// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_profile_menu_slot.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"

namespace koan {

ProfileMenuSlot::ProfileMenuSlot() = default;

ProfileMenuSlot::~ProfileMenuSlot() {
  weak_factory_.InvalidateWeakPtrs();
  Reset();
}

uint64_t ProfileMenuSlot::Reset() {
  ++generation_;
  if (!session_) {
    return generation_;
  }
  std::unique_ptr<ProfileMenuSession> old = std::move(session_);
  old->DropPendingCommands();
  old->Cancel();
  if (old->IsInCommand()) {
    // A posted command is closing this window and is still on the stack, so
    // keep the session alive until it returns.
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE,
                                                               std::move(old));
  }
  return generation_;
}

void ProfileMenuSlot::Set(std::unique_ptr<ProfileMenuSession> session) {
  session_ = std::move(session);
}

void ProfileMenuSlot::ScheduleRelease(uint64_t generation) {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&ProfileMenuSlot::ReleaseIfCurrent,
                                weak_factory_.GetWeakPtr(), generation));
}

base::WeakPtr<ProfileMenuSlot> ProfileMenuSlot::GetWeakPtr() {
  return weak_factory_.GetWeakPtr();
}

void ProfileMenuSlot::ReleaseIfCurrent(uint64_t generation) {
  if (session_ && generation_ == generation && !session_->IsRunning()) {
    session_.reset();
  }
}

}  // namespace koan
