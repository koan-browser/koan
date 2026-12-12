// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_pinned_tabs.h"

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/auto_reset.h"
#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/strings/utf_string_conversions.h"
#include "base/supports_user_data.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_manager_observer.h"
#include "chrome/browser/resource_coordinator/lifecycle_unit_state.mojom.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_external.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/ui/browser_tabrestore.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/tabs/tab_strip_user_gesture_details.h"
#include "chrome/common/webui_url_constants.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/content/content_serialized_navigation_builder.h"
#include "components/sessions/content/content_serialized_navigation_driver.h"
#include "components/sessions/content/extended_info_handler.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/session_constants.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_details.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "content/public/common/referrer.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"

#if BUILDFLAG(IS_MAC)
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/location.h"
#include "base/path_service.h"
#include "base/task/thread_pool.h"
#include "chrome/common/chrome_paths.h"
#endif

namespace koan {

namespace {

// The profile pref with the list.
constexpr char kPinnedTabsPref[] = "koan.pinned_tabs";

// The extended info key in the session file, and the entries' user data key:
// the id of the list entry a tab shows.
constexpr char kPinnedIdKey[] = "koan_pinned_id";

// The entry id on a tab's navigation entries ------------------------------

class PinnedIdData : public base::SupportsUserData::Data {
 public:
  explicit PinnedIdData(std::string id) : id_(std::move(id)) {}

  // Copied with the entry (a duplicated tab, a restored one).
  std::unique_ptr<base::SupportsUserData::Data> Clone() override {
    return std::make_unique<PinnedIdData>(id_);
  }

  const std::string& id() const { return id_; }

 private:
  const std::string id_;
};

std::string EntryPinnedId(content::NavigationEntry* entry) {
  auto* data = static_cast<PinnedIdData*>(entry->GetUserData(kPinnedIdKey));
  return data ? data->id() : std::string();
}

// Writes and reads the id with each navigation entry Chrome saves.
class PinnedIdInfoHandler : public sessions::ExtendedInfoHandler {
 public:
  std::string GetExtendedInfo(content::NavigationEntry* entry) const override {
    return EntryPinnedId(entry);
  }

  void RestoreExtendedInfo(const std::string& info,
                           content::NavigationEntry* entry) override {
    if (!info.empty()) {
      entry->SetUserData(kPinnedIdKey, std::make_unique<PinnedIdData>(info));
    }
  }
};

// Any entry's id (they all carry the same one), newest first.
std::string FindPinnedId(content::WebContents* contents) {
  content::NavigationController& controller = contents->GetController();
  for (int i = controller.GetEntryCount() - 1; i >= 0; --i) {
    std::string id = EntryPinnedId(controller.GetEntryAtIndex(i));
    if (!id.empty()) {
      return id;
    }
  }
  return std::string();
}

// Tells the session about entries [from, to) again, now with (or without)
// the id.
void SaveEntries(content::WebContents* contents, int from, int to) {
  SessionService* service = SessionServiceFactory::GetForProfileIfExisting(
      Profile::FromBrowserContext(contents->GetBrowserContext()));
  if (!service) {
    return;  // Incognito, or no session.
  }
  const SessionID window_id =
      sessions::SessionTabHelper::IdForWindowContainingTab(contents);
  const SessionID tab_id = sessions::SessionTabHelper::IdForTab(contents);
  if (!window_id.is_valid() || !tab_id.is_valid()) {
    return;
  }
  content::NavigationController& controller = contents->GetController();
  for (int i = std::max(from, 0); i < std::min(to, controller.GetEntryCount());
       ++i) {
    content::NavigationEntry* entry = controller.GetEntryAtIndex(i);
    if (entry->IsInitialEntry()) {
      continue;
    }
    service->UpdateTabNavigation(
        window_id, tab_id,
        sessions::ContentSerializedNavigationBuilder::FromNavigationEntry(
            i, entry));
  }
}

// Gives every entry of `contents` the id `id` (none when empty), and saves
// the ones the session keeps (as SessionServiceBase::BuildCommandsForTab
// picks them).
void SetPinnedId(content::WebContents* contents, const std::string& id) {
  content::NavigationController& controller = contents->GetController();
  for (int i = 0; i < controller.GetEntryCount(); ++i) {
    content::NavigationEntry* entry = controller.GetEntryAtIndex(i);
    if (id.empty()) {
      entry->RemoveUserData(kPinnedIdKey);
    } else {
      entry->SetUserData(kPinnedIdKey, std::make_unique<PinnedIdData>(id));
    }
  }
  const int current = controller.GetCurrentEntryIndex();
  SaveEntries(contents, current - sessions::gMaxPersistNavigationCount,
              current + sessions::gMaxPersistNavigationCount);
}

// Chrome's "Choose a tab" page (chrome::NewSplitTab), the placeholder half
// of a split until a tab is picked. Split from a pinned tab, it is pinned too
// (a split is pinned or not as a whole), but it is never a pin of its own: it
// gets no entry, so it isn't saved in the list, brought back after a restart
// or copied to other windows. Out of a split it closes itself (the
// tab_search/split_view/app.ts patch). The tab picked in it takes its place
// and is adopted like any newly pinned tab.
bool IsSplitPickerUrl(const GURL& url) {
  // The spec, as search::IsSplitViewNewTabPage compares it.
  return url.is_valid() &&
         url.spec() == chrome::kChromeUISplitViewNewTabPageURL;
}

bool IsSplitPicker(content::WebContents* contents) {
  // Its first load may not have committed yet.
  return IsSplitPickerUrl(contents->GetLastCommittedURL()) ||
         (!contents->GetLastCommittedURL().is_valid() &&
          IsSplitPickerUrl(contents->GetVisibleURL()));
}

// Where the list's entry `k` goes in `model`: the index of its `k`th pinned
// tab that isn't a split picker (a picker keeps its place beside the tab it
// was split from), or the end of the pinned tabs. `placing` is the tab put
// there, if it is in `model` already. A place inside a split is moved past
// the picker that is that split's other half: put between the halves, a tab
// ends the split (TabStripModel removes a split that an insert or a move
// would break), and the picker closes.
int PinnedSlot(TabStripModel* model,
               int k,
               const tabs::TabInterface* placing = nullptr) {
  const int end = model->IndexOfFirstNonPinnedTab();
  const int from =
      placing ? model->GetIndexOfTab(placing) : TabStripModel::kNoTab;
  for (int i = 0; i < end; ++i) {
    tabs::TabInterface* tab = model->GetTabAtIndex(i);
    if (IsSplitPicker(tab->GetContents()) || k-- != 0) {
      continue;
    }
    if (tab == placing || !tab->IsSplit()) {
      return i;
    }
    auto its_picker = [&](int j) {
      tabs::TabInterface* other = model->GetTabAtIndex(j);
      return other->GetSplit() == tab->GetSplit() &&
             IsSplitPicker(other->GetContents());
    };
    if (from != TabStripModel::kNoTab && from < i) {
      // Moved down, the tab lands after `tab`: after its picker too.
      while (i + 1 < end && its_picker(i + 1)) {
        ++i;
      }
    } else {
      // Inserted or moved up, it lands before `tab`: before its picker too.
      while (i > 0 && its_picker(i - 1)) {
        --i;
      }
    }
    return i;
  }
  return end;
}

// The profile's list ------------------------------------------------------

struct Entry {
  std::string id;
  GURL url;
  std::u16string title;
  bool tile = false;
};

void ScheduleReconcile();

// Lives on the profile. A regular profile loads it from its pref and writes
// it back at once on every change; an off-the-record one keeps it in memory.
class PinnedList : public base::SupportsUserData::Data {
 public:
  static PinnedList* For(Profile* profile) {
    static const char kKey = 0;
    auto* list = static_cast<PinnedList*>(profile->GetUserData(&kKey));
    if (!list) {
      auto owned = std::make_unique<PinnedList>(profile);
      list = owned.get();
      profile->SetUserData(&kKey, std::move(owned));
    }
    return list;
  }

  explicit PinnedList(Profile* profile) : profile_(profile) {
    if (profile->IsOffTheRecord()) {
      return;
    }
    for (const base::Value& value :
         profile->GetPrefs()->GetList(kPinnedTabsPref)) {
      const base::DictValue* dict = value.GetIfDict();
      const std::string* id = dict ? dict->FindString("id") : nullptr;
      const std::string* url = dict ? dict->FindString("url") : nullptr;
      // A split picker saved before it was kept out of the list (#830):
      // brought back, it opened a lone picker that crashed the browser.
      if (!id || id->empty() || !url || !GURL(*url).is_valid() ||
          IsSplitPickerUrl(GURL(*url)) || Find(*id)) {
        continue;
      }
      const std::string* title = dict->FindString("title");
      entries_.push_back({*id, GURL(*url),
                          title ? base::UTF8ToUTF16(*title) : std::u16string(),
                          dict->FindBool("tile").value_or(false)});
    }
    Normalize();
  }

  const std::vector<Entry>& entries() const { return entries_; }

  const Entry* Find(std::string_view id) const {
    int index = IndexOf(id);
    return index < 0 ? nullptr : &entries_[index];
  }

  int IndexOf(std::string_view id) const {
    for (size_t i = 0; i < entries_.size(); ++i) {
      if (entries_[i].id == id) {
        return static_cast<int>(i);
      }
    }
    return -1;
  }

  int TileCount() const {
    return static_cast<int>(
        std::ranges::count_if(entries_, [](const Entry& e) { return e.tile; }));
  }

  // Adds `entry` right after the entry `after`, or first of its kind when
  // there is none (the list keeps tiles first).
  void Insert(Entry entry, std::string_view after) {
    if (Find(entry.id)) {
      return;
    }
    const int index = IndexAfter(after, entry.tile);
    entries_.insert(entries_.begin() + index, std::move(entry));
    Changed(Write::kNow);
  }

  void Remove(std::string_view id) {
    int index = IndexOf(id);
    if (index < 0) {
      return;
    }
    // Other windows' copies of it are judged by it a moment later
    // (PinnedTabsController::Reconcile).
    if (removed_urls_.size() >= 64) {
      removed_urls_.clear();
    }
    removed_urls_[entries_[index].id] = entries_[index].url;
    entries_.erase(entries_.begin() + index);
    Changed(Write::kNow);
  }

  // The pinned URL of `id`, in the list or removed from it in this run.
  GURL UrlOf(std::string_view id) const {
    if (const Entry* entry = Find(id)) {
      return entry->url;
    }
    auto it = removed_urls_.find(std::string(id));
    return it == removed_urls_.end() ? GURL() : it->second;
  }

  // Moves `id` right after `after`, as Insert() places it.
  void Move(std::string_view id, std::string_view after) {
    int from = IndexOf(id);
    if (from < 0 || id == after) {
      return;
    }
    Entry entry = std::move(entries_[from]);
    entries_.erase(entries_.begin() + from);
    const int index = IndexAfter(after, entry.tile);
    entries_.insert(entries_.begin() + index, std::move(entry));
    Changed(Write::kSoon);
  }

  // Makes `id` a tile or a row, at `index` among its new kind. False when
  // the tiles are full.
  bool SetTile(std::string_view id, bool tile, int index) {
    int from = IndexOf(id);
    if (from < 0 ||
        (tile && !entries_[from].tile && TileCount() >= kMaxPinnedTiles)) {
      return false;
    }
    Entry entry = std::move(entries_[from]);
    entries_.erase(entries_.begin() + from);
    entry.tile = tile;
    const int tiles = TileCount();
    index = tile
                ? std::clamp(index, 0, tiles)
                : tiles + std::clamp(index, 0,
                                     static_cast<int>(entries_.size()) - tiles);
    entries_.insert(entries_.begin() + index, std::move(entry));
    Changed(Write::kSoon);
    return true;
  }

 private:
  int IndexAfter(std::string_view after, bool tile) const {
    const int at = after.empty() ? -1 : IndexOf(after);
    return at >= 0 ? at + 1 : (tile ? 0 : TileCount());
  }

  // Tiles first, in their order, then rows; no more tiles than the cap.
  void Normalize() {
    std::ranges::stable_partition(entries_,
                                  [](const Entry& e) { return e.tile; });
    int tiles = 0;
    for (Entry& entry : entries_) {
      if (entry.tile && ++tiles > kMaxPinnedTiles) {
        entry.tile = false;
      }
    }
  }

  // When the list reaches the disk.
  enum class Write {
    // Now: an entry came or went, and a crash right after must not lose it.
    // The session file, written a few seconds later, is then behind the
    // list, never ahead of it.
    kNow,
    // With the profile's next scheduled write (order and tiles: a crash
    // loses only the change, Reconcile() lays the tabs out by the list).
    kSoon,
  };

  void Changed(Write write) {
    Normalize();
    if (!profile_->IsOffTheRecord()) {
      base::ListValue list;
      for (const Entry& entry : entries_) {
        list.Append(base::DictValue()
                        .Set("id", entry.id)
                        .Set("url", entry.url.spec())
                        .Set("title", entry.title)
                        .Set("tile", entry.tile));
      }
      PrefService* prefs = profile_->GetPrefs();
      prefs->SetList(kPinnedTabsPref, std::move(list));
      if (write == Write::kNow) {
        prefs->CommitPendingWrite();
      }
    }
    ScheduleReconcile();
  }

  raw_ptr<Profile> profile_;
  std::vector<Entry> entries_;
  // Entries removed in this run, by id: their pinned URLs.
  std::map<std::string, GURL> removed_urls_;
};

std::string IdOf(tabs::TabInterface* tab) {
  return FindPinnedId(tab->GetContents());
}

PinnedList* ListFor(TabStripModel* model) {
  return PinnedList::For(model->profile());
}

// The entry of the nearest pinned tab before `index` of `model` that has
// one: where a tab at `index` goes in the list (right after it). Empty when
// none.
std::string EntryBefore(TabStripModel* model, int index) {
  PinnedList* list = ListFor(model);
  for (int i = std::min(index, model->count()) - 1; i >= 0; --i) {
    tabs::TabInterface* before = model->GetTabAtIndex(i);
    if (!before->IsPinned()) {
      continue;
    }
    std::string id = IdOf(before);
    if (list->Find(id)) {
      return id;
    }
  }
  return std::string();
}

// Same page, ignoring the fragment (a web app's in-page state).
bool IsSamePage(const GURL& a, const GURL& b) {
  return a.GetWithoutRef() == b.GetWithoutRef();
}

void Unload(content::WebContents* contents) {
  if (auto* lifecycle =
          resource_coordinator::TabLifecycleUnitExternal::FromWebContents(
              contents)) {
    lifecycle->DiscardTab(::mojom::LifecycleUnitDiscardReason::EXTERNAL);
  }
}

// Per pinned tab: carries the id onto each new page, and unloads a tab sent
// back to its pinned URL once that page has loaded.
class PinnedTabHelper : public content::WebContentsObserver,
                        public content::WebContentsUserData<PinnedTabHelper> {
 public:
  ~PinnedTabHelper() override = default;

  // Unload the tab when its current load stops, unless it is selected first.
  void UnloadWhenLoaded() { unload_when_loaded_ = true; }

  // content::WebContentsObserver:
  void NavigationEntryCommitted(
      const content::LoadCommittedDetails& details) override {
    tabs::TabInterface* tab =
        tabs::TabInterface::MaybeGetFromContents(web_contents());
    if (tab && details.is_main_frame) {
      // Its page now has its own title and icon (AddUnloadedTab).
      if (TabUIHelper* ui = TabUIHelper::From(tab)) {
        ui->ClearPendingNavigationState();
      }
    }
    if (!tab || !tab->IsPinned() || !details.entry ||
        !EntryPinnedId(details.entry).empty()) {
      return;
    }
    const std::string id = FindPinnedId(web_contents());
    if (id.empty()) {
      return;
    }
    // SessionTabHelper saved this entry a moment ago, without the id.
    details.entry->SetUserData(kPinnedIdKey,
                               std::make_unique<PinnedIdData>(id));
    const int index =
        web_contents()->GetController().GetLastCommittedEntryIndex();
    SaveEntries(web_contents(), index, index + 1);
  }

  void DidStopLoading() override {
    if (!unload_when_loaded_) {
      return;
    }
    unload_when_loaded_ = false;
    // Not from inside the load's own notification.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&PinnedTabHelper::UnloadIfHidden,
                                  weak_factory_.GetWeakPtr()));
  }

  void OnVisibilityChanged(content::Visibility visibility) override {
    if (visibility == content::Visibility::VISIBLE) {
      unload_when_loaded_ = false;  // Selected again: keep it.
    }
  }

 private:
  friend class content::WebContentsUserData<PinnedTabHelper>;

  explicit PinnedTabHelper(content::WebContents* contents)
      : content::WebContentsObserver(contents),
        content::WebContentsUserData<PinnedTabHelper>(*contents) {}

  void UnloadIfHidden() {
    tabs::TabInterface* tab =
        tabs::TabInterface::MaybeGetFromContents(web_contents());
    if (tab && !tab->IsActivated() && !IsTabUnloaded(tab)) {
      Unload(web_contents());
    }
  }

  bool unload_when_loaded_ = false;
  base::WeakPtrFactory<PinnedTabHelper> weak_factory_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(PinnedTabHelper);

// Keeping windows in line with their list ---------------------------------

bool IsNormalWindow(BrowserWindowInterface* browser) {
  return browser->GetType() == BrowserWindowInterface::TYPE_NORMAL;
}

// Watches every normal window. A user's change to a window's pinned tabs
// changes the list; a change of the list (from any window) reconciles every
// window, in a posted task. Reconciling never reads a window's state back
// into the list, except to take in a pinned tab that has no entry at all.
class PinnedTabsController : public BrowserCollectionObserver,
                             public TabStripModelObserver,
                             public ProfileManagerObserver {
 public:
  static PinnedTabsController& Get() {
    static base::NoDestructor<PinnedTabsController> controller;
    return *controller;
  }

  void Start() {
    GlobalBrowserCollection* browsers = GlobalBrowserCollection::GetInstance();
    browsers_.Observe(browsers);
    if (ProfileManager* profiles = g_browser_process->profile_manager()) {
      profiles_.Observe(profiles);
    }
    browsers->ForEach([this](BrowserWindowInterface* browser) {
      OnBrowserCreated(browser);
      return true;
    });
    restored_subscription_ = SessionRestore::RegisterOnSessionRestoredCallback(
        base::BindRepeating([](Profile*, int) { ScheduleReconcile(); }));
  }

  void Schedule() {
    if (scheduled_) {
      return;
    }
    scheduled_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&PinnedTabsController::ReconcileAll,
                                  weak_factory_.GetWeakPtr()));
  }

  // BrowserCollectionObserver:
  void OnBrowserCreated(BrowserWindowInterface* browser) override {
    TabStripModel* model = browser->GetTabStripModel();
    if (!IsNormalWindow(browser) || !model) {
      return;
    }
    // A window reopened from Recently closed (Ctrl+Shift+T): its pinned
    // tabs are what was pinned when it closed, so the list, not they, says
    // what is pinned now.
    if (IsTabRestoreRunning(browser->GetProfile())) {
      reopened_windows_.insert(browser);
    }
    model->AddObserver(this);
    Schedule();
  }

  void OnBrowserClosed(BrowserWindowInterface* browser) override {
    reopened_windows_.erase(browser);
  }

  // ProfileManagerObserver: teardown destroys the profile manager (every
  // window is gone by then) before GlobalFeatures, which owns the browser
  // collection. This controller is never destroyed, so an observation left
  // on the collection would dangle (fatal with dangling-pointer checks).
  void OnProfileManagerDestroying() override {
    browsers_.Reset();
    profiles_.Reset();
  }

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override {
    if (applying_) {
      return;
    }
    switch (change.type()) {
      case TabStripModelChange::kInserted:
        for (const auto& inserted : change.GetInsert()->contents) {
          if (inserted.tab->IsPinned()) {
            // Session restore's tabs are reconciled once it is done, and so
            // are those of a window reopened from Recently closed (a pin
            // removed since it closed stays removed); any other pinned tab
            // arriving with no entry (a reopened closed tab, an extension)
            // is pinned by the user.
            if (!SessionRestore::IsRestoring(model->profile()) &&
                !IsReopenedWindow(model)) {
              Adopt(model, inserted.tab);
            }
            Schedule();
          }
        }
        return;
      case TabStripModelChange::kRemoved:
        for (const auto& removed : change.GetRemove()->contents) {
          // The tab menu's Close, an extension: the pin goes, everywhere.
          // A window closing takes its tabs, not the pins. (Only pinned tabs
          // carry an id: unpinning clears it.)
          if ((removed.remove_reason != TabRemovedReason::kDeleted &&
               removed.remove_reason !=
                   TabRemovedReason::kDeletedAndExpandSidePanel) ||
              model->closing_all()) {
            continue;
          }
          ListFor(model)->Remove(FindPinnedId(removed.contents));
        }
        return;
      case TabStripModelChange::kMoved: {
        const TabStripModelChange::Move* move = change.GetMove();
        if (!move->tab->IsPinned()) {
          return;
        }
        ListFor(model)->Move(IdOf(move->tab),
                             EntryBefore(model, move->to_index));
        return;
      }
      case TabStripModelChange::kReplaced:
        if (change.GetReplace()->tab->IsPinned()) {
          Schedule();  // The new contents needs its helper.
        }
        return;
      case TabStripModelChange::kSelectionOnly:
        return;
    }
  }

  void OnTabPinnedStateChanged(tabs::TabInterface* tab, int index) override {
    if (applying_) {
      return;
    }
    TabStripModel* model =
        tab->GetBrowserWindowInterface()
            ? tab->GetBrowserWindowInterface()->GetTabStripModel()
            : nullptr;
    if (!model) {
      return;
    }
    if (tab->IsPinned()) {
      Adopt(model, tab);
      return;
    }
    // Unpinned: the pin goes everywhere; this tab stays as a normal tab.
    const std::string id = IdOf(tab);
    if (!id.empty()) {
      SetPinnedId(tab->GetContents(), std::string());
      ListFor(model)->Remove(id);
    }
  }

  void OnTabStripModelDestroyed(TabStripModel* model) override {
    model->RemoveObserver(this);
  }

  base::CallbackListSubscription AddChangedCallback(
      base::RepeatingClosure callback) {
    return changed_callbacks_.Add(std::move(callback));
  }

  // While it lives, the controller's own changes aren't read as the user's.
  base::AutoReset<bool> Applying() {
    return base::AutoReset<bool>(&applying_, true);
  }

 private:
  friend class base::NoDestructor<PinnedTabsController>;

  PinnedTabsController() = default;
  ~PinnedTabsController() override = default;

  static bool IsTabRestoreRunning(Profile* profile) {
    sessions::TabRestoreService* service =
        TabRestoreServiceFactory::GetForProfileIfExisting(profile);
    return service && service->IsRestoring();
  }

  // `model` is a window being reopened from Recently closed right now.
  bool IsReopenedWindow(TabStripModel* model) {
    return std::ranges::any_of(
        reopened_windows_, [&](BrowserWindowInterface* browser) {
          return browser->GetTabStripModel() == model &&
                 IsTabRestoreRunning(browser->GetProfile());
        });
  }

  // A pinned `tab` with no entry in its profile's list gets one, at its
  // place: it takes its current page as its pinned URL.
  void Adopt(TabStripModel* model, tabs::TabInterface* tab) {
    PinnedList* list = ListFor(model);
    content::WebContents* contents = tab->GetContents();
    if (IsSplitPicker(contents)) {
      return;
    }
    std::string id = IdOf(tab);
    if (list->Find(id)) {
      return;  // Another window's copy, moved here.
    }
    if (id.empty()) {
      id = base::Uuid::GenerateRandomV4().AsLowercaseString();
    }
    SetPinnedId(contents, id);
    PinnedTabHelper::CreateForWebContents(contents);
    const int index = model->GetIndexOfTab(tab);
    GURL url = contents->GetLastCommittedURL();
    if (!url.is_valid() || url.is_empty()) {
      url = contents->GetVisibleURL();
    }
    list->Insert({id, url, contents->GetTitle(), /*tile=*/false},
                 EntryBefore(model, index));
  }

  void ReconcileAll() {
    scheduled_ = false;
    // A reopen is done once its task is: a later one into the same window
    // (a single closed tab) is the user's.
    std::erase_if(reopened_windows_, [](BrowserWindowInterface* browser) {
      return !IsTabRestoreRunning(browser->GetProfile());
    });
    bool restoring = false;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* browser) {
          restoring |= SessionRestore::IsRestoring(browser->GetProfile());
          Reconcile(browser);
          return true;
        });
    changed_callbacks_.Notify();
    // Session restore's "restored" callback can come before it stops
    // counting as restoring (its restorer is deleted later, or runs a nested
    // loop); try again shortly, until it is done.
    if (restoring) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,
          base::BindOnce(&PinnedTabsController::Schedule,
                         weak_factory_.GetWeakPtr()),
          base::Milliseconds(250));
    }
  }

  // Makes `browser`'s pinned tabs one per entry of its profile's list, in
  // order: pinned tabs with no entry are taken in, stale copies and
  // duplicates go, missing entries get an unloaded tab. A copy of an entry
  // removed in this run is closed quietly when it only shows its pinned page
  // (nothing is lost), and unpinned into a normal tab when someone may be
  // using it: it is the selected tab, or it is away from its pinned page. A
  // copy whose entry this run never knew is unpinned while the list is empty
  // (the list was lost), and otherwise closed unless it is selected.
  void Reconcile(BrowserWindowInterface* browser) {
    TabStripModel* model = browser->GetTabStripModel();
    Profile* profile = browser->GetProfile();
    if (!IsNormalWindow(browser) || !model || browser->IsDeleteScheduled() ||
        model->closing_all() || SessionRestore::IsRestoring(profile)) {
      return;
    }
    PinnedList* list = PinnedList::For(profile);

    // Pinned tabs with no id at all: pinned before this code, or by a path
    // that didn't say. They join the list (Adopt leaves out split pickers).
    for (int i = 0; i < model->IndexOfFirstNonPinnedTab(); ++i) {
      tabs::TabInterface* tab = model->GetTabAtIndex(i);
      if (IdOf(tab).empty()) {
        Adopt(model, tab);
      }
    }

    base::AutoReset<bool> applying(&applying_, true);

    // One tab per entry: the active one, else a loaded one, else the first.
    std::map<std::string, tabs::TabInterface*> keep;
    // Copies of removed entries, and second copies of an entry (a tab moved
    // in from another window, a duplicated tab).
    std::vector<tabs::TabInterface*> stale;
    std::vector<tabs::TabInterface*> duplicates;
    for (int i = 0; i < model->IndexOfFirstNonPinnedTab(); ++i) {
      tabs::TabInterface* tab = model->GetTabAtIndex(i);
      const std::string id = IdOf(tab);
      // A split picker stays with the tab it was split from. One restored
      // from a list that still held it (#830) loses that entry's id.
      if (IsSplitPicker(tab->GetContents())) {
        if (!id.empty()) {
          SetPinnedId(tab->GetContents(), std::string());
        }
        continue;
      }
      if (!list->Find(id)) {
        stale.push_back(tab);
        continue;
      }
      auto it = keep.find(id);
      if (it == keep.end()) {
        keep[id] = tab;
        continue;
      }
      const auto rank = [](tabs::TabInterface* t) {
        return t->IsActivated() ? 2 : IsTabUnloaded(t) ? 0 : 1;
      };
      if (rank(tab) > rank(it->second)) {
        duplicates.push_back(it->second);
        it->second = tab;
      } else {
        duplicates.push_back(tab);
      }
    }
    // A copy that goes is closed quietly when nothing in it is lost, and
    // otherwise unpinned into a normal tab: a stale copy that is selected or
    // away from its pinned page, a duplicate that is loaded (the user made
    // it, or moved it here).
    const auto release = [&](tabs::TabInterface* tab, bool keep_page) {
      const int index = model->GetIndexOfTab(tab);
      if (index == TabStripModel::kNoTab) {
        return;
      }
      if (keep_page || tab->IsActivated()) {
        SetPinnedId(tab->GetContents(), std::string());
        model->SetTabPinned(index, false);
      } else {
        model->CloseWebContentsAt(index, TabCloseTypes::CLOSE_NONE);
      }
    };
    // A copy whose id this run never knew, while the list has no entries at
    // all: the list pref was lost or reset, or the profile was copied without
    // its Preferences. Nothing says the user dropped it, so it stays,
    // unpinned. With a non-empty list such an id is an entry removed in an
    // earlier run (a reopened window still holds it), and the copy goes like
    // any other stale copy: closed unless it is selected.
    const bool list_lost = list->entries().empty();
    for (tabs::TabInterface* tab : stale) {
      const GURL pinned_url = list->UrlOf(IdOf(tab));
      const GURL& url = tab->GetContents()->GetLastCommittedURL();
      release(tab, pinned_url.is_valid()
                       ? !IsTabUnloaded(tab) && url.is_valid() &&
                             !IsSamePage(url, pinned_url)
                       : list_lost);
    }
    for (tabs::TabInterface* tab : duplicates) {
      release(tab, !IsTabUnloaded(tab));
    }

    // In the list's order, around split pickers; a missing entry gets an
    // unloaded tab.
    const std::vector<Entry>& entries = list->entries();
    for (size_t k = 0; k < entries.size(); ++k) {
      const Entry& entry = entries[k];
      auto it = keep.find(entry.id);
      const int slot = PinnedSlot(model, static_cast<int>(k),
                                  it != keep.end() ? it->second : nullptr);
      if (it != keep.end()) {
        PinnedTabHelper::CreateForWebContents(it->second->GetContents());
        const int index = model->GetIndexOfTab(it->second);
        if (index != slot) {
          model->MoveWebContentsAt(index, slot, /*select_after_move=*/false);
        }
        continue;
      }
      AddUnloadedTab(browser, entry, slot);
    }
  }

  // A pinned tab for `entry` at `index`, restored but not loaded: it loads
  // when selected, like a tab session restore brought back.
  void AddUnloadedTab(BrowserWindowInterface* browser,
                      const Entry& entry,
                      int index) {
    std::unique_ptr<content::NavigationEntry> nav =
        content::NavigationController::CreateNavigationEntry(
            entry.url, content::Referrer(), std::nullopt, std::nullopt,
            ui::PAGE_TRANSITION_AUTO_BOOKMARK, false, std::string(),
            browser->GetProfile(), nullptr);
    nav->SetTitle(entry.title);
    nav->SetUserData(kPinnedIdKey, std::make_unique<PinnedIdData>(entry.id));
    sessions::SerializedNavigationEntry serialized =
        sessions::ContentSerializedNavigationBuilder::FromNavigationEntry(
            0, nav.get());
    // The entry has never held a document, so the page state built from it
    // carries unset sequence numbers (-1). Saved that way, the tab comes
    // back after a restart with a renderer that is killed as it commits the
    // page (bad message RFH_INVALID_DOCUMENT_SEQUENCE_NUMBER): a sad face.
    // With no page state, restore builds one from the URL, as it does for
    // any entry the session has none for.
    // Note: .agents/notes/features/session-restore.md
    serialized.set_encoded_page_state(std::string());
    content::WebContents* contents = chrome::AddRestoredTab(
        browser, {serialized}, index, 0, std::string(), std::nullopt,
        /*select=*/false, /*pin=*/true, base::TimeTicks(), base::Time(),
        nullptr, sessions::SerializedUserAgentOverride(), {},
        /*from_session_restore=*/true, /*is_active_browser=*/false);
    if (!contents) {
      return;
    }
    PinnedTabHelper::CreateForWebContents(contents);
    // Until it loads, the entry's title and the icon history has for its
    // page (the tab has none of its own yet).
    if (tabs::TabInterface* tab =
            tabs::TabInterface::MaybeGetFromContents(contents)) {
      if (TabUIHelper* ui = TabUIHelper::From(tab)) {
        ui->SetPendingNavigationState(entry.url, entry.title);
      }
    }
  }

  base::ScopedObservation<GlobalBrowserCollection, BrowserCollectionObserver>
      browsers_{this};
  base::ScopedObservation<ProfileManager, ProfileManagerObserver> profiles_{
      this};
  base::CallbackListSubscription restored_subscription_;
  // Windows created while Recently closed was reopening something.
  std::set<raw_ptr<BrowserWindowInterface>> reopened_windows_;
  bool applying_ = false;
  bool scheduled_ = false;
  base::RepeatingClosureList changed_callbacks_;
  base::WeakPtrFactory<PinnedTabsController> weak_factory_{this};
};

void ScheduleReconcile() {
  PinnedTabsController::Get().Schedule();
}

// The tab other than `tab` the user was on last.
tabs::TabInterface* MostRecentlyUsedOther(TabStripModel* model,
                                          tabs::TabInterface* tab) {
  tabs::TabInterface* best = nullptr;
  base::TimeTicks best_time;
  for (int i = 0; i < model->count(); ++i) {
    tabs::TabInterface* other = model->GetTabAtIndex(i);
    if (other == tab) {
      continue;
    }
    const base::TimeTicks time = other->GetContents()->GetLastActiveTimeTicks();
    if (!best || time > best_time) {
      best = other;
      best_time = time;
    }
  }
  return best;
}

const Entry* EntryFor(tabs::TabInterface* tab) {
  if (!tab->IsPinned()) {
    return nullptr;
  }
  Profile* profile =
      Profile::FromBrowserContext(tab->GetContents()->GetBrowserContext());
  return PinnedList::For(profile)->Find(IdOf(tab));
}

}  // namespace

void StartPinnedTabs() {
  sessions::ContentSerializedNavigationDriver::GetInstance()
      ->RegisterExtendedInfoHandler(kPinnedIdKey,
                                    std::make_unique<PinnedIdInfoHandler>());
  PinnedTabsController::Get().Start();
#if BUILDFLAG(IS_MAC)
  // Confirm an in-place upgrade from Koan 0.0.4's macOS updater once this build
  // stays up cleanly for 10 s: removing Updates/install.json tells 0.0.4's
  // koan-update-helper that launch succeeded so quitting within 2 minutes will
  // not roll back to 0.0.4.
  base::FilePath user_data;
  if (base::PathService::Get(chrome::DIR_USER_DATA, &user_data)) {
    base::ThreadPool::PostDelayedTask(
        FROM_HERE,
        {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
         base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
        base::BindOnce(
            [](base::FilePath marker) {
              if (base::PathExists(marker)) {
                base::DeleteFile(marker);
              }
            },
            user_data.AppendASCII("Updates").AppendASCII("install.json")),
        base::Seconds(10));
  }
#endif
}

void RegisterPinnedTabPrefs(PrefRegistrySimple* registry) {
  registry->RegisterListPref(kPinnedTabsPref);
}

bool HandleCloseTabCommand(BrowserWindowInterface* browser) {
  TabStripModel* model = browser->GetTabStripModel();
  tabs::TabInterface* tab = model ? model->GetActiveTab() : nullptr;
  // A multiple selection or a split closes as Chrome closes it.
  if (!tab || !tab->IsPinned() || tab->IsSplit() ||
      model->selection_model().size() > 1) {
    return false;
  }
  ClosePinnedTab(browser, tab);
  return true;
}

GURL GetPinnedUrl(tabs::TabInterface* tab) {
  const Entry* entry = EntryFor(tab);
  return entry ? entry->url : GURL();
}

bool IsPinnedTile(tabs::TabInterface* tab) {
  const Entry* entry = EntryFor(tab);
  return entry && entry->tile;
}

bool CanBePinnedTile(tabs::TabInterface* tab) {
  if (IsPinnedTile(tab)) {
    return false;
  }
  Profile* profile =
      Profile::FromBrowserContext(tab->GetContents()->GetBrowserContext());
  return PinnedList::For(profile)->TileCount() < kMaxPinnedTiles;
}

bool PlacePinnedTab(BrowserWindowInterface* browser,
                    tabs::TabInterface* tab,
                    bool tile,
                    int index) {
  TabStripModel* model = browser->GetTabStripModel();
  if (!model || model->GetIndexOfTab(tab) == TabStripModel::kNoTab ||
      (tile && !IsPinnedTile(tab) && !CanBePinnedTile(tab))) {
    return false;
  }
  if (!tab->IsPinned()) {
    // Chrome pins it; the controller gives it an entry.
    model->SetTabPinned(model->GetIndexOfTab(tab), true);
  }
  PinnedList* list = PinnedList::For(browser->GetProfile());
  const std::string id = IdOf(tab);
  if (!list->Find(id) || !list->SetTile(id, tile, index)) {
    return false;
  }
  // This window at once, so the place the user dropped it on is right in the
  // next frame; the others follow in the scheduled pass.
  // The list has no entry for a split picker, so its index is the tab's
  // place among the tabs that aren't one (PinnedSlot, as Reconcile places
  // it).
  const int at = list->IndexOf(id);
  if (at >= 0) {
    const int from = model->GetIndexOfTab(tab);
    const int to = PinnedSlot(model, at, tab);
    if (from != to) {
      auto applying = PinnedTabsController::Get().Applying();
      model->MoveWebContentsAt(from, to, /*select_after_move=*/false);
    }
  }
  return true;
}

base::CallbackListSubscription AddPinnedTabsChangedCallback(
    base::RepeatingClosure callback) {
  return PinnedTabsController::Get().AddChangedCallback(std::move(callback));
}

bool IsTabUnloaded(tabs::TabInterface* tab) {
  content::WebContents* contents = tab->GetContents();
  return contents->WasDiscarded() || contents->GetController().NeedsReload();
}

void ClosePinnedTab(BrowserWindowInterface* browser, tabs::TabInterface* tab) {
  if (!tab->IsPinned()) {
    return;
  }
  content::WebContents* contents = tab->GetContents();
  TabStripModel* model = browser->GetTabStripModel();
  if (IsSplitPicker(contents)) {
    // Not a pin of its own: its close button closes it.
    const int index = model->GetIndexOfTab(tab);
    if (index != TabStripModel::kNoTab) {
      model->CloseWebContentsAt(index, TabCloseTypes::CLOSE_USER_GESTURE);
    }
    return;
  }
  PinnedTabHelper::CreateForWebContents(contents);
  if (tab == model->GetActiveTab()) {
    tabs::TabInterface* next = MostRecentlyUsedOther(model, tab);
    if (!next) {
      ResetPinnedTab(tab);  // Nothing to switch to: stay, back home.
      return;
    }
    model->ActivateTabAt(model->GetIndexOfTab(next),
                         TabStripUserGestureDetails(
                             TabStripUserGestureDetails::GestureType::kOther));
  }
  // Away from its page, it goes back first (the page then shows its own
  // title and icon, and a restart restores it), then unloads.
  const GURL pinned_url = GetPinnedUrl(tab);
  if (pinned_url.is_valid() &&
      !IsSamePage(contents->GetLastCommittedURL(), pinned_url)) {
    ResetPinnedTab(tab);
    PinnedTabHelper::FromWebContents(contents)->UnloadWhenLoaded();
  } else if (!IsTabUnloaded(tab)) {
    Unload(contents);
  }
}

void ResetPinnedTab(tabs::TabInterface* tab) {
  const GURL url = GetPinnedUrl(tab);
  if (!url.is_valid()) {
    return;
  }
  content::NavigationController::LoadURLParams params(url);
  params.transition_type = ui::PAGE_TRANSITION_AUTO_BOOKMARK;
  tab->GetContents()->GetController().LoadURLWithParams(params);
}

}  // namespace koan
