// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_ssh_tunnel_platform_posix.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/containers/span.h"
#include "base/environment.h"
#include "base/files/file_descriptor_watcher_posix.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/files/scoped_file.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/posix/eintr_wrapper.h"
#include "base/process/launch.h"
#include "base/process/process.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/string_view_util.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/threading/scoped_blocking_call.h"
#include "base/threading/sequence_bound.h"
#include "build/build_config.h"
#include "koan/browser/remote/koan_ssh_askpass_server.h"
#include "koan/browser/remote/koan_ssh_command.h"
#include "koan/browser/remote/koan_ssh_failure.h"
#include "koan/browser/remote/koan_ssh_flatpak.h"

#if BUILDFLAG(IS_APPLE)
#include <sys/mount.h>
#else
#include <sys/statvfs.h>
#endif

namespace koan::remote {

namespace {

// After SIGTERM, how long the group has before SIGKILL.
constexpr base::TimeDelta kKillGrace = base::Seconds(kSshKillGraceSeconds);
// How often an exited supervisor is polled for until it can be reaped.
constexpr base::TimeDelta kReapPoll = base::Milliseconds(20);
// Longer stderr "lines" are passed on in pieces.
constexpr size_t kMaxStderrLine = 4096;
// The supervisor's end of its exit pipe (BuildSupervisedArgv()).
constexpr int kExitPipeFd = 4;
// How long `ssh -G` may take to print the effective config (a config's
// "Match exec" runs a command).
constexpr base::TimeDelta kConfigQueryTimeout = base::Seconds(10);
// ssh -G prints a few kilobytes; more than this isn't a config dump.
constexpr size_t kMaxConfigDump = 1024 * 1024;

constexpr base::TaskTraits kBlockingTraits = {
    base::MayBlock(), base::TaskPriority::USER_VISIBLE,
    base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN};

// /.flatpak-info is small (a few kilobytes); more than this isn't it.
constexpr size_t kMaxFlatpakInfo = 64 * 1024;
// How long the SSH agent may take to list its keys.
constexpr int kAgentProbeTimeoutSeconds = 1;
// SSH2_AGENTC_REQUEST_IDENTITIES and SSH2_AGENT_IDENTITIES_ANSWER
// (draft-miller-ssh-agent, OpenSSH's authfd.h).
constexpr uint8_t kAgentRequestIdentities = 11;
constexpr uint8_t kAgentIdentitiesAnswer = 12;
// An agent's answer is a few kilobytes per key.
constexpr uint32_t kMaxAgentAnswer = 256 * 1024;

bool IsTrustedSystemExecutable(const base::FilePath& path) {
  struct stat info;
  if (stat(path.value().c_str(), &info) != 0) {
    return false;
  }
  bool on_read_only_mount = false;
#if !BUILDFLAG(IS_APPLE)
  // statvfs() reports the mount's own read-only flag (ST_RDONLY) as well as
  // the file system's, for the mount the path (links followed) is on.
  struct statvfs mount;
  on_read_only_mount = statvfs(path.value().c_str(), &mount) == 0 &&
                       (mount.f_flag & ST_RDONLY) != 0;
#endif
  const bool in_flatpak = IsInFlatpakSandbox();
  return IsTrustedSystemExecutableInfo(
             info, on_read_only_mount, in_flatpak, geteuid(),
             in_flatpak ? KernelOverflowUid() : std::nullopt) &&
         access(path.value().c_str(), X_OK) == 0;
}

// The text of a small file, read with plain system calls: this runs once,
// also on the UI thread, where base's file functions may not block.
std::optional<std::string> ReadSmallFile(const char* path, size_t max_size) {
  base::ScopedFD fd(HANDLE_EINTR(open(path, O_RDONLY | O_CLOEXEC)));
  if (!fd.is_valid()) {
    return std::nullopt;
  }
  std::string text;
  std::array<char, 4096> buffer;
  while (text.size() <= max_size) {
    const ssize_t n =
        HANDLE_EINTR(read(fd.get(), buffer.data(), buffer.size()));
    if (n < 0) {
      return std::nullopt;
    }
    if (n == 0) {
      return text;
    }
    text.append(
        base::as_string_view(base::span(buffer).first(static_cast<size_t>(n))));
  }
  return std::nullopt;
}

// Receives exactly `out.size()` bytes, or false.
bool ReceiveAll(int fd, base::span<uint8_t> out) {
  size_t received = 0;
  while (received < out.size()) {
    base::span<uint8_t> rest = out.subspan(received);
    const ssize_t n = HANDLE_EINTR(recv(fd, rest.data(), rest.size(), 0));
    if (n <= 0) {
      return false;
    }
    received += static_cast<size_t>(n);
  }
  return true;
}

uint32_t ReadBigEndian32(base::span<const uint8_t, 4> bytes) {
  return (static_cast<uint32_t>(bytes[0]) << 24) |
         (static_cast<uint32_t>(bytes[1]) << 16) |
         (static_cast<uint32_t>(bytes[2]) << 8) |
         static_cast<uint32_t>(bytes[3]);
}

bool SetBlocking(int fd) {
  const int flags = fcntl(fd, F_GETFL);
  return flags != -1 && fcntl(fd, F_SETFL, flags & ~O_NONBLOCK) == 0;
}

// Whether files in `dir` can be executed: its file system isn't mounted
// noexec. (A noexec /tmp is a common hardening setting on Linux.)
bool IsOnExecutableFileSystem(const base::FilePath& dir) {
#if BUILDFLAG(IS_APPLE)
  struct statfs info;
  return statfs(dir.value().c_str(), &info) == 0 &&
         (info.f_flags & MNT_NOEXEC) == 0;
#else
  struct statvfs info;
  return statvfs(dir.value().c_str(), &info) == 0 &&
         (info.f_flag & ST_NOEXEC) == 0;
#endif
}

// Whether `path` is a directory of this user's that only they can use (it is
// made so if it is theirs).
bool IsPrivateDirectory(const base::FilePath& path) {
  struct stat info;
  if (lstat(path.value().c_str(), &info) != 0 || !S_ISDIR(info.st_mode) ||
      info.st_uid != geteuid()) {
    return false;
  }
  return (info.st_mode & 0777) == 0700 ||
         chmod(path.value().c_str(), 0700) == 0;
}

// What RunAndRead() saw.
struct RunResult {
  // The exit status, if the process exited by itself within the time and
  // all it printed was read; nullopt if it couldn't start, timed out, was
  // killed by a signal or printed too much.
  std::optional<int> exit_code;
  std::string output;
};

// Runs `argv` in a process group of its own, with no stdin and stderr, and
// reads what it prints within `timeout`. Kills the group either way.
// Blocking.
RunResult RunAndRead(const std::vector<std::string>& argv,
                     const base::EnvironmentMap& environment,
                     base::TimeDelta timeout) {
  RunResult result;
  std::array<int, 2> fds;
  if (!base::CreateLocalNonBlockingPipe(fds)) {
    return result;
  }
  base::ScopedFD read_end(fds[0]);
  base::ScopedFD write_end(fds[1]);
  base::ScopedFD dev_null(HANDLE_EINTR(open("/dev/null", O_RDWR | O_CLOEXEC)));
  if (!dev_null.is_valid() || !SetBlocking(write_end.get())) {
    return result;
  }
  base::LaunchOptions options;
  options.fds_to_remap = {{dev_null.get(), STDIN_FILENO},
                          {write_end.get(), STDOUT_FILENO},
                          {dev_null.get(), STDERR_FILENO}};
  options.new_process_group = true;
  options.environment = environment;
  base::Process process = base::LaunchProcess(argv, options);
  write_end.reset();
  if (!process.IsValid()) {
    return result;
  }
  std::string& output = result.output;
  bool complete = false;
  const base::TimeTicks deadline = base::TimeTicks::Now() + timeout;
  while (output.size() <= kMaxConfigDump) {
    const base::TimeDelta left = deadline - base::TimeTicks::Now();
    if (!left.is_positive()) {
      break;
    }
    pollfd watched = {read_end.get(), POLLIN, 0};
    const int ready = HANDLE_EINTR(
        poll(&watched, 1, static_cast<int>(left.InMillisecondsRoundedUp())));
    if (ready <= 0) {
      break;
    }
    std::array<char, 4096> buffer;
    const ssize_t n =
        HANDLE_EINTR(read(read_end.get(), buffer.data(), buffer.size()));
    if (n == 0) {
      complete = true;
      break;
    }
    if (n < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        continue;
      }
      break;
    }
    output.append(
        base::as_string_view(base::span(buffer).first(static_cast<size_t>(n))));
  }
  // Whatever is left of it (a "Match exec" command) goes; not reaped yet,
  // so the group id is still its own.
  kill(-process.Pid(), SIGKILL);
  int status = 0;
  if (HANDLE_EINTR(waitpid(process.Pid(), &status, 0)) == process.Pid() &&
      complete && WIFEXITED(status)) {
    result.exit_code = WEXITSTATUS(status);
  }
  return result;
}

// What `argv` printed if it exited with 0 within `timeout` (RunAndRead()).
std::optional<std::string> ReadOutputOf(const std::vector<std::string>& argv,
                                        const base::EnvironmentMap& environment,
                                        base::TimeDelta timeout) {
  RunResult result = RunAndRead(argv, environment, timeout);
  if (result.exit_code != 0) {
    return std::nullopt;
  }
  return std::move(result.output);
}

// Whether `file` lists `name` (ssh-keygen -F): a missing file lists nothing
// (ssh doesn't read it either); any other trouble (ssh-keygen can't start,
// times out, can't read the file) is kUnknown.
KnownHostsLookup LookUpKnownHost(const base::FilePath& keygen,
                                 const std::string& name,
                                 const std::string& file,
                                 const base::EnvironmentMap& environment) {
  struct stat info;
  if (stat(file.c_str(), &info) != 0 && errno == ENOENT) {
    return KnownHostsLookup::kNotListed;
  }
  return KnownHostsLookupFromKeygenExit(
      RunAndRead({keygen.value(), "-F", name, "-f", file}, environment,
                 kConfigQueryTimeout)
          .exit_code);
}

base::FilePath ResolveTrusted(const char* path) {
  base::ScopedBlockingCall scoped_blocking_call(FROM_HERE,
                                                base::BlockingType::MAY_BLOCK);
  const base::FilePath file(path);
  return IsTrustedSystemExecutable(file) ? file : base::FilePath();
}

// A pipe with close-on-exec on both ends; the end `child_end` (0 read,
// 1 write) is blocking, the other non-blocking.
bool CreateChildPipe(int child_end,
                     base::ScopedFD* read_end,
                     base::ScopedFD* write_end) {
  std::array<int, 2> fds;
  if (!base::CreateLocalNonBlockingPipe(fds)) {
    return false;
  }
  read_end->reset(fds[0]);
  write_end->reset(fds[1]);
  return SetBlocking(child_end == 0 ? read_end->get() : write_end->get());
}

// Whether the supervisor has exited (or is exiting): its exit pipe, of which
// it holds the only write end and never writes to, is closed. Non-blocking.
bool IsExitPipeClosed(int fd) {
  std::array<char, 1> byte;
  const ssize_t n = HANDLE_EINTR(read(fd, byte.data(), byte.size()));
  return n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK);
}

// Reaps `process` (the supervisor) once it has exited, polling, and runs
// `done` with its exit code. Its group gets SIGKILL first: at `kill_at`, or
// as soon as the supervisor has exited (`exit_pipe` closed), so nothing of
// the group outlives it. The supervisor isn't reaped before that, so its pid,
// the group's id, can't have been reused.
void ReapWhenExited(base::Process process,
                    base::ScopedFD exit_pipe,
                    base::TimeTicks kill_at,
                    base::OnceCallback<void(int)> done) {
  if (base::TimeTicks::Now() >= kill_at || IsExitPipeClosed(exit_pipe.get())) {
    kill(-process.Pid(), SIGKILL);
    int exit_code = -1;
    if (process.WaitForExitWithTimeout(base::TimeDelta(), &exit_code)) {
      if (done) {
        std::move(done).Run(exit_code);
      }
      return;
    }
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(&ReapWhenExited, std::move(process), std::move(exit_pipe),
                     kill_at, std::move(done)),
      kReapPoll);
}

// The ssh process, on a blocking sequence of its own.
class SshProcessIo {
 public:
  struct Callbacks {
    // Each runs on the tunnel's sequence (BindPostTask).
    base::RepeatingCallback<void(std::string)> on_stderr_line;
    base::RepeatingCallback<void(int id, SshPrompt)> on_prompt;
    base::OnceCallback<void(int)> on_exit;
  };

  // What the launch found out, for RefineFailure(), IsRetryable() and
  // SavedHostKey(): the ProxyCommand's program (ProxyCommandProgramFromDump())
  // everywhere; inside the Flatpak (`sandboxed`) the agent and which
  // known_hosts file lists the host.
  struct SandboxFacts {
    bool sandboxed = false;
    std::string proxy_program;
    SshAgentState agent = SshAgentState::kUnknown;
    SshSavedHostKey saved_key;
  };

  // Start()'s result: the write end of the supervisor's stdin pipe (invalid
  // on failure), and the sandbox's facts.
  struct Started {
    base::ScopedFD stdin_write;
    SandboxFacts facts;
  };

  // `ssh_argv_for_testing`, if not empty, runs in place of ssh.
  // `helper_fallback_dir` is where the askpass helper goes when the
  // temporary folder is mounted noexec (empty: nowhere).
  // `known_hosts_file` is Koan's own known_hosts inside the Flatpak (empty
  // outside it).
  SshProcessIo(SshDestination destination,
               uint16_t port,
               std::string ready_token,
               base::FilePath helper_fallback_dir,
               base::FilePath known_hosts_file,
               std::vector<std::string> ssh_argv_for_testing,
               Callbacks callbacks)
      : destination_(std::move(destination)),
        port_(port),
        ready_token_(std::move(ready_token)),
        helper_fallback_dir_(std::move(helper_fallback_dir)),
        known_hosts_file_(std::move(known_hosts_file)),
        ssh_argv_for_testing_(std::move(ssh_argv_for_testing)),
        callbacks_(std::move(callbacks)) {}

  SshProcessIo(const SshProcessIo&) = delete;
  SshProcessIo& operator=(const SshProcessIo&) = delete;

  ~SshProcessIo() {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    if (process_.IsValid()) {
      // First of all: ssh must be gone before one of its askpass helpers
      // could finish, so an open prompt is never answered (not even with a
      // refusal, which ssh would send as an empty password). Not reaped yet,
      // so the group id is still ours. The tunnel's end of the stdin pipe is
      // closed already, which makes the supervisor do the same.
      kill(-process_.Pid(), SIGTERM);
    }
    stderr_watch_.reset();
    exit_watch_.reset();
    askpass_.reset();
    if (process_.IsValid()) {
      ReapWhenExited(std::move(process_), std::move(exit_pipe_),
                     base::TimeTicks::Now() + kKillGrace,
                     base::OnceCallback<void(int)>());
    }
    // The askpass directory goes with dir_ (a blocking sequence).
  }

  // Launches the supervisor. Returns the write end of its stdin pipe, or an
  // invalid fd on failure, after a stderr line saying why and on_exit with
  // one of the kSshExit* codes.
  Started Start() {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    base::ScopedBlockingCall scoped_blocking_call(
        FROM_HERE, base::BlockingType::MAY_BLOCK);
    Started started;
    const LaunchError error = Launch(started.stdin_write);
    if (!started.stdin_write.is_valid()) {
      askpass_.reset();
      if (!error.reason.empty()) {
        callbacks_.on_stderr_line.Run(std::string(error.reason));
      }
      std::move(callbacks_.on_exit).Run(error.exit_code);
    }
    started.facts = facts_;
    return started;
  }

  void Reply(int id, SshPromptReply reply) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    if (askpass_) {
      askpass_->Reply(id, reply);
    }
  }

  // Why Launch() failed, as Start() reports it.
  struct LaunchError {
    int exit_code = kSshExitLaunchFailed;
    std::string_view reason;
  };

 private:
  // A fresh 0700 directory for the askpass helper in the temporary folder,
  // or, if that is mounted noexec, in helper_fallback_dir_. False if there is
  // none: a helper ssh can't run would make it send an empty password.
  bool CreateHelperDir(LaunchError& error) {
    if (!dir_.CreateUniqueTempDir() ||
        !base::SetPosixFilePermissions(dir_.GetPath(), 0700)) {
      error.reason = "Koan couldn't create the tunnel's temporary folder.";
      return false;
    }
    if (IsOnExecutableFileSystem(dir_.GetPath())) {
      return true;
    }
    if (!dir_.Delete()) {
      error.reason = "Koan couldn't create the tunnel's temporary folder.";
      return false;
    }
    error = {kSshExitNoHelperDir,
             "Koan can't run ssh's sign-in helper: the temporary folder is "
             "mounted noexec, and the profile folder can't be used either."};
    base::FilePath dir;
    if (helper_fallback_dir_.empty() ||
        !base::CreateDirectory(helper_fallback_dir_) ||
        !IsPrivateDirectory(helper_fallback_dir_) ||
        !IsOnExecutableFileSystem(helper_fallback_dir_) ||
        !base::CreateTemporaryDirInDir(helper_fallback_dir_, "ssh-", &dir)) {
      return false;
    }
    if (!dir_.Set(dir) || !base::SetPosixFilePermissions(dir, 0700)) {
      error = LaunchError();
      error.reason = "Koan couldn't create the tunnel's temporary folder.";
      return false;
    }
    return true;
  }

  // ssh's arguments for the tunnel, or nullopt (and `error`).
  std::optional<std::vector<std::string>> BuildArgv(
      const base::EnvironmentMap& environment,
      LaunchError& error) {
    if (!ssh_argv_for_testing_.empty()) {
      return ssh_argv_for_testing_;
    }
    const base::FilePath ssh = ResolveSystemSsh();
    if (ssh.empty()) {
      error = {kSshExitNotFound, std::string_view()};
      return std::nullopt;
    }
    std::vector<std::string> argv =
        BuildSshTunnelArgv(ssh, destination_, port_, ready_token_);
    // --koan-ssh-config=<absolute file>: that config instead of the user's
    // (ssh -F), for tests with throwaway keys and known hosts. Refused, not
    // ignored, if unsafe: ignoring it would use the user's own config.
    const base::CommandLine& command_line =
        *base::CommandLine::ForCurrentProcess();
    if (command_line.HasSwitch(kSshConfigSwitch)) {
      const base::FilePath config =
          command_line.GetSwitchValuePath(kSshConfigSwitch);
      const std::string_view unsafe = UnsafeSshConfigReason(config);
      if (!unsafe.empty()) {
        error = {kSshExitUnsafeConfig, unsafe};
        return std::nullopt;
      }
      argv.insert(argv.begin() + 1, {"-F", config.value()});
    }
    // Inside the Flatpak, a ~/.ssh file replaced on the host since Koan
    // started is still the old copy here: an old known_hosts would trust a
    // key the user has removed (ssh-keygen -R replaces the file), and an
    // old config could send ssh elsewhere. No ssh starts, not even ssh -G,
    // until Koan restarts.
    if (!known_hosts_file_.empty() && SshFilesReplaced()) {
      facts_.sandboxed = true;
      error = {kSshExitFilesReplaced,
               "Koan didn't start ssh: ~/.ssh/config or ~/.ssh/known_hosts "
               "was replaced after Koan started, and the Flatpak still shows "
               "the old copy."};
      return std::nullopt;
    }
    // The user's StrictHostKeyChecking decides whether ssh asks about an
    // unknown host key, and "accept-new" or "no" would add one with no
    // Trust dialog. ssh -G prints the value that applies to this host; Koan
    // asks unless it's "yes" (stricter: an unknown key fails) or "ask". If
    // ssh -G fails, ssh itself would fail the same way; asking is the safe
    // side.
    const std::optional<std::string> dump = ReadOutputOf(
        SshConfigQueryArgv(argv), environment, kConfigQueryTimeout);
    if (!dump || ShouldForceHostKeyPrompt(*dump)) {
      ForceHostKeyPrompt(argv);
    }
    if (dump) {
      facts_.proxy_program = ProxyCommandProgramFromDump(*dump);
    }
    if (!known_hosts_file_.empty()) {
      facts_.sandboxed = true;
      AddSandboxKnownHosts(dump, environment, argv);
      ProbeSandboxAgent(dump);
    }
    return argv;
  }

  // Whether ~/.ssh/config or ~/.ssh/known_hosts was replaced on the host
  // since the sandbox started (IsReplacedBindMountedFile()).
  static bool SshFilesReplaced() {
    const base::FilePath ssh_dir = base::GetHomeDir().Append(".ssh");
    return IsReplacedBindMountedFile(ssh_dir.Append("config")) ||
           IsReplacedBindMountedFile(ssh_dir.Append("known_hosts"));
  }

  // Inside the Flatpak: ~/.ssh/known_hosts is read-only there, so a key the
  // user trusts goes to Koan's own file, and the user's files still decide
  // for every host they list (SandboxKnownHostsOption()). The user's files
  // here are their UserKnownHostsFile list and the GlobalKnownHostsFile
  // list, which ssh reads too. If Koan can't tell whether they list the host
  // (no ssh-keygen, no host name, ssh-keygen failed on a file), only the
  // user's files are given: a trusted key then isn't saved (ssh warns and
  // goes on), and a key that differs from theirs still fails closed. A list
  // of "none" or /dev/null only means the user keeps no host keys: Koan
  // doesn't either, and adds nothing (as outside the Flatpak, a key trusted
  // in the dialog is good for that connection only).
  void AddSandboxKnownHosts(const std::optional<std::string>& dump,
                            const base::EnvironmentMap& environment,
                            std::vector<std::string>& argv) {
    const base::FilePath home = base::GetHomeDir();
    std::vector<std::string> user_files = {
        home.Append(".ssh/known_hosts").value(),
        home.Append(".ssh/known_hosts2").value()};
    std::vector<std::string> global_files = {"/etc/ssh/ssh_known_hosts",
                                             "/etc/ssh/ssh_known_hosts2"};
    if (dump) {
      if (std::optional<std::vector<std::string>> files =
              KnownHostsFilesFromDump(*dump, "userknownhostsfile")) {
        user_files = std::move(*files);
      }
      if (std::optional<std::vector<std::string>> files =
              KnownHostsFilesFromDump(*dump, "globalknownhostsfile")) {
        global_files = std::move(*files);
      }
    }
    if (KeepsNoKnownHosts(user_files)) {
      return;
    }
    const std::string name = dump ? KnownHostsNameFromDump(*dump) : "";
    const base::FilePath keygen = ResolveSystemSshKeygen();
    const base::FilePath koan_dir = known_hosts_file_.DirName();
    bool user_files_know_host = true;
    if (name.empty() || keygen.empty()) {
      LOG(WARNING) << "SSH tunnel: Koan can't check whether your known_hosts "
                      "lists the host (no host name or no trusted "
                      "ssh-keygen); Koan's own known_hosts isn't used";
    } else if (!base::CreateDirectory(koan_dir) ||
               !IsPrivateDirectory(koan_dir)) {
      LOG(WARNING) << "SSH tunnel: Koan's known_hosts folder can't be made "
                      "private; it isn't used";
    } else {
      user_files_know_host = false;
      std::vector<std::string> checked = user_files;
      checked.insert(checked.end(), global_files.begin(), global_files.end());
      for (const std::string& file : checked) {
        const KnownHostsLookup lookup =
            LookUpKnownHost(keygen, name, file, environment);
        if (lookup == KnownHostsLookup::kNotListed) {
          continue;
        }
        user_files_know_host = true;
        if (lookup == KnownHostsLookup::kListed) {
          facts_.saved_key.where = SshSavedHostKey::Where::kUserFile;
          facts_.saved_key.file = file;
        } else {
          LOG(WARNING) << "SSH tunnel: ssh-keygen couldn't check one of your "
                          "known_hosts files; Koan's own known_hosts isn't "
                          "used for this connection";
        }
        break;
      }
      if (!user_files_know_host &&
          LookUpKnownHost(keygen, name, known_hosts_file_.value(),
                          environment) == KnownHostsLookup::kListed) {
        facts_.saved_key.where = SshSavedHostKey::Where::kKoanFile;
        facts_.saved_key.name = name;
      }
    }
    const std::optional<std::string> option = SandboxKnownHostsOption(
        known_hosts_file_, user_files, user_files_know_host);
    if (!option) {
      LOG(WARNING) << "SSH tunnel: a known_hosts path can't be given to ssh; "
                      "it uses the config's files only";
      return;
    }
    argv.insert(argv.begin() + 1, {"-o", *option});
  }

  // Inside the Flatpak: the agent ssh will use, for RefineFailure(): the
  // config's IdentityAgent, else SSH_AUTH_SOCK.
  void ProbeSandboxAgent(const std::optional<std::string>& dump) {
    std::unique_ptr<base::Environment> env = base::Environment::Create();
    const std::string agent = dump ? IdentityAgentFromDump(*dump) : "";
    std::string socket;
    if (agent.empty() || agent == "SSH_AUTH_SOCK") {
      socket = env->GetVar("SSH_AUTH_SOCK").value_or(std::string());
    } else if (agent.starts_with('$')) {
      socket = env->GetVar(agent.substr(1)).value_or(std::string());
    } else if (agent != "none") {
      socket = agent;
    }
    facts_.agent = ProbeSshAgent(base::FilePath(socket));
  }

  LaunchError Launch(base::ScopedFD& stdin_write_out) {
    LaunchError error;
    const base::FilePath sh = ResolveSystemShell();
    if (sh.empty()) {
      return {kSshExitNotFound, std::string_view()};
    }
    if (!CreateHelperDir(error)) {
      return error;
    }
    askpass_ = SshAskpassServer::Create(
        dir_.GetPath(),
        base::BindRepeating(&SshProcessIo::OnPrompt,
                            weak_factory_.GetWeakPtr()),
        base::BindRepeating(&SshProcessIo::OnBadPromptRequest,
                            weak_factory_.GetWeakPtr()));
    if (!askpass_) {
      error.reason = "Koan couldn't set up ssh's sign-in helper.";
      return error;
    }
    // On Linux, access() also checks the mount's noexec.
    if (access(askpass_->helper_path().value().c_str(), X_OK) != 0) {
      return {kSshExitNoHelperDir,
              "Koan can't run ssh's sign-in helper from its folder."};
    }
    base::EnvironmentMap environment = BuildSshEnvironment(
        askpass_->helper_path(), *base::Environment::Create());
    std::optional<std::vector<std::string>> ssh_argv =
        BuildArgv(environment, error);
    if (!ssh_argv) {
      return error;
    }
    error.reason = "Koan couldn't create the tunnel's pipes.";
    base::ScopedFD stdin_read, stdin_write, stderr_read, stderr_write,
        exit_read, exit_write;
    if (!CreateChildPipe(0, &stdin_read, &stdin_write) ||
        !CreateChildPipe(1, &stderr_read, &stderr_write) ||
        !CreateChildPipe(1, &exit_read, &exit_write)) {
      return error;
    }
    base::ScopedFD dev_null(
        HANDLE_EINTR(open("/dev/null", O_RDWR | O_CLOEXEC)));
    if (!dev_null.is_valid()) {
      return error;
    }
    base::LaunchOptions options;
    options.fds_to_remap = {{stdin_read.get(), STDIN_FILENO},
                            {dev_null.get(), STDOUT_FILENO},
                            {stderr_write.get(), STDERR_FILENO},
                            {exit_write.get(), kExitPipeFd}};
    options.new_process_group = true;
    options.environment = std::move(environment);
    process_ = base::LaunchProcess(BuildSupervisedArgv(sh, *ssh_argv), options);
    if (!process_.IsValid()) {
      error.reason = "Koan couldn't start ssh.";
      return error;
    }
    // The supervisor leads its group: its pid is the group's id.
    askpass_->SetProcessGroup(process_.Pid());
    stderr_ = std::move(stderr_read);
    stderr_watch_ = base::FileDescriptorWatcher::WatchReadable(
        stderr_.get(), base::BindRepeating(&SshProcessIo::OnStderrReadable,
                                           base::Unretained(this)));
    exit_pipe_ = std::move(exit_read);
    exit_watch_ = base::FileDescriptorWatcher::WatchReadable(
        exit_pipe_.get(), base::BindRepeating(&SshProcessIo::OnExitPipeReadable,
                                              base::Unretained(this)));
    stdin_write_out = std::move(stdin_write);
    return error;
  }

  void OnPrompt(int id, SshPrompt prompt) {
    callbacks_.on_prompt.Run(id, std::move(prompt));
  }

  // A helper's request couldn't be read, and it gets no answer: stop ssh
  // instead (the end is reported as for any exit).
  void OnBadPromptRequest() {
    if (process_.IsValid()) {
      kill(-process_.Pid(), SIGTERM);
    }
  }

  enum class ReadResult { kData, kEmpty, kClosed };

  // Reads what the stderr pipe holds (up to a buffer) and passes on its
  // lines.
  ReadResult ReadStderr() {
    std::array<char, 4096> buffer;
    const ssize_t n =
        HANDLE_EINTR(read(stderr_.get(), buffer.data(), buffer.size()));
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      return ReadResult::kEmpty;
    }
    if (n <= 0) {
      return ReadResult::kClosed;
    }
    partial_line_.append(
        base::as_string_view(base::span(buffer).first(static_cast<size_t>(n))));
    size_t newline;
    while ((newline = partial_line_.find('\n')) != std::string::npos) {
      callbacks_.on_stderr_line.Run(partial_line_.substr(0, newline));
      partial_line_.erase(0, newline + 1);
    }
    if (partial_line_.size() > kMaxStderrLine) {
      callbacks_.on_stderr_line.Run(std::move(partial_line_));
      partial_line_.clear();
    }
    return ReadResult::kData;
  }

  void OnStderrReadable() {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    if (ReadStderr() == ReadResult::kClosed) {
      OnSupervisorExited();
    }
  }

  void OnExitPipeReadable() {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    if (IsExitPipeClosed(exit_pipe_.get())) {
      OnSupervisorExited();
    }
  }

  // The supervisor has exited: its exit pipe closed, or stderr did (which
  // every member of the group holds, the supervisor until it exits). Stderr
  // can stay open after it, held by a member that ignores SIGTERM (a
  // ProxyCommand that traps it), so the exit pipe is what counts.
  void OnSupervisorExited() {
    if (!process_.IsValid()) {
      return;
    }
    // Whatever is left of the group goes now; until the supervisor is
    // reaped, the group id is still ours.
    kill(-process_.Pid(), SIGKILL);
    exit_watch_.reset();
    stderr_watch_.reset();
    // What ssh printed before it exited (its reason) is still in the pipe.
    while (ReadStderr() == ReadResult::kData) {
    }
    stderr_.reset();
    if (!partial_line_.empty()) {
      callbacks_.on_stderr_line.Run(std::move(partial_line_));
      partial_line_.clear();
    }
    askpass_.reset();
    ReapWhenExited(std::move(process_), std::move(exit_pipe_),
                   base::TimeTicks::Now(), std::move(callbacks_.on_exit));
  }

  const SshDestination destination_;
  const uint16_t port_;
  const std::string ready_token_;
  const base::FilePath helper_fallback_dir_;
  const base::FilePath known_hosts_file_;
  const std::vector<std::string> ssh_argv_for_testing_;
  Callbacks callbacks_;
  SandboxFacts facts_;
  base::ScopedTempDir dir_;
  std::unique_ptr<SshAskpassServer> askpass_;
  base::Process process_;
  base::ScopedFD stderr_;
  std::unique_ptr<base::FileDescriptorWatcher::Controller> stderr_watch_;
  base::ScopedFD exit_pipe_;
  std::unique_ptr<base::FileDescriptorWatcher::Controller> exit_watch_;
  std::string partial_line_;

  SEQUENCE_CHECKER(sequence_checker_);
  base::WeakPtrFactory<SshProcessIo> weak_factory_{this};
};

// The tunnel's handle, on the tunnel's sequence.
class SshProcessHandle : public SshTunnelPlatform::Process {
 public:
  SshProcessHandle(const SshDestination& destination,
                   uint16_t port,
                   std::string_view ready_token,
                   const base::FilePath& helper_fallback_dir,
                   const base::FilePath& known_hosts_file,
                   std::vector<std::string> ssh_argv_for_testing,
                   SshTunnelPlatform::ProcessCallbacks callbacks)
      : callbacks_(std::move(callbacks)) {
    scoped_refptr<base::SequencedTaskRunner> current =
        base::SequencedTaskRunner::GetCurrentDefault();
    SshProcessIo::Callbacks io_callbacks;
    io_callbacks.on_stderr_line = base::BindPostTask(
        current, base::BindRepeating(&SshProcessHandle::OnStderrLine,
                                     weak_factory_.GetWeakPtr()));
    io_callbacks.on_prompt = base::BindPostTask(
        current, base::BindRepeating(&SshProcessHandle::OnPrompt,
                                     weak_factory_.GetWeakPtr()));
    io_callbacks.on_exit = base::BindPostTask(
        current,
        base::BindOnce(&SshProcessHandle::OnExit, weak_factory_.GetWeakPtr()));
    io_ = base::SequenceBound<SshProcessIo>(
        base::ThreadPool::CreateSequencedTaskRunner(kBlockingTraits),
        destination, port, std::string(ready_token), helper_fallback_dir,
        known_hosts_file, std::move(ssh_argv_for_testing),
        std::move(io_callbacks));
    // If this handle is gone by the reply, dropping the fd closes the pipe.
    io_.AsyncCall(&SshProcessIo::Start)
        .Then(base::BindOnce(&SshProcessHandle::OnStarted,
                             weak_factory_.GetWeakPtr()));
  }

  SshProcessHandle(const SshProcessHandle&) = delete;
  SshProcessHandle& operator=(const SshProcessHandle&) = delete;

  // Closing the pipe ends the tunnel (SshTunnelPlatformPosix); destroying
  // io_ kills and reaps the group.
  ~SshProcessHandle() override = default;

  // SshTunnelPlatform::Process:
  SshFailure RefineFailure(
      SshFailure failure,
      const std::vector<std::string>& lines) const override {
    failure = RefineProxyCommandFailure(failure, lines, facts_.proxy_program);
    return facts_.sandboxed
               ? RefineSandboxedSshFailure(failure, lines, facts_.agent)
               : failure;
  }
  // A program missing from Koan's runtime stays missing until Koan's update;
  // on the host the user may install it meanwhile.
  bool IsRetryable(SshFailure failure) const override {
    return failure == SshFailure::kProxyCommandNotFound
               ? !facts_.sandboxed
               : IsRetryableSshFailure(failure);
  }
  SshSavedHostKey SavedHostKey() const override { return facts_.saved_key; }

 private:
  // Before ssh's exit: Start()'s reply is posted when it returns, before ssh
  // can have run long enough to exit.
  void OnStarted(SshProcessIo::Started started) {
    stdin_write_ = std::move(started.stdin_write);
    facts_ = started.facts;
  }

  void OnStderrLine(std::string line) {
    callbacks_.on_stderr_line.Run(std::move(line));
  }

  void OnPrompt(int id, SshPrompt prompt) {
    SshPromptReplyCallback reply;
    if (prompt.kind != SshPromptKind::kNotice) {
      reply = base::BindOnce(&SshProcessHandle::Reply,
                             weak_factory_.GetWeakPtr(), id);
    }
    callbacks_.on_prompt.Run(std::move(prompt), std::move(reply));
  }

  void Reply(int id, SshPromptReply reply) {
    io_.AsyncCall(&SshProcessIo::Reply).WithArgs(id, std::move(reply));
  }

  void OnExit(int exit_code) {
    stdin_write_.reset();
    std::move(callbacks_.on_exit).Run(exit_code);
  }

  SshTunnelPlatform::ProcessCallbacks callbacks_;
  base::ScopedFD stdin_write_;
  SshProcessIo::SandboxFacts facts_;
  base::SequenceBound<SshProcessIo> io_;
  base::WeakPtrFactory<SshProcessHandle> weak_factory_{this};
};

}  // namespace

base::FilePath ResolveSystemSsh() {
  return ResolveTrusted("/usr/bin/ssh");
}

base::FilePath ResolveSystemShell() {
  return ResolveTrusted("/bin/sh");
}

base::FilePath ResolveSystemSshKeygen() {
  return ResolveTrusted("/usr/bin/ssh-keygen");
}

bool IsTrustedSystemExecutableInfo(const struct stat& info,
                                   bool on_read_only_mount,
                                   bool in_flatpak,
                                   uid_t euid,
                                   std::optional<uid_t> overflow_uid) {
  if (!S_ISREG(info.st_mode) || (info.st_mode & (S_IWGRP | S_IWOTH)) != 0 ||
      (info.st_mode & S_IXUSR) == 0) {
    return false;
  }
  if (info.st_uid == 0 && !in_flatpak) {
    return true;
  }
#if BUILDFLAG(IS_APPLE)
  return false;
#else
  return in_flatpak && on_read_only_mount &&
         (info.st_uid == 0 || info.st_uid == euid ||
          (overflow_uid && info.st_uid == *overflow_uid));
#endif
}

std::optional<uid_t> KernelOverflowUid() {
#if BUILDFLAG(IS_APPLE)
  return std::nullopt;
#else
  static const std::optional<uid_t> overflow_uid =
      []() -> std::optional<uid_t> {
    const std::optional<std::string> text =
        ReadSmallFile("/proc/sys/kernel/overflowuid", 64);
    unsigned value = 0;
    if (!text ||
        !base::StringToUint(base::TrimWhitespaceASCII(*text, base::TRIM_ALL),
                            &value) ||
        value == 0) {
      return std::nullopt;
    }
    return static_cast<uid_t>(value);
  }();
  return overflow_uid;
#endif
}

bool IsInFlatpakSandbox() {
#if BUILDFLAG(IS_APPLE)
  return false;
#else
  static const bool in_flatpak = [] {
    struct stat info;
    return stat("/.flatpak-info", &info) == 0 && S_ISREG(info.st_mode);
  }();
  return in_flatpak;
#endif
}

bool FlatpakAllowsSshAgent() {
  static const bool allows = [] {
    if (!IsInFlatpakSandbox()) {
      return false;
    }
    const std::optional<std::string> info =
        ReadSmallFile("/.flatpak-info", kMaxFlatpakInfo);
    return info && FlatpakInfoAllowsSshAgent(*info);
  }();
  return allows;
}

SshAgentState ProbeSshAgent(const base::FilePath& socket_path) {
  base::ScopedBlockingCall scoped_blocking_call(FROM_HERE,
                                                base::BlockingType::MAY_BLOCK);
  const std::string& path = socket_path.value();
  if (path.empty()) {
    return SshAgentState::kNone;
  }
  sockaddr_un address = {};
  if (path.size() >= sizeof(address.sun_path)) {
    return SshAgentState::kUnreachable;
  }
#if BUILDFLAG(IS_APPLE)
  address.sun_len = sizeof(address);
#endif
  address.sun_family = AF_UNIX;
  base::span<char>(address.sun_path)
      .first(path.size())
      .copy_from(base::span(path));
  base::ScopedFD fd(socket(AF_UNIX, SOCK_STREAM, 0));
  if (!fd.is_valid()) {
    return SshAgentState::kUnknown;
  }
  fcntl(fd.get(), F_SETFD, FD_CLOEXEC);
#if BUILDFLAG(IS_APPLE)
  const int one = 1;
  setsockopt(fd.get(), SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
  timeval timeout = {};
  timeout.tv_sec = kAgentProbeTimeoutSeconds;
  setsockopt(fd.get(), SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  setsockopt(fd.get(), SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
  if (HANDLE_EINTR(connect(fd.get(),
                           reinterpret_cast<const sockaddr*>(&address),
                           sizeof(address))) != 0) {
    return SshAgentState::kUnreachable;
  }
  // uint32 length 1, then the request's type.
  constexpr std::array<uint8_t, 5> kRequest = {0, 0, 0, 1,
                                               kAgentRequestIdentities};
  int flags = 0;
#if defined(MSG_NOSIGNAL)
  flags = MSG_NOSIGNAL;
#endif
  if (HANDLE_EINTR(send(fd.get(), kRequest.data(), kRequest.size(), flags)) !=
      static_cast<ssize_t>(kRequest.size())) {
    return SshAgentState::kUnreachable;
  }
  // uint32 length, byte type, uint32 number of keys, then the keys (not
  // read).
  std::array<uint8_t, 9> answer = {};
  if (!ReceiveAll(fd.get(), answer)) {
    return SshAgentState::kUnknown;
  }
  return ReadSshAgentIdentitiesAnswer(answer);
}

SshAgentState ReadSshAgentIdentitiesAnswer(
    base::span<const uint8_t, 9> answer) {
  const uint32_t length = ReadBigEndian32(answer.first<4>());
  if (length < 5 || length > kMaxAgentAnswer ||
      answer[4] != kAgentIdentitiesAnswer) {
    return SshAgentState::kUnknown;
  }
  return ReadBigEndian32(answer.subspan<5, 4>()) == 0 ? SshAgentState::kEmpty
                                                      : SshAgentState::kHasKeys;
}

bool IsReplacedBindMountedFile(const base::FilePath& path) {
  base::ScopedBlockingCall scoped_blocking_call(FROM_HERE,
                                                base::BlockingType::MAY_BLOCK);
  struct stat info;
  return stat(path.value().c_str(), &info) == 0 && info.st_nlink == 0;
}

bool ForgetKnownHost(const base::FilePath& keygen,
                     const base::FilePath& file,
                     const std::string& name) {
  base::ScopedBlockingCall scoped_blocking_call(FROM_HERE,
                                                base::BlockingType::MAY_BLOCK);
  if (keygen.empty() || file.empty() || name.empty()) {
    return false;
  }
  // ssh-keygen -R exits 0 whether or not the file listed the name, and
  // keeps the old file as <file>.old, which would still hold the key.
  const std::optional<int> exit_code =
      RunAndRead({keygen.value(), "-R", name, "-f", file.value()},
                 base::EnvironmentMap(), kConfigQueryTimeout)
          .exit_code;
  if (exit_code != 0) {
    return false;
  }
  base::DeleteFile(file.AddExtension(".old"));
  return true;
}

std::optional<uint16_t> PickFreeLoopbackPort(
    std::optional<uint16_t> preferred) {
  base::ScopedBlockingCall scoped_blocking_call(FROM_HERE,
                                                base::BlockingType::MAY_BLOCK);
  auto try_bind = [](uint16_t port) -> std::optional<uint16_t> {
    base::ScopedFD fd(socket(AF_INET, SOCK_STREAM, 0));
    if (!fd.is_valid()) {
      return std::nullopt;
    }
    sockaddr_in address = {};
#if BUILDFLAG(IS_APPLE)
    address.sin_len = sizeof(address);
#endif
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(fd.get(), reinterpret_cast<const sockaddr*>(&address),
             sizeof(address)) != 0) {
      return std::nullopt;
    }
    socklen_t length = sizeof(address);
    if (getsockname(fd.get(), reinterpret_cast<sockaddr*>(&address), &length) !=
        0) {
      return std::nullopt;
    }
    const uint16_t bound = ntohs(address.sin_port);
    return bound == 0 ? std::nullopt : std::optional<uint16_t>(bound);
  };
  if (preferred && *preferred != 0) {
    if (std::optional<uint16_t> port = try_bind(*preferred)) {
      return port;
    }
  }
  return try_bind(0);
}

bool ProbeSocks5(uint16_t port) {
  base::ScopedBlockingCall scoped_blocking_call(FROM_HERE,
                                                base::BlockingType::MAY_BLOCK);
  base::ScopedFD fd(socket(AF_INET, SOCK_STREAM, 0));
  if (!fd.is_valid()) {
    return false;
  }
  fcntl(fd.get(), F_SETFD, FD_CLOEXEC);
#if BUILDFLAG(IS_APPLE)
  const int one = 1;
  setsockopt(fd.get(), SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
  timeval timeout = {};
  timeout.tv_sec = 1;
  setsockopt(fd.get(), SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  setsockopt(fd.get(), SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
  sockaddr_in address = {};
#if BUILDFLAG(IS_APPLE)
  address.sin_len = sizeof(address);
#endif
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (HANDLE_EINTR(connect(fd.get(),
                           reinterpret_cast<const sockaddr*>(&address),
                           sizeof(address))) != 0) {
    return false;
  }
  // SOCKS5 greeting: version 5, one method, "no authentication" (RFC 1928).
  constexpr std::array<uint8_t, 3> kGreeting = {0x05, 0x01, 0x00};
  int flags = 0;
#if defined(MSG_NOSIGNAL)
  flags = MSG_NOSIGNAL;
#endif
  if (HANDLE_EINTR(send(fd.get(), kGreeting.data(), kGreeting.size(), flags)) !=
      static_cast<ssize_t>(kGreeting.size())) {
    return false;
  }
  std::array<uint8_t, 2> reply = {};
  size_t received = 0;
  while (received < reply.size()) {
    base::span<uint8_t> rest = base::span(reply).subspan(received);
    const ssize_t n = HANDLE_EINTR(recv(fd.get(), rest.data(), rest.size(), 0));
    if (n <= 0) {
      return false;
    }
    received += static_cast<size_t>(n);
  }
  return reply[0] == 0x05 && reply[1] == 0x00;
}

void DeleteStaleSshHelperDirs(const base::FilePath& dir, base::Time before) {
  base::ScopedBlockingCall scoped_blocking_call(FROM_HERE,
                                                base::BlockingType::MAY_BLOCK);
  base::FileEnumerator folders(
      dir, /*recursive=*/false,
      base::FileEnumerator::DIRECTORIES | base::FileEnumerator::SHOW_SYM_LINKS,
      "ssh-*");
  // SHOW_SYM_LINKS: lstat(), so a link to a folder isn't one.
  for (base::FilePath path = folders.Next(); !path.empty();
       path = folders.Next()) {
    const base::FileEnumerator::FileInfo info = folders.GetInfo();
    if (info.IsDirectory() && info.stat().st_uid == geteuid() &&
        info.GetLastModifiedTime() < before) {
      base::DeletePathRecursively(path);
    }
  }
}

// ssh checks ~/.ssh/config itself (readconf.c, SSHCONF_CHECKPERM), but not a
// -F file: anyone who could change the file could add a ProxyCommand.
std::string_view UnsafeSshConfigReason(const base::FilePath& path) {
  base::ScopedBlockingCall scoped_blocking_call(FROM_HERE,
                                                base::BlockingType::MAY_BLOCK);
  constexpr std::string_view kReason =
      "Koan refused --koan-ssh-config: it must be the absolute path of a "
      "file you own that no one else can change.";
  if (!path.IsAbsolute()) {
    return kReason;
  }
  struct stat info;
  if (lstat(path.value().c_str(), &info) != 0 || !S_ISREG(info.st_mode) ||
      info.st_uid != geteuid() || (info.st_mode & (S_IWGRP | S_IWOTH)) != 0) {
    return kReason;
  }
  struct stat parent;
  if (stat(path.DirName().value().c_str(), &parent) != 0 ||
      ((parent.st_mode & (S_IWGRP | S_IWOTH)) != 0 &&
       (parent.st_mode & S_ISVTX) == 0) ||
      (parent.st_uid != geteuid() && parent.st_uid != 0)) {
    return kReason;
  }
  return std::string_view();
}

SshTunnelPlatformPosix::SshTunnelPlatformPosix(
    base::FilePath helper_fallback_dir,
    base::FilePath known_hosts_file)
    : helper_fallback_dir_(std::move(helper_fallback_dir)),
      known_hosts_file_(std::move(known_hosts_file)) {}
SshTunnelPlatformPosix::~SshTunnelPlatformPosix() = default;

std::unique_ptr<SshTunnelPlatform::Process> SshTunnelPlatformPosix::Launch(
    const SshDestination& destination,
    uint16_t port,
    std::string_view ready_token,
    ProcessCallbacks callbacks) {
  if (!deleted_stale_helper_dirs_ && !helper_fallback_dir_.empty()) {
    deleted_stale_helper_dirs_ = true;
    // Left by a crash: a running tunnel's folder is newer. The margin covers
    // the file system's coarse clock.
    base::ThreadPool::PostTask(
        FROM_HERE,
        {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
         base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
        base::BindOnce(&DeleteStaleSshHelperDirs, helper_fallback_dir_,
                       base::Time::Now() - base::Minutes(1)));
  }
  return std::make_unique<SshProcessHandle>(
      destination, port, ready_token, helper_fallback_dir_, known_hosts_file_,
      ssh_argv_for_testing_, std::move(callbacks));
}

void SshTunnelPlatformPosix::ForgetSavedHostKey(
    const std::string& name,
    base::OnceCallback<void(bool)> done) {
  if (known_hosts_file_.empty()) {
    std::move(done).Run(false);
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kBlockingTraits,
      base::BindOnce(
          [](base::FilePath file, std::string name) {
            return ForgetKnownHost(ResolveSystemSshKeygen(), file, name);
          },
          known_hosts_file_, name),
      std::move(done));
}

void SshTunnelPlatformPosix::PickPort(
    std::optional<uint16_t> preferred,
    base::OnceCallback<void(std::optional<uint16_t>)> callback) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kBlockingTraits,
      base::BindOnce(&PickFreeLoopbackPort, preferred), std::move(callback));
}

void SshTunnelPlatformPosix::ProbeSocks(
    uint16_t port,
    base::OnceCallback<void(bool)> callback) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kBlockingTraits, base::BindOnce(&ProbeSocks5, port),
      std::move(callback));
}

}  // namespace koan::remote
