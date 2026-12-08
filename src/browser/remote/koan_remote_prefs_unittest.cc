// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_remote_prefs.h"

#include <string>

#include "base/command_line.h"
#include "base/values.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "components/proxy_config/pref_proxy_config_tracker_impl.h"
#include "components/proxy_config/proxy_config_dictionary.h"
#include "components/proxy_config/proxy_config_pref_names.h"
#include "components/proxy_config/proxy_prefs.h"
#include "net/base/host_port_pair.h"
#include "net/base/proxy_server.h"
#include "net/proxy_resolution/proxy_config.h"
#include "net/proxy_resolution/proxy_config_with_annotation.h"
#include "net/proxy_resolution/proxy_info.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/peerconnection/webrtc_ip_handling_policy.h"
#include "url/gurl.h"

namespace koan::remote {
namespace {

constexpr char kProxy[] = "proxy";
constexpr char kWebRtc[] = "webrtc.ip_handling_policy";

// Registers what a profile registers, with upstream's own functions where
// they are reachable without a profile.
void RegisterProfilePrefs(PrefRegistrySimple* registry) {
  RegisterRemoteProfilePrefs(registry);
  PrefProxyConfigTrackerImpl::RegisterProfilePrefs(registry);
  // browser_ui_prefs.cc's registration.
  registry->RegisterStringPref(::prefs::kWebRTCIPHandlingPolicy,
                               blink::kWebRTCIPHandlingDefault);
}

base::DictValue Expected(const std::string& port) {
  base::DictValue expected;
  expected.Set("mode", "fixed_servers");
  expected.Set("server", "socks5://127.0.0.1:" + port);
  expected.Set("bypass_list", "<-loopback>");
  return expected;
}

class KoanRemotePrefsTest : public testing::Test {
 protected:
  KoanRemotePrefsTest() { RegisterProfilePrefs(prefs_.registry()); }

  const base::Value* UserProxy() { return prefs_.GetUserPrefValue(kProxy); }
  const base::Value* UserWebRtc() { return prefs_.GetUserPrefValue(kWebRtc); }

  // The user's own values before the profile became remote.
  void SetUsersValues() {
    prefs_.SetUserPref(kProxy, ProxyConfigDictionary::CreateFixedServers(
                                   "http://proxy.example:8080", "*.corp"));
    prefs_.SetUserPref(
        kWebRtc,
        base::Value(blink::kWebRTCIPHandlingDefaultPublicInterfaceOnly));
  }

  TestingPrefServiceSimple prefs_;
  base::CommandLine command_line_{base::CommandLine::NO_PROGRAM};
};

// The pref names Koan writes are upstream's.
TEST_F(KoanRemotePrefsTest, PrefNamesAreUpstreams) {
  EXPECT_STREQ(proxy_config::prefs::kProxy, kProxy);
  EXPECT_STREQ(::prefs::kWebRTCIPHandlingPolicy, kWebRtc);
  EXPECT_STREQ(blink::kWebRTCIPHandlingDisableNonProxiedUdp,
               "disable_non_proxied_udp");
}

// Rule 1 and 2: one socks5 server on loopback, the bypass list exactly
// "<-loopback>", nothing else; port 0 is DOWN, never an empty server.
TEST_F(KoanRemotePrefsTest, ProxyValueIsOneSocks5ServerAndNothingElse) {
  EXPECT_EQ(RemoteProxyValue(kDownPort), Expected("1"));
  EXPECT_EQ(RemoteProxyValue(0), Expected("1"));
  EXPECT_EQ(RemoteProxyValue(1080), Expected("1080"));
  EXPECT_EQ(RemoteProxyValue(65535), Expected("65535"));

  ProxyConfigDictionary dict(RemoteProxyValue(1080));
  ProxyPrefs::ProxyMode mode;
  ASSERT_TRUE(dict.GetMode(&mode));
  EXPECT_EQ(mode, ProxyPrefs::MODE_FIXED_SERVERS);
  std::string server;
  ASSERT_TRUE(dict.GetProxyServer(&server));
  EXPECT_EQ(server, "socks5://127.0.0.1:1080");
  std::string bypass;
  ASSERT_TRUE(dict.GetBypassList(&bypass));
  EXPECT_EQ(bypass, "<-loopback>");
  std::string pac_url;
  EXPECT_FALSE(dict.GetPacUrl(&pac_url));
}

// The behaviour the design rests on (the issue's source checks, A3): with
// that value, loopback, *.localhost and every other host go to the SOCKS5
// proxy, none direct.
TEST_F(KoanRemotePrefsTest, LocalhostAndEverythingElseGoThroughTheProxy) {
  for (uint16_t port : {kDownPort, static_cast<uint16_t>(1080)}) {
    net::ProxyConfigWithAnnotation config;
    ASSERT_TRUE(PrefProxyConfigTrackerImpl::PrefConfigToNetConfig(
        ProxyConfigDictionary(RemoteProxyValue(port)), &config));
    for (const char* url :
         {"http://localhost:3000/", "http://127.0.0.1:8080/",
          "http://app.localhost/", "http://[::1]:5173/", "http://169.254.1.1/",
          "https://example.com/", "ws://localhost:3000/"}) {
      SCOPED_TRACE(url);
      net::ProxyInfo info;
      config.value().proxy_rules().Apply(GURL(url), &info);
      ASSERT_FALSE(info.is_empty());
      EXPECT_FALSE(info.is_direct());
      ASSERT_TRUE(info.proxy_chain().is_single_proxy());
      EXPECT_EQ(info.proxy_chain().First().scheme(),
                net::ProxyServer::SCHEME_SOCKS5);
      EXPECT_EQ(info.proxy_chain().First().host_port_pair(),
                net::HostPortPair("127.0.0.1", port));
    }
  }
}

TEST_F(KoanRemotePrefsTest, NotRemoteLeavesThePrefsAlone) {
  ApplyRemotePrefsAtLoad(prefs_);
  EXPECT_FALSE(IsRemote(prefs_));
  EXPECT_FALSE(UserProxy());
  EXPECT_FALSE(UserWebRtc());
  EXPECT_FALSE(prefs_.HasPrefPath(kRemoteSavedPref));
}

TEST_F(KoanRemotePrefsTest, SettingTakesOnlyAnSshDestination) {
  EXPECT_TRUE(SetRemoteSsh(prefs_, "  me@203.0.113.5:2222 "));
  EXPECT_TRUE(IsRemote(prefs_));
  EXPECT_EQ(GetRemoteSshText(prefs_), "me@203.0.113.5:2222");
  EXPECT_TRUE(SetRemoteSsh(prefs_, "box"));
  EXPECT_EQ(GetRemoteSshText(prefs_), "box");
  for (const char* bad :
       {"", "  ", "-oProxyCommand=sh", "a b", "box;rm", "ssh://box"}) {
    SCOPED_TRACE(bad);
    EXPECT_FALSE(SetRemoteSsh(prefs_, bad));
    EXPECT_EQ(GetRemoteSshText(prefs_), "box");
  }
  ClearRemote(prefs_);
  EXPECT_FALSE(IsRemote(prefs_));
}

// Fail closed: any non-empty setting is remote, even one Koan can't use.
TEST_F(KoanRemotePrefsTest, UnusableSettingIsStillRemote) {
  base::DictValue setting;
  setting.Set(kRemoteSshKey, "-oProxyCommand=sh");
  prefs_.SetUserPref(kRemotePref, std::move(setting));
  EXPECT_TRUE(IsRemote(prefs_));
  ApplyRemotePrefsAtLoad(prefs_);
  EXPECT_EQ(WrittenProxyPort(prefs_), kDownPort);

  base::DictValue other;
  other.Set("server", "socks5://x");
  prefs_.SetUserPref(kRemotePref, std::move(other));
  EXPECT_TRUE(IsRemote(prefs_));
  EXPECT_EQ(GetRemoteSshText(prefs_), "");
}

TEST_F(KoanRemotePrefsTest, WritesDownThenTheLivePort) {
  ASSERT_TRUE(SetRemoteSsh(prefs_, "box"));
  WriteRemoteProxy(prefs_, std::nullopt);
  ASSERT_TRUE(UserProxy());
  EXPECT_EQ(*UserProxy(), base::Value(Expected("1")));
  EXPECT_EQ(WrittenProxyPort(prefs_), kDownPort);
  EXPECT_EQ(prefs_.GetString(kWebRtc), "disable_non_proxied_udp");

  WriteRemoteProxy(prefs_, 40123);
  EXPECT_EQ(*UserProxy(), base::Value(Expected("40123")));
  EXPECT_EQ(WrittenProxyPort(prefs_), 40123);

  WriteRemoteProxy(prefs_, 0);
  EXPECT_EQ(WrittenProxyPort(prefs_), kDownPort);
  EXPECT_EQ(prefs_.GetString(kWebRtc), "disable_non_proxied_udp");
}

// Rule 4: a live port in the file (a crash, a power loss) is DOWN again
// before anything reads it.
TEST_F(KoanRemotePrefsTest, LoadPutsALivePortBackToDown) {
  ASSERT_TRUE(SetRemoteSsh(prefs_, "box"));
  WriteRemoteProxy(prefs_, 40123);
  ASSERT_EQ(WrittenProxyPort(prefs_), 40123);
  ApplyRemotePrefsAtLoad(prefs_);
  EXPECT_EQ(WrittenProxyPort(prefs_), kDownPort);
  EXPECT_EQ(prefs_.GetString(kWebRtc), "disable_non_proxied_udp");
}

TEST_F(KoanRemotePrefsTest, LoadOnInitializedPrefsAppliesAtOnce) {
  ASSERT_TRUE(SetRemoteSsh(prefs_, "box"));
  WriteRemoteProxy(prefs_, 40123);
  ApplyRemotePrefsWhenLoaded(&prefs_);
  EXPECT_EQ(WrittenProxyPort(prefs_), kDownPort);
}

TEST_F(KoanRemotePrefsTest, RemovingTheSettingRestoresTheUsersValues) {
  SetUsersValues();
  const base::Value users_proxy = UserProxy()->Clone();
  ASSERT_TRUE(SetRemoteSsh(prefs_, "box"));
  WriteRemoteProxy(prefs_, std::nullopt);
  WriteRemoteProxy(prefs_, 40123);
  WriteRemoteProxy(prefs_, std::nullopt);
  EXPECT_EQ(WrittenProxyPort(prefs_), kDownPort);

  ClearRemote(prefs_);
  RestoreProxyPrefs(prefs_);
  ASSERT_TRUE(UserProxy());
  EXPECT_EQ(*UserProxy(), users_proxy);
  EXPECT_EQ(prefs_.GetString(kWebRtc),
            blink::kWebRTCIPHandlingDefaultPublicInterfaceOnly);
  EXPECT_FALSE(prefs_.HasPrefPath(kRemoteSavedPref));
}

TEST_F(KoanRemotePrefsTest, RemovingTheSettingClearsWhatKoanSet) {
  ASSERT_TRUE(SetRemoteSsh(prefs_, "box"));
  WriteRemoteProxy(prefs_, 40123);
  ClearRemote(prefs_);
  RestoreProxyPrefs(prefs_);
  EXPECT_FALSE(UserProxy());
  EXPECT_FALSE(UserWebRtc());
  EXPECT_FALSE(prefs_.HasPrefPath(kRemoteSavedPref));
  // Nothing saved: nothing to do.
  RestoreProxyPrefs(prefs_);
  EXPECT_FALSE(UserProxy());
}

// A setting removed while Koan wasn't running to see it (or a run that
// crashed between the two writes) is restored at the next load.
TEST_F(KoanRemotePrefsTest, LoadRestoresWhenTheSettingIsGone) {
  SetUsersValues();
  const base::Value users_proxy = UserProxy()->Clone();
  ASSERT_TRUE(SetRemoteSsh(prefs_, "box"));
  WriteRemoteProxy(prefs_, std::nullopt);
  ClearRemote(prefs_);
  ApplyRemotePrefsAtLoad(prefs_);
  ASSERT_TRUE(UserProxy());
  EXPECT_EQ(*UserProxy(), users_proxy);
  EXPECT_FALSE(prefs_.HasPrefPath(kRemoteSavedPref));
}

// A DOWN or live value of Koan's own is never saved as the user's: restoring
// it would leave the profile on a dead port.
TEST_F(KoanRemotePrefsTest, KoansOwnValueIsNotSavedAsTheUsers) {
  prefs_.SetUserPref(kProxy, RemoteProxyValue(40123));
  ASSERT_TRUE(SetRemoteSsh(prefs_, "box"));
  WriteRemoteProxy(prefs_, std::nullopt);
  ClearRemote(prefs_);
  RestoreProxyPrefs(prefs_);
  EXPECT_FALSE(UserProxy());
}

TEST_F(KoanRemotePrefsTest, WrittenPortIsOnlyKoansExactValue) {
  EXPECT_FALSE(WrittenProxyPort(prefs_));
  prefs_.SetUserPref(kProxy, ProxyConfigDictionary::CreateFixedServers(
                                 "socks5://127.0.0.1:1080", ""));
  EXPECT_FALSE(WrittenProxyPort(prefs_));
  prefs_.SetUserPref(kProxy, ProxyConfigDictionary::CreateFixedServers(
                                 "socks5://127.0.0.1:1080", "<-loopback>;x"));
  EXPECT_FALSE(WrittenProxyPort(prefs_));
  prefs_.SetUserPref(kProxy, ProxyConfigDictionary::CreateFixedServers(
                                 "socks5://127.0.0.1:0", "<-loopback>"));
  EXPECT_FALSE(WrittenProxyPort(prefs_));
  prefs_.SetUserPref(kProxy, ProxyConfigDictionary::CreateDirect());
  EXPECT_FALSE(WrittenProxyPort(prefs_));
  prefs_.SetUserPref(kProxy, RemoteProxyValue(1080));
  EXPECT_EQ(WrittenProxyPort(prefs_), 1080);
}

TEST_F(KoanRemotePrefsTest, NothingOverridesKoansOwnValues) {
  ASSERT_TRUE(SetRemoteSsh(prefs_, "box"));
  // Before Koan writes, the defaults rule: no override either.
  EXPECT_EQ(FindProxyOverride(prefs_, command_line_), ProxyOverride::kNone);
  WriteRemoteProxy(prefs_, std::nullopt);
  EXPECT_EQ(FindProxyOverride(prefs_, command_line_), ProxyOverride::kNone);
  // A recommended policy ranks below the user store.
  prefs_.SetRecommendedPref(kProxy, ProxyConfigDictionary::CreateDirect());
  EXPECT_EQ(FindProxyOverride(prefs_, command_line_), ProxyOverride::kNone);
}

TEST_F(KoanRemotePrefsTest, AnExtensionsProxyIsAnOverride) {
  WriteRemoteProxy(prefs_, std::nullopt);
  prefs_.SetExtensionPref(kProxy, ProxyConfigDictionary::CreateDirect());
  EXPECT_EQ(FindProxyOverride(prefs_, command_line_),
            ProxyOverride::kExtension);
  prefs_.RemoveExtensionPref(kProxy);
  prefs_.SetExtensionPref(kWebRtc,
                          base::Value(blink::kWebRTCIPHandlingDefault));
  EXPECT_EQ(FindProxyOverride(prefs_, command_line_),
            ProxyOverride::kExtension);
}

TEST_F(KoanRemotePrefsTest, APolicyIsAnOverride) {
  WriteRemoteProxy(prefs_, std::nullopt);
  prefs_.SetManagedPref(kProxy, ProxyConfigDictionary::CreateSystem());
  EXPECT_EQ(FindProxyOverride(prefs_, command_line_), ProxyOverride::kPolicy);
  prefs_.RemoveManagedPref(kProxy);
  EXPECT_EQ(FindProxyOverride(prefs_, command_line_), ProxyOverride::kNone);

  // A policy that asks for what Koan asks for is no override.
  prefs_.SetManagedPref(
      kWebRtc, base::Value(blink::kWebRTCIPHandlingDisableNonProxiedUdp));
  EXPECT_EQ(FindProxyOverride(prefs_, command_line_), ProxyOverride::kNone);
  prefs_.SetManagedPref(kWebRtc, base::Value(blink::kWebRTCIPHandlingDefault));
  EXPECT_EQ(FindProxyOverride(prefs_, command_line_), ProxyOverride::kPolicy);
}

TEST_F(KoanRemotePrefsTest, OverrideRulesAreAnOverride) {
  WriteRemoteProxy(prefs_, std::nullopt);
  base::ListValue rules;
  rules.Append(base::DictValue());
  prefs_.SetManagedPref(proxy_config::prefs::kProxyOverrideRules,
                        std::move(rules));
  EXPECT_EQ(FindProxyOverride(prefs_, command_line_),
            ProxyOverride::kOverrideRules);
}

TEST_F(KoanRemotePrefsTest, ProxySwitchesAreAnOverride) {
  WriteRemoteProxy(prefs_, std::nullopt);
  for (const char* proxy_switch :
       {switches::kProxyServer, switches::kNoProxyServer,
        switches::kProxyPacUrl, switches::kProxyAutoDetect,
        switches::kProxyBypassList}) {
    SCOPED_TRACE(proxy_switch);
    base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
    command_line.AppendSwitch(proxy_switch);
    EXPECT_EQ(FindProxyOverride(prefs_, command_line),
              ProxyOverride::kCommandLine);
  }
}

TEST_F(KoanRemotePrefsTest, OverrideNames) {
  EXPECT_EQ(ProxyOverrideName(ProxyOverride::kNone), "");
  EXPECT_EQ(ProxyOverrideName(ProxyOverride::kPolicy), "policy");
  EXPECT_EQ(ProxyOverrideName(ProxyOverride::kExtension), "extension");
  EXPECT_EQ(ProxyOverrideName(ProxyOverride::kCommandLine), "command line");
  EXPECT_EQ(ProxyOverrideName(ProxyOverride::kOverrideRules), "override rules");
}

}  // namespace
}  // namespace koan::remote
