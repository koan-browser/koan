// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_PROFILE_MENU_SLOT_H_
#define KOAN_BROWSER_KOAN_PROFILE_MENU_SLOT_H_

#include <cstdint>
#include <memory>

#include "base/memory/weak_ptr.h"

namespace koan {

// One open (or just closed) profile menu held by ProfileMenuSlot. Separated
// from Views and AppMenuModel so the lifetime and task-ordering rules can be
// unit-tested without a browser.
class ProfileMenuSession {
 public:
  virtual ~ProfileMenuSession() = default;
  virtual bool IsRunning() const = 0;
  virtual bool IsInCommand() const = 0;
  virtual void Cancel() = 0;
  virtual void DropPendingCommands() = 0;
};

// Owns at most one ProfileMenuSession for a window.
//
// - Reset() / destruction cancels any open menu, drops pending posted
//   commands, and destroys the session synchronously while the window and
//   Browser are still alive (so AppMenuModel raw_ptrs do not dangle). Only
//   when a posted command is currently on the stack (IsInCommand()) is
//   destruction deferred with DeleteSoon.
// - Each Reset() advances a generation id. ScheduleRelease(generation) posts a
//   task bound to that generation so a stale close task from an older menu
//   cannot reset a newer menu or drop its queued command.
class ProfileMenuSlot {
 public:
  ProfileMenuSlot();
  ProfileMenuSlot(const ProfileMenuSlot&) = delete;
  ProfileMenuSlot& operator=(const ProfileMenuSlot&) = delete;
  ~ProfileMenuSlot();

  // Drops pending commands, cancels and releases any current session
  // (synchronously unless IsInCommand()), and returns a fresh generation id
  // for the next session to be installed with Set().
  uint64_t Reset();

  // Installs `session` under the current generation id returned by Reset().
  void Set(std::unique_ptr<ProfileMenuSession> session);

  // Posts a task to release the session for `generation` once it is no longer
  // running. Stale tasks from earlier generations are ignored.
  void ScheduleRelease(uint64_t generation);

  base::WeakPtr<ProfileMenuSlot> GetWeakPtr();
  ProfileMenuSession* session() const { return session_.get(); }

 private:
  void ReleaseIfCurrent(uint64_t generation);

  uint64_t generation_ = 0;
  std::unique_ptr<ProfileMenuSession> session_;
  base::WeakPtrFactory<ProfileMenuSlot> weak_factory_{this};
};

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_PROFILE_MENU_SLOT_H_
