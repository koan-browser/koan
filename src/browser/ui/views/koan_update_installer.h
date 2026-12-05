// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_UPDATE_INSTALLER_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_UPDATE_INSTALLER_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/callback_list.h"
#include "base/files/file.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/threading/sequence_bound.h"
#include "base/timer/timer.h"
#include "base/timer/wall_clock_timer.h"
#include "koan/browser/updates/koan_about_status.h"
#include "koan/browser/updates/koan_update_install_logic.h"
#include "koan/browser/updates/koan_update_logic.h"
#include "koan/browser/updates/koan_update_platform.h"
#include "koan/browser/updates/koan_update_source.h"
#include "services/network/public/cpp/simple_url_loader_stream_consumer.h"

namespace base {
class SequencedTaskRunner;
}

namespace network {
class SimpleURLLoader;
namespace mojom {
class URLResponseHead;
}
}  // namespace network

namespace koan::updates {

// What the installer asks the sidebar to show (koan_updates.cc).
enum class InstallNotice {
  // "Update Available!" with Update ("let me choose").
  kAskToUpdate,
  // Staged: "Restart to update".
  kRestartToUpdate,
  // Koan can't install it itself: #549's notice with the release page.
  kDownloadByHand,
  // The Linux Flatpak follows the other channel than the remote it came
  // from (#764): the notice copies FlatpakChannelMoveCommand().
  kMoveChannel,
};

// What koan_updates.cc drives: the Mac's UpdateInstaller below, or the Linux
// Flatpak's FlatpakInstaller (koan_flatpak_installer.h). Both take the same
// settings, share InstallFlow's decisions (koan_update_install_logic.h) and
// ask for the same notices; only how a release gets installed differs.
class Installer {
 public:
  using ShowNotice =
      base::RepeatingCallback<void(const UpdateInfo&, InstallNotice)>;

  Installer();
  virtual ~Installer();

  // Finds out what the last install left, then takes releases.
  virtual void Start() = 0;
  // A normal window is shown.
  virtual void OnWindowShown() = 0;
  // A release newer than this build whose manifest verified.
  virtual void OnUpdateFound(const UpdateInfo& update) = 0;
  // Update in "Update Available!".
  virtual void Accept() = 0;
  // Whether an update is installed or staged, waiting for a restart.
  virtual bool IsReady() const = 0;
  // Finds out whether another Koan would keep the restart from installing
  // the update: `callback` gets whether one does.
  virtual void CheckOtherInstances(base::OnceCallback<void(bool)> callback) = 0;
  // Gets the restart ready to come back as the new version, just before
  // Chromium's relaunch: `callback` gets whether it may go ahead.
  virtual void PrepareRestart(base::OnceCallback<void(bool)> callback) = 0;
  // "Check for updates" or "When a new version is out" changed.
  virtual void OnSettingsChanged() = 0;
  // "Update channel" changed to `channel` (#764): what was found on the
  // other channel is dropped, unless it is a release already staged
  // (InstallFlow::OnChannelChanged()).
  virtual void OnChannelChanged(UpdateChannel channel) = 0;
  // Where it stands with the newest release, for the About page (#684,
  // koan_about_status.h).
  virtual InstallStatus GetStatus() const = 0;

  // `callback` runs when GetStatus() may have changed.
  void SetStatusCallback(base::RepeatingClosure callback);

 protected:
  void NotifyStatus() const;

 private:
  base::RepeatingClosure status_changed_;
};

// The installer for this platform and install, or null where Koan only
// tells about releases (a Flatpak-less Linux build, other platforms).
std::unique_ptr<Installer> CreateInstaller(UpdateSource source,
                                           Installer::ShowNotice show_notice);

// The mode the settings say (prefs::kUpdatesAutoInstall).
InstallMode CurrentInstallMode();

// Chromium's own relaunch command line (upgrade_util), without the program:
// the same switches, and --restart so the session is restored.
std::vector<std::string> RelaunchArgs();

// What Start() finds out on the file sequence.
struct UpdateStartState {
  InstallLocation location;
  std::optional<InstallMarker> marker;
};

// Where a download stands before it starts.
struct UpdateDownloadStart {
  base::FilePath final_path;
  base::FilePath part_path;
  // The file is there already and is the release's.
  bool complete = false;
  // Bytes in the partial file, to resume from.
  int64_t partial = 0;
};

// The download's partial file, on the installer's file sequence.
class UpdatePartialFile {
 public:
  UpdatePartialFile();
  UpdatePartialFile(const UpdatePartialFile&) = delete;
  UpdatePartialFile& operator=(const UpdatePartialFile&) = delete;
  ~UpdatePartialFile();

  // Opens `path`, to append to what is there or emptied. False on failure.
  bool Open(const base::FilePath& path, bool append);
  bool Write(const std::string& data);
  void Close();
  // Closes and deletes it: it doesn't continue the file the server has.
  void Discard();
  // Closes it, and renames it to `final_path` if it is `update`'s file (its
  // signed size and SHA-256); deletes it otherwise. Whether it was.
  bool Finish(const base::FilePath& final_path, const UpdateInfo& update);

 private:
  base::FilePath path_;
  base::File file_;
};

// Koan updating itself on the Mac (#550), with koan_update_install_logic.h's
// decisions and koan_update_platform.h's mechanics:
//
// - A newer release that verified (koan_updates.cc) is downloaded in the
//   background into <user data>/Updates (resumed with a Range after a failure
//   or a restart), and kept only if its size and SHA-256 are the signed ones.
// - Its app is staged and checked (signature pinned to the release
//   certificate, bundle ID, version), and install.json says so.
// - Chromium's UpgradeDetector is told through BuildState (the app menu's
//   badge and "Relaunch to update"; upgrade_detector_impl.cc.patch), and the
//   sidebar says "Restart to update", again after 6 days.
// - When Koan terminates with it staged, the helper is started: it swaps the
//   apps once Koan has exited, and opens the new one if this was a restart.
//   Chromium's own relaunch is turned off for that restart (the helper
//   relaunches with the same arguments), so the session still comes back.
// - The next launch confirms the new version, or rolls it back when it keeps
//   failing to start.
//
// One per browser process, from the first normal window to the end.
class UpdateInstaller : public Installer,
                        public network::SimpleURLLoaderStreamConsumer {
 public:
  UpdateInstaller(std::unique_ptr<InstallPlatform> platform,
                  UpdateSource source,
                  ShowNotice show_notice);
  UpdateInstaller(const UpdateInstaller&) = delete;
  UpdateInstaller& operator=(const UpdateInstaller&) = delete;
  ~UpdateInstaller() override;

  // Installer:
  // Finds out where Koan is and what the last install left (the marker):
  // confirms, rolls back or cleans up, then takes releases.
  void Start() override;
  // The new version's confirmation waits for a window.
  void OnWindowShown() override;
  void OnUpdateFound(const UpdateInfo& update) override;
  void Accept() override;
  bool IsReady() const override;
  // Finds out (off the UI thread) whether another Koan runs from the app,
  // which the helper couldn't replace.
  void CheckOtherInstances(base::OnceCallback<void(bool)> callback) override;
  // Nothing to do: the helper relaunches once it has swapped the apps.
  void PrepareRestart(base::OnceCallback<void(bool)> callback) override;
  void OnSettingsChanged() override;
  void OnChannelChanged(UpdateChannel channel) override;
  InstallStatus GetStatus() const override;

 private:
  void OnStartState(UpdateStartState state);
  void TakeUpdate(const UpdateInfo& update);
  void Run(Step step);

  void StartDownload();
  void OnDownloadStart(UpdateDownloadStart start);
  void Fetch(int64_t partial);
  void OnResponseStarted(const GURL& final_url,
                         const network::mojom::URLResponseHead& head);
  void OnOpened(bool ok);
  void OnWritten(base::OnceClosure resume, bool ok);
  void OnFinished(bool ok);
  // Ends this try as a failure, keeping the partial file for the next one
  // unless `discard_partial`.
  void AbortDownload(bool discard_partial);
  // Stops the download and the wait for a retry, keeping the partial file.
  void CancelDownload();
  // Step::kDiscardStaged: removes the staged copy and its marker.
  void DiscardStaged();
  void OnDownloadFinished(DownloadResult result);

  // network::SimpleURLLoaderStreamConsumer:
  void OnDataReceived(std::string_view data, base::OnceClosure resume) override;
  void OnComplete(bool success) override;
  void OnRetry(base::OnceClosure start_retry) override;

  PrepareRequest MakePrepareRequest() const;
  void Prepare(bool staged_before);
  void OnPrepared(PrepareResult result);
  void AnnounceReady();
  void RemindToRestart();

  void Confirm();
  void HoldVersion(std::string_view version);
  InstallHold ReadHold() const;
  void WatchTermination();
  void OnAppTerminating();

  base::FilePath marker_path() const;

  const std::unique_ptr<InstallPlatform> platform_;
  const UpdateSource source_;
  const ShowNotice show_notice_;
  // Downloads, staging and clean-up: may run for a minute, never holds up
  // the app's exit.
  const scoped_refptr<base::SequencedTaskRunner> file_runner_;
  // The confirmation's marker write, which must land before Koan exits.
  const scoped_refptr<base::SequencedTaskRunner> marker_runner_;

  base::FilePath updates_dir_;
  InstallLocation location_;
  bool started_ = false;
  bool window_shown_ = false;
  // The release found before Start() finished, or while the new version
  // wasn't confirmed yet.
  std::optional<UpdateInfo> pending_;

  InstallFlow flow_;
  UpdateInfo update_;
  // Why Koan can't install update_ itself, if that is why the release page
  // is offered.
  std::optional<Blocker> blocker_;
  // A copy staged before the restart, offered again when its release is
  // found again.
  std::optional<InstallMarker> resume_;
  // The marker of the new version, until it is confirmed.
  std::optional<InstallMarker> unconfirmed_;
  bool rolling_back_ = false;
  base::OneShotTimer confirm_timer_;

  std::unique_ptr<network::SimpleURLLoader> loader_;
  base::SequenceBound<UpdatePartialFile> partial_file_;
  base::FilePath final_path_;
  base::FilePath part_path_;
  // Bytes on disk when the request was made, those the Range asked to
  // continue from (0 without one), those the response continues from (0 if
  // it starts over), and those received since.
  int64_t on_disk_ = 0;
  int64_t partial_ = 0;
  int64_t offset_ = 0;
  int64_t received_ = 0;
  // The download's progress the About page was last told about.
  int notified_percent_ = -1;
  base::OneShotTimer retry_timer_;

  // Wall-clock: the reminder survives the Mac sleeping.
  base::WallClockTimer reminder_timer_;
  base::CallbackListSubscription terminating_;
  bool watching_termination_ = false;

  base::WeakPtrFactory<UpdateInstaller> weak_factory_{this};
};

}  // namespace koan::updates

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_UPDATE_INSTALLER_H_
