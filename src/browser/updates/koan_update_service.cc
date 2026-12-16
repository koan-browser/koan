// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/updates/koan_update_service.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/lifetime/application_lifetime.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/version_info/version_info.h"
#include "content/public/browser/web_contents.h"
#include "koan/browser/koan_agent_tabs.h"
#include "koan/browser/updates/koan_about_status.h"
#include "koan/browser/updates/koan_update_hooks.h"
#include "koan/browser/updates/koan_update_install_logic.h"
#include "koan/browser/updates/koan_update_installer.h"
#include "koan/browser/updates/koan_update_logic.h"
#include "koan/browser/updates/koan_update_platform.h"
#include "koan/browser/updates/koan_update_prefs.h"
#include "koan/browser/updates/koan_update_source.h"
#include "koan/version/koan_version.h"
#include "net/base/load_flags.h"
#include "net/http/http_request_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"

#if BUILDFLAG(IS_LINUX)
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/download/download_prefs.h"
#include "ui/base/clipboard/clipboard_buffer.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#endif

namespace koan::updates {

namespace {

constexpr base::TimeDelta kRequestTimeout = base::Seconds(30);

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("koan_update_check", R"(
      semantics {
        sender: "Koan update check"
        description:
          "At most every 6 hours Koan downloads the signed update manifest "
          "(koan-update.json, about 1 KB) of its latest release on GitHub, "
          "to tell the user when a newer version is out. On the Mac, a newer "
          "release is then downloaded and installed (koan_update_download); "
          "in the Linux Flatpak, Flatpak's portal updates Koan from its "
          "Flatpak repository (Flatpak's own requests, not Koan's)."
        trigger:
          "A minute after the first normal shell window opens, then at most "
          "every 6 hours while one is open."
        data:
          "None: a fixed URL. No cookies, credentials or identifiers."
        destination: OTHER
        destination_other:
          "github.com (koan-browser/koan's releases), which redirects to "
          "GitHub's release asset host."
      }
      policy {
        cookies_allowed: NO
        setting:
          "Koan's 'Check for updates', on by default."
        policy_exception_justification: "Not implemented."
      })");

// Why Koan can't install a release itself, as one line for the shell (the
// About page tells the same at length, koan_about_status.cc).
std::string_view BlockerMessage(std::optional<Blocker> blocker) {
  if (!blocker) {
    return "Koan couldn't download or verify the update.";
  }
  switch (*blocker) {
    case Blocker::kTranslocated:
      return "macOS runs this copy of Koan from a read-only place, so it "
             "can't update itself.";
    case Blocker::kReadOnly:
      return "This copy of Koan is on a read-only disk, so it can't update "
             "itself.";
    case Blocker::kNotWritable:
      return "Koan can't write to the folder it's in, so it can't update "
             "itself.";
    case Blocker::kNoRenameSwap:
      return "The disk Koan is on can't swap in a new version, so Koan "
             "can't update itself.";
    case Blocker::kHeld:
      return "That version didn't install correctly before, so Koan won't "
             "try it again by itself.";
    case Blocker::kUnsupported:
    case Blocker::kNoFile:
      return "Koan can't install updates here by itself.";
  }
  return "Koan can't install updates here by itself.";
}

// The updater itself, one per browser process. Everything runs on the UI
// thread; the installer's work goes through its own sequences
// (koan_update_installer.cc).
class Updater {
 public:
  Updater() = default;
  Updater(const Updater&) = delete;
  Updater& operator=(const Updater&) = delete;

  // koan_update_hooks.h: from ChromeBrowserMainParts, before any window.
  void Start() {
    if (started_) {
      return;
    }
    started_ = true;
    // Zen's checkForZenUpdates(): "Update Complete!" is for a launch of a
    // build other than the previous launch's, never the first one. The
    // shell hears it on its first window (CurrentShellState()).
    const std::string build =
        BuildStamp(koan::version::Full(), version_info::GetVersionNumber());
    const std::string previous_build =
        local_state()->GetString(prefs::kUpdatesLastBuild);
    if (previous_build != build) {
      local_state()->SetString(prefs::kUpdatesLastBuild, build);
      complete_pending_ =
          !previous_build.empty() &&
          local_state()->GetBoolean(prefs::kUpdatesShowUpdateNotification);
    }
    platform_ = CurrentPlatform();
    source_ = GetUpdateSource(*base::CommandLine::ForCurrentProcess());
    if (platform_) {
      installer_ = CreateInstaller(
          source_, base::BindRepeating(&Updater::ShowInstallNotice,
                                       base::Unretained(this)));
      if (installer_) {
        installer_->SetStatusCallback(
            base::BindRepeating(&Updater::NotifyAll, base::Unretained(this)));
        // Finds out what the last install left (the marker): confirms,
        // rolls back or cleans up, before any release is taken.
        installer_->Start();
      }
    }
    // Releases and nightlies found before, verified again with this build's
    // keys.
    ParseAndStoreManifest(
        local_state()->GetString(prefs::kUpdatesLatestManifest),
        UpdateChannel::kRelease);
    ParseAndStoreManifest(
        local_state()->GetString(prefs::kUpdatesLatestNightlyManifest),
        UpdateChannel::kNightly);
    ApplyBestUpdate();
    registrar_.Init(local_state());
    registrar_.Add(prefs::kUpdatesCheckEnabled,
                   base::BindRepeating(&Updater::OnCheckSettingChanged,
                                       base::Unretained(this)));
    registrar_.Add(prefs::kUpdatesIncludeNightlies,
                   base::BindRepeating(&Updater::OnIncludeNightliesChanged,
                                       base::Unretained(this)));
    if (installer_) {
      registrar_.Add(prefs::kUpdatesAutoInstall,
                     base::BindRepeating(&Installer::OnSettingsChanged,
                                         base::Unretained(installer_.get())));
    }
    agent_tabs_subscription_ =
        koan::AddAgentTabsChangedCallback(base::BindRepeating(
            &Updater::OnAgentTabsChanged, base::Unretained(this)));
    // An About page opened before any shell window (a restored tab) learns
    // the platform.
    NotifyAbout();
  }

  // The first normal shell window is ready (koan_shell_events.cc): the
  // check begins, and whatever there is to say is said.
  void OnShellReady() {
    if (!started_ || g_browser_process->IsShuttingDown()) {
      return;
    }
    // The new version's confirmation (the installer's marker) starts with
    // a window.
    if (installer_) {
      installer_->OnWindowShown();
    }
    if (shell_ready_) {
      return;
    }
    shell_ready_ = true;
    ScheduleCheck();
    NotifyShell();
  }

  // The shell's state -----------------------------------------------------

  ShellUpdateState CurrentShellState(Profile* profile) {
    ShellUpdateState state;
    state.error = error_;
    state.agent_active = agent_prompt_ || koan::AnyAgentTabs();
    if (installer_) {
      const InstallStatus install = installer_->GetStatus();
      state.version = install.version;
      Stage stage = install.stage;
      // A release whose notice was shown once already (kDownloadByHand):
      // the About page still tells about it, the shell doesn't.
      if (stage == Stage::kManual && manual_hidden_) {
        stage = Stage::kIdle;
      }
      switch (stage) {
        case Stage::kIdle:
          break;
        case Stage::kWaitingForUser:
          state.kind = ShellUpdateKind::kAvailable;
          state.can_install = true;
          break;
        case Stage::kDownloading:
          state.kind = ShellUpdateKind::kDownloading;
          state.percent = install.percent;
          state.can_install = true;
          break;
        case Stage::kPreparing:
          state.kind = ShellUpdateKind::kPreparing;
          state.can_install = true;
          break;
        case Stage::kReady:
          state.kind = ShellUpdateKind::kReady;
          state.can_install = true;
          break;
        case Stage::kManual:
          state.kind = ShellUpdateKind::kAvailable;
          state.can_install = false;
          state.error = std::string(BlockerMessage(install.blocker));
          break;
      }
    } else if (update_pending_) {
      // No installer on this install: the release page, once per newer
      // version.
      state.kind = ShellUpdateKind::kAvailable;
      state.version = update_pending_->version;
      state.notes_url = update_pending_->notes_url;
    }
    if (state.kind == ShellUpdateKind::kNone) {
      // Nothing else to say: a new build since the last launch, until it
      // is dismissed or a newer update supersedes it.
      if (complete_pending_ && !updated_dismissed_) {
        state.kind = ShellUpdateKind::kUpdated;
        state.version = koan::version::Full();
        state.channel = IsNightlyVersion(state.version)
                            ? UpdateChannel::kNightly
                            : UpdateChannel::kRelease;
        state.notes_url = ReleasePageUrl(koan::version::Full());
        state.download_url = state.notes_url;
      }
      return state;
    }
    if (update_ && update_->version == state.version) {
      state.channel = update_->channel;
      state.notes_url = update_->notes_url;
    } else if (update_pending_ && update_pending_->version == state.version) {
      state.channel = update_pending_->channel;
      state.notes_url = update_pending_->notes_url;
    } else {
      state.channel = IsNightlyVersion(state.version) ? UpdateChannel::kNightly
                                                      : UpdateChannel::kRelease;
    }
    if (!state.download_url.is_valid()) {
      state.download_url = ReleasePageUrl(state.version);
    }
#if BUILDFLAG(IS_LINUX)
    const UpdateInfo* active_update =
        update_ && update_->version == state.version
            ? &*update_
            : (update_pending_ && update_pending_->version == state.version
                   ? &*update_pending_
                   : nullptr);
    if (CurrentPlatform() == kPlatformLinuxX8664 &&
        (state.kind == ShellUpdateKind::kAvailable ||
         state.kind == ShellUpdateKind::kReady) &&
        active_update) {
      state.flatpak_command =
          FlatpakInstallCommand(*active_update, DownloadDir(profile))
              .value_or(std::string());
    }
#endif
    // The banner the user put away stays away until its state changes:
    // "ready" comes back (ShowInstallNotice() resets dismissed_), a newer
    // update supersedes it, and a restart's error or prompt still surfaces.
    if (dismissed_ && !agent_prompt_ && error_.empty()) {
      return ShellUpdateState();
    }
    return state;
  }

  // The shell's actions ---------------------------------------------------

  // "install": start the download and install, and restart once it is
  // ready ("Update & Restart" from a state that isn't ready yet).
  void Install() {
    if (!installer_ || g_browser_process->IsShuttingDown()) {
      return;
    }
    switch (installer_->GetStatus().stage) {
      case Stage::kIdle:
      case Stage::kManual:
        return;
      case Stage::kReady:
        restart_when_ready_ = true;
        MaybeRestartNow();
        return;
      case Stage::kDownloading:
      case Stage::kPreparing:
        // On its way already.
        restart_when_ready_ = true;
        return;
      case Stage::kWaitingForUser:
        restart_when_ready_ = true;
        installer_->Accept();
        return;
    }
  }

  // "restart": restart if ready; if waiting or available and Koan can
  // install it, "install".
  void Restart(bool force) {
    if (!installer_ || g_browser_process->IsShuttingDown()) {
      return;
    }
    if (!installer_->IsReady()) {
      switch (installer_->GetStatus().stage) {
        case Stage::kWaitingForUser:
        case Stage::kDownloading:
        case Stage::kPreparing:
          Install();
          return;
        case Stage::kIdle:
        case Stage::kReady:
        case Stage::kManual:
          return;
      }
      return;
    }
    dismissed_ = false;
    error_.clear();
    agent_prompt_ = false;
    installer_->CheckOtherInstances(base::BindOnce(
        &Updater::OnOtherInstances, base::Unretained(this), force));
  }

  // "dismiss": the banner for this state, not the install behind it.
  void Dismiss() {
    switch (CurrentShellState(nullptr).kind) {
      case ShellUpdateKind::kNone:
        return;
      case ShellUpdateKind::kUpdated:
        updated_dismissed_ = true;
        break;
      case ShellUpdateKind::kAvailable:
        if (installer_ && installer_->GetStatus().stage == Stage::kManual) {
          // Once per version (per channel): a re-check won't offer it again.
          const std::string version = installer_->GetStatus().version;
          const UpdateChannel channel =
              update_ && update_->version == version
                  ? update_->channel
                  : (IsNightlyVersion(version) ? UpdateChannel::kNightly
                                               : UpdateChannel::kRelease);
          local_state()->SetString(NotifiedVersionPref(channel), version);
          manual_hidden_ = true;
        } else if (installer_) {
          dismissed_ = true;
        } else if (update_pending_) {
          // Once per version (per channel).
          local_state()->SetString(
              NotifiedVersionPref(update_pending_->channel),
              update_pending_->version);
          update_pending_.reset();
        }
        break;
      case ShellUpdateKind::kDownloading:
      case ShellUpdateKind::kPreparing:
      case ShellUpdateKind::kReady:
        // The install goes on; the banner comes back when it is ready or on
        // the next reminder.
        dismissed_ = true;
        agent_prompt_ = false;
        error_.clear();
        break;
    }
    NotifyShell();
  }

  // "open-notes": the release's notes in a new foreground tab. The shell
  // sends no URL; this is the verified one of the release it is told
  // about.
  void OpenNotes(BrowserWindowInterface* browser) {
    Profile* profile = browser ? browser->GetProfile() : nullptr;
    const GURL url = CurrentShellState(profile).notes_url;
    if (browser && IsReleasesPageUrl(url)) {
      chrome::AddTabAt(browser, url, -1, /*foreground=*/true);
    }
  }

  // "open-download": the release's page, and on Linux the command that
  // installs the Flatpak, copied.
  void OpenDownload(BrowserWindowInterface* browser) {
    Profile* profile = browser ? browser->GetProfile() : nullptr;
    const ShellUpdateState state = CurrentShellState(profile);
    if (!browser || !IsReleasesPageUrl(state.download_url)) {
      return;
    }
    chrome::AddTabAt(browser, state.download_url, -1, /*foreground=*/true);
#if BUILDFLAG(IS_LINUX)
    if (!state.flatpak_command.empty()) {
      ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
          .WriteText(base::UTF8ToUTF16(state.flatpak_command));
    }
#endif
  }

  // The About page --------------------------------------------------------

  AboutState GetAboutState() {
    AboutState state;
    state.supported = platform_.has_value();
    state.checks_enabled =
        local_state()->GetBoolean(prefs::kUpdatesCheckEnabled);
    state.checking = IsChecking();
    state.check_failed = check_failed_;
    state.running_version = koan::version::Full();
    state.latest_version = latest_version_;
    if (installer_) {
      state.install = installer_->GetStatus();
    }
    state.ready = IsReadyToInstall();
    return state;
  }

  void CheckForAbout() {
    if (!started_ || g_browser_process->IsShuttingDown() ||
        !ShouldCheckForAbout(GetAboutState(), last_success_,
                             base::Time::Now())) {
      return;
    }
    // The timed check's request; the next timed one is 6 hours after it.
    check_timer_.Stop();
    Check();
  }

  bool IsReadyToInstall() const { return installer_ && installer_->IsReady(); }

  [[nodiscard]] base::CallbackListSubscription AddShellObserver(
      base::RepeatingClosure callback) {
    return shell_observers_.Add(std::move(callback));
  }

  [[nodiscard]] base::CallbackListSubscription AddAboutObserver(
      base::RepeatingClosure callback) {
    return about_observers_.Add(std::move(callback));
  }

 private:
  PrefService* local_state() { return g_browser_process->local_state(); }

#if BUILDFLAG(IS_LINUX)
  // The release's Flatpak file goes to the profile's download folder; the
  // command that installs it names the path.
  std::string DownloadDir(Profile* profile) {
    if (!profile || profile->IsOffTheRecord()) {
      return std::string();
    }
    return DownloadPrefs::FromBrowserContext(profile)
        ->DownloadPath()
        .AsUTF8Unsafe();
  }
#endif

  void OnAgentTabsChanged() {
    if (!koan::AnyAgentTabs()) {
      agent_prompt_ = false;
    }
    NotifyShell();
  }

  bool IncludeNightlies() {
    return local_state()->GetBoolean(prefs::kUpdatesIncludeNightlies);
  }

  bool IsChecking() const { return release_loader_ || nightly_loader_; }

  static const char* NotifiedVersionPref(UpdateChannel channel) {
    return channel == UpdateChannel::kNightly
               ? prefs::kUpdatesNotifiedNightlyVersion
               : prefs::kUpdatesNotifiedVersion;
  }

  // "Check for updates" changed: the installer stops a download when it is
  // turned off, and an update found before is taken again when it is back on
  // (rather than at the next check, up to 6 hours later).
  void OnCheckSettingChanged() {
    ScheduleCheck();
    if (installer_) {
      installer_->OnSettingsChanged();
    }
    if (CanCheck()) {
      ParseAndStoreManifest(
          local_state()->GetString(prefs::kUpdatesLatestManifest),
          UpdateChannel::kRelease);
      ParseAndStoreManifest(
          local_state()->GetString(prefs::kUpdatesLatestNightlyManifest),
          UpdateChannel::kNightly);
      ApplyBestUpdate();
    }
    NotifyAll();
  }

  // "Include nightly updates" changed: turning it off cancels any in-flight
  // nightly check or install and falls back to releases; turning it on
  // applies any cached nightly or checks promptly if none is cached.
  void OnIncludeNightliesChanged() {
    if (!IncludeNightlies()) {
      const bool was_checking = IsChecking();
      nightly_loader_.reset();
      nightly_check_ok_ = false;
      const bool installer_was_nightly =
          installer_ && IsNightlyVersion(installer_->GetStatus().version);
      if (installer_) {
        installer_->CancelIfNightly();
      }
      bool cleared_nightly = installer_was_nightly;
      if (update_ && update_->channel == UpdateChannel::kNightly) {
        update_.reset();
        cleared_nightly = true;
      }
      if (update_pending_ &&
          update_pending_->channel == UpdateChannel::kNightly) {
        update_pending_.reset();
        cleared_nightly = true;
      }
      if (cleared_nightly) {
        dismissed_ = false;
        manual_hidden_ = false;
        restart_when_ready_ = false;
        agent_prompt_ = false;
        error_.clear();
      }
      if (was_checking && !IsChecking()) {
        check_failed_ = !release_check_ok_;
        if (release_check_ok_) {
          last_success_ = base::Time::Now();
        }
        ScheduleCheck();
      }
      ApplyBestUpdate();
      NotifyAll();
      return;
    }
    ApplyBestUpdate();
    NotifyAll();
    if (!nightly_update_ && CanCheck() && !IsChecking() && shell_ready_) {
      check_timer_.Stop();
      Check();
    }
  }

  bool CanCheck() {
    return local_state()->GetBoolean(prefs::kUpdatesCheckEnabled) &&
           platform_.has_value();
  }

  void ScheduleCheck() {
    // Not before the first normal shell window (OnShellReady()).
    if (!shell_ready_ || !CanCheck()) {
      check_timer_.Stop();
      release_loader_.reset();
      nightly_loader_.reset();
      return;
    }
    if (IsChecking()) {
      return;
    }
    check_timer_.Start(
        FROM_HERE,
        NextCheckDelay(local_state()->GetTime(prefs::kUpdatesLastCheck),
                       base::Time::Now()),
        base::BindOnce(&Updater::Check, base::Unretained(this)));
  }

  std::unique_ptr<network::SimpleURLLoader> CreateManifestLoader(
      const GURL& url) {
    auto request = std::make_unique<network::ResourceRequest>();
    request->url = url;
    request->method = net::HttpRequestHeaders::kGetMethod;
    request->credentials_mode = network::mojom::CredentialsMode::kOmit;
    request->load_flags = net::LOAD_DISABLE_CACHE;
    auto loader = network::SimpleURLLoader::Create(std::move(request),
                                                   kTrafficAnnotation);
    loader->SetTimeoutDuration(kRequestTimeout);
    return loader;
  }

  void Check() {
    if (!CanCheck() || g_browser_process->IsShuttingDown()) {
      return;
    }
    // Counted whatever the outcome: one check every 6 hours at most, also
    // when GitHub is unreachable.
    local_state()->SetTime(prefs::kUpdatesLastCheck, base::Time::Now());
    release_check_ok_ = false;
    nightly_check_ok_ = false;
    release_loader_ = CreateManifestLoader(source_.manifest_url);
    release_loader_->DownloadToString(
        g_browser_process->shared_url_loader_factory().get(),
        base::BindOnce(&Updater::OnManifestResponse, base::Unretained(this),
                       UpdateChannel::kRelease),
        kMaxManifestSize);
    if (IncludeNightlies() && source_.nightly_manifest_url.is_valid()) {
      nightly_loader_ = CreateManifestLoader(source_.nightly_manifest_url);
      nightly_loader_->DownloadToString(
          g_browser_process->shared_url_loader_factory().get(),
          base::BindOnce(&Updater::OnManifestResponse, base::Unretained(this),
                         UpdateChannel::kNightly),
          kMaxManifestSize);
    }
    NotifyAbout();
  }

  void OnManifestResponse(UpdateChannel channel,
                          std::optional<std::string> body) {
    if (channel == UpdateChannel::kNightly) {
      nightly_loader_.reset();
    } else {
      release_loader_.reset();
    }
    if (g_browser_process->IsShuttingDown()) {
      return;
    }
    // A manifest that doesn't verify changes nothing (not even the one
    // kept).
    const bool ok = body && ParseAndStoreManifest(*body, channel);
    if (ok) {
      if (channel == UpdateChannel::kNightly) {
        nightly_check_ok_ = true;
        local_state()->SetString(prefs::kUpdatesLatestNightlyManifest, *body);
      } else {
        release_check_ok_ = true;
        local_state()->SetString(prefs::kUpdatesLatestManifest, *body);
      }
    }
    if (IsChecking()) {
      return;
    }
    const bool any_succeeded = release_check_ok_ || nightly_check_ok_;
    check_failed_ = !any_succeeded;
    if (any_succeeded) {
      last_success_ = base::Time::Now();
    }
    ApplyBestUpdate();
    ScheduleCheck();
    NotifyAll();
  }

  void NotifyAll() {
    NotifyShell();
    NotifyAbout();
  }

  void NotifyShell() { shell_observers_.Notify(); }

  void NotifyAbout() { about_observers_.Notify(); }

  // Whether `json` is a manifest for this platform and `channel` that
  // verifies. If it is, stores it in `release_update_` or `nightly_update_`.
  bool ParseAndStoreManifest(std::string_view json, UpdateChannel channel) {
    if (!platform_ || json.empty()) {
      return false;
    }
    const PublicKey& key = channel == UpdateChannel::kNightly
                               ? source_.nightly_public_key
                               : source_.public_key;
    base::expected<UpdateInfo, ManifestError> update =
        ParseManifest(json, *platform_, key, channel);
    if (!update.has_value()) {
      VLOG(1) << "Ignoring the "
              << (channel == UpdateChannel::kNightly ? "nightly" : "release")
              << " update manifest: error " << static_cast<int>(update.error());
      return false;
    }
    if (channel == UpdateChannel::kNightly) {
      nightly_update_ = std::move(update).value();
    } else {
      release_update_ = std::move(update).value();
    }
    return true;
  }

  // Picks the newest eligible update across channels and hands it to the
  // installer (or `update_pending_` when there is no installer).
  void ApplyBestUpdate() {
    const std::optional<UpdateInfo> best =
        PickNewestUpdate(release_update_, nightly_update_, IncludeNightlies());
    if (!best) {
      latest_version_.clear();
      update_pending_.reset();
      return;
    }
    latest_version_ = best->version;
    if (installer_) {
      // The Mac and the Flatpak install it themselves, and say what they
      // do (ShowInstallNotice()).
      if (CanCheck() && IsNewerVersion(best->version, koan::version::Full())) {
        const InstallStatus status = installer_->GetStatus();
        if (status.version.empty() || status.version == best->version ||
            status.stage == Stage::kIdle ||
            status.stage == Stage::kWaitingForUser ||
            status.stage == Stage::kManual) {
          update_ = *best;
        }
        installer_->OnUpdateFound(*best);
      }
      return;
    }
    // No installer: the notice with the release page, once per newer
    // version (tracked per channel).
    if (ShouldNotify(
            best->version, koan::version::Full(),
            local_state()->GetString(NotifiedVersionPref(best->channel)))) {
      update_pending_ = *best;
    } else {
      update_pending_.reset();
    }
  }

  // From the installer: what to tell about `update`. "Restart to update"
  // comes back even after a dismiss; "Update Available!" (let me choose)
  // once per launch until it is clicked; the release page once per version.
  void ShowInstallNotice(const UpdateInfo& update, InstallNotice notice) {
    update_ = update;
    if (notice == InstallNotice::kDownloadByHand &&
        !ShouldNotify(
            update.version, koan::version::Full(),
            local_state()->GetString(NotifiedVersionPref(update.channel)))) {
      manual_hidden_ = true;
    } else {
      manual_hidden_ = false;
      dismissed_ = false;
    }
    NotifyShell();
    // "Update & Restart" clicked while the update wasn't ready: it is now.
    if (notice == InstallNotice::kRestartToUpdate && restart_when_ready_) {
      MaybeRestartNow();
    }
  }

  // An update reached "ready" with a restart asked for: restart now, past
  // the same checks as the shell's "restart".
  void MaybeRestartNow() {
    if (!restart_when_ready_ || !installer_ || !installer_->IsReady() ||
        g_browser_process->IsShuttingDown()) {
      return;
    }
    error_.clear();
    agent_prompt_ = false;
    installer_->CheckOtherInstances(base::BindOnce(
        &Updater::OnOtherInstances, base::Unretained(this), /*force=*/false));
  }

  // The restart's checks are done: `other_instance_running` is whether
  // another Koan would keep the restart from installing the update.
  void OnOtherInstances(bool force, bool other_instance_running) {
    if (g_browser_process->IsShuttingDown()) {
      return;
    }
    if (other_instance_running) {
      // The helper can't replace the app while that one runs from it, so a
      // restart now would only bring this version back.
      agent_prompt_ = false;
      error_ = "Quit the other Koan first";
      NotifyShell();
      return;
    }
    // Nothing restarts on its own, and not under an agent without asking
    // ("restart-force" is the answer).
    if (!force && koan::AnyAgentTabs()) {
      error_.clear();
      agent_prompt_ = true;
      NotifyShell();
      return;
    }
    agent_prompt_ = false;
    installer_->PrepareRestart(
        base::BindOnce(&Updater::OnPreparedRestart, base::Unretained(this)));
  }

  // Everything is set for the restart: Chromium's own relaunch, so the
  // session comes back and the update is swapped in on the way (the
  // installer's OnAppTerminating).
  void OnPreparedRestart(bool ok) {
    if (g_browser_process->IsShuttingDown()) {
      return;
    }
    if (ok) {
      chrome::AttemptRelaunch();
      return;
    }
    error_ =
        "Koan couldn't restart. Quit and open it again to use the new "
        "version.";
    NotifyShell();
  }

  bool started_ = false;
  bool shell_ready_ = false;
  // "Update Complete!" is waiting for the first shell window.
  bool complete_pending_ = false;
  // ... and was put away by "dismiss" (this launch; the next launch's build
  // stamp decides again).
  bool updated_dismissed_ = false;
  std::optional<std::string_view> platform_;
  UpdateSource source_;
  // The last verified release and nightly manifests.
  std::optional<UpdateInfo> release_update_;
  std::optional<UpdateInfo> nightly_update_;
  // The newest update the installer is working on (its notes, its file),
  // and without an installer the update to tell about.
  std::optional<UpdateInfo> update_;
  std::optional<UpdateInfo> update_pending_;
  // The banner was put away until its state changes (ready, or a newer
  // release).
  bool dismissed_ = false;
  // The installer's kManual release had its notice once already.
  bool manual_hidden_ = false;
  // "Update & Restart" was clicked before the update was ready.
  bool restart_when_ready_ = false;
  // The last "restart" was stopped for an agent; the shell asks, and
  // answers with "restart-force".
  bool agent_prompt_ = false;
  std::string error_;
  // The Mac's or the Flatpak's (null elsewhere).
  std::unique_ptr<Installer> installer_;
  base::CallbackListSubscription agent_tabs_subscription_;
  PrefChangeRegistrar registrar_;
  base::OneShotTimer check_timer_;
  std::unique_ptr<network::SimpleURLLoader> release_loader_;
  std::unique_ptr<network::SimpleURLLoader> nightly_loader_;
  bool release_check_ok_ = false;
  bool nightly_check_ok_ = false;
  // For the About page: whether this launch's last check failed, the newest
  // release that verified, and this launch's last check that did.
  bool check_failed_ = false;
  std::string latest_version_;
  base::Time last_success_;
  base::RepeatingClosureList shell_observers_;
  base::RepeatingClosureList about_observers_;
};

Updater& GetUpdater() {
  static base::NoDestructor<Updater> updater;
  return *updater;
}

}  // namespace

const char* ShellUpdateKindName(ShellUpdateKind kind) {
  switch (kind) {
    case ShellUpdateKind::kNone:
      return "none";
    case ShellUpdateKind::kAvailable:
      return "available";
    case ShellUpdateKind::kDownloading:
      return "downloading";
    case ShellUpdateKind::kPreparing:
      return "preparing";
    case ShellUpdateKind::kReady:
      return "ready";
    case ShellUpdateKind::kUpdated:
      return "updated";
  }
  return "none";
}

void Start() {
  GetUpdater().Start();
}

void RegisterLocalStatePrefs(PrefRegistrySimple* registry) {
  registry->RegisterBooleanPref(prefs::kUpdatesCheckEnabled, true);
  registry->RegisterTimePref(prefs::kUpdatesLastCheck, base::Time());
  registry->RegisterStringPref(prefs::kUpdatesLatestManifest, std::string());
  registry->RegisterStringPref(prefs::kUpdatesNotifiedVersion, std::string());
  registry->RegisterBooleanPref(prefs::kUpdatesIncludeNightlies, true);
  registry->RegisterStringPref(prefs::kUpdatesLatestNightlyManifest,
                               std::string());
  registry->RegisterStringPref(prefs::kUpdatesNotifiedNightlyVersion,
                               std::string());
  registry->RegisterBooleanPref(prefs::kUpdatesShowUpdateNotification, true);
  registry->RegisterStringPref(prefs::kUpdatesLastBuild, std::string());
  registry->RegisterBooleanPref(prefs::kUpdatesAutoInstall, true);
  registry->RegisterStringPref(prefs::kUpdatesHeldVersion, std::string());
  registry->RegisterTimePref(prefs::kUpdatesHeldUntil, base::Time());
  registry->RegisterIntegerPref(prefs::kUpdatesHeldCount, 0);
}

void OnShellReady() {
  GetUpdater().OnShellReady();
}

base::DictValue GetShellUpdateState(Profile* profile) {
  const ShellUpdateState state = GetUpdater().CurrentShellState(profile);
  base::DictValue dict;
  dict.Set("kind", ShellUpdateKindName(state.kind));
  dict.Set("channel",
           state.channel == UpdateChannel::kNightly ? "nightly" : "release");
  dict.Set("version", state.version);
  dict.Set("notesUrl",
           state.notes_url.is_valid() ? state.notes_url.spec() : std::string());
  dict.Set("downloadUrl", state.download_url.is_valid()
                              ? state.download_url.spec()
                              : std::string());
  dict.Set("flatpakCommand", state.flatpak_command);
  dict.Set("percent", state.percent);
  dict.Set("canInstall", state.can_install);
  dict.Set("agentActive", state.agent_active);
  dict.Set("error", state.error);
  return dict;
}

void RunShellAction(BrowserWindowInterface* browser, std::string_view action) {
  Updater& updater = GetUpdater();
  if (action == "install") {
    updater.Install();
    return;
  }
  if (action == "restart") {
    updater.Restart(/*force=*/false);
    return;
  }
  if (action == "restart-force") {
    updater.Restart(/*force=*/true);
    return;
  }
  if (action == "dismiss") {
    updater.Dismiss();
    return;
  }
  if (action == "open-notes") {
    updater.OpenNotes(browser);
    return;
  }
  if (action == "open-download") {
    updater.OpenDownload(browser);
    return;
  }
  if (action == "check") {
    CheckForAbout();
    return;
  }
}

AboutState GetAboutState() {
  return GetUpdater().GetAboutState();
}

void CheckForAbout() {
  GetUpdater().CheckForAbout();
}

bool IsUpdateReadyToInstall() {
  return GetUpdater().IsReadyToInstall();
}

bool RestartToUpdate(content::WebContents* web_contents) {
  if (!IsUpdateReadyToInstall()) {
    return false;
  }
  BrowserWindowInterface* browser =
      web_contents ? GlobalBrowserCollection::GetInstance()->FindBrowserWithTab(
                         web_contents)
                   : nullptr;
  RunShellAction(browser, "restart");
  return true;
}

bool RelaunchToUpdate(content::WebContents* web_contents) {
  return RestartToUpdate(web_contents);
}

base::CallbackListSubscription AddShellObserver(
    base::RepeatingClosure callback) {
  return GetUpdater().AddShellObserver(std::move(callback));
}

base::CallbackListSubscription AddAboutObserver(
    base::RepeatingClosure callback) {
  return GetUpdater().AddAboutObserver(std::move(callback));
}

}  // namespace koan::updates
