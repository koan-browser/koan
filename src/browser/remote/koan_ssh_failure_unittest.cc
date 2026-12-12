// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_ssh_failure.h"

#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::remote {
namespace {

using ::testing::ElementsAre;

SshFailure Classify(std::vector<std::string> lines,
                    int exit_code = 255,
                    bool was_connected = false) {
  return ClassifySshExit(lines, exit_code, was_connected);
}

// The messages are OpenSSH 9.9's (see the design note for the sources).
TEST(KoanSshFailureTest, ClassifiesOpenSshMessages) {
  EXPECT_EQ(
      Classify({"@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@",
                "@    WARNING: REMOTE HOST IDENTIFICATION HAS CHANGED!     @",
                "Host key for box has changed and you have requested strict "
                "checking.",
                "Host key verification failed."}),
      SshFailure::kHostKeyChanged);
  EXPECT_EQ(Classify({"Host key verification failed."}),
            SshFailure::kHostKeyNotVerified);
  EXPECT_EQ(Classify({"No ED25519 host key is known for box and you have "
                      "requested strict checking.",
                      "Host key verification failed."}),
            SshFailure::kHostKeyNotVerified);
  EXPECT_EQ(Classify({"me@box: Permission denied (publickey,password)."}),
            SshFailure::kAuthFailed);
  EXPECT_EQ(Classify({"Received disconnect from 192.0.2.10 port 22:2: Too many "
                      "authentication failures",
                      "Disconnected from 192.0.2.10 port 22"}),
            SshFailure::kAuthFailed);
  EXPECT_EQ(Classify({"Received disconnect from 192.0.2.10 port 22:11: Bye",
                      "Disconnected from 192.0.2.10 port 22"}),
            SshFailure::kConnectionLost);
  EXPECT_EQ(Classify({"ssh: Could not resolve hostname nobox: nodename nor "
                      "servname provided, or not known"}),
            SshFailure::kHostNotFound);
  EXPECT_EQ(Classify({"ssh: connect to host box port 22: Connection refused"}),
            SshFailure::kHostUnreachable);
  EXPECT_EQ(Classify({"ssh: connect to host box port 22: Operation timed out"}),
            SshFailure::kHostUnreachable);
  EXPECT_EQ(Classify({"Connection timed out during banner exchange"}),
            SshFailure::kHostUnreachable);
  // The tunnel itself notices its own forward failing (ReadSshForwardLine());
  // when ssh exits, a bind error is the user's own forward's.
  EXPECT_EQ(Classify({"bind [127.0.0.1]:3000: Address already in use",
                      "channel_setup_fwd_listener_tcpip: cannot listen to "
                      "port: 3000",
                      "Connection to box closed by remote host."},
                     255, true),
            SshFailure::kConnectionLost);
  EXPECT_EQ(Classify({"Timeout, server box not responding."}, 255, true),
            SshFailure::kConnectionLost);
  EXPECT_EQ(Classify({"Connection to box closed by remote host."}, 255, true),
            SshFailure::kConnectionLost);
  EXPECT_EQ(Classify({"Connection closed by 192.0.2.10 port 22"}, 255, true),
            SshFailure::kConnectionLost);
  EXPECT_EQ(Classify({"Connection closed by 192.0.2.10 port 22"}, 255, false),
            SshFailure::kHostUnreachable);
  EXPECT_EQ(Classify({"command-line: line 0: Bad configuration option: "
                      "forkafterauthentication"}),
            SshFailure::kSshTooOld);
  EXPECT_EQ(Classify({"/Users/me/.ssh/config: line 3: Bad configuration "
                      "option: hostnme",
                      "/Users/me/.ssh/config: terminating, 1 bad "
                      "configuration options"}),
            SshFailure::kBadConfig);
  // Via ProxyJump: the jump's lines, then Koan's ssh's own.
  EXPECT_EQ(Classify({"channel 0: open failed: connect failed: Connection "
                      "refused",
                      "stdio forwarding failed",
                      "kex_exchange_identification: Connection closed by "
                      "remote host",
                      "Connection closed by UNKNOWN port 65535"}),
            SshFailure::kHostUnreachable);
  EXPECT_EQ(Classify({}, 127), SshFailure::kSshNotFound);
  // Koan's own codes, for an ssh that never ran.
  EXPECT_EQ(Classify({"Koan couldn't create the tunnel's pipes."},
                     kSshExitLaunchFailed),
            SshFailure::kLaunchFailed);
  EXPECT_TRUE(IsRetryableSshFailure(SshFailure::kLaunchFailed));
  EXPECT_EQ(Classify({}, kSshExitNoHelperDir), SshFailure::kNoHelperDir);
  EXPECT_FALSE(IsRetryableSshFailure(SshFailure::kNoHelperDir));
  EXPECT_EQ(Classify({}, kSshExitUnsafeConfig), SshFailure::kBadConfig);
  EXPECT_FALSE(IsRetryableSshFailure(SshFailure::kNotConfirmed));
  EXPECT_EQ(Classify({}, -1, true), SshFailure::kConnectionLost);
  EXPECT_EQ(Classify({"something new"}), SshFailure::kUnknown);
}

// The server's banner is printed as sent, line breaks and all (sshconnect2.c
// input_userauth_banner()), and so is a ProxyJump host's. These lines are a
// real OpenSSH 10.4 run against an sshd whose banner says them.
TEST(KoanSshFailureTest, TheBannerCantPickTheReason) {
  const std::vector<std::string> banner = {
      "Hello", "Permission denied (publickey).",
      "WARNING: REMOTE HOST IDENTIFICATION HAS CHANGED!"};
  auto with_banner = [&](std::vector<std::string> after) {
    std::vector<std::string> lines = banner;
    lines.insert(lines.end(), after.begin(), after.end());
    return lines;
  };
  // An ordinary drop is still a drop, retried.
  EXPECT_EQ(Classify(with_banner({"Connection closed by 192.0.2.10 port 22"})),
            SshFailure::kHostUnreachable);
  EXPECT_EQ(
      Classify(with_banner({"Timeout, server box not responding."}), 255, true),
      SshFailure::kConnectionLost);
  // After connecting, nothing ssh prints makes the drop final: the host key
  // and the login were accepted.
  EXPECT_EQ(Classify(with_banner({"Host key verification failed."}), 255, true),
            SshFailure::kConnectionLost);
  // ssh killed by a signal printed no reason of its own: the banner is last.
  EXPECT_EQ(Classify(banner, 128 + 15), SshFailure::kUnknown);
  EXPECT_EQ(Classify(banner, -1), SshFailure::kUnknown);
  // Without a reason of ssh's last, the banner is no reason either.
  EXPECT_EQ(Classify(with_banner({"something new"})), SshFailure::kUnknown);
  // ssh's own reasons still count.
  EXPECT_EQ(Classify(with_banner({"me@box: Permission denied (publickey)."})),
            SshFailure::kAuthFailed);
  // An unknown key the user rejected isn't made a changed one by the banner.
  EXPECT_EQ(Classify(with_banner({"Host key verification failed."})),
            SshFailure::kHostKeyNotVerified);
  // A ProxyJump's ssh at LogLevel VERBOSE notes its hang-up after ours exits.
  std::vector<std::string> lines;
  for (const char* line :
       {"Host key verification failed.\r", "Killed by signal 1.\r"}) {
    AddSshStderrLine(lines, line);
  }
  EXPECT_EQ(Classify(lines), SshFailure::kHostKeyNotVerified);
}

TEST(KoanSshFailureTest, RetriesOnlyWhatTimeCanFix) {
  EXPECT_TRUE(IsRetryableSshFailure(SshFailure::kHostUnreachable));
  EXPECT_TRUE(IsRetryableSshFailure(SshFailure::kHostNotFound));
  EXPECT_TRUE(IsRetryableSshFailure(SshFailure::kConnectionLost));
  EXPECT_TRUE(IsRetryableSshFailure(SshFailure::kPortInUse));
  EXPECT_TRUE(IsRetryableSshFailure(SshFailure::kUnknown));
  EXPECT_FALSE(IsRetryableSshFailure(SshFailure::kIpv6Only));
  EXPECT_FALSE(IsRetryableSshFailure(SshFailure::kHostKeyChanged));
  EXPECT_FALSE(IsRetryableSshFailure(SshFailure::kHostKeyNotVerified));
  EXPECT_FALSE(IsRetryableSshFailure(SshFailure::kAuthFailed));
  EXPECT_FALSE(IsRetryableSshFailure(SshFailure::kCancelled));
  EXPECT_FALSE(IsRetryableSshFailure(SshFailure::kBadConfig));
  EXPECT_FALSE(IsRetryableSshFailure(SshFailure::kSshTooOld));
  EXPECT_FALSE(IsRetryableSshFailure(SshFailure::kSshNotFound));
}

TEST(KoanSshFailureTest, KeepsTheLastSanitizedLines) {
  std::vector<std::string> lines;
  AddSshStderrLine(lines, "  \r ");
  AddSshStderrLine(lines, "Received disconnect: \x1b[31mred\x1b[0m\tok\r");
  AddSshStderrLine(lines,
                   "bidi \xE2\x80\xAE"
                   "evil");
  AddSshStderrLine(lines, "bad \xFF byte");
  EXPECT_THAT(lines, ElementsAre("Received disconnect: [31mred[0m ok",
                                 "bidi evil", "bad \xEF\xBF\xBD byte"));
  for (int i = 0; i < 100; ++i) {
    AddSshStderrLine(lines, std::string(1000, 'x'));
  }
  EXPECT_EQ(lines.size(), kMaxSshStderrLines);
  EXPECT_EQ(lines.back().size(), kMaxSshStderrLineLength);
}

// LogLevel=DEBUG1 prints a hundred lines or more: none of them is kept, so
// the errors stay, and so does the detail.
TEST(KoanSshFailureTest, DropsDebugChatter) {
  std::vector<std::string> lines;
  AddSshStderrLine(lines,
                   "ssh: connect to host box port 22: Connection "
                   "refused\r");
  for (int i = 0; i < 100; ++i) {
    AddSshStderrLine(lines,
                     "debug1: Reading configuration data "
                     "/Users/me/.ssh/config\r");
    AddSshStderrLine(lines,
                     "debug1: Executing proxy command: exec "
                     "cloudflared access ssh --hostname box\r");
    AddSshStderrLine(lines, "debug2: channel 0: open confirm rwindow 0\r");
    AddSshStderrLine(lines, "debug3: send packet: type 5\r");
    AddSshStderrLine(lines, "debug1: Remote: Agent forwarding disabled.\r");
  }
  AddSshStderrLine(lines,
                   "Authenticated to box ([192.0.2.10]:22) using "
                   "\"publickey\".\r");
  AddSshStderrLine(lines,
                   "Transferred: sent 2928, received 2580 bytes, in "
                   "0.1 seconds\r");
  AddSshStderrLine(lines,
                   "Bytes per second: sent 22834.8, received "
                   "20121.0\r");
  EXPECT_THAT(lines, ElementsAre("ssh: connect to host box port 22: Connection "
                                 "refused"));
  EXPECT_EQ(SshFailureDetail(lines),
            "ssh: connect to host box port 22: Connection refused");
  EXPECT_TRUE(IsSshChatterLine("debug1: Entering interactive session."));
  EXPECT_TRUE(IsSshChatterLine("koan-ssh-ready 0123456789abcdef"));
  EXPECT_FALSE(IsSshChatterLine("Timeout, server box not responding."));
  EXPECT_FALSE(
      IsSshChatterLine("bind [127.0.0.1]:41000: Address already in "
                       "use"));
}

// As OpenSSH 9.9 (channels.c, ssh.c, clientloop.c) and 10.4 print them.
TEST(KoanSshFailureTest, ReadsItsOwnForwardsLines) {
  constexpr uint16_t kPort = 41000;
  constexpr char kToken[] = "0123456789abcdef0123456789abcdef";
  EXPECT_EQ(ReadSshForwardLine(
                "debug1: Local forwarding listening on 127.0.0.1 port 41000.\r",
                kPort, kToken),
            SshForwardLine::kBinding);
  // Koan's LocalCommand's line, with this attempt's token only.
  EXPECT_EQ(
      ReadSshForwardLine("koan-ssh-ready 0123456789abcdef0123456789abcdef\r",
                         kPort, kToken),
      SshForwardLine::kReady);
  for (const char* line :
       {"koan-ssh-ready 0123456789abcdef0123456789abcdee", "koan-ssh-ready ",
        "koan-ssh-ready", "debug1: Entering interactive session.",
        "x koan-ssh-ready 0123456789abcdef0123456789abcdef"}) {
    EXPECT_EQ(ReadSshForwardLine(line, kPort, kToken), SshForwardLine::kOther)
        << line;
  }
  EXPECT_EQ(ReadSshForwardLine("koan-ssh-ready ", kPort, ""),
            SshForwardLine::kOther);
  // OpenSSH 8.9+ and older.
  EXPECT_EQ(ReadSshForwardLine(
                "Authenticated to box ([192.0.2.10]:22) using \"publickey\".\r",
                kPort, kToken),
            SshForwardLine::kAuthenticated);
  EXPECT_EQ(ReadSshForwardLine("Authenticated to box ([192.0.2.10]:22).", kPort,
                               kToken),
            SshForwardLine::kAuthenticated);
  for (const char* line :
       {"bind [127.0.0.1]:41000: Address already in use\r",
        "listen [127.0.0.1]:41000: Invalid argument",
        "socket [127.0.0.1]:41000: Too many open files",
        "channel_setup_fwd_listener_tcpip: cannot listen to port: 41000",
        "Could not request local forwarding."}) {
    EXPECT_EQ(ReadSshForwardLine(line, kPort, kToken), SshForwardLine::kFailed)
        << line;
  }
  // "AddressFamily inet6" in the user's config (OpenSSH 10.4, verified).
  EXPECT_EQ(ReadSshForwardLine("channel_setup_fwd_listener_tcpip: "
                               "getaddrinfo(127.0.0.1): Address family for "
                               "hostname not supported\r",
                               kPort, kToken),
            SshForwardLine::kUnsupported);
  for (const char* line :
       {"debug1: Local forwarding listening on 127.0.0.1 port 41001.",
        "debug1: Local forwarding listening on 127.0.0.1 port 410001.",
        "debug1: Local forwarding listening on ::1 port 41000.",
        "debug1: Local forwarding listening on 127.0.0.10 port 41000.",
        "Local forwarding listening on 127.0.0.1 port 41000.",
        "x debug1: Entering interactive session.",
        "debug1: Authenticated to box",
        "bind [127.0.0.1]:4100: Address already in use",
        "bind [127.0.0.1]:410001: Address already in use",
        "bind [::1]:41000: Address already in use",
        "channel_setup_fwd_listener_tcpip: cannot listen to port: 410001",
        "channel_setup_fwd_listener_tcpip: cannot listen to port: 1000",
        "getaddrinfo(127.0.0.1): Address family for hostname not supported",
        "Timeout, server box not responding."}) {
    EXPECT_EQ(ReadSshForwardLine(line, kPort, kToken), SshForwardLine::kOther)
        << line;
  }
}

// ssh's last line, not an earlier one the server may have written.
TEST(KoanSshFailureTest, DetailIsSshsLastLine) {
  EXPECT_EQ(SshFailureDetail({"Permission denied (publickey).",
                              "Connection closed by 192.0.2.10 port 22"}),
            "Connection closed by 192.0.2.10 port 22");
  // A disconnect's reason is the line before.
  EXPECT_EQ(SshFailureDetail({"Received disconnect from 192.0.2.10 port 22:2: "
                              "Too many authentication failures",
                              "Disconnected from 192.0.2.10 port 22"}),
            "Received disconnect from 192.0.2.10 port 22:2: Too many "
            "authentication failures");
  EXPECT_EQ(SshFailureDetail({"just this"}), "just this");
  EXPECT_EQ(SshFailureDetail({}), "");
}

// A ProxyCommand whose program isn't there, as OpenSSH 10.6p2 in
// org.freedesktop.Platform 25.08 printed it (2026-12-09), and as dash and
// zsh word it (zsh 5.9 and OpenSSH 10.4 on Linux, 2026-12-10).
TEST(KoanSshFailureTest, ProxyCommandNotFound) {
  const std::vector<std::string> closed = {
      "kex_exchange_identification: Connection closed by remote host",
      "Connection closed by UNKNOWN port 65535"};
  const struct {
    const char* line;
    const char* program;
  } kCases[] = {
      {"/bin/sh: line 1: exec: cloudflared: not found", "cloudflared"},
      {"/bin/sh: line 1: /usr/local/bin/tailscale: No such file or directory",
       "/usr/local/bin/tailscale"},
      {"/bin/sh: 1: exec: cloudflared: not found", "cloudflared"},
      {"zsh:1: command not found: cloudflared", "cloudflared"},
      {"zsh:1: no such file or directory: /usr/local/bin/x",
       "/usr/local/bin/x"},
      {"bash: cloudflared: command not found", "cloudflared"},
  };
  for (const auto& c : kCases) {
    std::vector<std::string> lines = {c.line};
    lines.insert(lines.end(), closed.begin(), closed.end());
    // ClassifySshExit() alone can't tell: it is an unreachable host.
    ASSERT_EQ(Classify(lines), SshFailure::kHostUnreachable) << c.line;
    EXPECT_EQ(RefineProxyCommandFailure(SshFailure::kHostUnreachable, lines,
                                        c.program),
              SshFailure::kProxyCommandNotFound)
        << c.line;
    EXPECT_EQ(RefineProxyCommandFailure(SshFailure::kHostUnreachable,
                                        {c.line, closed[1]}, c.program),
              SshFailure::kProxyCommandNotFound)
        << c.line;
    // Another program's name, or none (no ProxyCommand), isn't it.
    EXPECT_EQ(
        RefineProxyCommandFailure(SshFailure::kHostUnreachable, lines, "other"),
        SshFailure::kHostUnreachable)
        << c.line;
    EXPECT_EQ(
        RefineProxyCommandFailure(SshFailure::kHostUnreachable, lines, ""),
        SshFailure::kHostUnreachable)
        << c.line;
  }
  // The program ran and found no socket (a VM or container whose socket
  // comes up later): an unreachable host, retried as before.
  for (const char* line :
       {"nc: unix connect failed: No such file or directory",
        "2026/12/10 10:00:00 socat[42] E connect(5, AF=1 \"/run/vm.sock\", "
        "14): No such file or directory"}) {
    EXPECT_EQ(RefineProxyCommandFailure(SshFailure::kHostUnreachable,
                                        {line, closed[1]}, "nc"),
              SshFailure::kHostUnreachable)
        << line;
    EXPECT_EQ(RefineProxyCommandFailure(SshFailure::kHostUnreachable,
                                        {line, closed[1]}, "socat"),
              SshFailure::kHostUnreachable)
        << line;
  }
  EXPECT_FALSE(IsRetryableSshFailure(SshFailure::kProxyCommandNotFound));
  // A "not found" line elsewhere, or another failure, is what it was.
  EXPECT_EQ(Classify(closed), SshFailure::kHostUnreachable);
  EXPECT_EQ(Classify({"/bin/sh: 1: exec: x: not found",
                      "me@box: Permission denied (publickey)."}),
            SshFailure::kAuthFailed);
  EXPECT_EQ(RefineProxyCommandFailure(
                SshFailure::kHostUnreachable,
                {"/bin/sh: 1: exec: x: not found",
                 "ssh: connect to host box port 22: Connection refused"},
                "x"),
            SshFailure::kHostUnreachable);
  EXPECT_EQ(RefineProxyCommandFailure(
                SshFailure::kAuthFailed,
                {"/bin/sh: 1: exec: x: not found", closed[1]}, "x"),
            SshFailure::kAuthFailed);
}

SshFailure Refine(SshFailure failure,
                  std::vector<std::string> lines,
                  SshAgentState agent) {
  return RefineSandboxedSshFailure(failure, lines, agent);
}

// Inside the Flatpak Koan's ssh can use only keys an SSH agent holds.
TEST(KoanSshFailureTest, SandboxedSignInFailuresNameTheAgent) {
  const std::vector<std::string> denied = {
      "me@127.0.0.1: Permission denied (publickey)."};
  EXPECT_EQ(Refine(SshFailure::kAuthFailed, denied, SshAgentState::kNone),
            SshFailure::kNoSshAgent);
  EXPECT_EQ(
      Refine(SshFailure::kAuthFailed, denied, SshAgentState::kUnreachable),
      SshFailure::kNoSshAgent);
  EXPECT_EQ(Refine(SshFailure::kAuthFailed, denied, SshAgentState::kEmpty),
            SshFailure::kSshAgentEmpty);
  EXPECT_EQ(Refine(SshFailure::kAuthFailed, denied, SshAgentState::kHasKeys),
            SshFailure::kSshAgentKeysRefused);
  EXPECT_EQ(Refine(SshFailure::kAuthFailed, denied, SshAgentState::kUnknown),
            SshFailure::kAuthFailed);
  // OpenSSH 10.6p2 with "IdentityFile <missing>" and "IdentitiesOnly yes".
  EXPECT_EQ(
      Refine(
          SshFailure::kAuthFailed,
          {"no such identity: /home/me/.ssh/test_key_ed25519: No such file or "
           "directory",
           "me@127.0.0.1: Permission denied (publickey)."},
          SshAgentState::kHasKeys),
      SshFailure::kKeyFileUnreadable);
  // Keys among several methods still count.
  EXPECT_EQ(Refine(SshFailure::kAuthFailed,
                   {"me@box: Permission denied (password,publickey)."},
                   SshAgentState::kEmpty),
            SshFailure::kSshAgentEmpty);
  // Too many keys offered.
  EXPECT_EQ(Refine(SshFailure::kAuthFailed,
                   {"Received disconnect from 192.0.2.10 port 22:2: Too many "
                    "authentication failures",
                    "Disconnected from 192.0.2.10 port 22"},
                   SshAgentState::kHasKeys),
            SshFailure::kSshAgentKeysRefused);
  // A server that takes no keys: the agent isn't why.
  EXPECT_EQ(
      Refine(SshFailure::kAuthFailed, {"me@box: Permission denied (password)."},
             SshAgentState::kNone),
      SshFailure::kAuthFailed);
  EXPECT_EQ(Refine(SshFailure::kAuthFailed,
                   {"me@box: Permission denied (keyboard-interactive)."},
                   SshAgentState::kEmpty),
            SshFailure::kAuthFailed);
  for (SshFailure failure :
       {SshFailure::kNoSshAgent, SshFailure::kSshAgentEmpty,
        SshFailure::kKeyFileUnreadable, SshFailure::kSshAgentKeysRefused}) {
    EXPECT_FALSE(IsRetryableSshFailure(failure)) << SshFailureName(failure);
  }
}

// A replaced ~/.ssh file stops the launch (kSshExitFilesReplaced); a
// failure ssh reported is never relabelled as one, so a changed host key
// always says so.
TEST(KoanSshFailureTest, AReplacedSshFileFailsTheLaunch) {
  EXPECT_EQ(ClassifySshExit({}, kSshExitFilesReplaced, false),
            SshFailure::kSshFilesReplaced);
  EXPECT_FALSE(IsRetryableSshFailure(SshFailure::kSshFilesReplaced));
  for (SshFailure failure :
       {SshFailure::kBadConfig, SshFailure::kHostNotFound,
        SshFailure::kHostKeyChanged, SshFailure::kHostKeyNotVerified,
        SshFailure::kHostUnreachable, SshFailure::kConnectionLost,
        SshFailure::kCancelled, SshFailure::kNotConfirmed,
        SshFailure::kProxyCommandNotFound, SshFailure::kUnknown}) {
    EXPECT_EQ(Refine(failure, {"x"}, SshAgentState::kHasKeys), failure)
        << SshFailureName(failure);
  }
}

}  // namespace
}  // namespace koan::remote
