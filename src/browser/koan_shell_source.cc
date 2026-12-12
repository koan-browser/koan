// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_shell_source.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/containers/flat_map.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_util.h"
#include "base/supports_user_data.h"
#include "base/task/thread_pool.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "content/public/browser/web_ui_data_source.h"
#include "koan/browser/koan_shell_source_check.h"
#include "ui/base/resource/resource_bundle.h"

namespace koan {

namespace {

using PathToId = base::flat_map<std::string, int>;

class ProfileTrackers;

// The shell load showing in one shell page's WebContents, and who to tell when
// it changes (the window's badge). UI thread.
class ShellSourceTracker
    : public content::WebContentsUserData<ShellSourceTracker> {
 public:
  ShellSourceTracker(const ShellSourceTracker&) = delete;
  ShellSourceTracker& operator=(const ShellSourceTracker&) = delete;
  ~ShellSourceTracker() override;

  // The load showing, or null before the first one.
  const scoped_refptr<ShellSourceLoad>& load() const { return load_; }

  void StartLoad(scoped_refptr<ShellSourceLoad> load) {
    load_ = std::move(load);
    callbacks_.Notify();
  }

  void Notify() { callbacks_.Notify(); }

  base::CallbackListSubscription AddCallback(base::RepeatingClosure callback) {
    return callbacks_.Add(std::move(callback));
  }

  base::WeakPtr<ShellSourceTracker> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

 private:
  friend WebContentsUserData;
  explicit ShellSourceTracker(content::WebContents* web_contents);

  base::WeakPtr<ProfileTrackers> profile_trackers_;
  scoped_refptr<ShellSourceLoad> load_;
  base::RepeatingClosureList callbacks_;
  base::WeakPtrFactory<ShellSourceTracker> weak_factory_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(ShellSourceTracker);

const void* const kProfileTrackersKey = &kProfileTrackersKey;

// All live shell windows in one profile (BrowserContext). Chromium replaces
// the profile's single "webui-browser" WebUIDataSource on every new window, so
// closing a newer window would otherwise orphan the request filter's WeakPtr
// and leave older windows' badges amber on a later refusal. UI thread.
class ProfileTrackers : public base::SupportsUserData::Data {
 public:
  ProfileTrackers() = default;
  ProfileTrackers(const ProfileTrackers&) = delete;
  ProfileTrackers& operator=(const ProfileTrackers&) = delete;
  ~ProfileTrackers() override = default;

  static ProfileTrackers* GetOrCreate(content::BrowserContext* context) {
    auto* existing = static_cast<ProfileTrackers*>(
        context->GetUserData(kProfileTrackersKey));
    if (existing) {
      return existing;
    }
    auto created = std::make_unique<ProfileTrackers>();
    ProfileTrackers* raw = created.get();
    context->SetUserData(kProfileTrackersKey, std::move(created));
    return raw;
  }

  void Add(base::WeakPtr<ShellSourceTracker> tracker) {
    Prune();
    for (const auto& existing : trackers_) {
      if (existing.get() == tracker.get()) {
        return;
      }
    }
    trackers_.push_back(std::move(tracker));
  }

  void Prune() {
    std::erase_if(trackers_,
                  [](const base::WeakPtr<ShellSourceTracker>& tracker) {
                    return !tracker;
                  });
  }

  void SetActiveLoad(scoped_refptr<ShellSourceLoad> load) {
    active_load_ = std::move(load);
  }

  // A refusal on the profile's shared data source affects every live window
  // still serving from it, even if the window that installed the data source
  // has since closed.
  void OnRefused(const ShellSourceLoad* load, const std::string& reason) {
    Prune();
    const bool is_active = (load == active_load_.get());
    std::vector<base::WeakPtr<ShellSourceTracker>> live = trackers_;
    for (const base::WeakPtr<ShellSourceTracker>& tracker : live) {
      if (!tracker) {
        continue;
      }
      if (tracker->load().get() == load) {
        tracker->Notify();
      } else if (is_active && tracker->load() &&
                 tracker->load()->Refuse(reason)) {
        tracker->Notify();
      }
    }
  }

  base::WeakPtr<ProfileTrackers> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

 private:
  std::vector<base::WeakPtr<ShellSourceTracker>> trackers_;
  scoped_refptr<ShellSourceLoad> active_load_;
  base::WeakPtrFactory<ProfileTrackers> weak_factory_{this};
};

ShellSourceTracker::ShellSourceTracker(content::WebContents* web_contents)
    : WebContentsUserData(*web_contents) {
  if (content::BrowserContext* context = web_contents->GetBrowserContext()) {
    ProfileTrackers* registry = ProfileTrackers::GetOrCreate(context);
    profile_trackers_ = registry->GetWeakPtr();
    registry->Add(weak_factory_.GetWeakPtr());
  }
}

ShellSourceTracker::~ShellSourceTracker() {
  weak_factory_.InvalidateWeakPtrs();
  if (profile_trackers_) {
    profile_trackers_->Prune();
  }
}

std::optional<base::FilePath> SwitchFolder() {
  const base::CommandLine& command_line =
      *base::CommandLine::ForCurrentProcess();
  if (!command_line.HasSwitch(kShellSourceSwitch)) {
    return std::nullopt;
  }
  return command_line.GetSwitchValuePath(kShellSourceSwitch);
}

void LogRefusal(const ShellSourceLoad& load, const std::string& reason) {
  LOG(ERROR) << "--" << kShellSourceSwitch << "=" << load.folder()
             << ": refused, " << reason
             << (load.refused_mid_load()
                     ? "; built-in shell served for remaining requests (fix "
                       "it, then reload the shell)"
                     : "; Koan's built-in shell is served for this load (fix "
                       "it, then reload the shell)");
}

// "tab_strip/tab.js?v=1" -> "tab_strip/tab.js".
std::string_view StripQuery(std::string_view path) {
  return path.substr(0, path.find_first_of("?#"));
}

// The HTML document stays the binary's: Chromium fills its $i18n{} values,
// and the shell's code lives in the modules it loads. Modules the binary
// doesn't have (a new component) are served from the folder too; deciding
// that by name keeps file I/O off the UI thread.
bool IsServedFromFolder(const PathToId& paths, const std::string& request) {
  const std::string_view path = StripQuery(request);
  // strings.m.js is generated by the data source itself (localized strings).
  if (path.empty() || base::EndsWith(path, ".html") || path == "strings.m.js") {
    return false;
  }
  return paths.contains(path) || base::EndsWith(path, ".js");
}

// Runs on a worker thread: the folder's copy of `path` (checked by `load`),
// or the binary's copy (resource `id`) when the folder doesn't have the file
// or this load was refused.
ShellFileRead Read(scoped_refptr<ShellSourceLoad> load,
                   const std::string& path,
                   int id) {
  ShellFileRead read = load->Read(base::FilePath::FromUTF8Unsafe(path));
  if (!read.bytes && id) {
    read.bytes =
        ui::ResourceBundle::GetSharedInstance().LoadDataResourceBytes(id);
  }
  return read;  // Null bytes: neither the folder nor the binary has it.
}

void Reply(base::WeakPtr<ProfileTrackers> registry,
           scoped_refptr<ShellSourceLoad> load,
           content::WebUIDataSource::GotDataCallback callback,
           ShellFileRead read) {
  if (read.refusal) {
    LogRefusal(*load, *read.refusal);
    if (registry) {
      registry->OnRefused(load.get(), *read.refusal);
    }
  }
  std::move(callback).Run(std::move(read.bytes));
}

void Serve(base::WeakPtr<ProfileTrackers> registry,
           scoped_refptr<ShellSourceLoad> load,
           const PathToId& paths,
           const std::string& path,
           content::WebUIDataSource::GotDataCallback callback) {
  const std::string file(StripQuery(path));
  const auto it = paths.find(file);
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_BLOCKING,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&Read, load, file, it == paths.end() ? 0 : it->second),
      base::BindOnce(&Reply, registry, load, std::move(callback)));
}

}  // namespace

ShellSourceState::ShellSourceState() = default;
ShellSourceState::ShellSourceState(const ShellSourceState&) = default;
ShellSourceState& ShellSourceState::operator=(const ShellSourceState&) =
    default;
ShellSourceState::~ShellSourceState() = default;

std::optional<ShellSourceState> GetShellSourceState(
    content::WebContents* web_contents) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  std::optional<base::FilePath> folder = SwitchFolder();
  if (!folder) {
    return std::nullopt;
  }
  ShellSourceState state;
  state.folder = std::move(*folder);
  const ShellSourceTracker* tracker =
      web_contents ? ShellSourceTracker::FromWebContents(web_contents)
                   : nullptr;
  if (tracker && tracker->load()) {
    state.refusal = tracker->load()->refusal();
    state.refused_mid_load = tracker->load()->refused_mid_load();
  } else if (!state.folder.IsAbsolute()) {
    state.refusal = "the path is not absolute";
  }
  return state;
}

base::CallbackListSubscription AddShellSourceStateCallback(
    content::WebContents* web_contents,
    base::RepeatingClosure callback) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  return ShellSourceTracker::GetOrCreateForWebContents(web_contents)
      ->AddCallback(std::move(callback));
}

void MaybeServeShellFromFolder(
    content::WebContents* web_contents,
    content::WebUIDataSource* source,
    std::initializer_list<base::span<const webui::ResourcePath>> resources) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  std::optional<base::FilePath> folder = SwitchFolder();
  if (!folder) {
    return;
  }
  ShellSourceTracker* tracker =
      ShellSourceTracker::GetOrCreateForWebContents(web_contents);
  auto load = base::MakeRefCounted<ShellSourceLoad>(std::move(*folder));
  // Absolute only: resolving a relative path would read the working directory
  // here, on the UI thread. Refused; the window badge says so.
  if (!load->folder().IsAbsolute()) {
    load->Refuse("the path is not absolute");
    LOG(ERROR) << "--" << kShellSourceSwitch
               << " needs an absolute folder path; Koan's built-in shell is "
                  "served instead";
    tracker->StartLoad(std::move(load));
    return;
  }

  PathToId paths;
  for (base::span<const webui::ResourcePath> table : resources) {
    for (const webui::ResourcePath& resource : table) {
      paths.emplace(resource.path, resource.id);
    }
  }
  LOG(WARNING) << "Koan's shell is served from " << load->folder();

  base::WeakPtr<ProfileTrackers> registry;
  if (content::BrowserContext* context = web_contents->GetBrowserContext()) {
    ProfileTrackers* profile_trackers = ProfileTrackers::GetOrCreate(context);
    profile_trackers->Add(tracker->GetWeakPtr());
    profile_trackers->SetActiveLoad(load);
    registry = profile_trackers->GetWeakPtr();
  }
  source->SetRequestFilter(base::BindRepeating(&IsServedFromFolder, paths),
                           base::BindRepeating(&Serve, registry, load, paths));
  tracker->StartLoad(std::move(load));
}

}  // namespace koan
