// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_profile_menu_slot.h"

#include <cstdint>
#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/run_loop.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan {
namespace {

struct SessionRecord {
  bool destroyed = false;
  int cancel_calls = 0;
  int drop_calls = 0;
  int command_runs = 0;
};

class FakeSession : public ProfileMenuSession {
 public:
  explicit FakeSession(SessionRecord* record) : record_(record) {}
  ~FakeSession() override { record_->destroyed = true; }

  void set_running(bool running) { running_ = running; }
  void set_in_command(bool in_command) { in_command_ = in_command; }
  void set_on_cancel(base::OnceClosure on_cancel) {
    on_cancel_ = std::move(on_cancel);
  }

  void PostCommand() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&FakeSession::RunCommand, weak_factory_.GetWeakPtr()));
  }

  // ProfileMenuSession:
  bool IsRunning() const override { return running_; }
  bool IsInCommand() const override { return in_command_; }
  void Cancel() override {
    ++record_->cancel_calls;
    running_ = false;
    if (on_cancel_) {
      std::move(on_cancel_).Run();
    }
  }
  void DropPendingCommands() override {
    ++record_->drop_calls;
    weak_factory_.InvalidateWeakPtrs();
  }

 private:
  void RunCommand() { ++record_->command_runs; }

  raw_ptr<SessionRecord> record_;
  bool running_ = true;
  bool in_command_ = false;
  base::OnceClosure on_cancel_;
  base::WeakPtrFactory<FakeSession> weak_factory_{this};
};

TEST(KoanProfileMenuSlotTest, DestructorCancelsAndDestroysSynchronously) {
  base::test::SingleThreadTaskEnvironment task_environment;
  SessionRecord record;
  {
    ProfileMenuSlot slot;
    slot.Reset();
    auto session = std::make_unique<FakeSession>(&record);
    session->PostCommand();
    slot.Set(std::move(session));
    EXPECT_FALSE(record.destroyed);
  }
  // Destroyed synchronously before any posted task runs.
  EXPECT_TRUE(record.destroyed);
  EXPECT_EQ(record.cancel_calls, 1);
  EXPECT_EQ(record.drop_calls, 1);

  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(record.command_runs, 0);
}

TEST(KoanProfileMenuSlotTest, DestructorDefersWhenInCommand) {
  base::test::SingleThreadTaskEnvironment task_environment;
  SessionRecord record;
  {
    ProfileMenuSlot slot;
    slot.Reset();
    auto session = std::make_unique<FakeSession>(&record);
    session->set_running(false);
    session->set_in_command(true);
    session->PostCommand();
    slot.Set(std::move(session));
  }
  // Still alive until the DeleteSoon task runs.
  EXPECT_FALSE(record.destroyed);
  EXPECT_EQ(record.cancel_calls, 1);
  EXPECT_EQ(record.drop_calls, 1);

  base::RunLoop().RunUntilIdle();
  EXPECT_TRUE(record.destroyed);
  EXPECT_EQ(record.command_runs, 0);
}

TEST(KoanProfileMenuSlotTest, StaleReleaseTaskDoesNotDropNewerMenu) {
  base::test::SingleThreadTaskEnvironment task_environment;
  SessionRecord record_a;
  SessionRecord record_b;
  ProfileMenuSlot slot;

  // Menu A opens, then closes and posts its release task (T1).
  const uint64_t gen_a = slot.Reset();
  auto session_a = std::make_unique<FakeSession>(&record_a);
  session_a->set_running(false);
  slot.Set(std::move(session_a));
  slot.ScheduleRelease(gen_a);

  // Before T1 runs, Menu B opens, closes with a queued command (T2), and
  // posts its own release task (T3).
  const uint64_t gen_b = slot.Reset();
  EXPECT_TRUE(record_a.destroyed);
  auto session_b = std::make_unique<FakeSession>(&record_b);
  session_b->set_running(false);
  session_b->PostCommand();
  slot.Set(std::move(session_b));
  slot.ScheduleRelease(gen_b);

  // Running the queue executes T1 (stale, ignored), then T2 (runs B's
  // command), then T3 (releases B).
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(record_b.command_runs, 1);
  EXPECT_TRUE(record_b.destroyed);
  EXPECT_EQ(slot.session(), nullptr);
}

TEST(KoanProfileMenuSlotTest, ReleaseTaskOnlyFreesClosedCurrentMenu) {
  base::test::SingleThreadTaskEnvironment task_environment;
  SessionRecord record;
  ProfileMenuSlot slot;

  const uint64_t gen = slot.Reset();
  auto session = std::make_unique<FakeSession>(&record);
  FakeSession* raw_session = session.get();
  slot.Set(std::move(session));

  // While still running, a release task leaves the menu alive.
  slot.ScheduleRelease(gen);
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(record.destroyed);
  EXPECT_EQ(slot.session(), raw_session);

  // Once closed, a release task frees it.
  raw_session->set_running(false);
  slot.ScheduleRelease(gen);
  base::RunLoop().RunUntilIdle();
  EXPECT_TRUE(record.destroyed);
  EXPECT_EQ(slot.session(), nullptr);
}

TEST(KoanProfileMenuSlotTest, ResetIgnoresReleasePostedDuringCancel) {
  base::test::SingleThreadTaskEnvironment task_environment;
  SessionRecord record_a;
  SessionRecord record_b;
  ProfileMenuSlot slot;

  const uint64_t gen_a = slot.Reset();
  auto session_a = std::make_unique<FakeSession>(&record_a);
  session_a->set_on_cancel(base::BindOnce(&ProfileMenuSlot::ScheduleRelease,
                                          slot.GetWeakPtr(), gen_a));
  slot.Set(std::move(session_a));

  // Resetting Menu A invokes its Cancel(), which posts ScheduleRelease(gen_a).
  slot.Reset();
  EXPECT_TRUE(record_a.destroyed);

  auto session_b = std::make_unique<FakeSession>(&record_b);
  session_b->set_running(false);
  slot.Set(std::move(session_b));

  // The release task posted by Menu A's Cancel() must not free Menu B.
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(record_b.destroyed);
  EXPECT_NE(slot.session(), nullptr);
}

}  // namespace
}  // namespace koan
