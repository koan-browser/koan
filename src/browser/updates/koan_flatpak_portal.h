// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UPDATES_KOAN_FLATPAK_PORTAL_H_
#define KOAN_BROWSER_UPDATES_KOAN_FLATPAK_PORTAL_H_

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/files/scoped_file.h"
#include "base/functional/callback.h"
#include "koan/browser/updates/koan_flatpak_update_logic.h"

// The calls Koan's Flatpak makes to Flatpak's portal
// (org.freedesktop.portal.Flatpak on the session bus, which every Flatpak app
// may talk to without a finish-arg), with Chromium's dbus::Bus
// (dbus_thread_linux's shared session bus). What they mean and when Koan
// makes them: koan_flatpak_update_logic.h, koan_flatpak_installer.h.
namespace koan::updates {

class FlatpakPortal {
 public:
  using ReportCallback = base::RepeatingCallback<void(const PortalCommits&)>;
  using ProgressCallback = base::RepeatingCallback<void(const PortalProgress&)>;
  using DoneCallback = base::OnceCallback<void(bool ok)>;

  virtual ~FlatpakPortal() = default;

  // CreateUpdateMonitor: from then on the portal reports the origin's commit
  // (UpdateAvailable, to `on_report`) and an update's progress (Progress, to
  // `on_progress`). `done` gets whether the monitor was created.
  virtual void CreateUpdateMonitor(ReportCallback on_report,
                                   ProgressCallback on_progress,
                                   DoneCallback done) = 0;

  // UpdateMonitor.Update: the portal installs the origin's newest commit in
  // the background (the first time it asks the user whether Koan may update
  // itself). `done` gets whether it took the request; the outcome comes
  // through `on_progress`.
  virtual void Update(DoneCallback done) = 0;

  // Spawn with kSpawnLatestVersion: runs `argv` in a new instance of the
  // newest installed version of Koan, with `environment` set and `fd` as
  // kRelaunchFd. `done` gets whether it started.
  virtual void SpawnInLatestVersion(
      const std::vector<std::string>& argv,
      const std::vector<std::pair<std::string, std::string>>& environment,
      base::ScopedFD fd,
      DoneCallback done) = 0;
};

// In a Flatpak sandbox on Linux; null elsewhere (a build run outside one, the
// Mac).
std::unique_ptr<FlatpakPortal> CreateFlatpakPortal();

}  // namespace koan::updates

#endif  // KOAN_BROWSER_UPDATES_KOAN_FLATPAK_PORTAL_H_
