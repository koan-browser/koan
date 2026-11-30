// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/components/sessions/koan_session_recovery.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/scoped_refptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "components/sessions/core/command_storage_backend.h"
#include "components/sessions/core/command_storage_manager.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/session_command.h"
#include "components/sessions/core/session_constants.h"
#include "components/sessions/core/session_id.h"
#include "components/sessions/core/session_service_commands.h"
#include "components/sessions/core/session_types.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

// The session file Koan restores when some are damaged (#676), through
// Chromium's own CommandStorageBackend with the command_storage_backend.cc
// patch applied: files written as the session service writes them, then cut
// short, garbled or overwritten, as the Mac crash test did.
namespace koan {
namespace {

using sessions::CommandStorageBackend;
using sessions::SessionCommand;
using SessionType = sessions::CommandStorageManager::SessionType;

class KoanSessionRecoveryTest : public testing::Test {
 protected:
  void SetUp() override { ASSERT_TRUE(dir_.CreateUniqueTempDir()); }

  scoped_refptr<CommandStorageBackend> NewBackend() {
    return base::MakeRefCounted<CommandStorageBackend>(
        task_environment_.GetMainThreadTaskRunner(), dir_.GetPath(),
        SessionType::kSessionRestore, /*encryptor=*/nullptr);
  }

  // Writes a new session file, as a rebuild does: one window with the tabs
  // `first`..`first + count - 1` (https://tab<id>.test/), then the marker.
  // `backend` keeps the files it wrote before, so the last two stay.
  void WriteSession(CommandStorageBackend* backend, int first, int count) {
    const SessionID window = SessionID::FromSerializedValue(1);
    std::vector<std::unique_ptr<SessionCommand>> commands;
    commands.push_back(sessions::CreateSetWindowTypeCommand(
        window, sessions::SessionWindow::TYPE_NORMAL));
    for (int i = 0; i < count; ++i) {
      const SessionID tab = SessionID::FromSerializedValue(first + i);
      commands.push_back(sessions::CreateSetTabWindowCommand(window, tab));
      commands.push_back(sessions::CreateSetTabIndexInWindowCommand(tab, i));
      sessions::SerializedNavigationEntry entry;
      entry.set_index(0);
      entry.set_virtual_url(GURL(Url(first + i)));
      commands.push_back(
          sessions::CreateUpdateTabNavigationCommand(tab, entry));
      commands.push_back(
          sessions::CreateSetSelectedNavigationIndexCommand(tab, 0));
    }
    commands.push_back(sessions::CreateSetActiveWindowCommand(window));
    backend->AppendCommands(std::move(commands), /*truncate=*/true,
                            base::DoNothing());
  }

  // Writes two session files, an older one with `older` tabs and a newer one
  // with `newer`, as a session that was rebuilt once leaves them.
  void WriteTwoSessions(int older, int newer) {
    scoped_refptr<CommandStorageBackend> backend = NewBackend();
    WriteSession(backend.get(), 1, older);
    WriteSession(backend.get(), 100, newer);
    backend.reset();
    task_environment_.RunUntilIdle();
    ASSERT_EQ(Files().size(), 2u);
  }

  static std::string Url(int tab) {
    return "https://tab" + base::NumberToString(tab) + ".test/";
  }

  // The session files, newest first.
  std::vector<base::FilePath> Files() const {
    std::vector<std::pair<base::Time, base::FilePath>> files;
    base::FileEnumerator it(dir_.GetPath().Append(sessions::kSessionsDirectory),
                            false, base::FileEnumerator::FILES);
    for (base::FilePath path = it.Next(); !path.empty(); path = it.Next()) {
      base::Time time;
      if (CommandStorageBackend::TimestampFromPath(path, time)) {
        files.emplace_back(time, path);
      }
    }
    std::ranges::sort(files, std::greater<>());
    std::vector<base::FilePath> paths;
    for (const auto& [time, path] : files) {
      paths.push_back(path);
    }
    return paths;
  }

  static void Truncate(const base::FilePath& path, double fraction) {
    std::optional<std::vector<uint8_t>> bytes = base::ReadFileToBytes(path);
    ASSERT_TRUE(bytes);
    bytes->resize(static_cast<size_t>(bytes->size() * fraction));
    ASSERT_TRUE(base::WriteFile(path, *bytes));
  }

  // Every 97th byte flipped, from the first command on (the header stays).
  static void Garble(const base::FilePath& path) {
    std::optional<std::vector<uint8_t>> bytes = base::ReadFileToBytes(path);
    ASSERT_TRUE(bytes);
    for (size_t i = 97; i < bytes->size(); i += 97) {
      (*bytes)[i] ^= 0x5a;
    }
    ASSERT_TRUE(base::WriteFile(path, *bytes));
  }

  // The same size of noise (a fixed one, so a failure repeats).
  static void Randomize(const base::FilePath& path) {
    std::optional<int64_t> size = base::GetFileSize(path);
    ASSERT_TRUE(size);
    std::vector<uint8_t> bytes(static_cast<size_t>(*size));
    uint32_t state = 676;
    for (uint8_t& byte : bytes) {
      state = state * 1664525u + 1013904223u;
      byte = static_cast<uint8_t>(state >> 24);
    }
    ASSERT_TRUE(base::WriteFile(path, bytes));
  }

  // The tabs the next start restores, as the session service reads them.
  std::vector<std::string> Restore() {
    scoped_refptr<CommandStorageBackend> backend = NewBackend();
    CommandStorageBackend::ReadCommandsResult result =
        backend->ReadLastSessionCommands();
    std::vector<std::unique_ptr<sessions::SessionWindow>> windows;
    SessionID active = SessionID::InvalidValue();
    std::string platform_session_id;
    std::set<SessionID> discarded;
    sessions::RestoreSessionFromCommands(result.commands, &windows, &active,
                                         &platform_session_id, &discarded);
    std::vector<std::string> urls;
    for (const auto& window : windows) {
      for (const auto& tab : window->tabs) {
        urls.push_back(tab->navigations.front().virtual_url().spec());
      }
    }
    backend.reset();
    task_environment_.RunUntilIdle();
    return urls;
  }

  // The first `count` tabs of the file whose tabs start at `first`.
  static std::vector<std::string> Tabs(int first, int count) {
    std::vector<std::string> urls;
    for (int i = 0; i < count; ++i) {
      urls.push_back(Url(first + i));
    }
    return urls;
  }

  base::test::TaskEnvironment task_environment_;
  base::ScopedTempDir dir_;
};

TEST_F(KoanSessionRecoveryTest, UndamagedRestoresTheNewestFile) {
  WriteTwoSessions(/*older=*/2, /*newer=*/10);
  EXPECT_EQ(Restore(), Tabs(100, 10));
}

// The Mac crash test's half-truncated session: the newest file lost its
// marker, so Chromium restored the older file's few tabs, or with no older
// one nothing. Koan restores the newest file's tabs up to the damage.
TEST_F(KoanSessionRecoveryTest, NewestCutInHalfRestoresItsTabsBeforeTheCut) {
  WriteTwoSessions(/*older=*/2, /*newer=*/10);
  Truncate(Files()[0], 0.5);
  const std::vector<std::string> urls = Restore();
  ASSERT_GE(urls.size(), 4u);
  EXPECT_LT(urls.size(), 10u);
  EXPECT_EQ(urls, Tabs(100, static_cast<int>(urls.size())));
}

TEST_F(KoanSessionRecoveryTest, EveryFileCutInHalfRestoresTheNewestsTabs) {
  WriteTwoSessions(/*older=*/2, /*newer=*/10);
  for (const base::FilePath& file : Files()) {
    Truncate(file, 0.5);
  }
  const std::vector<std::string> urls = Restore();
  ASSERT_GE(urls.size(), 4u);
  EXPECT_EQ(urls, Tabs(100, static_cast<int>(urls.size())));
}

TEST_F(KoanSessionRecoveryTest, OnlyFileCutInHalfRestoresItsTabsBeforeTheCut) {
  {
    scoped_refptr<CommandStorageBackend> backend = NewBackend();
    WriteSession(backend.get(), 1, 10);
  }
  task_environment_.RunUntilIdle();
  ASSERT_EQ(Files().size(), 1u);
  Truncate(Files()[0], 0.5);
  const std::vector<std::string> urls = Restore();
  ASSERT_GE(urls.size(), 4u);
  EXPECT_EQ(urls, Tabs(1, static_cast<int>(urls.size())));
}

// A rebuild cut short by a crash: its part of the state is no more than the
// older file has, so the older file stays the one restored (Chromium's
// choice).
TEST_F(KoanSessionRecoveryTest, RebuildCutShortRestoresTheOlderFile) {
  WriteTwoSessions(/*older=*/10, /*newer=*/10);
  Truncate(Files()[0], 0.5);
  EXPECT_EQ(Restore(), Tabs(1, 10));
}

TEST_F(KoanSessionRecoveryTest, UnreadableNewestRestoresTheOlderFile) {
  WriteTwoSessions(/*older=*/3, /*newer=*/10);
  Randomize(Files()[0]);
  EXPECT_EQ(Restore(), Tabs(1, 3));
}

TEST_F(KoanSessionRecoveryTest, RandomFilesRestoreNothing) {
  WriteTwoSessions(/*older=*/3, /*newer=*/10);
  for (const base::FilePath& file : Files()) {
    Randomize(file);
  }
  EXPECT_TRUE(Restore().empty());
}

// Garbled commands: no crash, and no more tabs than the files had.
TEST_F(KoanSessionRecoveryTest, GarbledFilesRestoreNoMoreThanTheyHad) {
  WriteTwoSessions(/*older=*/3, /*newer=*/10);
  for (const base::FilePath& file : Files()) {
    Garble(file);
  }
  EXPECT_LE(Restore().size(), 10u);
}

// Without files lacking the marker (every normal start), the picked file is
// the marked one and nothing is read.
TEST(KoanPickSessionFileTest, MarkedOnlyReadsNothing) {
  bool read = false;
  const std::vector<base::FilePath> files = {base::FilePath("Session_1")};
  EXPECT_EQ(
      PickSessionFile(SessionType::kSessionRestore, files,
                      /*last_has_marker=*/true,
                      [&](const base::FilePath&) {
                        read = true;
                        return std::vector<std::unique_ptr<SessionCommand>>();
                      }),
      0u);
  EXPECT_FALSE(read);
  EXPECT_EQ(
      PickSessionFile(SessionType::kSessionRestore, {},
                      /*last_has_marker=*/false,
                      [&](const base::FilePath&) {
                        read = true;
                        return std::vector<std::unique_ptr<SessionCommand>>();
                      }),
      std::nullopt);
  EXPECT_FALSE(read);
}

}  // namespace
}  // namespace koan
