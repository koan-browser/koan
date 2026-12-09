// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_remote_shell.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/test/bind.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/values.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "components/proxy_config/pref_proxy_config_tracker_impl.h"
#include "koan/browser/remote/koan_remote_prefs.h"
#include "koan/browser/remote/koan_remote_profile_controller.h"
#include "koan/browser/remote/koan_ssh_askpass.h"
#include "koan/browser/remote/koan_ssh_failure.h"
#include "koan/browser/remote/koan_ssh_test_fakes.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/peerconnection/webrtc_ip_handling_policy.h"

namespace koan::remote {
namespace {

SshPrompt Prompt(SshPromptKind kind, std::string text = "(me@box) Password: ") {
  SshPrompt prompt;
  prompt.kind = kind;
  prompt.text = std::move(text);
  return prompt;
}

RemoteProfileStatus Status(SshTunnelState state) {
  RemoteProfileStatus status;
  status.host = "box";
  status.valid = true;
  status.tunnel.state = state;
  return status;
}

base::ListValue Args(base::Value a, base::Value b) {
  base::ListValue args;
  args.Append(std::move(a));
  args.Append(std::move(b));
  return args;
}

base::ListValue Args(base::Value a, base::Value b, base::Value c) {
  base::ListValue args = Args(std::move(a), std::move(b));
  args.Append(std::move(c));
  return args;
}

// State mapping ---------------------------------------------------------------

TEST(KoanRemoteShellTest, StateOfEachTunnelState) {
  EXPECT_EQ(RemoteShellStateOf(Status(SshTunnelState::kStopped)),
            RemoteShellState::kStopped);
  EXPECT_EQ(RemoteShellStateOf(Status(SshTunnelState::kConnecting)),
            RemoteShellState::kConnecting);
  // Waiting for the user's answer is still connecting (yellow).
  EXPECT_EQ(RemoteShellStateOf(Status(SshTunnelState::kNeedsInput)),
            RemoteShellState::kConnecting);
  EXPECT_EQ(RemoteShellStateOf(Status(SshTunnelState::kConnected)),
            RemoteShellState::kConnected);
  EXPECT_EQ(RemoteShellStateOf(Status(SshTunnelState::kRetrying)),
            RemoteShellState::kReconnecting);
  EXPECT_EQ(RemoteShellStateOf(Status(SshTunnelState::kFailed)),
            RemoteShellState::kFailed);
}

TEST(KoanRemoteShellTest, OverridesAndUnavailableWin) {
  RemoteProfileStatus status = Status(SshTunnelState::kConnected);
  status.overridden_by = ProxyOverride::kPolicy;
  // Never "connected" while something else holds the proxy.
  EXPECT_EQ(RemoteShellStateOf(status), RemoteShellState::kOverridden);
  status.available = false;
  EXPECT_EQ(RemoteShellStateOf(status), RemoteShellState::kUnavailable);

  RemoteProfileStatus invalid = Status(SshTunnelState::kStopped);
  invalid.valid = false;
  EXPECT_EQ(RemoteShellStateOf(invalid), RemoteShellState::kFailed);
}

TEST(KoanRemoteShellTest, ValueOfADirectProfile) {
  const base::DictValue value =
      RemoteShellValue(nullptr, /*available=*/true, /*off_the_record=*/false);
  EXPECT_EQ(value.FindBool("remote"), false);
  EXPECT_EQ(value.FindBool("canConnect"), true);
  EXPECT_FALSE(value.Find("state"));
  // Incognito can't make its profile remote, nor can the Flatpak.
  EXPECT_EQ(RemoteShellValue(nullptr, true, /*off_the_record=*/true)
                .FindBool("canConnect"),
            false);
  EXPECT_EQ(RemoteShellValue(nullptr, /*available=*/false, false)
                .FindBool("canConnect"),
            false);
}

TEST(KoanRemoteShellTest, ValueOfAFailedProfile) {
  RemoteProfileStatus status = Status(SshTunnelState::kFailed);
  status.tunnel.failure = SshFailure::kHostKeyNotVerified;
  // ssh's line is untrusted: control and bidi characters go.
  status.tunnel.detail =
      "Host key verification failed.\x1b[31m"
      "\xe2\x80\xae";  // U+202E
  status.removed_extensions = {{"abcdefghijklmnopabcdefghijklmnop", ""},
                               {"bcdefghijklmnopabcdefghijklmnopa", "Switch"}};
  const base::DictValue value = RemoteShellValue(&status, true, false);
  EXPECT_EQ(value.FindBool("remote"), true);
  EXPECT_EQ(*value.FindString("host"), "box");
  EXPECT_EQ(*value.FindString("state"), "failed");
  EXPECT_EQ(*value.FindString("failure"), "host-key-not-verified");
  EXPECT_EQ(*value.FindString("detail"), "Host key verification failed.[31m");
  EXPECT_EQ(*value.FindString("overriddenBy"), "");
  const base::ListValue* removed = value.FindList("removedExtensions");
  ASSERT_TRUE(removed);
  ASSERT_EQ(removed->size(), 2u);
  // No name (an unpacked extension not loaded yet): its id.
  EXPECT_EQ((*removed)[0].GetString(), "abcdefghijklmnopabcdefghijklmnop");
  EXPECT_EQ((*removed)[1].GetString(), "Switch");
}

TEST(KoanRemoteShellTest, ValueHidesAnOldFailureWhileConnected) {
  RemoteProfileStatus status = Status(SshTunnelState::kConnected);
  status.tunnel.failure = SshFailure::kConnectionLost;
  status.tunnel.detail = "Broken pipe";
  const base::DictValue value = RemoteShellValue(&status, true, false);
  EXPECT_EQ(*value.FindString("state"), "connected");
  EXPECT_EQ(*value.FindString("failure"), "");
  EXPECT_EQ(*value.FindString("detail"), "");

  RemoteProfileStatus waiting = Status(SshTunnelState::kNeedsInput);
  EXPECT_EQ(RemoteShellValue(&waiting, true, false).FindBool("waiting"), true);

  RemoteProfileStatus overridden = Status(SshTunnelState::kStopped);
  overridden.overridden_by = ProxyOverride::kCommandLine;
  EXPECT_EQ(
      *RemoteShellValue(&overridden, true, false).FindString("overriddenBy"),
      "command line");
}

TEST(KoanRemoteShellTest, EveryFailureHasAName) {
  for (int i = static_cast<int>(SshFailure::kSshNotFound);
       i <= static_cast<int>(SshFailure::kUnknown); ++i) {
    EXPECT_FALSE(SshFailureShellName(static_cast<SshFailure>(i)).empty()) << i;
  }
  EXPECT_TRUE(SshFailureShellName(SshFailure::kNone).empty());
}

// Prompt kinds ----------------------------------------------------------------

TEST(KoanRemoteShellTest, PromptKinds) {
  EXPECT_EQ(SshPromptShellKind(Prompt(SshPromptKind::kSecret,
                                      "Enter passphrase for key '/k/id': ")),
            "passphrase");
  // ssh's own password question.
  EXPECT_EQ(
      SshPromptShellKind(Prompt(SshPromptKind::kSecret, "me@box's password: ")),
      "password");
  // The server's (keyboard-interactive) questions.
  EXPECT_EQ(
      SshPromptShellKind(Prompt(SshPromptKind::kSecret, "(me@box) Password: ")),
      "password");
  EXPECT_EQ(SshPromptShellKind(
                Prompt(SshPromptKind::kSecret, "(me@box) Verification code: ")),
            "code");
  // A server can't pass its prompt off as a key passphrase.
  EXPECT_EQ(
      SshPromptShellKind(Prompt(SshPromptKind::kSecret,
                                "(me@box) Enter passphrase for key '/k/id': ")),
      "code");
  EXPECT_EQ(SshPromptShellKind(Prompt(SshPromptKind::kHostKey)), "hostKey");
  EXPECT_EQ(SshPromptShellKind(Prompt(SshPromptKind::kConfirm)), "confirm");
  EXPECT_EQ(SshPromptShellKind(Prompt(SshPromptKind::kNotice)), "notice");
}

// Arguments -------------------------------------------------------------------

TEST(KoanRemoteShellTest, ConnectArguments) {
  EXPECT_EQ(ParseRemoteConnectArgs(
                Args(base::Value("cb"), base::Value("  me@box:2222 "))),
            "me@box:2222");
  EXPECT_EQ(ParseRemoteConnectArgs(Args(base::Value("cb"), base::Value("box"))),
            "box");
  // Options, spaces inside, empty, not a string, missing.
  EXPECT_FALSE(ParseRemoteConnectArgs(
      Args(base::Value("cb"), base::Value("-oProxy=x"))));
  EXPECT_FALSE(
      ParseRemoteConnectArgs(Args(base::Value("cb"), base::Value("a b"))));
  EXPECT_FALSE(
      ParseRemoteConnectArgs(Args(base::Value("cb"), base::Value(""))));
  EXPECT_FALSE(ParseRemoteConnectArgs(Args(base::Value("cb"), base::Value(3))));
  base::ListValue only_callback;
  only_callback.Append("cb");
  EXPECT_FALSE(ParseRemoteConnectArgs(only_callback));
  EXPECT_FALSE(ParseRemoteConnectArgs(
      Args(base::Value("cb"), base::Value(std::string(2000, 'a')))));
}

TEST(KoanRemoteShellTest, ReplyArguments) {
  std::optional<ShellSshReply> answer = ParseShellSshReply(
      Args(base::Value(3), base::Value("answer"), base::Value("hunter2")));
  ASSERT_TRUE(answer);
  EXPECT_EQ(answer->id, 3);
  EXPECT_EQ(answer->action, ShellSshReply::Action::kAnswer);
  EXPECT_EQ(answer->secret.value(), "hunter2");
  // A whole double is an id too.
  EXPECT_TRUE(ParseShellSshReply(Args(base::Value(4.0), base::Value("yes"))));
  EXPECT_EQ(ParseShellSshReply(Args(base::Value(1), base::Value("no")))->action,
            ShellSshReply::Action::kNo);
  EXPECT_EQ(
      ParseShellSshReply(Args(base::Value(1), base::Value("cancel")))->action,
      ShellSshReply::Action::kCancel);

  // Ids: not a number, not whole, not positive.
  EXPECT_FALSE(ParseShellSshReply(Args(base::Value("1"), base::Value("yes"))));
  EXPECT_FALSE(ParseShellSshReply(Args(base::Value(1.5), base::Value("yes"))));
  EXPECT_FALSE(ParseShellSshReply(Args(base::Value(0), base::Value("yes"))));
  // Actions.
  EXPECT_FALSE(ParseShellSshReply(Args(base::Value(1), base::Value("maybe"))));
  EXPECT_FALSE(ParseShellSshReply(Args(base::Value(1), base::Value(true))));
  // Answers ssh can't take: none, empty, a line break, too long.
  EXPECT_FALSE(ParseShellSshReply(Args(base::Value(1), base::Value("answer"))));
  EXPECT_FALSE(ParseShellSshReply(
      Args(base::Value(1), base::Value("answer"), base::Value(""))));
  EXPECT_FALSE(ParseShellSshReply(
      Args(base::Value(1), base::Value("answer"), base::Value("a\nb"))));
  EXPECT_FALSE(ParseShellSshReply(
      Args(base::Value(1), base::Value("answer"),
           base::Value(std::string(kMaxSshAnswerBytes + 1, 'a')))));
}

// The prompt delegate ---------------------------------------------------------

class KoanShellSshPromptDelegateTest : public testing::Test {
 protected:
  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  int changes_ = 0;
  ShellSshPromptDelegate prompts_{
      base::BindLambdaForTesting([this] { ++changes_; })};
};

TEST_F(KoanShellSshPromptDelegateTest, AnswersGoToSsh) {
  prompts_.SetShellCount(1);
  base::test::TestFuture<SshPromptReply> reply;
  prompts_.ShowSshPrompt(7, "box", Prompt(SshPromptKind::kSecret),
                         reply.GetCallback());
  EXPECT_EQ(changes_, 1);
  const base::ListValue list = prompts_.Prompts();
  ASSERT_EQ(list.size(), 1u);
  const int id = *list[0].GetDict().FindInt("id");
  EXPECT_EQ(*list[0].GetDict().FindString("kind"), "password");
  EXPECT_EQ(*list[0].GetDict().FindString("host"), "box");
  EXPECT_EQ(*list[0].GetDict().FindString("text"), "(me@box) Password: ");

  // The wrong action for a secret, an unknown id: nothing happens.
  ShellSshReply yes;
  yes.id = id;
  yes.action = ShellSshReply::Action::kYes;
  EXPECT_FALSE(prompts_.Reply(std::move(yes)));
  ShellSshReply other;
  other.id = id + 1;
  other.action = ShellSshReply::Action::kCancel;
  EXPECT_FALSE(prompts_.Reply(std::move(other)));
  EXPECT_FALSE(reply.IsReady());

  ShellSshReply answer;
  answer.id = id;
  answer.action = ShellSshReply::Action::kAnswer;
  answer.secret = SshSecret("hunter2");
  EXPECT_TRUE(prompts_.Reply(std::move(answer)));
  SshPromptReply got = reply.Take();
  EXPECT_TRUE(got.accepted);
  EXPECT_EQ(got.secret.value(), "hunter2");
  EXPECT_EQ(prompts_.size(), 0u);
  EXPECT_EQ(changes_, 2);
}

TEST_F(KoanShellSshPromptDelegateTest, HostKeyIsNeverAnsweredWithASecret) {
  prompts_.SetShellCount(1);
  base::test::TestFuture<SshPromptReply> reply;
  SshPrompt host_key = Prompt(SshPromptKind::kHostKey, "The authenticity...");
  host_key.fingerprint = "SHA256:abc";
  prompts_.ShowSshPrompt(1, "box", host_key, reply.GetCallback());
  const int id = *prompts_.Prompts()[0].GetDict().FindInt("id");
  EXPECT_EQ(*prompts_.Prompts()[0].GetDict().FindString("fingerprint"),
            "SHA256:abc");
  ShellSshReply answer;
  answer.id = id;
  answer.action = ShellSshReply::Action::kAnswer;
  answer.secret = SshSecret("yes");
  EXPECT_FALSE(prompts_.Reply(std::move(answer)));
  // Cancel is "no" for a question.
  ShellSshReply cancel;
  cancel.id = id;
  cancel.action = ShellSshReply::Action::kCancel;
  EXPECT_TRUE(prompts_.Reply(std::move(cancel)));
  SshPromptReply got = reply.Take();
  EXPECT_FALSE(got.accepted);
  EXPECT_EQ(EncodeAskpassAnswer(SshPromptKind::kHostKey, got).value(),
            "ok\nno\n");
}

TEST_F(KoanShellSshPromptDelegateTest, PromptsQueueInOrder) {
  prompts_.SetShellCount(1);
  base::test::TestFuture<SshPromptReply> first;
  base::test::TestFuture<SshPromptReply> second;
  prompts_.ShowSshPrompt(1, "box", Prompt(SshPromptKind::kHostKey),
                         first.GetCallback());
  prompts_.ShowSshPrompt(2, "box", Prompt(SshPromptKind::kSecret),
                         second.GetCallback());
  prompts_.ShowSshPrompt(3, "box", Prompt(SshPromptKind::kNotice),
                         SshPromptReplyCallback());
  base::ListValue list = prompts_.Prompts();
  ASSERT_EQ(list.size(), 3u);
  EXPECT_EQ(*list[0].GetDict().FindString("kind"), "hostKey");
  EXPECT_EQ(*list[1].GetDict().FindString("kind"), "password");
  EXPECT_EQ(*list[2].GetDict().FindString("kind"), "notice");
  // A notice has no answer.
  ShellSshReply notice;
  notice.id = *list[2].GetDict().FindInt("id");
  notice.action = ShellSshReply::Action::kCancel;
  EXPECT_FALSE(prompts_.Reply(std::move(notice)));
  // ssh moved on: the tunnel cancels by its own ids.
  prompts_.CancelSshPrompt(1);
  list = prompts_.Prompts();
  ASSERT_EQ(list.size(), 2u);
  EXPECT_EQ(*list[0].GetDict().FindString("kind"), "password");
  EXPECT_FALSE(first.IsReady());
}

TEST_F(KoanShellSshPromptDelegateTest, NoShellCancelsAfterTheTimeout) {
  // No shell listens (a window still loading its shell, or one that is
  // gone): the prompts wait, then a secret is cancelled and a question gets
  // "no". Never an answer, never an empty secret.
  base::test::TestFuture<SshPromptReply> secret;
  base::test::TestFuture<SshPromptReply> question;
  prompts_.ShowSshPrompt(1, "box", Prompt(SshPromptKind::kSecret),
                         secret.GetCallback());
  prompts_.ShowSshPrompt(2, "box", Prompt(SshPromptKind::kConfirm),
                         question.GetCallback());
  prompts_.ShowSshPrompt(3, "box", Prompt(SshPromptKind::kNotice),
                         SshPromptReplyCallback());
  task_environment_.FastForwardBy(ShellSshPromptDelegate::kNoShellTimeout -
                                  base::Seconds(1));
  EXPECT_FALSE(secret.IsReady());
  task_environment_.FastForwardBy(base::Seconds(1));
  ASSERT_TRUE(secret.IsReady());
  SshPromptReply cancelled = secret.Take();
  EXPECT_FALSE(cancelled.accepted);
  EXPECT_TRUE(cancelled.secret.empty());
  EXPECT_TRUE(EncodeAskpassAnswer(SshPromptKind::kSecret, cancelled).empty());
  EXPECT_FALSE(question.Take().accepted);
  // The notice stays until ssh moves on.
  EXPECT_EQ(prompts_.size(), 1u);
}

TEST_F(KoanShellSshPromptDelegateTest, AShellThatComesBackKeepsThePrompt) {
  prompts_.SetShellCount(1);
  base::test::TestFuture<SshPromptReply> reply;
  prompts_.ShowSshPrompt(1, "box", Prompt(SshPromptKind::kSecret),
                         reply.GetCallback());
  // The shell reloads: gone for a moment, then back. It gets the same
  // prompt again (Prompts()), and nothing is cancelled.
  prompts_.SetShellCount(0);
  task_environment_.FastForwardBy(base::Seconds(5));
  prompts_.SetShellCount(1);
  task_environment_.FastForwardBy(ShellSshPromptDelegate::kNoShellTimeout * 2);
  EXPECT_FALSE(reply.IsReady());
  EXPECT_EQ(prompts_.Prompts().size(), 1u);
  // With a shell there, a prompt waits as long as ssh does.
  prompts_.SetShellCount(0);
  task_environment_.FastForwardBy(ShellSshPromptDelegate::kNoShellTimeout);
  EXPECT_TRUE(reply.IsReady());
}

// With the controller and a fake ssh: a password typed in the shell reaches
// ssh; with no shell, ssh is killed and gets no answer at all.
class KoanShellPromptsControllerTest : public testing::Test {
 protected:
  void SetUp() override {
    RegisterRemoteProfilePrefs(prefs_.registry());
    PrefProxyConfigTrackerImpl::RegisterProfilePrefs(prefs_.registry());
    prefs_.registry()->RegisterStringPref(::prefs::kWebRTCIPHandlingPolicy,
                                          blink::kWebRTCIPHandlingDefault);
    ASSERT_TRUE(SetRemoteSsh(prefs_, "box"));
    auto prompts = std::make_unique<ShellSshPromptDelegate>(base::DoNothing());
    prompts_ = prompts.get();
    RemoteProfileController::Params params;
    params.prefs = &prefs_;
    params.platform = &platform_;
    params.prompts = std::move(prompts);
    params.command_line = &command_line_;
    params.system_events = false;
    controller_ = std::make_unique<RemoteProfileController>(std::move(params));
  }
  void TearDown() override {
    prompts_ = nullptr;
    controller_.reset();
  }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  TestingPrefServiceSimple prefs_;
  FakeSshTunnelPlatform platform_;
  base::CommandLine command_line_{base::CommandLine::NO_PROGRAM};
  raw_ptr<ShellSshPromptDelegate> prompts_ = nullptr;
  std::unique_ptr<RemoteProfileController> controller_;
};

TEST_F(KoanShellPromptsControllerTest, APasswordFromTheShellReachesSsh) {
  prompts_->SetShellCount(1);
  controller_->SetHasTabs(true);
  task_environment_.RunUntilIdle();
  platform_.EmitPrompt(Prompt(SshPromptKind::kSecret));
  EXPECT_EQ(controller_->status().tunnel.state, SshTunnelState::kNeedsInput);
  ShellSshReply answer;
  answer.id = *prompts_->Prompts()[0].GetDict().FindInt("id");
  answer.action = ShellSshReply::Action::kAnswer;
  answer.secret = SshSecret("hunter2");
  ASSERT_TRUE(prompts_->Reply(std::move(answer)));
  task_environment_.RunUntilIdle();
  ASSERT_EQ(platform_.replies().size(), 1u);
  EXPECT_EQ(platform_.replies()[0].secret.value(), "hunter2");
  EXPECT_TRUE(platform_.launched().back().alive);
}

TEST_F(KoanShellPromptsControllerTest, NoShellKillsSshWithoutAnAnswer) {
  controller_->SetHasTabs(true);
  task_environment_.RunUntilIdle();
  platform_.EmitPrompt(Prompt(SshPromptKind::kSecret));
  task_environment_.FastForwardBy(ShellSshPromptDelegate::kNoShellTimeout);
  EXPECT_EQ(controller_->status().tunnel.state, SshTunnelState::kFailed);
  EXPECT_EQ(controller_->status().tunnel.failure, SshFailure::kCancelled);
  EXPECT_FALSE(platform_.launched().back().alive);
  // ssh got no answer at all, so it never sent an empty password.
  EXPECT_TRUE(platform_.replies().empty());
  EXPECT_TRUE(WrittenProxyIsDown(prefs_));
}

}  // namespace
}  // namespace koan::remote
