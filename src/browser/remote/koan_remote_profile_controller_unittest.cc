// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_remote_profile_controller.h"

#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/test/mock_log.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/values.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "components/proxy_config/pref_proxy_config_tracker_impl.h"
#include "components/proxy_config/proxy_config_dictionary.h"
#include "components/proxy_config/proxy_config_pref_names.h"
#include "koan/browser/remote/koan_remote_prefs.h"
#include "koan/browser/remote/koan_ssh_askpass.h"
#include "koan/browser/remote/koan_ssh_failure.h"
#include "koan/browser/remote/koan_ssh_test_fakes.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/peerconnection/webrtc_ip_handling_policy.h"

namespace koan::remote {
namespace {

constexpr char kProxy[] = "proxy";
constexpr char kWebRtc[] = "webrtc.ip_handling_policy";

RemovedExtension Switcher() {
  return {"abcdefghijklmnopabcdefghijklmnop", "Proxy Switcher"};
}

void RegisterProfilePrefs(PrefRegistrySimple* registry) {
  RegisterRemoteProfilePrefs(registry);
  PrefProxyConfigTrackerImpl::RegisterProfilePrefs(registry);
  registry->RegisterStringPref(::prefs::kWebRTCIPHandlingPolicy,
                               blink::kWebRTCIPHandlingDefault);
}

SshPrompt Prompt(SshPromptKind kind) {
  SshPrompt prompt;
  prompt.kind = kind;
  prompt.text = "(me@box) Password: ";
  return prompt;
}

class KoanRemoteProfileControllerTest : public testing::Test {
 public:
  // Status callbacks of the re-entrancy tests: once connected, reconnect, or
  // give the profile another host.
  void ReconnectOnceConnected(bool* done) {
    if (!*done && status().tunnel.state == SshTunnelState::kConnected) {
      *done = true;
      controller_->Reconnect();
    }
  }
  void ChangeHostOnceConnected(bool* done) {
    if (!*done && status().tunnel.state == SshTunnelState::kConnected) {
      *done = true;
      ASSERT_TRUE(SetRemoteSsh(prefs_, "me@other:2222"));
    }
  }

 protected:
  KoanRemoteProfileControllerTest() {
    RegisterProfilePrefs(prefs_.registry());
    RegisterProfilePrefs(otr_prefs_.registry());
  }

  // A controller for the profile, made remote with `host` first. With
  // `can_remove_extensions`, Koan's removal of an extension's control works
  // as the profiles glue's does on a real profile (here: the testing
  // extension store of the profile and of its Incognito).
  void Create(const char* host = "box",
              bool available = true,
              bool can_remove_extensions = true) {
    if (host) {
      ASSERT_TRUE(SetRemoteSsh(prefs_, host));
    }
    auto prompts = std::make_unique<FakeSshPromptDelegate>();
    prompts_ = prompts.get();
    RemoteProfileController::Params params;
    params.prefs = &prefs_;
    params.platform = available ? &platform_ : nullptr;
    params.prompts = std::move(prompts);
    params.reload_failed_tabs = base::BindRepeating(
        [](int* reloads) { ++*reloads; }, base::Unretained(&reloads_));
    params.command_line = &command_line_;
    params.system_events = false;
    if (can_remove_extensions) {
      params.remove_extension_control = base::BindRepeating(
          &KoanRemoteProfileControllerTest::RemoveExtensionControl,
          base::Unretained(this));
    }
    params.extension_control =
        base::BindRepeating([](const bool* held) { return *held; },
                            base::Unretained(&hidden_extension_value_));
    controller_ = std::make_unique<RemoteProfileController>(std::move(params));
  }

  std::vector<RemovedExtension> RemoveExtensionControl() {
    std::vector<RemovedExtension> removed;
    if (!extension_in_registry_) {
      return removed;  // The profiles glue removes only registered ones.
    }
    if (hidden_extension_value_) {
      // It held the proxy and the WebRTC policy: the glue returns it once,
      // but the controller must not log it twice if it didn't.
      hidden_extension_value_ = false;
      RemovedExtension hidden = Switcher();
      if (name_unknown_) {
        hidden.name.clear();  // Only a "__MSG_...__" name in its record.
      }
      removed.push_back(hidden);
      removed.push_back(hidden);
    }
    for (TestingPrefServiceSimple* prefs : {&prefs_, &otr_prefs_}) {
      for (const char* path : ExtensionBlockedRemotePrefs()) {
        if (prefs->FindPreference(path)->IsExtensionControlled()) {
          prefs->RemoveExtensionPref(path);
          removed.push_back(Switcher());
        }
      }
    }
    return removed;
  }

  // Opens a tab, and ssh connects.
  void Connect() {
    controller_->SetHasTabs(true);
    platform_.set_socks_ready(true);
    platform_.EmitListening();
    ASSERT_EQ(status().tunnel.state, SshTunnelState::kConnected);
  }

  const RemoteProfileStatus& status() { return controller_->status(); }
  // The live port the proxy pref names; nullopt for DOWN.
  std::optional<uint16_t> pref_port() { return WrittenProxyPort(prefs_); }
  bool down() { return WrittenProxyIsDown(prefs_); }
  uint16_t live_port() { return platform_.launched().back().port; }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  TestingPrefServiceSimple prefs_;
  TestingPrefServiceSimple otr_prefs_;
  base::CommandLine command_line_{base::CommandLine::NO_PROGRAM};
  FakeSshTunnelPlatform platform_;
  int reloads_ = 0;
  // Whether the extension that controls a pref is in the registry, so that
  // RemoveExtensionControl() can remove its control.
  bool extension_in_registry_ = true;
  // An extension's value of the remote prefs in the profile's
  // ExtensionPrefValueMap, which Koan's extension pref store keeps out of
  // the prefs (Params::extension_control).
  bool hidden_extension_value_ = false;
  // The hidden value's extension has no usable name yet (start-up).
  bool name_unknown_ = false;
  std::unique_ptr<RemoteProfileController> controller_;
  raw_ptr<FakeSshPromptDelegate> prompts_ = nullptr;
};

TEST_F(KoanRemoteProfileControllerTest, DownUntilTheTunnelIsProved) {
  Create();
  EXPECT_EQ(status().host, "box");
  EXPECT_TRUE(status().valid);
  EXPECT_TRUE(status().available);
  EXPECT_TRUE(down());
  EXPECT_EQ(prefs_.GetString(kWebRtc), "disable_non_proxied_udp");
  // No tab, no ssh.
  EXPECT_TRUE(platform_.launched().empty());

  controller_->SetHasTabs(true);
  ASSERT_EQ(platform_.launched().size(), 1u);
  EXPECT_EQ(platform_.launched()[0].destination.host, "box");
  EXPECT_EQ(status().tunnel.state, SshTunnelState::kConnecting);
  EXPECT_TRUE(down());

  // ssh authenticated and says it listens, but the port doesn't answer yet.
  platform_.EmitListening();
  EXPECT_NE(status().tunnel.state, SshTunnelState::kConnected);
  EXPECT_TRUE(down());
}

TEST_F(KoanRemoteProfileControllerTest, ConnectedWritesTheLivePort) {
  Create();
  Connect();
  EXPECT_EQ(pref_port(), live_port());
  EXPECT_EQ(status().pref_port, live_port());
  EXPECT_TRUE(status().connected());
  EXPECT_EQ(prefs_.GetString(kWebRtc), "disable_non_proxied_udp");
}

TEST_F(KoanRemoteProfileControllerTest, EveryLossWritesDown) {
  Create();
  Connect();
  platform_.Exit(255);
  EXPECT_EQ(status().tunnel.state, SshTunnelState::kRetrying);
  EXPECT_TRUE(down());
  EXPECT_FALSE(status().connected());

  // The retry connects again, maybe on another port.
  task_environment_.FastForwardBy(SshTunnel::kFirstRetryDelay);
  platform_.EmitListening();
  ASSERT_EQ(status().tunnel.state, SshTunnelState::kConnected);
  EXPECT_EQ(pref_port(), live_port());

  controller_->Reconnect();
  EXPECT_TRUE(down());
}

TEST_F(KoanRemoteProfileControllerTest, FailedTabsReloadOnceConnected) {
  Create();
  Connect();
  EXPECT_EQ(reloads_, 0);  // Posted.
  task_environment_.RunUntilIdle();
  EXPECT_EQ(reloads_, 1);
  // Staying connected reloads nothing more.
  controller_->SetHasTabs(true);
  task_environment_.RunUntilIdle();
  EXPECT_EQ(reloads_, 1);
}

TEST_F(KoanRemoteProfileControllerTest, StopsThirtySecondsAfterTheLastTab) {
  Create();
  Connect();
  controller_->SetHasTabs(false);
  task_environment_.FastForwardBy(RemoteProfileController::kStopAfterLastTab -
                                  base::Seconds(1));
  EXPECT_EQ(status().tunnel.state, SshTunnelState::kConnected);
  // A tab in time keeps it.
  controller_->SetHasTabs(true);
  controller_->SetHasTabs(false);
  task_environment_.FastForwardBy(RemoteProfileController::kStopAfterLastTab -
                                  base::Seconds(1));
  EXPECT_EQ(status().tunnel.state, SshTunnelState::kConnected);
  task_environment_.FastForwardBy(base::Seconds(2));
  EXPECT_EQ(status().tunnel.state, SshTunnelState::kStopped);
  EXPECT_FALSE(platform_.launched().back().alive);
  EXPECT_TRUE(down());

  // The next tab starts it again.
  controller_->SetHasTabs(true);
  EXPECT_EQ(platform_.launched().size(), 2u);
}

TEST_F(KoanRemoteProfileControllerTest, ANewHostIsANewTunnel) {
  Create();
  Connect();
  ASSERT_TRUE(SetRemoteSsh(prefs_, "me@other:2222"));
  EXPECT_EQ(status().host, "me@other:2222");
  EXPECT_FALSE(platform_.launched()[0].alive);
  ASSERT_EQ(platform_.launched().size(), 2u);
  EXPECT_EQ(platform_.launched()[1].destination.host, "other");
  EXPECT_EQ(platform_.launched()[1].destination.port, 2222);
  EXPECT_TRUE(down());
}

TEST_F(KoanRemoteProfileControllerTest, GoingAwayLeavesTheDownPort) {
  Create();
  Connect();
  controller_.reset();
  EXPECT_FALSE(platform_.launched().back().alive);
  EXPECT_TRUE(down());
  EXPECT_EQ(prefs_.GetString(kWebRtc), "disable_non_proxied_udp");
}

TEST_F(KoanRemoteProfileControllerTest, RemovingTheSettingRestores) {
  const base::DictValue users =
      ProxyConfigDictionary::CreateFixedServers("http://proxy:8080", "");
  prefs_.SetUserPref(kProxy, users.Clone());
  Create();
  Connect();
  ClearRemote(prefs_);
  // The owner destroys the controller of a profile that isn't remote.
  controller_.reset();
  EXPECT_FALSE(platform_.launched().back().alive);
  ASSERT_TRUE(prefs_.GetUserPrefValue(kProxy));
  EXPECT_EQ(*prefs_.GetUserPrefValue(kProxy), base::Value(users.Clone()));
  EXPECT_FALSE(prefs_.GetUserPrefValue(kWebRtc));
}

TEST_F(KoanRemoteProfileControllerTest, AnUnusableHostHoldsDown) {
  base::DictValue setting;
  setting.Set(kRemoteSshKey, "-oProxyCommand=sh");
  prefs_.SetUserPref(kRemotePref, std::move(setting));
  Create(/*host=*/nullptr);
  controller_->SetHasTabs(true);
  EXPECT_FALSE(status().valid);
  EXPECT_EQ(status().tunnel.state, SshTunnelState::kFailed);
  EXPECT_TRUE(platform_.launched().empty());
  EXPECT_TRUE(down());
}

TEST_F(KoanRemoteProfileControllerTest, NoTunnelsHereHoldsDown) {
  Create("box", /*available=*/false);
  controller_->SetHasTabs(true);
  controller_->Reconnect();
  EXPECT_FALSE(status().available);
  EXPECT_EQ(status().tunnel.state, SshTunnelState::kFailed);
  EXPECT_TRUE(platform_.launched().empty());
  EXPECT_TRUE(down());
}

TEST_F(KoanRemoteProfileControllerTest, AnotherUserStoreWriteIsUndone) {
  Create();
  prefs_.SetUserPref(kProxy, ProxyConfigDictionary::CreateDirect());
  EXPECT_TRUE(down());
  prefs_.SetUserPref(kWebRtc, base::Value(blink::kWebRTCIPHandlingDefault));
  EXPECT_EQ(prefs_.GetString(kWebRtc), "disable_non_proxied_udp");
}

// Decision 2: an extension that controlled the proxy before the profile
// became remote loses that control, and the controller says which one.
TEST_F(KoanRemoteProfileControllerTest, AnExtensionsEarlierProxyIsRemoved) {
  prefs_.SetExtensionPref(kProxy, ProxyConfigDictionary::CreateDirect());
  Create();
  EXPECT_FALSE(prefs_.FindPreference(kProxy)->IsExtensionControlled());
  EXPECT_EQ(status().removed_extensions,
            std::vector<RemovedExtension>{Switcher()});
  EXPECT_FALSE(status().blocked_by_extension);
  EXPECT_EQ(status().overridden_by, ProxyOverride::kNone);
  EXPECT_TRUE(down());
  Connect();
  EXPECT_TRUE(status().connected());
  EXPECT_EQ(pref_port(), live_port());
}

// And one that takes control while the profile is remote (it was disabled,
// then enabled again) loses it at once; the tunnel stays up. Each
// extension is recorded once.
TEST_F(KoanRemoteProfileControllerTest, AnExtensionsLaterValueIsRemoved) {
  Create();
  Connect();
  task_environment_.RunUntilIdle();
  ASSERT_EQ(reloads_, 1);
  prefs_.SetExtensionPref(kProxy, ProxyConfigDictionary::CreateDirect());
  prefs_.SetExtensionPref(kWebRtc,
                          base::Value(blink::kWebRTCIPHandlingDefault));
  EXPECT_FALSE(prefs_.FindPreference(kProxy)->IsExtensionControlled());
  EXPECT_FALSE(prefs_.FindPreference(kWebRtc)->IsExtensionControlled());
  EXPECT_EQ(status().removed_extensions,
            std::vector<RemovedExtension>{Switcher()});
  EXPECT_TRUE(status().connected());
  EXPECT_EQ(pref_port(), live_port());
}

// If Koan can't remove the control, the tunnel doesn't run: the profile is
// DOWN, overridden and never connected, until the control is gone.
TEST_F(KoanRemoteProfileControllerTest, ControlKoanCantRemoveKeepsItOff) {
  prefs_.SetExtensionPref(kProxy, ProxyConfigDictionary::CreateDirect());
  Create("box", /*available=*/true, /*can_remove_extensions=*/false);
  EXPECT_TRUE(status().blocked_by_extension);
  EXPECT_EQ(status().overridden_by, ProxyOverride::kExtension);
  EXPECT_TRUE(status().removed_extensions.empty());
  controller_->SetHasTabs(true);
  controller_->Reconnect();
  EXPECT_TRUE(platform_.launched().empty());
  EXPECT_TRUE(down());
  EXPECT_FALSE(status().connected());

  // The extension goes (uninstalled): the tunnel starts for the open tab.
  prefs_.RemoveExtensionPref(kProxy);
  EXPECT_FALSE(status().blocked_by_extension);
  EXPECT_EQ(status().overridden_by, ProxyOverride::kNone);
  ASSERT_EQ(platform_.launched().size(), 1u);
  platform_.set_socks_ready(true);
  platform_.EmitListening();
  EXPECT_TRUE(status().connected());
  EXPECT_EQ(pref_port(), live_port());

  // It comes back while connected: ssh stops and the profile is DOWN.
  prefs_.SetExtensionPref(kProxy, ProxyConfigDictionary::CreateDirect());
  EXPECT_TRUE(status().blocked_by_extension);
  EXPECT_FALSE(platform_.launched().back().alive);
  EXPECT_EQ(status().tunnel.state, SshTunnelState::kStopped);
  EXPECT_TRUE(down());
  EXPECT_FALSE(status().connected());
}

// An extension whose stored value is in effect before it is in the registry
// (it loads later) can't be removed at first: the profile is blocked. Its
// loading changes no pref, so the owner calls Recheck() then, and the
// control goes.
TEST_F(KoanRemoteProfileControllerTest, RecheckRemovesALateExtension) {
  prefs_.SetExtensionPref(kProxy, ProxyConfigDictionary::CreateDirect());
  extension_in_registry_ = false;
  Create();
  controller_->SetHasTabs(true);
  EXPECT_TRUE(status().blocked_by_extension);
  EXPECT_TRUE(platform_.launched().empty());
  EXPECT_TRUE(down());
  controller_->Recheck();
  EXPECT_TRUE(status().blocked_by_extension);
  EXPECT_FALSE(status().connected());

  extension_in_registry_ = true;
  controller_->Recheck();
  EXPECT_FALSE(status().blocked_by_extension);
  EXPECT_EQ(status().removed_extensions,
            std::vector<RemovedExtension>{Switcher()});
  EXPECT_EQ(status().overridden_by, ProxyOverride::kNone);
  ASSERT_EQ(platform_.launched().size(), 1u);
  platform_.set_socks_ready(true);
  platform_.EmitListening();
  EXPECT_TRUE(status().connected());
  EXPECT_EQ(pref_port(), live_port());
}

// An extension's WebRTC value that equals Koan's is no override, but its
// control is removed all the same, or keeps the tunnel off.
TEST_F(KoanRemoteProfileControllerTest, AnExtensionsWebRtcControlCounts) {
  prefs_.SetExtensionPref(
      kWebRtc, base::Value(blink::kWebRTCIPHandlingDisableNonProxiedUdp));
  Create("box", /*available=*/true, /*can_remove_extensions=*/false);
  EXPECT_TRUE(status().blocked_by_extension);
  EXPECT_EQ(status().overridden_by, ProxyOverride::kExtension);
}

// Decided after the run-time test of #826: while a proxy switch overrides
// the profile's proxy, the state is Overridden, no tunnel runs (nothing
// would use it), and the profile is never connected.
TEST_F(KoanRemoteProfileControllerTest, ASwitchKeepsTheTunnelOff) {
  command_line_.AppendSwitchASCII("proxy-server", "http://proxy.example:8080");
  Create();
  EXPECT_EQ(status().overridden_by, ProxyOverride::kCommandLine);
  EXPECT_TRUE(status().overridden());
  controller_->SetHasTabs(true);
  controller_->Reconnect();
  EXPECT_TRUE(platform_.launched().empty());
  EXPECT_NE(status().tunnel.state, SshTunnelState::kConnected);
  EXPECT_FALSE(status().connected());
  EXPECT_TRUE(down());
  task_environment_.RunUntilIdle();
  EXPECT_EQ(reloads_, 0);
}

// A policy can come and go while Koan runs: the tunnel stops when it comes,
// and connects again when it goes.
TEST_F(KoanRemoteProfileControllerTest, APolicyKeepsTheTunnelOffUntilItGoes) {
  Create();
  Connect();
  ASSERT_TRUE(status().connected());
  prefs_.SetManagedPref(kProxy, ProxyConfigDictionary::CreateDirect());
  EXPECT_EQ(status().overridden_by, ProxyOverride::kPolicy);
  EXPECT_EQ(status().tunnel.state, SshTunnelState::kStopped);
  EXPECT_FALSE(platform_.launched().back().alive);
  EXPECT_FALSE(status().connected());
  EXPECT_TRUE(down());
  // Neither a tab nor Reconnect() runs it while overridden.
  controller_->SetHasTabs(true);
  controller_->Reconnect();
  EXPECT_EQ(platform_.launched().size(), 1u);

  prefs_.RemoveManagedPref(kProxy);
  EXPECT_EQ(status().overridden_by, ProxyOverride::kNone);
  ASSERT_EQ(platform_.launched().size(), 2u);
  EXPECT_TRUE(down());
  platform_.EmitListening();
  EXPECT_TRUE(status().connected());
  EXPECT_EQ(pref_port(), live_port());
}

// Defect 2 of the run-time test: at start-up an extension's stored values
// (proxy and WebRTC policy) are in the profile's ExtensionPrefValueMap,
// hidden from the prefs by Koan's extension pref store. Koan removes them at
// once: one line names the extension, no error claims it couldn't, and the
// extension is recorded once.
TEST_F(KoanRemoteProfileControllerTest, AHiddenExtensionValueIsRemovedOnce) {
  hidden_extension_value_ = true;
  base::test::MockLog log;
  EXPECT_CALL(log, Log).Times(testing::AnyNumber());
  EXPECT_CALL(log, Log(logging::LOGGING_ERROR, testing::_, testing::_,
                       testing::_, testing::_))
      .Times(0);
  EXPECT_CALL(log, Log(logging::LOGGING_WARNING, testing::_, testing::_,
                       testing::_, testing::HasSubstr("removed extension")))
      .Times(1);
  log.StartCapturingLogs();
  Create();
  EXPECT_FALSE(hidden_extension_value_);
  EXPECT_EQ(status().removed_extensions,
            std::vector<RemovedExtension>{Switcher()});
  EXPECT_FALSE(status().blocked_by_extension);
  EXPECT_EQ(status().overridden_by, ProxyOverride::kNone);
  Connect();
  EXPECT_TRUE(status().connected());
  log.StopCapturingLogs();
}

// A hidden value Koan can't remove keeps the tunnel off all the same, with
// one error.
TEST_F(KoanRemoteProfileControllerTest, AHiddenValueKoanCantRemoveIsLogged) {
  hidden_extension_value_ = true;
  extension_in_registry_ = false;
  base::test::MockLog log;
  EXPECT_CALL(log, Log).Times(testing::AnyNumber());
  EXPECT_CALL(log, Log(logging::LOGGING_ERROR, testing::_, testing::_,
                       testing::_, testing::HasSubstr("could not remove")))
      .Times(1);
  log.StartCapturingLogs();
  Create();
  controller_->SetHasTabs(true);
  controller_->Recheck();
  EXPECT_TRUE(status().blocked_by_extension);
  EXPECT_EQ(status().overridden_by, ProxyOverride::kExtension);
  EXPECT_TRUE(platform_.launched().empty());
  EXPECT_TRUE(down());
  log.StopCapturingLogs();

  extension_in_registry_ = true;
  controller_->Recheck();
  EXPECT_FALSE(status().blocked_by_extension);
  EXPECT_EQ(platform_.launched().size(), 1u);
}

// An observation of the run-time test: a connection shorter than
// SshTunnel::kStableConnection leaves the backoff as it was, so a drop soon
// after a reconnect can wait up to a minute. The controller's Reconnect()
// (slice 2's button) starts an attempt at once and resets the backoff.
TEST_F(KoanRemoteProfileControllerTest, ReconnectResetsTheBackoff) {
  Create();
  controller_->SetHasTabs(true);
  platform_.Exit(255);
  for (int seconds : {1, 2, 4, 8}) {
    task_environment_.FastForwardBy(base::Seconds(seconds));
    platform_.Exit(255);
  }
  ASSERT_EQ(status().tunnel.failed_attempts, 5);
  task_environment_.FastForwardBy(base::Seconds(16));
  platform_.set_socks_ready(true);
  platform_.EmitListening();
  ASSERT_TRUE(status().connected());
  // It drops after 7 s: the backoff keeps growing.
  task_environment_.FastForwardBy(base::Seconds(7));
  platform_.Exit(255);
  EXPECT_EQ(status().tunnel.state, SshTunnelState::kRetrying);
  EXPECT_EQ(status().tunnel.next_attempt,
            base::TimeTicks::Now() + base::Seconds(32));

  const size_t launches = platform_.launched().size();
  controller_->Reconnect();
  ASSERT_EQ(platform_.launched().size(), launches + 1);
  EXPECT_EQ(status().tunnel.failed_attempts, 0);
  EXPECT_TRUE(down());
  platform_.Exit(255);
  EXPECT_EQ(status().tunnel.next_attempt,
            base::TimeTicks::Now() + SshTunnel::kFirstRetryDelay);
}

// Finding 2 of the second re-check of #826: an override that comes and goes
// leaves a failed tunnel failed, with its reason, until the user's
// Reconnect(); ssh isn't started again by itself.
TEST_F(KoanRemoteProfileControllerTest, AFailedTunnelStaysFailed) {
  Create();
  controller_->SetHasTabs(true);
  platform_.EmitAuthenticated();
  task_environment_.FastForwardBy(SshTunnel::kConfirmTimeout);
  ASSERT_EQ(status().tunnel.state, SshTunnelState::kFailed);
  ASSERT_EQ(status().tunnel.failure, SshFailure::kNotConfirmed);

  prefs_.SetManagedPref(kProxy, ProxyConfigDictionary::CreateDirect());
  EXPECT_TRUE(status().overridden());
  EXPECT_EQ(status().tunnel.state, SshTunnelState::kFailed);
  EXPECT_EQ(status().tunnel.failure, SshFailure::kNotConfirmed);
  prefs_.RemoveManagedPref(kProxy);
  EXPECT_FALSE(status().overridden());
  EXPECT_EQ(status().tunnel.state, SshTunnelState::kFailed);
  EXPECT_EQ(status().tunnel.failure, SshFailure::kNotConfirmed);
  task_environment_.FastForwardBy(base::Minutes(2));
  EXPECT_EQ(platform_.launched().size(), 1u);
  EXPECT_TRUE(down());

  controller_->Reconnect();
  EXPECT_EQ(platform_.launched().size(), 2u);
}

// Finding 3: a policy that comes and goes doesn't start ssh each time. The
// first restart is at once; one soon after the previous waits the tunnel's
// backoff, and a tab doesn't skip the wait. A quiet SshTunnel::
// kStableConnection resets it.
TEST_F(KoanRemoteProfileControllerTest, AFlappingPolicyWaitsTheBackoff) {
  Create();
  Connect();
  auto flap = [&] {
    prefs_.SetManagedPref(kProxy, ProxyConfigDictionary::CreateDirect());
    ASSERT_TRUE(status().overridden());
    prefs_.RemoveManagedPref(kProxy);
    ASSERT_FALSE(status().overridden());
  };
  flap();
  EXPECT_EQ(platform_.launched().size(), 2u);
  for (int seconds : {1, 2, 4}) {
    SCOPED_TRACE(seconds);
    const size_t launches = platform_.launched().size();
    flap();
    controller_->SetHasTabs(true);
    EXPECT_EQ(platform_.launched().size(), launches);
    EXPECT_TRUE(down());
    task_environment_.FastForwardBy(base::Seconds(seconds) -
                                    base::Milliseconds(1));
    EXPECT_EQ(platform_.launched().size(), launches);
    task_environment_.FastForwardBy(base::Milliseconds(1));
    EXPECT_EQ(platform_.launched().size(), launches + 1);
  }
  task_environment_.FastForwardBy(SshTunnel::kStableConnection);
  const size_t launches = platform_.launched().size();
  flap();
  EXPECT_EQ(platform_.launched().size(), launches + 1);
}

// Finding 5: an extension removed at start-up, before it loaded, is recorded
// and logged by its id alone, and gets its name when it loads.
TEST_F(KoanRemoteProfileControllerTest, ANameArrivesWhenTheExtensionLoads) {
  hidden_extension_value_ = true;
  name_unknown_ = true;
  base::test::MockLog log;
  EXPECT_CALL(log, Log).Times(testing::AnyNumber());
  EXPECT_CALL(log,
              Log(logging::LOGGING_WARNING, testing::_, testing::_, testing::_,
                  testing::HasSubstr("removed extension " + Switcher().id +
                                     "'s control")))
      .Times(1);
  log.StartCapturingLogs();
  Create();
  log.StopCapturingLogs();
  ASSERT_EQ(status().removed_extensions.size(), 1u);
  EXPECT_EQ(status().removed_extensions[0].name, "");

  int changes = 0;
  base::CallbackListSubscription subscription =
      controller_->AddStatusChangedCallback(
          base::BindRepeating([](int* count) { ++*count; }, &changes));
  controller_->SetRemovedExtensionName("another", "Other");
  controller_->SetRemovedExtensionName(Switcher().id, "");
  EXPECT_EQ(changes, 0);
  controller_->SetRemovedExtensionName(Switcher().id, Switcher().name);
  EXPECT_EQ(status().removed_extensions,
            std::vector<RemovedExtension>{Switcher()});
  EXPECT_EQ(changes, 1);
  // A known name stays.
  controller_->SetRemovedExtensionName(Switcher().id, "Renamed");
  EXPECT_EQ(status().removed_extensions[0].name, Switcher().name);
}

TEST_F(KoanRemoteProfileControllerTest, IncognitosExtensionValueIsRemoved) {
  Create();
  controller_->AddOffTheRecordPrefs(&otr_prefs_);
  EXPECT_EQ(status().overridden_by, ProxyOverride::kNone);
  otr_prefs_.SetExtensionPref(kProxy, ProxyConfigDictionary::CreateDirect());
  EXPECT_FALSE(otr_prefs_.FindPreference(kProxy)->IsExtensionControlled());
  EXPECT_EQ(status().removed_extensions,
            std::vector<RemovedExtension>{Switcher()});
  EXPECT_EQ(status().overridden_by, ProxyOverride::kNone);
}

TEST_F(KoanRemoteProfileControllerTest, IncognitosExtensionValueIsReported) {
  Create("box", /*available=*/true, /*can_remove_extensions=*/false);
  controller_->AddOffTheRecordPrefs(&otr_prefs_);
  EXPECT_EQ(status().overridden_by, ProxyOverride::kNone);
  otr_prefs_.SetExtensionPref(kProxy, ProxyConfigDictionary::CreateDirect());
  EXPECT_EQ(status().overridden_by, ProxyOverride::kExtension);
  EXPECT_TRUE(status().blocked_by_extension);
  controller_->RemoveOffTheRecordPrefs(&otr_prefs_);
  EXPECT_EQ(status().overridden_by, ProxyOverride::kNone);
  EXPECT_FALSE(status().blocked_by_extension);
}

TEST_F(KoanRemoteProfileControllerTest, StatusChangesAreAnnounced) {
  Create();
  int changes = 0;
  base::CallbackListSubscription subscription =
      controller_->AddStatusChangedCallback(base::BindRepeating(
          [](int* changes) { ++*changes; }, base::Unretained(&changes)));
  Connect();
  EXPECT_GT(changes, 0);
}

// Finding 3: a status callback that reconnects is not dropped. The old
// port is gone from the pref at once, and DOWN holds until the new attempt
// is proved.
TEST_F(KoanRemoteProfileControllerTest, ACallbackThatReconnectsLeavesDown) {
  Create();
  bool reconnected = false;
  base::CallbackListSubscription subscription =
      controller_->AddStatusChangedCallback(base::BindRepeating(
          &KoanRemoteProfileControllerTest::ReconnectOnceConnected,
          base::Unretained(this), base::Unretained(&reconnected)));
  controller_->SetHasTabs(true);
  platform_.set_socks_ready(true);
  platform_.EmitListening();
  ASSERT_TRUE(reconnected);
  ASSERT_EQ(platform_.launched().size(), 2u);
  EXPECT_FALSE(platform_.launched()[0].alive);
  EXPECT_NE(status().tunnel.state, SshTunnelState::kConnected);
  EXPECT_FALSE(status().pref_port.has_value());
  EXPECT_TRUE(down());

  platform_.EmitListening();
  EXPECT_EQ(status().tunnel.state, SshTunnelState::kConnected);
  EXPECT_EQ(pref_port(), live_port());
}

// The same for a callback that changes the host: the old tunnel is stopped
// inside its own notification, never destroyed there, and the pref is DOWN
// until the new host's tunnel is proved.
TEST_F(KoanRemoteProfileControllerTest, ACallbackThatChangesTheHostLeavesDown) {
  Create();
  bool changed = false;
  base::CallbackListSubscription subscription =
      controller_->AddStatusChangedCallback(base::BindRepeating(
          &KoanRemoteProfileControllerTest::ChangeHostOnceConnected,
          base::Unretained(this), base::Unretained(&changed)));
  controller_->SetHasTabs(true);
  platform_.set_socks_ready(true);
  platform_.EmitListening();
  ASSERT_TRUE(changed);
  EXPECT_EQ(status().host, "me@other:2222");
  ASSERT_EQ(platform_.launched().size(), 2u);
  EXPECT_FALSE(platform_.launched()[0].alive);
  EXPECT_EQ(platform_.launched()[1].destination.host, "other");
  EXPECT_FALSE(status().pref_port.has_value());
  EXPECT_TRUE(down());
  // The old tunnel goes in a later task.
  task_environment_.RunUntilIdle();
  EXPECT_TRUE(down());

  platform_.EmitListening();
  EXPECT_EQ(status().tunnel.state, SshTunnelState::kConnected);
  EXPECT_EQ(pref_port(), live_port());
}

// A status callback that reconnects every time it runs would make Update()
// run another pass after every Notify(). The passes are capped: the call
// returns, the profile is DOWN, and the next event starts a fresh Update().
TEST_F(KoanRemoteProfileControllerTest, ACallbackThatAlwaysReconnectsStops) {
  Create();
  Connect();
  ASSERT_EQ(pref_port(), live_port());
  int calls = 0;
  base::CallbackListSubscription subscription =
      controller_->AddStatusChangedCallback(base::BindRepeating(
          [](RemoteProfileController* controller, int* calls) {
            ++*calls;
            controller->Reconnect();
          },
          base::Unretained(controller_.get()), base::Unretained(&calls)));
  controller_->Reconnect();
  EXPECT_GT(calls, 0);
  EXPECT_LE(calls, RemoteProfileController::kMaxUpdatePasses);
  EXPECT_FALSE(status().pref_port.has_value());
  EXPECT_TRUE(down());
  EXPECT_FALSE(status().connected());

  // The next event is a fresh Update(), capped again.
  calls = 0;
  controller_->Reconnect();
  EXPECT_GT(calls, 0);
  EXPECT_LE(calls, RemoteProfileController::kMaxUpdatePasses);
  EXPECT_TRUE(down());
  subscription = {};
  task_environment_.RunUntilIdle();
  EXPECT_TRUE(down());
}

// The prompt UI of this slice never gives ssh an answer to a secret: a
// cancel ends the attempt and kills ssh.
TEST(KoanCancellingSshPromptDelegateTest, RefusesEveryQuestion) {
  base::test::TaskEnvironment task_environment;
  CancellingSshPromptDelegate prompts;
  for (SshPromptKind kind : {SshPromptKind::kSecret, SshPromptKind::kHostKey,
                             SshPromptKind::kConfirm}) {
    base::test::TestFuture<SshPromptReply> reply;
    prompts.ShowSshPrompt(1, "box", Prompt(kind), reply.GetCallback());
    EXPECT_FALSE(reply.IsReady());  // Posted.
    SshPromptReply answer = reply.Take();
    EXPECT_FALSE(answer.accepted);
    EXPECT_TRUE(answer.secret.empty());
    EXPECT_TRUE(EncodeAskpassAnswer(SshPromptKind::kSecret, answer).empty());
  }
  // A notice has no reply.
  prompts.ShowSshPrompt(2, "box", Prompt(SshPromptKind::kNotice),
                        SshPromptReplyCallback());
  task_environment.RunUntilIdle();
}

TEST(KoanCancellingSshPromptDelegateTest, ACancelledPasswordKillsSsh) {
  base::test::TaskEnvironment task_environment;
  TestingPrefServiceSimple prefs;
  RegisterProfilePrefs(prefs.registry());
  ASSERT_TRUE(SetRemoteSsh(prefs, "box"));
  FakeSshTunnelPlatform platform;
  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  RemoteProfileController::Params params;
  params.prefs = &prefs;
  params.platform = &platform;
  params.prompts = std::make_unique<CancellingSshPromptDelegate>();
  params.command_line = &command_line;
  params.system_events = false;
  RemoteProfileController controller(std::move(params));
  controller.SetHasTabs(true);
  platform.EmitPrompt(Prompt(SshPromptKind::kSecret));
  task_environment.RunUntilIdle();
  EXPECT_EQ(controller.status().tunnel.state, SshTunnelState::kFailed);
  EXPECT_EQ(controller.status().tunnel.failure, SshFailure::kCancelled);
  EXPECT_FALSE(platform.launched().back().alive);
  // ssh got no answer at all, so it never sent an empty password.
  EXPECT_TRUE(platform.replies().empty());
  EXPECT_TRUE(WrittenProxyIsDown(prefs));
}

}  // namespace
}  // namespace koan::remote
