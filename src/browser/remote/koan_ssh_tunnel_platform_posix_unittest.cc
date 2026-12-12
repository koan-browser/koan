// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_ssh_tunnel_platform_posix.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <memory>
#include <optional>
#include <string>

#include "base/files/file_util.h"
#include "base/files/scoped_file.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/callback_helpers.h"
#include "base/posix/eintr_wrapper.h"
#include "base/process/launch.h"
#include "base/process/process.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/repeating_test_future.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/test/test_timeouts.h"
#include "base/threading/platform_thread.h"
#include "base/threading/thread_restrictions.h"
#include "build/build_config.h"
#include "koan/browser/remote/koan_ssh_command.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::remote {
namespace {

// A listening loopback socket; its port.
base::ScopedFD Listen(uint16_t* port) {
  base::ScopedFD fd(socket(AF_INET, SOCK_STREAM, 0));
  CHECK(fd.is_valid());
  sockaddr_in address = {};
#if BUILDFLAG(IS_APPLE)
  address.sin_len = sizeof(address);
#endif
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  CHECK_EQ(bind(fd.get(), reinterpret_cast<const sockaddr*>(&address),
                sizeof(address)),
           0);
  CHECK_EQ(listen(fd.get(), 1), 0);
  socklen_t length = sizeof(address);
  CHECK_EQ(
      getsockname(fd.get(), reinterpret_cast<sockaddr*>(&address), &length), 0);
  *port = ntohs(address.sin_port);
  return fd;
}

TEST(KoanSshTunnelPlatformPosixTest, PicksFreeLoopbackPorts) {
  const std::optional<uint16_t> port = PickFreeLoopbackPort(std::nullopt);
  ASSERT_TRUE(port);
  EXPECT_NE(*port, 0);
  // A free preferred port is kept; a taken one isn't.
  EXPECT_EQ(PickFreeLoopbackPort(port), port);
  uint16_t taken = 0;
  base::ScopedFD listener = Listen(&taken);
  const std::optional<uint16_t> other = PickFreeLoopbackPort(taken);
  ASSERT_TRUE(other);
  EXPECT_NE(*other, taken);
}

TEST(KoanSshTunnelPlatformPosixTest, ProbesForASocks5Server) {
  base::test::TaskEnvironment task_environment;
  uint16_t port = 0;
  base::ScopedFD listener = Listen(&port);
  // Something listens, but no SOCKS5 answer: the probe times out (1 s).
  {
    base::test::TestFuture<bool> probe;
    SshTunnelPlatformPosix(base::FilePath())
        .ProbeSocks(port, probe.GetCallback());
    EXPECT_FALSE(probe.Get());
  }
  listener.reset();
  // Nothing listens.
  {
    base::test::TestFuture<bool> probe;
    SshTunnelPlatformPosix(base::FilePath())
        .ProbeSocks(port, probe.GetCallback());
    EXPECT_FALSE(probe.Get());
  }
  // ssh's -D listener answers the greeting with "no authentication".
  listener = Listen(&port);
  base::test::TestFuture<bool> probe;
  SshTunnelPlatformPosix(base::FilePath())
      .ProbeSocks(port, probe.GetCallback());
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    base::ScopedFD client(
        HANDLE_EINTR(accept(listener.get(), nullptr, nullptr)));
    ASSERT_TRUE(client.is_valid());
    std::array<uint8_t, 3> greeting = {};
    ASSERT_EQ(HANDLE_EINTR(recv(client.get(), greeting.data(), greeting.size(),
                                MSG_WAITALL)),
              3);
    EXPECT_EQ(greeting, (std::array<uint8_t, 3>{0x05, 0x01, 0x00}));
    constexpr std::array<uint8_t, 2> kChoice = {0x05, 0x00};
    ASSERT_EQ(
        HANDLE_EINTR(send(client.get(), kChoice.data(), kChoice.size(), 0)), 2);
  }
  EXPECT_TRUE(probe.Get());
}

// The supervisor (koan_ssh_command.h), with a stand-in for ssh.
class Supervised {
 public:
  explicit Supervised(std::vector<std::string> command) {
    std::array<int, 2> fds;
    CHECK_EQ(pipe(fds.data()), 0);
    base::ScopedFD read_end(fds[0]);
    stdin_write_.reset(fds[1]);
    base::LaunchOptions options;
    options.fds_to_remap = {{read_end.get(), STDIN_FILENO}};
    options.new_process_group = true;
    process_ = base::LaunchProcess(
        BuildSupervisedArgv(base::FilePath("/bin/sh"), command), options);
    CHECK(process_.IsValid());
  }

  void ClosePipe() { stdin_write_.reset(); }

  pid_t pid() const { return process_.Pid(); }

  // The exit code, or nullopt if it's still running after the timeout.
  std::optional<int> Wait(base::TimeDelta timeout) {
    base::ScopedAllowBaseSyncPrimitivesForTesting allow_wait;
    int exit_code = 0;
    if (!process_.WaitForExitWithTimeout(timeout, &exit_code)) {
      return std::nullopt;
    }
    return exit_code;
  }

  // Whether any process is left in the supervisor's group.
  bool GroupAlive() const { return kill(-process_.Pid(), 0) == 0; }

  void KillGroup() { kill(-process_.Pid(), SIGKILL); }

 private:
  base::ScopedFD stdin_write_;
  base::Process process_;
};

TEST(KoanSshTunnelPlatformPosixTest, TheSupervisorPassesSshsExitCode) {
  Supervised supervised({"/bin/sh", "-c", "exit 255"});
  EXPECT_EQ(supervised.Wait(TestTimeouts::action_timeout()), 255);
}

// Whether process group `group` is empty, waiting up to `timeout` for its
// members to go.
bool GroupGoneWithin(pid_t group, base::TimeDelta timeout) {
  const base::TimeTicks end = base::TimeTicks::Now() + timeout;
  while (kill(-group, 0) == 0) {
    if (base::TimeTicks::Now() >= end) {
      return false;
    }
    base::PlatformThread::Sleep(base::Milliseconds(20));
  }
  return true;
}

TEST(KoanSshTunnelPlatformPosixTest, ClosingThePipeKillsTheGroup) {
  // "ssh", a helper it started, and a ProxyCommand that ignores SIGTERM, all
  // of which would run for a long time.
  Supervised supervised({"/bin/sh", "-c",
                         "(trap '' TERM; exec sleep 600) & sleep 600 & "
                         "sleep 600"});
  EXPECT_FALSE(supervised.Wait(base::Milliseconds(200)));
  // Koan crashes (or stops the tunnel, or quits).
  supervised.ClosePipe();
  const std::optional<int> exit_code =
      supervised.Wait(TestTimeouts::action_timeout());
  EXPECT_EQ(exit_code, -1);  // SIGTERM.
  // Nobody is left to send SIGKILL but the watcher, after its grace.
  const pid_t group = supervised.pid();
  EXPECT_TRUE(GroupGoneWithin(group, base::Seconds(kSshKillGraceSeconds + 2)));
  if (kill(-group, 0) == 0) {
    kill(-group, SIGKILL);
  }
}

TEST(KoanSshTunnelPlatformPosixTest, SshExitingEndsWhatItLeftBehind) {
  // ssh exits, leaving a child (a stray helper) in the group.
  Supervised supervised({"/bin/sh", "-c", "sleep 600 & exit 7"});
  EXPECT_EQ(supervised.Wait(TestTimeouts::action_timeout()), 7);
  for (int i = 0; i < 50 && supervised.GroupAlive(); ++i) {
    base::PlatformThread::Sleep(base::Milliseconds(20));
  }
  EXPECT_FALSE(supervised.GroupAlive());
  if (supervised.GroupAlive()) {
    supervised.KillGroup();
  }
}

// The real platform, with a stand-in for ssh that prints its group (the
// supervisor's pid) first.
class KoanSshTunnelPlatformPosixProcessTest : public testing::Test {
 protected:
  ~KoanSshTunnelPlatformPosixProcessTest() override {
    if (group_ > 0 && kill(-group_, 0) == 0) {
      kill(-group_, SIGKILL);
    }
  }

  // Launches `script` as ssh and waits for its first line, the group.
  void Launch(const std::string& script) {
    platform_.set_ssh_argv_for_testing(
        {"/bin/sh", "-c", "echo $PPID >&2; " + script});
    SshDestination destination;
    destination.host = "box";
    SshTunnelPlatform::ProcessCallbacks callbacks;
    callbacks.on_stderr_line = lines_.GetCallback();
    callbacks.on_prompt = base::DoNothing();
    callbacks.on_exit = exit_.GetCallback();
    process_ =
        platform_.Launch(destination, 41000, "0123456789abcdef0123456789abcdef",
                         std::move(callbacks));
    ASSERT_TRUE(base::StringToInt(lines_.Take(), &group_));
    ASSERT_GT(group_, 1);
  }

  base::test::TaskEnvironment task_environment_;
  SshTunnelPlatformPosix platform_{base::FilePath()};
  base::test::RepeatingTestFuture<std::string> lines_;
  base::test::TestFuture<int> exit_;
  std::unique_ptr<SshTunnelPlatform::Process> process_;
  int group_ = 0;
};

// ssh exits, but a member of its group that ignores SIGTERM (a ProxyCommand
// that traps it) keeps stderr open: the exit is still reported, with ssh's
// last line and status, and that member is killed.
TEST_F(KoanSshTunnelPlatformPosixProcessTest, ReportsTheExitWhileStderrIsHeld) {
  Launch("(trap '' TERM; exec sleep 60) & echo bye >&2; exit 3");
  EXPECT_EQ(exit_.Get(), 3);
  EXPECT_EQ(lines_.Take(), "bye");
  EXPECT_TRUE(GroupGoneWithin(group_, base::Seconds(1)));
}

// Stopping the tunnel kills such a member too, as soon as the supervisor is
// gone (before it's reaped).
TEST_F(KoanSshTunnelPlatformPosixProcessTest, StoppingKillsWhatIgnoresTerm) {
  Launch("(trap '' TERM; exec sleep 60) & exec sleep 60");
  process_.reset();
  EXPECT_TRUE(GroupGoneWithin(group_, base::Seconds(kSshKillGraceSeconds - 1)));
  EXPECT_FALSE(exit_.IsReady());
}

// --koan-ssh-config must be the user's own file that no one else can change:
// a group- or world-writable one could get a ProxyCommand added.
TEST(KoanSshTunnelPlatformPosixTest, ChecksTheSshConfigFile) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  ASSERT_TRUE(base::SetPosixFilePermissions(dir.GetPath(), 0700));
  const base::FilePath config = dir.GetPath().Append("config");
  ASSERT_TRUE(base::WriteFile(config, "Host box\n"));
  ASSERT_TRUE(base::SetPosixFilePermissions(config, 0600));
  EXPECT_TRUE(UnsafeSshConfigReason(config).empty());
  ASSERT_TRUE(base::SetPosixFilePermissions(config, 0644));
  EXPECT_TRUE(UnsafeSshConfigReason(config).empty());

  for (int mode : {0620, 0602, 0666}) {
    ASSERT_TRUE(base::SetPosixFilePermissions(config, mode));
    EXPECT_FALSE(UnsafeSshConfigReason(config).empty()) << mode;
  }
  ASSERT_TRUE(base::SetPosixFilePermissions(config, 0600));
  // In a folder others can write to (and rename it in).
  ASSERT_TRUE(base::SetPosixFilePermissions(dir.GetPath(), 0777));
  EXPECT_FALSE(UnsafeSshConfigReason(config).empty());
  ASSERT_TRUE(base::SetPosixFilePermissions(dir.GetPath(), 0700));
  // A link, a folder, a missing file, a relative path.
  const base::FilePath link = dir.GetPath().Append("link");
  ASSERT_TRUE(base::CreateSymbolicLink(config, link));
  EXPECT_FALSE(UnsafeSshConfigReason(link).empty());
  EXPECT_FALSE(UnsafeSshConfigReason(dir.GetPath()).empty());
  EXPECT_FALSE(UnsafeSshConfigReason(dir.GetPath().Append("none")).empty());
  EXPECT_FALSE(UnsafeSshConfigReason(base::FilePath("config")).empty());
}

// A crash leaves the askpass folders in <profile>/KoanSsh behind; a running
// tunnel's folder (newer than the cutoff) and anything else stay.
TEST(KoanSshTunnelPlatformPosixTest, DeletesStaleHelperFolders) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::Time cutoff = base::Time::Now() - base::Minutes(1);
  const base::Time old = cutoff - base::Hours(1);
  const base::FilePath stale = dir.GetPath().Append("ssh-stale");
  const base::FilePath live = dir.GetPath().Append("ssh-live");
  const base::FilePath other = dir.GetPath().Append("other");
  const base::FilePath target = dir.GetPath().Append("target");
  const base::FilePath link = dir.GetPath().Append("ssh-link");
  for (const base::FilePath& folder : {stale, live, other, target}) {
    ASSERT_TRUE(base::CreateDirectory(folder));
  }
  ASSERT_TRUE(base::WriteFile(stale.Append("askpass"), "#!/bin/sh\n"));
  ASSERT_TRUE(base::CreateSymbolicLink(target, link));
  for (const base::FilePath& path : {stale, other, target}) {
    ASSERT_TRUE(base::TouchFile(path, old, old));
  }

  DeleteStaleSshHelperDirs(dir.GetPath(), cutoff);
  EXPECT_FALSE(base::PathExists(stale));
  EXPECT_TRUE(base::DirectoryExists(live));
  EXPECT_TRUE(base::DirectoryExists(other));
  EXPECT_TRUE(base::IsLink(link));
  EXPECT_TRUE(base::DirectoryExists(target));
  // A missing folder (no tunnel ever needed it) is fine.
  DeleteStaleSshHelperDirs(dir.GetPath().Append("none"), cutoff);
}

TEST(KoanSshTunnelPlatformPosixTest, TrustsOnlyRootOwnedSystemBinaries) {
  // /bin/sh always qualifies; on macOS so does /usr/bin/ssh.
  EXPECT_EQ(ResolveSystemShell(), base::FilePath("/bin/sh"));
#if BUILDFLAG(IS_MAC)
  EXPECT_EQ(ResolveSystemSsh(), base::FilePath("/usr/bin/ssh"));
#endif
}

struct stat FileInfo(uid_t owner, mode_t mode) {
  struct stat info = {};
  info.st_uid = owner;
  info.st_mode = S_IFREG | mode;
  return info;
}

// The rule that replaces "owned by root" inside the Flatpak, and stays as
// strict as before outside it.
TEST(KoanSshTunnelPlatformPosixTest, TrustRuleForSystemBinaries) {
  constexpr uid_t kUser = 1000;
  constexpr uid_t kOther = 1001;
  constexpr uid_t kOverflow = 65534;
  auto trusted = [&](const struct stat& info, bool read_only, bool in_flatpak) {
    return IsTrustedSystemExecutableInfo(info, read_only, in_flatpak, kUser,
                                         kOverflow);
  };
  // Outside a Flatpak: root's, not writable by group or others, executable.
  for (bool read_only : {false, true}) {
    EXPECT_TRUE(trusted(FileInfo(0, 0755), read_only, /*in_flatpak=*/false));
    // The user's own file, or the overflow uid's, is refused there, even on
    // a read-only mount.
    EXPECT_FALSE(trusted(FileInfo(kUser, 0755), read_only, false));
    EXPECT_FALSE(trusted(FileInfo(kOverflow, 0755), read_only, false));
  }
  EXPECT_FALSE(trusted(FileInfo(0, 0775), false, false));
  EXPECT_FALSE(trusted(FileInfo(0, 0757), false, false));
  EXPECT_FALSE(trusted(FileInfo(0, 0644), false, false));
  struct stat folder = FileInfo(0, 0755);
  folder.st_mode = S_IFDIR | 0755;
  EXPECT_FALSE(trusted(folder, false, false));

#if BUILDFLAG(IS_LINUX)
  // Inside the Flatpak, on the runtime's read-only /usr: owned by the user
  // (a --user runtime), shown as the overflow uid (a system runtime: its
  // owner, root on the host, isn't mapped into the sandbox's user
  // namespace), or by root (a sandbox whose namespace maps root).
  EXPECT_TRUE(trusted(FileInfo(kUser, 0755), true, true));
  EXPECT_TRUE(trusted(FileInfo(kOverflow, 0755), true, true));
  EXPECT_TRUE(trusted(FileInfo(0, 0755), true, true));
  // A writable mount (the sandbox's /tmp, its root, the app's data) never.
  for (uid_t owner : {kUser, kOverflow, uid_t{0}}) {
    EXPECT_FALSE(trusted(FileInfo(owner, 0755), false, true)) << owner;
  }
  // Another user's file, or one others can write, never.
  EXPECT_FALSE(trusted(FileInfo(kOther, 0755), true, true));
  EXPECT_FALSE(trusted(FileInfo(kUser, 0775), true, true));
  EXPECT_FALSE(trusted(FileInfo(kOverflow, 0757), true, true));
  EXPECT_FALSE(trusted(FileInfo(kUser, 0644), true, true));
  // No overflow uid read: only the user's and root's.
  EXPECT_FALSE(IsTrustedSystemExecutableInfo(FileInfo(kOverflow, 0755), true,
                                             true, kUser, std::nullopt));
  EXPECT_TRUE(IsTrustedSystemExecutableInfo(FileInfo(kUser, 0755), true, true,
                                            kUser, std::nullopt));
  // The kernel's value (65534 by default) is never root's.
  const std::optional<uid_t> overflow = KernelOverflowUid();
  ASSERT_TRUE(overflow.has_value());
  EXPECT_NE(*overflow, 0u);
#else
  // macOS has no Flatpak: only root's file, whatever is passed.
  EXPECT_FALSE(trusted(FileInfo(kUser, 0755), true, true));
  EXPECT_FALSE(trusted(FileInfo(kOverflow, 0755), true, true));
  EXPECT_FALSE(KernelOverflowUid().has_value());
#endif
}

// Forgetting a key Koan saved: the host's entries go, others stay, and
// ssh-keygen's backup, which would still hold the key, goes too.
TEST(KoanSshTunnelPlatformPosixTest, ForgetsAHostInKoansKnownHosts) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  const base::FilePath keygen = ResolveSystemSshKeygen();
  if (keygen.empty()) {
    GTEST_SKIP() << "no trusted /usr/bin/ssh-keygen here";
  }
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath file = dir.GetPath().Append("known_hosts");
  constexpr char kKey[] =
      "ssh-ed25519 "
      "AAAAC3NzaC1lZDI1NTE5AAAAIOMqqnkVzrm0SdG6UOoqKLsabgH5C9okWi0dh2l9GKJl";
  ASSERT_TRUE(base::WriteFile(
      file, base::StrCat({"[box]:2222 ", kKey, "\nother ", kKey, "\n"})));
  EXPECT_TRUE(ForgetKnownHost(keygen, file, "[box]:2222"));
  std::string left;
  ASSERT_TRUE(base::ReadFileToString(file, &left));
  EXPECT_EQ(left.find("[box]:2222"), std::string::npos);
  EXPECT_NE(left.find("other "), std::string::npos);
  EXPECT_FALSE(base::PathExists(file.AddExtension(".old")));
  EXPECT_FALSE(ForgetKnownHost(keygen, file, ""));
  EXPECT_FALSE(ForgetKnownHost(base::FilePath(), file, "box"));
}

TEST(KoanSshTunnelPlatformPosixTest, ReadsTheAgentsAnswer) {
  // uint32 length, SSH2_AGENT_IDENTITIES_ANSWER (12), uint32 count.
  constexpr std::array<uint8_t, 9> kNoKeys = {0, 0, 0, 5, 12, 0, 0, 0, 0};
  constexpr std::array<uint8_t, 9> kTwoKeys = {0, 0, 1, 0, 12, 0, 0, 0, 2};
  // SSH_AGENT_FAILURE (5), and a length that can't be an answer.
  constexpr std::array<uint8_t, 9> kFailure = {0, 0, 0, 1, 5, 0, 0, 0, 0};
  constexpr std::array<uint8_t, 9> kShort = {0, 0, 0, 4, 12, 0, 0, 0, 0};
  constexpr std::array<uint8_t, 9> kHuge = {0x7f, 0, 0, 0, 12, 0, 0, 0, 1};
  EXPECT_EQ(ReadSshAgentIdentitiesAnswer(kNoKeys), SshAgentState::kEmpty);
  EXPECT_EQ(ReadSshAgentIdentitiesAnswer(kTwoKeys), SshAgentState::kHasKeys);
  EXPECT_EQ(ReadSshAgentIdentitiesAnswer(kFailure), SshAgentState::kUnknown);
  EXPECT_EQ(ReadSshAgentIdentitiesAnswer(kShort), SshAgentState::kUnknown);
  EXPECT_EQ(ReadSshAgentIdentitiesAnswer(kHuge), SshAgentState::kUnknown);
}

TEST(KoanSshTunnelPlatformPosixTest, ProbesTheAgentSocket) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  EXPECT_EQ(ProbeSshAgent(base::FilePath()), SshAgentState::kNone);
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  EXPECT_EQ(ProbeSshAgent(dir.GetPath().Append("agent.sock")),
            SshAgentState::kUnreachable);
  // A path too long for a Unix socket.
  EXPECT_EQ(ProbeSshAgent(base::FilePath("/" + std::string(200, 'a'))),
            SshAgentState::kUnreachable);
}

TEST(KoanSshTunnelPlatformPosixTest, AFileOnDiskIsNotAReplacedBindMount) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath file = dir.GetPath().Append("config");
  ASSERT_TRUE(base::WriteFile(file, "Host box\n"));
  EXPECT_FALSE(IsReplacedBindMountedFile(file));
  EXPECT_FALSE(IsReplacedBindMountedFile(dir.GetPath().Append("none")));
}

}  // namespace
}  // namespace koan::remote
