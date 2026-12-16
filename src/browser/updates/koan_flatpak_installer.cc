// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/updates/koan_flatpak_installer.h"

#include <fcntl.h>
#include <unistd.h>

#include <array>
#include <tuple>
#include <utility>

#include "base/environment.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/time/time.h"
#include "base/version.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/lifetime/termination_notification.h"
#include "chrome/browser/upgrade_detector/build_state.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "koan/browser/updates/koan_update_prefs.h"
#include "koan/version/koan_version.h"

namespace koan::updates {

namespace {

PrefService* LocalState() {
  return g_browser_process->local_state();
}

}  // namespace

FlatpakInstaller::FlatpakInstaller(std::unique_ptr<FlatpakPortal> portal,
                                   UpdateSource source,
                                   ShowNotice show_notice)
    : portal_(std::move(portal)),
      repo_wait_(source.repo_wait.value_or(kRepoWait)),
      source_overridden_(source.overridden),
      show_notice_(std::move(show_notice)) {}

FlatpakInstaller::~FlatpakInstaller() = default;

void FlatpakInstaller::Start() {
  portal_->CreateUpdateMonitor(
      base::BindRepeating(&FlatpakInstaller::OnReport,
                          weak_factory_.GetWeakPtr()),
      base::BindRepeating(&FlatpakInstaller::OnProgress,
                          weak_factory_.GetWeakPtr()),
      base::BindOnce(&FlatpakInstaller::OnMonitorCreated,
                     weak_factory_.GetWeakPtr()));
}

void FlatpakInstaller::OnWindowShown() {}

void FlatpakInstaller::OnMonitorCreated(bool ok) {
  monitor_answered_ = true;
  monitor_ready_ = ok;
  Decide();
}

void FlatpakInstaller::OnUpdateFound(const UpdateInfo& update) {
  // One release at a time, as on the Mac: a newer one waits for the next
  // check while this one installs or waits for the restart.
  switch (flow_.stage()) {
    case Stage::kDownloading:
    case Stage::kPreparing:
    case Stage::kReady:
      if (update.version != flow_.version()) {
        return;
      }
      break;
    case Stage::kIdle:
    case Stage::kWaitingForUser:
    case Stage::kManual:
      break;
  }
  if (!update_ || update_->version != update.version ||
      update_->flatpak_commit != update.flatpak_commit) {
    repo_wait_over_ = false;
    repo_wait_timer_.Stop();
    installed_ = false;
    manual_ = false;
  }
  update_ = update;
  Decide();
}

void FlatpakInstaller::OnReport(const PortalCommits& commits) {
  VLOG(1) << "Flatpak origin: running " << commits.running << ", installed "
          << commits.installed << ", served " << commits.remote;
  reported_ = commits;
  Decide();
}

void FlatpakInstaller::Decide() {
  if (!update_ || !monitor_answered_) {
    return;
  }
  if (!monitor_ready_) {
    // No portal to update through (or one without update monitors).
    OfferManual();
    return;
  }
  if (!source_overridden_ && (update_->channel == UpdateChannel::kNightly) !=
                                 IsNightlyVersion(koan::version::Full())) {
    // The installed Flatpak's origin only serves its own channel's commits.
    LOG(WARNING) << "Koan " << update_->version
                 << " is on another channel than this Flatpak's origin: "
                    "offering the download";
    OfferManual();
    return;
  }
  switch (CheckRepo(update_->flatpak_commit, reported_)) {
    case RepoState::kUnsigned:
      LOG(WARNING) << "Koan " << update_->version
                   << "'s manifest signs no Flatpak commit";
      OfferManual();
      return;
    case RepoState::kMismatch:
      LOG(ERROR) << "Koan's Flatpak repository serves " << reported_->remote
                 << ", not Koan " << update_->version << "'s signed commit "
                 << update_->flatpak_commit << ": not updating";
      OfferManual();
      return;
    case RepoState::kWaiting:
      if (!repo_wait_over_ && !repo_wait_timer_.IsRunning()) {
        repo_wait_timer_.Start(FROM_HERE, repo_wait_,
                               base::BindOnce(&FlatpakInstaller::OnRepoWaitOver,
                                              base::Unretained(this)));
      }
      return;
    case RepoState::kRunning:
      return;
    case RepoState::kInstalled:
      repo_wait_timer_.Stop();
      manual_ = false;
      OnInstalledFound();
      return;
    case RepoState::kServed:
      repo_wait_timer_.Stop();
      manual_ = false;
      Run(flow_.OnUpdateFound(update_->version, CurrentInstallMode(),
                              std::nullopt));
      return;
  }
}

void FlatpakInstaller::OnRepoWaitOver() {
  repo_wait_over_ = true;
  if (update_ &&
      CheckRepo(update_->flatpak_commit, reported_) == RepoState::kWaiting) {
    LOG(WARNING) << "Koan's Flatpak origin hasn't served Koan "
                 << update_->version << " in " << repo_wait_
                 << ": offering the download";
    OfferManual();
  }
}

void FlatpakInstaller::OnInstalledFound() {
  installed_ = true;
  switch (flow_.stage()) {
    case Stage::kIdle:
      Run(flow_.OnStagedCopyFound(update_->version));
      return;
    case Stage::kDownloading:
      // The portal's Progress says so too when the update is Koan's.
      if (!updating_) {
        Run(flow_.OnDownloaded(DownloadResult::kOk));
      }
      return;
    case Stage::kWaitingForUser:
    case Stage::kPreparing:
    case Stage::kReady:
    case Stage::kManual:
      return;
  }
}

void FlatpakInstaller::OfferManual() {
  manual_ = true;
  NotifyStatus();
  // Once per version (koan_update_service.cc's ShowInstallNotice()).
  show_notice_.Run(*update_, InstallNotice::kDownloadByHand);
}

void FlatpakInstaller::Accept() {
  Run(flow_.OnUserAccepted());
}

bool FlatpakInstaller::IsReady() const {
  return flow_.stage() == Stage::kReady;
}

InstallStatus FlatpakInstaller::GetStatus() const {
  InstallStatus status;
  status.stage = flow_.stage();
  status.version = flow_.version();
  if (status.stage == Stage::kDownloading) {
    status.percent = updating_ ? percent_ : -1;
  }
  // The portal can't install it: the release page, as on the Mac when Koan
  // can't replace itself. A flow that ended in kManual had failed updates.
  if (status.stage == Stage::kIdle && manual_ && update_) {
    status.stage = Stage::kManual;
    status.version = update_->version;
    status.blocker = Blocker::kUnsupported;
  }
  return status;
}

void FlatpakInstaller::CheckOtherInstances(
    base::OnceCallback<void(bool)> callback) {
  std::move(callback).Run(false);
}

void FlatpakInstaller::OnSettingsChanged() {
  if (!LocalState()->GetBoolean(prefs::kUpdatesCheckEnabled)) {
    Run(flow_.OnChecksTurnedOff());
    return;
  }
  Run(flow_.OnModeChanged(CurrentInstallMode()));
}

void FlatpakInstaller::CancelIfNightly() {
  if (!update_ || update_->channel != UpdateChannel::kNightly) {
    return;
  }
  const bool was_ready = flow_.stage() == Stage::kReady;
  repo_wait_timer_.Stop();
  retry_timer_.Stop();
  reminder_timer_.Stop();
  manual_ = false;
  repo_wait_over_ = false;
  installed_ = false;
  updating_ = false;
  percent_ = -1;
  logged_percent_ = -1;
  relaunch_pipe_.reset();
  flow_.Reset();
  update_.reset();
  if (was_ready) {
    g_browser_process->GetBuildState()->SetUpdate(BuildState::UpdateType::kNone,
                                                  std::nullopt, std::nullopt);
  }
  NotifyStatus();
}

void FlatpakInstaller::Run(Step step) {
  // flow_ has moved on: the About page follows.
  NotifyStatus();
  switch (step) {
    case Step::kNone:
      return;
    case Step::kCancel:
      // An update the portal runs can't be stopped; it ends on its own, and
      // nothing restarts.
      retry_timer_.Stop();
      return;
    case Step::kAskUser:
      retry_timer_.Stop();
      show_notice_.Run(*update_, InstallNotice::kAskToUpdate);
      return;
    case Step::kDownload:
      StartUpdate();
      return;
    case Step::kRetryLater:
      retry_timer_.Start(FROM_HERE, flow_.retry_delay(),
                         base::BindOnce(&FlatpakInstaller::StartUpdate,
                                        base::Unretained(this)));
      return;
    case Step::kPrepare:
    case Step::kVerifyStaged:
      // Nothing to stage: the portal deployed it, and Flatpak keeps the
      // running version until Koan restarts.
      Run(flow_.OnPrepared(std::nullopt));
      return;
    case Step::kAnnounceReady:
      AnnounceReady();
      return;
    case Step::kOfferManual:
      OfferManual();
      return;
  }
}

void FlatpakInstaller::StartUpdate() {
  if (flow_.stage() != Stage::kDownloading || updating_ ||
      g_browser_process->IsShuttingDown()) {
    return;
  }
  if (installed_) {
    Run(flow_.OnDownloaded(DownloadResult::kOk));
    return;
  }
  LOG(WARNING) << "Updating Koan to " << update_->version
               << " through Flatpak's portal";
  updating_ = true;
  logged_percent_ = -1;
  percent_ = -1;
  portal_->Update(base::BindOnce(&FlatpakInstaller::OnUpdateRequested,
                                 weak_factory_.GetWeakPtr()));
}

void FlatpakInstaller::OnUpdateRequested(bool ok) {
  if (!updating_ || ok) {
    return;
  }
  updating_ = false;
  Run(flow_.OnDownloaded(DownloadResult::kFailed));
}

void FlatpakInstaller::OnProgress(const PortalProgress& progress) {
  if (!updating_) {
    return;
  }
  switch (ClassifyProgress(progress)) {
    case UpdateProgress::kRunning: {
      const int percent = OverallPercent(progress);
      if (percent / 10 != logged_percent_ / 10) {
        logged_percent_ = percent;
        VLOG(1) << "Flatpak update: " << percent << "%";
      }
      if (percent != percent_) {
        percent_ = percent;
        NotifyStatus();
      }
      return;
    }
    case UpdateProgress::kInstalled:
      LOG(WARNING) << "Koan " << update_->version
                   << " is installed; it runs after a restart";
      updating_ = false;
      installed_ = true;
      Run(flow_.OnDownloaded(DownloadResult::kOk));
      return;
    case UpdateProgress::kFailed:
      // Also the portal's own refusals: the user said no to "Update Koan?",
      // or the new version asks for more permissions than this one has.
      LOG(ERROR) << "The Flatpak update failed: " << progress.error << ": "
                 << progress.error_message;
      updating_ = false;
      Run(flow_.OnDownloaded(DownloadResult::kFailed));
      return;
  }
}

void FlatpakInstaller::AnnounceReady() {
  // Chromium's app menu badge and "Relaunch to update", as on the Mac
  // (upgrade_detector_impl.cc.patch).
  g_browser_process->GetBuildState()->SetUpdate(
      BuildState::UpdateType::kNormalUpdate, base::Version(update_->chromium),
      std::nullopt);
  show_notice_.Run(*update_, InstallNotice::kRestartToUpdate);
  reminder_timer_.Start(FROM_HERE, base::Time::Now() + kRestartReminderDelay,
                        base::BindOnce(&FlatpakInstaller::RemindToRestart,
                                       base::Unretained(this)));
}

void FlatpakInstaller::RemindToRestart() {
  if (!IsReady()) {
    return;
  }
  show_notice_.Run(*update_, InstallNotice::kRestartToUpdate);
  reminder_timer_.Start(FROM_HERE, base::Time::Now() + kRestartReminderDelay,
                        base::BindOnce(&FlatpakInstaller::RemindToRestart,
                                       base::Unretained(this)));
}

void FlatpakInstaller::PrepareRestart(base::OnceCallback<void(bool)> callback) {
  if (!IsReady()) {
    std::move(callback).Run(false);
    return;
  }
  if (relaunch_pipe_.is_valid()) {
    // Asked again (a restart that an unload handler kept from happening).
    std::move(callback).Run(true);
    return;
  }
  // Close-on-exec, so no process Koan starts keeps the write end open (the
  // relauncher waits for its end of file).
  std::array<int, 2> fds;
  if (pipe2(fds.data(), O_CLOEXEC) != 0) {
    PLOG(ERROR) << "pipe2";
    std::move(callback).Run(false);
    return;
  }
  base::ScopedFD read_end(fds[0]);
  base::ScopedFD write_end(fds[1]);
  const std::unique_ptr<base::Environment> environment =
      base::Environment::Create();
  portal_->SpawnInLatestVersion(
      RelauncherArgv(RelaunchArgs()),
      RelauncherEnvironment([&](std::string_view name) {
        return environment->GetVar(std::string(name));
      }),
      std::move(read_end),
      base::BindOnce(&FlatpakInstaller::OnRelauncherStarted,
                     weak_factory_.GetWeakPtr(), std::move(callback),
                     std::move(write_end)));
}

void FlatpakInstaller::OnRelauncherStarted(
    base::OnceCallback<void(bool)> callback,
    base::ScopedFD write_end,
    bool ok) {
  if (ok) {
    relaunch_pipe_ = std::move(write_end);
    WatchTermination();
  }
  std::move(callback).Run(ok);
}

void FlatpakInstaller::WatchTermination() {
  if (watching_termination_) {
    return;
  }
  watching_termination_ = true;
  terminating_ = browser_shutdown::AddAppTerminatingCallback(base::BindOnce(
      &FlatpakInstaller::OnAppTerminating, base::Unretained(this)));
}

void FlatpakInstaller::OnAppTerminating() {
  if (!relaunch_pipe_.is_valid()) {
    return;
  }
  // Chromium's restart (AttemptRelaunch(), "Restart to update") asks for a
  // relaunch at the end of shutdown: from this sandbox, that would start
  // this version again. The relauncher starts the new one instead, once this
  // process has exited. kWasRestarted stays set, so the session comes back
  // all the same.
  PrefService* local_state = LocalState();
  if (local_state->GetBoolean(::prefs::kRestartLastSessionOnShutdown) &&
      base::WriteFileDescriptor(relaunch_pipe_.get(), kRelaunchLine)) {
    local_state->ClearPref(::prefs::kRestartLastSessionOnShutdown);
    // Open until this process exits: its end of file tells the relauncher
    // that Koan's profile is free.
    std::ignore = relaunch_pipe_.release();
    return;
  }
  // Quitting, not restarting: the relauncher exits without starting Koan.
  relaunch_pipe_.reset();
}

}  // namespace koan::updates
