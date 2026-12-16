// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UPDATES_KOAN_FLATPAK_INSTALLER_H_
#define KOAN_BROWSER_UPDATES_KOAN_FLATPAK_INSTALLER_H_

#include <memory>
#include <optional>

#include "base/callback_list.h"
#include "base/files/scoped_file.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/timer/wall_clock_timer.h"
#include "koan/browser/updates/koan_flatpak_portal.h"
#include "koan/browser/updates/koan_flatpak_update_logic.h"
#include "koan/browser/updates/koan_update_install_logic.h"
#include "koan/browser/updates/koan_update_installer.h"
#include "koan/browser/updates/koan_update_logic.h"
#include "koan/browser/updates/koan_update_source.h"

namespace koan::updates {

// Koan's Flatpak updating itself (#638), the Linux twin of the Mac's
// UpdateInstaller, with the same InstallFlow, settings and notices:
//
// - At startup it creates the portal's update monitor, which reports the
//   commit Koan's Flatpak repository (the app's origin) serves.
// - A newer release that verified (koan_update_service.cc) is installed only
// once
//   the origin serves the commit its manifest signs (CheckRepo()): then the
//   portal updates Koan in the background (UpdateMonitor.Update), or after
//   Update ("let me choose"). Its first update asks whether Koan may update
//   itself; that is the portal's dialog.
// - Once it is installed, Chromium's UpgradeDetector is told through
//   BuildState and the sidebar says "Restart to update", as on the Mac.
// - "Restart to update" starts a relauncher in a new instance of the newest
//   version (Spawn), then Chromium's own restart; when Koan terminates for
//   it, it tells the relauncher, which starts Koan again once this one has
//   exited (RelauncherArgv()). The session comes back as after any restart.
// - Without the portal, an origin, or the signed commit in the origin within
//   kRepoWait, it shows #549's notice (the release page and the install
//   command) instead.
//
// One per browser process, from the first normal window to the end.
class FlatpakInstaller : public Installer {
 public:
  FlatpakInstaller(std::unique_ptr<FlatpakPortal> portal,
                   UpdateSource source,
                   ShowNotice show_notice);
  FlatpakInstaller(const FlatpakInstaller&) = delete;
  FlatpakInstaller& operator=(const FlatpakInstaller&) = delete;
  ~FlatpakInstaller() override;

  // Installer:
  void Start() override;
  void OnWindowShown() override;
  void OnUpdateFound(const UpdateInfo& update) override;
  void Accept() override;
  bool IsReady() const override;
  // False: another Koan (another profile's) runs in a sandbox of its own,
  // and keeps the old version until it restarts too.
  void CheckOtherInstances(base::OnceCallback<void(bool)> callback) override;
  // Starts the relauncher.
  void PrepareRestart(base::OnceCallback<void(bool)> callback) override;
  void OnSettingsChanged() override;
  void CancelIfNightly() override;
  InstallStatus GetStatus() const override;

 private:
  void OnMonitorCreated(bool ok);
  void OnReport(const PortalCommits& commits);
  void OnProgress(const PortalProgress& progress);
  // What to do about update_, given the last report.
  void Decide();
  void OnRepoWaitOver();
  void OnInstalledFound();
  void OfferManual();
  void Run(Step step);
  void StartUpdate();
  void OnUpdateRequested(bool ok);
  void AnnounceReady();
  void RemindToRestart();
  void OnRelauncherStarted(base::OnceCallback<void(bool)> callback,
                           base::ScopedFD write_end,
                           bool ok);
  void WatchTermination();
  void OnAppTerminating();

  const std::unique_ptr<FlatpakPortal> portal_;
  // How long to wait for the origin to serve the signed commit.
  const base::TimeDelta repo_wait_;
  // Whether test hooks overrode the update source (allows cross-channel tests).
  const bool source_overridden_;
  const ShowNotice show_notice_;

  // The monitor's creation was answered, and whether it was created.
  bool monitor_answered_ = false;
  bool monitor_ready_ = false;
  // The newest release that verified, and the portal's last report.
  std::optional<UpdateInfo> update_;
  std::optional<PortalCommits> reported_;
  // kRepoWait is over for update_ without the origin serving its commit.
  bool repo_wait_over_ = false;
  // The release page is offered for update_ because the portal can't install
  // it (OfferManual() outside InstallFlow: no portal, no signed commit, or
  // the origin doesn't serve it).
  bool manual_ = false;
  base::OneShotTimer repo_wait_timer_;

  InstallFlow flow_;
  // UpdateMonitor.Update was asked for and hasn't ended.
  bool updating_ = false;
  // The signed commit is installed (the portal said so).
  bool installed_ = false;
  int logged_percent_ = -1;
  // The update's progress while updating_ (-1 until the portal says).
  int percent_ = -1;
  base::OneShotTimer retry_timer_;
  // Wall-clock: the reminder survives a suspend.
  base::WallClockTimer reminder_timer_;

  // The write end of the relauncher's pipe, once it runs.
  base::ScopedFD relaunch_pipe_;
  base::CallbackListSubscription terminating_;
  bool watching_termination_ = false;

  base::WeakPtrFactory<FlatpakInstaller> weak_factory_{this};
};

}  // namespace koan::updates

#endif  // KOAN_BROWSER_UPDATES_KOAN_FLATPAK_INSTALLER_H_
