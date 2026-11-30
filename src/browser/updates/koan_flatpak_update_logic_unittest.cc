// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/updates/koan_flatpak_update_logic.h"

#include <array>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_file.h"
#include "base/files/scoped_temp_dir.h"
#include "base/posix/eintr_wrapper.h"
#include "base/process/launch.h"
#include "base/process/process.h"
#include "base/strings/strcat.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "testing/gtest/include/gtest/gtest.h"

#if BUILDFLAG(IS_POSIX)
#include <unistd.h>
#endif

namespace koan::updates {
namespace {

constexpr char kSigned[] =
    "3f5b0c1d2e3f405162738495a6b7c8d9e0f1a2b3c4d5e6f708192a3b4c5d6e7f";
constexpr char kOld[] =
    "1111111111111111111111111111111111111111111111111111111111111111";
constexpr char kOther[] =
    "2222222222222222222222222222222222222222222222222222222222222222";

PortalCommits Commits(std::string running,
                      std::string installed,
                      std::string remote) {
  return {std::move(running), std::move(installed), std::move(remote)};
}

TEST(KoanFlatpakUpdateLogicTest, UpdatesOnlyToTheSignedCommit) {
  // The origin serves the release's commit.
  EXPECT_EQ(CheckRepo(kSigned, Commits(kOld, kOld, kSigned)),
            RepoState::kServed);
  // It serves something else: an older release, another build, a commit
  // the release didn't sign.
  EXPECT_EQ(CheckRepo(kSigned, Commits(kOld, kOld, kOther)),
            RepoState::kMismatch);
  // Installed already (Koan's update before a restart, `flatpak update`),
  // also if the origin has moved on since.
  EXPECT_EQ(CheckRepo(kSigned, Commits(kOld, kSigned, kSigned)),
            RepoState::kInstalled);
  EXPECT_EQ(CheckRepo(kSigned, Commits(kOld, kSigned, kOther)),
            RepoState::kInstalled);
  EXPECT_EQ(CheckRepo(kSigned, Commits(kSigned, kSigned, kSigned)),
            RepoState::kRunning);
}

TEST(KoanFlatpakUpdateLogicTest, WaitsForTheRepositoryToHaveTheRelease) {
  // No report yet (the portal's first poll is 30 minutes after the monitor
  // is created).
  EXPECT_EQ(CheckRepo(kSigned, std::nullopt), RepoState::kWaiting);
  // The origin still serves what is installed, or can't be reached (the
  // portal then reports the installed commit as the remote one).
  EXPECT_EQ(CheckRepo(kSigned, Commits(kOld, kOld, kOld)), RepoState::kWaiting);
  EXPECT_EQ(CheckRepo(kSigned, Commits(kOld, kOther, kOther)),
            RepoState::kWaiting);
  EXPECT_EQ(CheckRepo(kSigned, Commits(kOld, kOther, kOld)),
            RepoState::kWaiting);
  EXPECT_EQ(CheckRepo(kSigned, Commits(kOld, kOld, "")), RepoState::kWaiting);
}

TEST(KoanFlatpakUpdateLogicTest, NeedsASignedCommit) {
  for (std::string_view commit :
       {"", "3f5b",
        "3F5B0C1D2E3F405162738495A6B7C8D9E0F1A2B3C4D5E6F708192A3B4C5D6E7F",
        "3f5b0c1d2e3f405162738495a6b7c8d9e0f1a2b3c4d5e6f708192a3b4c5d6e7g"}) {
    EXPECT_FALSE(IsOstreeChecksum(commit)) << commit;
    // Not even a report naming it makes it one.
    EXPECT_EQ(CheckRepo(commit, Commits(kOld, kOld, std::string(commit))),
              RepoState::kUnsigned)
        << commit;
  }
  EXPECT_TRUE(IsOstreeChecksum(kSigned));
}

TEST(KoanFlatpakUpdateLogicTest, ReadsTheUpdatesProgress) {
  PortalProgress progress;
  EXPECT_EQ(ClassifyProgress(progress), UpdateProgress::kRunning);
  progress.status = 1;  // Nothing to do: it is installed.
  EXPECT_EQ(ClassifyProgress(progress), UpdateProgress::kInstalled);
  progress.status = 2;
  EXPECT_EQ(ClassifyProgress(progress), UpdateProgress::kInstalled);
  progress.status = 3;
  EXPECT_EQ(ClassifyProgress(progress), UpdateProgress::kFailed);
  progress.status = 7;
  EXPECT_EQ(ClassifyProgress(progress), UpdateProgress::kFailed);

  // Two operations (the runtime, then Koan), half of the second done.
  progress.n_ops = 2;
  progress.op = 1;
  progress.progress = 50;
  EXPECT_EQ(OverallPercent(progress), 75);
  progress.op = 0;
  progress.progress = 0;
  EXPECT_EQ(OverallPercent(progress), 0);
  // Never past 100, whatever the portal sends.
  progress.op = 9;
  progress.progress = 900;
  EXPECT_EQ(OverallPercent(progress), 100);
  progress.n_ops = 0;
  EXPECT_EQ(OverallPercent(progress), 0);
}

TEST(KoanFlatpakUpdateLogicTest, RelauncherArgv) {
  const std::vector<std::string> argv =
      RelauncherArgv({"--restart", "--user-data-dir=/home/ada/Koan Test"});
  ASSERT_EQ(argv.size(), 7u);
  EXPECT_EQ(argv[0], "/bin/sh");
  EXPECT_EQ(argv[1], "-c");
  EXPECT_EQ(argv[4], kFlatpakLauncher);
  // Each argument stays one word: "$@", never re-split.
  EXPECT_EQ(argv[5], "--restart");
  EXPECT_EQ(argv[6], "--user-data-dir=/home/ada/Koan Test");
}

TEST(KoanFlatpakUpdateLogicTest, RelauncherEnvironment) {
  const auto environment = RelauncherEnvironment(
      [](std::string_view name) -> std::optional<std::string> {
        if (name == "PATH") {
          return "/app/bin:/usr/bin";
        }
        if (name == "XDG_DATA_DIRS") {
          return "/app/share:/usr/share";
        }
        return std::nullopt;
      });
  ASSERT_EQ(environment.size(), 2u);
  EXPECT_EQ(environment[0], std::make_pair(std::string("PATH"),
                                           std::string("/app/bin:/usr/bin")));
  EXPECT_EQ(environment[1].first, "XDG_DATA_DIRS");
}

#if BUILDFLAG(IS_POSIX)
// The relauncher's script, run by this machine's /bin/sh with a stand-in for
// the launcher that writes its arguments to a file.
class RelauncherTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(dir_.CreateUniqueTempDir());
    marker_ = dir_.GetPath().AppendASCII("started");
    std::array<int, 2> fds;
    ASSERT_EQ(pipe(fds.data()), 0);
    read_end_.reset(fds[0]);
    write_end_.reset(fds[1]);
    std::vector<std::string> argv = RelauncherArgv({"a b", "c"});
    // In place of /app/bin/koan.
    argv[4] = "/bin/sh";
    argv.insert(
        argv.begin() + 5,
        {"-c", base::StrCat({"printf '%s|' \"$@\" > '", marker_.value(), "'"}),
         "launcher"});
    base::LaunchOptions options;
    options.fds_to_remap.emplace_back(read_end_.get(), kRelaunchFd);
    process_ = base::LaunchProcess(argv, options);
    ASSERT_TRUE(process_.IsValid());
    read_end_.reset();
  }

  void TearDown() override {
    write_end_.reset();
    if (process_.IsValid()) {
      process_.Terminate(0, /*wait=*/true);
    }
  }

  bool ExitsWithin(base::TimeDelta timeout) {
    int code = -1;
    return process_.WaitForExitWithTimeout(timeout, &code) && code == 0;
  }

  void WriteLine() {
    ASSERT_TRUE(base::WriteFileDescriptor(write_end_.get(), kRelaunchLine));
  }

  base::ScopedTempDir dir_;
  base::FilePath marker_;
  base::ScopedFD read_end_;
  base::ScopedFD write_end_;
  base::Process process_;
};

TEST_F(RelauncherTest, StartsKoanOnceTheRestartingKoanHasExited) {
  WriteLine();
  // Still running: the old Koan hasn't exited (its end is open).
  EXPECT_FALSE(ExitsWithin(base::Milliseconds(300)));
  EXPECT_FALSE(base::PathExists(marker_));
  write_end_.reset();
  ASSERT_TRUE(ExitsWithin(base::Seconds(10)));
  std::string started;
  ASSERT_TRUE(base::ReadFileToString(marker_, &started));
  EXPECT_EQ(started, "a b|c|");
}

TEST_F(RelauncherTest, DoesNothingWhenKoanExitsWithoutRestarting) {
  write_end_.reset();
  ASSERT_TRUE(ExitsWithin(base::Seconds(10)));
  EXPECT_FALSE(base::PathExists(marker_));
}

TEST_F(RelauncherTest, DoesNothingForAnotherLine) {
  ASSERT_TRUE(base::WriteFileDescriptor(write_end_.get(), "quit\n"));
  ASSERT_TRUE(ExitsWithin(base::Seconds(10)));
  EXPECT_FALSE(base::PathExists(marker_));
}
#endif  // BUILDFLAG(IS_POSIX)

}  // namespace
}  // namespace koan::updates
