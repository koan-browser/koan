// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_import_summary.h"

#include <algorithm>
#include <set>
#include <string>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/browser/ui/browser_window/public/browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "koan/browser/containers/koan_container_extensions.h"
#include "koan/browser/importer/koan_extension_import.h"
#include "koan/browser/importer/koan_imported_extensions.h"
#include "koan/browser/importer/koan_install_tabs.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_toast.h"

namespace koan {

namespace {

// A sentence or three: longer than Zen's 2 s.
constexpr base::TimeDelta kSummaryTimeout = base::Seconds(10);

// How long a closer keeps working after the import: an extension's service
// worker starts and gets runtime.onInstalled a moment after its install.
constexpr base::TimeDelta kTabCloserGrace = base::Seconds(10);

std::u16string& LastSummary() {
  static base::NoDestructor<std::u16string> text;
  return *text;
}

// Closes the tab of `contents`, if it is still one.
void CloseTab(base::WeakPtr<content::WebContents> contents) {
  tabs::TabInterface* tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents.get())
               : nullptr;
  BrowserWindowInterface* browser =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  TabStripModel* model = browser ? browser->GetTabStripModel() : nullptr;
  const int index = model ? model->GetIndexOfWebContents(contents.get())
                          : TabStripModel::kNoTab;
  if (index != TabStripModel::kNoTab) {
    model->CloseWebContentsAt(index, TabCloseTypes::CLOSE_NONE);
  }
}

class ExtensionTabCloserImpl : public ExtensionTabCloser,
                               public BrowserCollectionObserver,
                               public TabStripModelObserver,
                               public ProfileObserver {
 public:
  ExtensionTabCloserImpl(base::span<Profile* const> profiles,
                         std::map<std::string, std::string> names)
      : names_(std::move(names)) {
    // It may outlive the profiles (a task that ends it is destroyed only at
    // shutdown): it lets go of each when it goes.
    for (Profile* profile : profiles) {
      Profile* original = profile->GetOriginalProfile();
      if (profiles_.insert(original).second) {
        observed_profiles_.AddObservation(original);
      }
    }
    // Every window: a tab of one of Koan's real profiles is in a window of
    // the host's (#758, #799), and is matched by its own profile.
    if (profiles_.empty()) {
      return;
    }
    GlobalBrowserCollection* browsers = GlobalBrowserCollection::GetInstance();
    browsers_.Observe(browsers);
    browsers->ForEach([&](BrowserWindowInterface* browser) {
      Watch(browser);
      return true;
    });
  }
  ExtensionTabCloserImpl(const ExtensionTabCloserImpl&) = delete;
  ExtensionTabCloserImpl& operator=(const ExtensionTabCloserImpl&) = delete;
  ~ExtensionTabCloserImpl() override = default;

  // ExtensionTabCloser:
  std::vector<std::string> closed() const override { return closed_; }
  void SetOnClosed(base::RepeatingClosure on_closed) override {
    on_closed_ = std::move(on_closed);
  }

 private:
  void Watch(BrowserWindowInterface* browser) {
    TabStripModel* model = browser->GetTabStripModel();
    // (TabStripModelObserver stops observing its models when it goes.)
    if (model && watched_.insert(model).second) {
      model->AddObserver(this);
    }
  }

  // BrowserCollectionObserver:
  void OnBrowserCreated(BrowserWindowInterface* browser) override {
    Watch(browser);
  }

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override {
    observed_profiles_.RemoveObservation(profile);
    if (const auto it = profiles_.find(profile); it != profiles_.end()) {
      profiles_.erase(it);
    }
    if (profiles_.empty()) {
      browsers_.Reset();
    }
  }

  // Whether `contents` is a tab of one of the profiles (or of one's
  // off-the-record profile).
  bool IsWatched(content::WebContents* contents) const {
    Profile* profile =
        Profile::FromBrowserContext(contents->GetBrowserContext());
    return profile && profiles_.contains(profile->GetOriginalProfile());
  }

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override {
    if (change.type() != TabStripModelChange::kInserted) {
      return;
    }
    // Added by an API call of one of the extensions being imported.
    const auto it = names_.find(std::string(containers::CallingExtensionId()));
    if (it == names_.end()) {
      return;
    }
    bool closing = false;
    for (const TabStripModelChange::ContentsWithIndex& inserted :
         change.GetInsert()->contents) {
      if (!IsWatched(inserted.contents)) {
        continue;
      }
      closing = true;
      LOG(INFO) << "Koan import: closing a tab " << it->second
                << " opened on install";
      if (!std::ranges::contains(closed_, it->second)) {
        closed_.push_back(it->second);
      }
      // Not while the tab strip tells its observers.
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(&CloseTab, inserted.contents->GetWeakPtr()));
    }
    if (!closing) {
      return;
    }
    // Through a weak pointer: the closer may be gone by then (its grace
    // ended, the profile went), and with it what `on_closed_` points at.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&ExtensionTabCloserImpl::RunOnClosed,
                                  weak_factory_.GetWeakPtr()));
  }

  void RunOnClosed() {
    if (on_closed_) {
      on_closed_.Run();
    }
  }
  void OnTabStripModelDestroyed(TabStripModel* model) override {
    watched_.erase(model);
  }

  const std::map<std::string, std::string> names_;
  std::vector<std::string> closed_;
  base::RepeatingClosure on_closed_;
  base::ScopedObservation<BrowserCollection, BrowserCollectionObserver>
      browsers_{this};
  std::set<raw_ptr<Profile, SetExperimental>> profiles_;
  base::ScopedMultiSourceObservation<Profile, ProfileObserver>
      observed_profiles_{this};
  std::set<raw_ptr<TabStripModel, SetExperimental>> watched_;
  base::WeakPtrFactory<ExtensionTabCloserImpl> weak_factory_{this};
};

}  // namespace

std::unique_ptr<ExtensionTabCloser> CloseTabsOpenedOnInstall(
    Profile* profile,
    std::map<std::string, std::string> names) {
  return CloseTabsOpenedOnInstall(base::span_from_ref(profile),
                                  std::move(names));
}

std::unique_ptr<ExtensionTabCloser> CloseTabsOpenedOnInstall(
    base::span<Profile* const> profiles,
    std::map<std::string, std::string> names) {
  return std::make_unique<ExtensionTabCloserImpl>(profiles, std::move(names));
}

namespace importer {

base::OnceClosure CloseTabsOpenedOnInstallSoon(
    Profile* profile,
    std::map<std::string, std::string> names) {
  return base::BindOnce(
      [](std::unique_ptr<ExtensionTabCloser> closer) {
        // A while longer, then it goes.
        base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
            FROM_HERE, base::DoNothingWithBoundArgs(std::move(closer)),
            kTabCloserGrace);
      },
      CloseTabsOpenedOnInstall(profile, std::move(names)));
}

}  // namespace importer

namespace {

// An import's summary and its tab closer, for the closer's last while.
struct SummaryWithCloser {
  base::WeakPtr<Profile> profile;
  importer::ExtensionImportResult result;
  std::unique_ptr<ExtensionTabCloser> closer;
};

}  // namespace

void ShowExtensionImportSummary(Profile* profile,
                                importer::ExtensionImportResult result,
                                std::unique_ptr<ExtensionTabCloser> closer,
                                bool show_now) {
  auto summary = std::make_unique<SummaryWithCloser>();
  summary->profile = profile ? profile->GetWeakPtr() : nullptr;
  summary->result = std::move(result);
  summary->result.welcome_closed = closer->closed();
  if (show_now) {
    ShowExtensionImportSummary(profile, summary->result);
  }
  // Unretained: `summary` owns the closer, which runs it only while it lives
  // (posted through its own weak pointer).
  closer->SetOnClosed(base::BindRepeating(
      [](SummaryWithCloser* summary) {
        summary->result.welcome_closed = summary->closer->closed();
        ShowExtensionImportSummary(summary->profile.get(), summary->result);
      },
      base::Unretained(summary.get())));
  summary->closer = std::move(closer);
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, base::DoNothingWithBoundArgs(std::move(summary)),
      kTabCloserGrace);
}

std::u16string LastExtensionImportSummaryForTesting() {
  return LastSummary();
}

void ShowExtensionImportSummary(Profile* profile,
                                const importer::ExtensionImportResult& result) {
  const std::u16string text = importer::ExtensionImportSummary(
      result.brought_ids.size(), result.pending, result.not_in_store,
      result.not_brought, result.welcome_closed);
  if (!profile || text.empty()) {
    return;
  }
  LastSummary() = text;
  LOG(INFO) << "Koan import: " << text;
  KoanToast* toast = nullptr;
  ProfileBrowserCollection::GetForProfile(profile)->ForEach(
      [&](BrowserWindowInterface* browser) {
        BrowserView* browser_view =
            BrowserView::GetBrowserViewForBrowser(browser);
        KoanBrowserViewController* controller =
            browser_view ? KoanBrowserViewController::From(browser_view)
                         : nullptr;
        if (browser->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
            !controller || !controller->toast()) {
          return true;
        }
        toast = controller->toast();
        return false;
      },
      BrowserCollection::Order::kActivation);
  if (toast) {
    toast->Show(text, std::u16string(), std::u16string(), std::u16string(),
                kSummaryTimeout);
  }
}

void ResumePendingExtensionImport(Profile* profile) {
  if (!profile || profile->IsOffTheRecord()) {
    return;
  }
  // The pages the pending extensions open once installed (#697).
  std::map<std::string, std::string> names;
  for (const base::Value& entry :
       profile->GetPrefs()->GetList(prefs::kImportPendingExtensions)) {
    if (std::optional<importer::ImportedExtension> extension =
            entry.is_dict()
                ? importer::PendingExtensionFromDict(entry.GetDict())
                : std::nullopt) {
      names.emplace(extension->id, extension->name);
    }
  }
  if (names.empty()) {
    importer::ResumeExtensionImport(profile, base::DoNothing());
    return;
  }
  importer::ResumeExtensionImport(
      profile, base::BindOnce(
                   [](base::WeakPtr<Profile> profile,
                      std::unique_ptr<ExtensionTabCloser> closer,
                      importer::ExtensionImportResult result) {
                     // Not at every start while they still can't come.
                     const bool show = !result.brought_ids.empty() ||
                                       !result.not_in_store.empty() ||
                                       !result.not_brought.empty() ||
                                       !closer->closed().empty();
                     ShowExtensionImportSummary(profile.get(),
                                                std::move(result),
                                                std::move(closer), show);
                   },
                   profile->GetWeakPtr(),
                   CloseTabsOpenedOnInstall(profile, std::move(names))));
}

}  // namespace koan
