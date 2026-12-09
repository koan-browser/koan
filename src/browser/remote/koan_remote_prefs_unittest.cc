// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_remote_prefs.h"

#include <array>
#include <memory>
#include <optional>
#include <string>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/memory/scoped_refptr.h"
#include "base/test/gtest_util.h"
#include "base/test/scoped_command_line.h"
#include "base/values.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/pref_service_factory.h"
#include "components/prefs/testing_pref_service.h"
#include "components/prefs/testing_pref_store.h"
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

base::DictValue ExpectedServer(const std::string& server) {
  base::DictValue expected;
  expected.Set("mode", "fixed_servers");
  expected.Set("server", server);
  expected.Set("bypass_list", "<-loopback>");
  return expected;
}

base::DictValue Expected(const std::string& port) {
  return ExpectedServer("socks5://127.0.0.1:" + port);
}

base::DictValue ExpectedDown() {
  return ExpectedServer("koan-tunnel-down://no-tunnel");
}

// The URLs a remote profile must never load directly.
constexpr auto kUrls = std::to_array<const char*>(
    {"http://localhost:3000/", "http://127.0.0.1:8080/",
     "http://app.localhost/", "http://[::1]:5173/", "http://169.254.1.1/",
     "https://example.com/", "ws://localhost:3000/"});

// What the profile's network contexts make of `value`: the same conversion
// PrefProxyConfigTrackerImpl::ReadPrefConfig() does.
net::ProxyConfigWithAnnotation NetConfig(base::DictValue value) {
  net::ProxyConfigWithAnnotation config;
  EXPECT_TRUE(PrefProxyConfigTrackerImpl::PrefConfigToNetConfig(
      ProxyConfigDictionary(std::move(value)), &config));
  return config;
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
// "<-loopback>", nothing else; no port and port 0 are DOWN, never an empty
// server.
TEST_F(KoanRemotePrefsTest, ProxyValueIsOneSocks5ServerAndNothingElse) {
  EXPECT_EQ(RemoteProxyValue(std::nullopt), ExpectedDown());
  EXPECT_EQ(RemoteProxyValue(0), ExpectedDown());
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

// DOWN is fixed_servers with a non-empty server, never direct, and names no
// port.
TEST_F(KoanRemotePrefsTest, DownIsFixedServersWithNoPort) {
  EXPECT_STREQ(kDownServer, "koan-tunnel-down://no-tunnel");
  ProxyConfigDictionary dict(RemoteProxyValue(std::nullopt));
  ProxyPrefs::ProxyMode mode;
  ASSERT_TRUE(dict.GetMode(&mode));
  EXPECT_EQ(mode, ProxyPrefs::MODE_FIXED_SERVERS);
  std::string server;
  ASSERT_TRUE(dict.GetProxyServer(&server));
  EXPECT_FALSE(server.empty());
  EXPECT_EQ(server.find_first_of("0123456789"), std::string::npos);
  std::string bypass;
  ASSERT_TRUE(dict.GetBypassList(&bypass));
  EXPECT_EQ(bypass, "<-loopback>");
}

// The behaviour DOWN rests on (decision 2 of the PR's review, 159): through
// the net code the browser uses, DOWN is a proxy list with no proxy in it,
// which is not empty() rules (empty rules mean direct), so every URL,
// loopback included, gets an empty ProxyInfo: no proxy and not direct.
// net::HttpStreamFactory::JobController fails such a request with
// ERR_NO_SUPPORTED_PROXIES; a browser test must pin that end to end.
TEST_F(KoanRemotePrefsTest, DownIsAProxyListWithNoProxy) {
  const net::ProxyConfigWithAnnotation config =
      NetConfig(RemoteProxyValue(std::nullopt));
  const net::ProxyConfig::ProxyRules& rules = config.value().proxy_rules();
  EXPECT_FALSE(config.value().HasAutomaticSettings());
  EXPECT_EQ(rules.type, net::ProxyConfig::ProxyRules::Type::PROXY_LIST);
  EXPECT_FALSE(rules.empty());
  EXPECT_TRUE(rules.single_proxies.IsEmpty());
  for (const char* url : kUrls) {
    SCOPED_TRACE(url);
    net::ProxyInfo info;
    rules.Apply(GURL(url), &info);
    EXPECT_TRUE(info.is_empty());
    EXPECT_FALSE(info.is_direct());
  }
}

// The behaviour the design rests on (the issue's source checks, A3): with
// that value, loopback, *.localhost and every other host go to the SOCKS5
// proxy, none direct.
TEST_F(KoanRemotePrefsTest, LocalhostAndEverythingElseGoThroughTheProxy) {
  for (uint16_t port : {uint16_t{1080}, uint16_t{40123}}) {
    const net::ProxyConfigWithAnnotation config =
        NetConfig(RemoteProxyValue(port));
    for (const char* url : kUrls) {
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
  EXPECT_TRUE(WrittenProxyIsDown(prefs_));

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
  EXPECT_EQ(*UserProxy(), base::Value(ExpectedDown()));
  EXPECT_TRUE(WrittenProxyIsDown(prefs_));
  EXPECT_FALSE(WrittenProxyPort(prefs_));
  EXPECT_EQ(prefs_.GetString(kWebRtc), "disable_non_proxied_udp");

  WriteRemoteProxy(prefs_, 40123);
  EXPECT_EQ(*UserProxy(), base::Value(Expected("40123")));
  EXPECT_EQ(WrittenProxyPort(prefs_), 40123);
  EXPECT_FALSE(WrittenProxyIsDown(prefs_));

  WriteRemoteProxy(prefs_, 0);
  EXPECT_TRUE(WrittenProxyIsDown(prefs_));
  EXPECT_EQ(prefs_.GetString(kWebRtc), "disable_non_proxied_udp");
}

// Rule 4: a live port in the file (a crash, a power loss) is DOWN again
// before anything reads it.
TEST_F(KoanRemotePrefsTest, LoadPutsALivePortBackToDown) {
  ASSERT_TRUE(SetRemoteSsh(prefs_, "box"));
  WriteRemoteProxy(prefs_, 40123);
  ASSERT_EQ(WrittenProxyPort(prefs_), 40123);
  ApplyRemotePrefsAtLoad(prefs_);
  EXPECT_TRUE(WrittenProxyIsDown(prefs_));
  EXPECT_EQ(prefs_.GetString(kWebRtc), "disable_non_proxied_udp");
}

TEST_F(KoanRemotePrefsTest, LoadOnInitializedPrefsAppliesAtOnce) {
  ASSERT_TRUE(SetRemoteSsh(prefs_, "box"));
  WriteRemoteProxy(prefs_, 40123);
  ApplyRemotePrefsWhenLoaded(&prefs_);
  EXPECT_TRUE(WrittenProxyIsDown(prefs_));
}

// The branch the "DOWN before the first read" promise lives in: prefs that
// load asynchronously, as a profile's do. Koan's init observer is added
// first (CreateProfilePrefService()), so an init observer added after it, as
// ProfileImpl::OnPrefsLoaded() is, already reads DOWN.
TEST_F(KoanRemotePrefsTest, LoadingPrefsAreDownBeforeTheNextInitObserver) {
  auto store = base::MakeRefCounted<TestingPrefStore>();
  store->SetBlockAsyncRead(true);
  base::DictValue setting;
  setting.Set(kRemoteSshKey, "box");
  store->SetValue(kRemotePref, base::Value(std::move(setting)), 0);
  store->SetValue(kProxy, base::Value(RemoteProxyValue(40123)), 0);
  auto registry = base::MakeRefCounted<PrefRegistrySimple>();
  RegisterProfilePrefs(registry.get());
  PrefServiceFactory factory;
  factory.set_user_prefs(store);
  factory.set_async(true);
  std::unique_ptr<PrefService> prefs = factory.Create(registry);
  ASSERT_EQ(prefs->GetInitializationStatus(),
            PrefService::INITIALIZATION_STATUS_WAITING);

  ApplyRemotePrefsWhenLoaded(prefs.get());
  // Nothing is read or written before the prefs have loaded.
  const base::Value* stored = nullptr;
  ASSERT_TRUE(store->GetValue(kProxy, &stored));
  EXPECT_EQ(*stored, base::Value(Expected("40123")));

  std::optional<base::Value> seen;
  prefs->AddPrefInitObserver(
      base::BindOnce([](PrefService* loaded, std::optional<base::Value>* seen,
                        bool) { *seen = loaded->GetValue(kProxy).Clone(); },
                     base::Unretained(prefs.get()), base::Unretained(&seen)));
  store->SetBlockAsyncRead(false);
  ASSERT_TRUE(seen);
  EXPECT_EQ(*seen, base::Value(ExpectedDown()));
  EXPECT_EQ(prefs->GetString(kWebRtc), "disable_non_proxied_udp");
}

// A rebase that loses one of the registrations must not leave a remote
// profile direct in silence.
TEST_F(KoanRemotePrefsTest, AMissingRegistrationIsACheck) {
  TestingPrefServiceSimple bare;
  RegisterRemoteProfilePrefs(bare.registry());
  EXPECT_CHECK_DEATH(ApplyRemotePrefsAtLoad(bare));
}

TEST_F(KoanRemotePrefsTest, RemovingTheSettingRestoresTheUsersValues) {
  SetUsersValues();
  const base::Value users_proxy = UserProxy()->Clone();
  ASSERT_TRUE(SetRemoteSsh(prefs_, "box"));
  WriteRemoteProxy(prefs_, std::nullopt);
  WriteRemoteProxy(prefs_, 40123);
  WriteRemoteProxy(prefs_, std::nullopt);
  EXPECT_TRUE(WrittenProxyIsDown(prefs_));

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
// it would leave the profile on DOWN or a dead port.
TEST_F(KoanRemotePrefsTest, KoansOwnValueIsNotSavedAsTheUsers) {
  for (std::optional<uint16_t> port :
       {std::optional<uint16_t>(40123), std::optional<uint16_t>()}) {
    prefs_.SetUserPref(kProxy, RemoteProxyValue(port));
    ASSERT_TRUE(SetRemoteSsh(prefs_, "box"));
    WriteRemoteProxy(prefs_, std::nullopt);
    ClearRemote(prefs_);
    RestoreProxyPrefs(prefs_);
    EXPECT_FALSE(UserProxy());
  }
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
  EXPECT_FALSE(WrittenProxyIsDown(prefs_));
  prefs_.SetUserPref(kProxy, RemoteProxyValue(1080));
  EXPECT_EQ(WrittenProxyPort(prefs_), 1080);
  EXPECT_FALSE(WrittenProxyIsDown(prefs_));
  prefs_.SetUserPref(
      kProxy, ProxyConfigDictionary::CreateFixedServers(kDownServer, ""));
  EXPECT_FALSE(WrittenProxyIsDown(prefs_));
  prefs_.SetUserPref(kProxy, RemoteProxyValue(std::nullopt));
  EXPECT_TRUE(WrittenProxyIsDown(prefs_));
  EXPECT_FALSE(WrittenProxyPort(prefs_));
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

TEST_F(KoanRemotePrefsTest, ExtensionControlOfAnyRemotePrefIsFound) {
  EXPECT_FALSE(ExtensionControlsRemotePrefs(prefs_));
  WriteRemoteProxy(prefs_, std::nullopt);
  EXPECT_FALSE(ExtensionControlsRemotePrefs(prefs_));
  for (const char* path : ExtensionBlockedRemotePrefs()) {
    SCOPED_TRACE(path);
    base::Value value = prefs_.FindPreference(path)->GetValue()->Clone();
    prefs_.SetExtensionPref(path, std::move(value));
    EXPECT_TRUE(ExtensionControlsRemotePrefs(prefs_));
    prefs_.RemoveExtensionPref(path);
    EXPECT_FALSE(ExtensionControlsRemotePrefs(prefs_));
  }
  // A policy above the extension: the extension's value is not the
  // effective one.
  prefs_.SetExtensionPref(kProxy, ProxyConfigDictionary::CreateDirect());
  prefs_.SetManagedPref(kProxy, ProxyConfigDictionary::CreateSystem());
  EXPECT_FALSE(ExtensionControlsRemotePrefs(prefs_));
}

TEST_F(KoanRemotePrefsTest, ExtensionBlockedRemotePrefsAreUpstreams) {
  const auto paths = ExtensionBlockedRemotePrefs();
  EXPECT_STREQ(paths[0], proxy_config::prefs::kProxy);
  EXPECT_STREQ(paths[1], ::prefs::kWebRTCIPHandlingPolicy);
  EXPECT_STREQ(paths[2], proxy_config::prefs::kProxyOverrideRules);
}

// The rule of Koan's extension transformers: no extension sets the proxy or
// WebRTC policy of a remote profile (its Incognito passes the original
// profile's prefs here).
TEST_F(KoanRemotePrefsTest, ExtensionsMayNotChangeARemoteProfilesProxy) {
  EXPECT_TRUE(ExtensionsMayChangeProxyPrefs(nullptr));
  EXPECT_TRUE(ExtensionsMayChangeProxyPrefs(&prefs_));
  ASSERT_TRUE(SetRemoteSsh(prefs_, "box"));
  EXPECT_FALSE(ExtensionsMayChangeProxyPrefs(&prefs_));
  // Fail closed: a setting Koan can't use is still remote.
  base::DictValue unusable;
  unusable.Set(kRemoteSshKey, "-oProxyCommand=sh");
  prefs_.SetUserPref(kRemotePref, std::move(unusable));
  EXPECT_FALSE(ExtensionsMayChangeProxyPrefs(&prefs_));
  ClearRemote(prefs_);
  EXPECT_TRUE(ExtensionsMayChangeProxyPrefs(&prefs_));
  // A PrefService without the setting isn't a profile's.
  TestingPrefServiceSimple other;
  EXPECT_TRUE(ExtensionsMayChangeProxyPrefs(&other));
}

TEST_F(KoanRemotePrefsTest, BlockedRemotePrefsAreKnownByName) {
  for (const char* path : ExtensionBlockedRemotePrefs()) {
    EXPECT_TRUE(IsExtensionBlockedRemotePref(path)) << path;
  }
  EXPECT_FALSE(IsExtensionBlockedRemotePref("proxy.mode"));
  EXPECT_FALSE(IsExtensionBlockedRemotePref("webrtc.ip_handling_url"));
  EXPECT_FALSE(IsExtensionBlockedRemotePref(""));
}

// The rule of Koan's extension pref store (defect 1 of the run-time test of
// #826): a remote profile's PrefService, and its Incognito's, never hold an
// extension's proxy, WebRTC policy or override rules, from the first value.
// Where Koan can't tell yet, it hides them.
TEST_F(KoanRemotePrefsTest, ExtensionProxyValuesAreHiddenFromARemoteProfile) {
  EXPECT_TRUE(HidesExtensionProxyValues(nullptr));
  EXPECT_FALSE(HidesExtensionProxyValues(&prefs_));
  ASSERT_TRUE(SetRemoteSsh(prefs_, "box"));
  EXPECT_TRUE(HidesExtensionProxyValues(&prefs_));
  base::DictValue unusable;
  unusable.Set(kRemoteSshKey, "-oProxyCommand=sh");
  prefs_.SetUserPref(kRemotePref, std::move(unusable));
  EXPECT_TRUE(HidesExtensionProxyValues(&prefs_));
  ClearRemote(prefs_);
  EXPECT_FALSE(HidesExtensionProxyValues(&prefs_));
  // A PrefService without the setting isn't a profile's.
  TestingPrefServiceSimple other;
  EXPECT_FALSE(HidesExtensionProxyValues(&other));
}

// Prefs still loading can't say whether the profile is remote: hidden until
// they have loaded, then the setting decides.
TEST_F(KoanRemotePrefsTest, ExtensionProxyValuesAreHiddenWhilePrefsLoad) {
  auto store = base::MakeRefCounted<TestingPrefStore>();
  store->SetBlockAsyncRead(true);
  auto registry = base::MakeRefCounted<PrefRegistrySimple>();
  RegisterProfilePrefs(registry.get());
  PrefServiceFactory factory;
  factory.set_user_prefs(store);
  factory.set_async(true);
  std::unique_ptr<PrefService> prefs = factory.Create(registry);
  ASSERT_EQ(prefs->GetInitializationStatus(),
            PrefService::INITIALIZATION_STATUS_WAITING);
  EXPECT_TRUE(HidesExtensionProxyValues(prefs.get()));
  store->SetBlockAsyncRead(false);
  EXPECT_FALSE(HidesExtensionProxyValues(prefs.get()));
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
  prefs_.RemoveManagedPref(proxy_config::prefs::kProxyOverrideRules);

  // proxyOverrideRulesPrivate stores them as an extension's value.
  base::ListValue extension_rules;
  extension_rules.Append(base::DictValue());
  prefs_.SetExtensionPref(proxy_config::prefs::kProxyOverrideRules,
                          std::move(extension_rules));
  EXPECT_EQ(FindProxyOverride(prefs_, command_line_),
            ProxyOverride::kExtension);
}

TEST_F(KoanRemotePrefsTest, ProxySwitchesAreAnOverride) {
  WriteRemoteProxy(prefs_, std::nullopt);
  for (const char* proxy_switch :
       {switches::kProxyServer, switches::kNoProxyServer,
        switches::kProxyPacUrl, switches::kProxyAutoDetect}) {
    SCOPED_TRACE(proxy_switch);
    base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
    command_line.AppendSwitch(proxy_switch);
    EXPECT_EQ(FindProxyOverride(prefs_, command_line),
              ProxyOverride::kCommandLine);
  }
}

// Upstream reads --proxy-bypass-list only with --proxy-server
// (ChromeCommandLinePrefStore::ApplyProxyMode()).
TEST_F(KoanRemotePrefsTest, ABypassListAloneIsNoOverride) {
  WriteRemoteProxy(prefs_, std::nullopt);
  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  command_line.AppendSwitchASCII(switches::kProxyBypassList, "*.corp");
  EXPECT_EQ(FindProxyOverride(prefs_, command_line), ProxyOverride::kNone);
  command_line.AppendSwitchASCII(switches::kProxyServer, "direct://");
  EXPECT_EQ(FindProxyOverride(prefs_, command_line),
            ProxyOverride::kCommandLine);
}

RemoteProfileSwitch ReadSwitch(base::CommandLine::StringVector argv) {
  argv.insert(argv.begin(), "koan");
  return ReadRemoteProfileSwitch(base::CommandLine(argv));
}

TEST(KoanRemoteProfileSwitchTest, TheValueOnlySets) {
  using Action = RemoteProfileSwitch::Action;
  EXPECT_EQ(ReadSwitch({}).action, Action::kNone);
  EXPECT_EQ(ReadSwitch({"--profile-directory=Default"}).action, Action::kNone);

  RemoteProfileSwitch set = ReadSwitch({"--koan-remote-profile=me@box:2222"});
  EXPECT_EQ(set.action, Action::kSet);
  EXPECT_EQ(set.destination, "me@box:2222");
  // UTF-8, not ASCII: the value reaches SetRemoteSsh(), which decides.
  set =
      ReadSwitch({"--koan-remote-profile=b\xC3\xBC"
                  "cher"});
  EXPECT_EQ(set.action, Action::kSet);
  EXPECT_EQ(set.destination,
            "b\xC3\xBC"
            "cher");

  // An empty or missing value, or one that isn't UTF-8, changes nothing:
  // base::CommandLine stores "=" with nothing after it as no value at all.
  EXPECT_EQ(ReadSwitch({"--koan-remote-profile="}).action, Action::kIgnore);
  EXPECT_EQ(ReadSwitch({"-koan-remote-profile="}).action, Action::kIgnore);
  EXPECT_EQ(ReadSwitch({"--koan-remote-profile"}).action, Action::kIgnore);
  EXPECT_EQ(ReadSwitch({"--koan-remote-profile=\xFF\xFE"}).action,
            Action::kIgnore);
  // After "--" nothing is a switch.
  EXPECT_EQ(ReadSwitch({"--", "--koan-remote-profile=me@box"}).action,
            Action::kNone);
}

TEST(KoanRemoteProfileSwitchTest, OnlyTheClearSwitchClears) {
  using Action = RemoteProfileSwitch::Action;
  EXPECT_EQ(ReadSwitch({"--koan-clear-remote-profile"}).action, Action::kClear);
  // Any value is ignored.
  EXPECT_EQ(ReadSwitch({"--koan-clear-remote-profile=me@box"}).action,
            Action::kClear);
  // Clear wins over set, whatever the order.
  EXPECT_EQ(ReadSwitch(
                {"--koan-remote-profile=me@box", "--koan-clear-remote-profile"})
                .action,
            Action::kClear);
  EXPECT_EQ(ReadSwitch(
                {"--koan-clear-remote-profile", "--koan-remote-profile=me@box"})
                .action,
            Action::kClear);
  EXPECT_EQ(ReadSwitch({"--", "--koan-clear-remote-profile"}).action,
            Action::kNone);
}

// The switches are for the profile the run starts with: the one
// --profile-directory names, else Local State's last used, as upstream picks
// it at 159 (profiles::GetLastUsedProfileBaseName()).
TEST(KoanRemoteProfileSwitchTest, TheTargetIsTheStartupProfile) {
  const base::FilePath default_profile(FILE_PATH_LITERAL("/data/Default"));
  const base::FilePath profile_1(FILE_PATH_LITERAL("/data/Profile 1"));
  const base::FilePath guest(FILE_PATH_LITERAL("/data/Guest Profile"));
  const base::CommandLine plain(base::CommandLine::NO_PROGRAM);
  TestingPrefServiceSimple local_state;
  local_state.registry()->RegisterStringPref(::prefs::kProfileLastUsed,
                                             std::string());

  // No Local State: can't tell (the profiles' glue decides later).
  EXPECT_FALSE(IsRemoteProfileSwitchTarget(default_profile, plain, nullptr));
  // Nothing recorded, or the system profile: "Default".
  EXPECT_TRUE(
      IsRemoteProfileSwitchTarget(default_profile, plain, &local_state));
  EXPECT_FALSE(IsRemoteProfileSwitchTarget(profile_1, plain, &local_state));
  local_state.SetString(::prefs::kProfileLastUsed, "System Profile");
  EXPECT_TRUE(
      IsRemoteProfileSwitchTarget(default_profile, plain, &local_state));
  local_state.SetString(::prefs::kProfileLastUsed, "Profile 1");
  EXPECT_TRUE(IsRemoteProfileSwitchTarget(profile_1, plain, &local_state));
  EXPECT_FALSE(
      IsRemoteProfileSwitchTarget(default_profile, plain, &local_state));

  // --profile-directory wins, and needs no Local State.
  base::CommandLine named(base::CommandLine::NO_PROGRAM);
  named.AppendSwitchASCII(switches::kProfileDirectory, "Default");
  EXPECT_TRUE(IsRemoteProfileSwitchTarget(default_profile, named, nullptr));
  EXPECT_FALSE(IsRemoteProfileSwitchTarget(profile_1, named, &local_state));

  // Never the guest or system profile.
  base::CommandLine guest_named(base::CommandLine::NO_PROGRAM);
  guest_named.AppendSwitchASCII(switches::kProfileDirectory, "Guest Profile");
  EXPECT_FALSE(IsRemoteProfileSwitchTarget(guest, guest_named, &local_state));
}

TEST_F(KoanRemotePrefsTest, TheSwitchSetsAndClears) {
  SetUsersValues();
  base::CommandLine set(base::CommandLine::NO_PROGRAM);
  set.AppendSwitchASCII(kRemoteProfileSwitch, "me@box");
  ApplyRemoteProfileSwitch(prefs_, set);
  EXPECT_TRUE(IsRemote(prefs_));
  EXPECT_EQ(GetRemoteSshText(prefs_), "me@box");
  ApplyRemotePrefsAtLoad(prefs_);
  EXPECT_TRUE(WrittenProxyIsDown(prefs_));

  // A value that isn't an ssh destination changes nothing.
  base::CommandLine bad(base::CommandLine::NO_PROGRAM);
  bad.AppendSwitchASCII(kRemoteProfileSwitch, "-oProxyCommand=x");
  ApplyRemoteProfileSwitch(prefs_, bad);
  EXPECT_EQ(GetRemoteSshText(prefs_), "me@box");

  base::CommandLine clear(base::CommandLine::NO_PROGRAM);
  clear.AppendSwitch(kClearRemoteProfileSwitch);
  ApplyRemoteProfileSwitch(prefs_, clear);
  EXPECT_FALSE(IsRemote(prefs_));
  ASSERT_TRUE(UserProxy());
  EXPECT_EQ(*UserProxy(), base::Value(ProxyConfigDictionary::CreateFixedServers(
                              "http://proxy.example:8080", "*.corp")));
}

// Finding 1 of the second re-check of #826: the switch's profile is marked
// in the load hook, so it is remote, and DOWN, for the first init observer
// after Koan's (ProfileImpl::OnPrefsLoaded(), and so before its extensions'
// stored values and its network contexts). The only test that claims the
// switch (it applies once per process).
TEST_F(KoanRemotePrefsTest, TheSwitchMarksTheProfileAtLoad) {
  base::test::ScopedCommandLine scoped_command_line;
  base::CommandLine* command_line = scoped_command_line.GetProcessCommandLine();
  command_line->AppendSwitchASCII(kRemoteProfileSwitch, "me@box");
  command_line->AppendSwitchASCII(switches::kProfileDirectory, "Profile 2");

  auto store = base::MakeRefCounted<TestingPrefStore>();
  store->SetBlockAsyncRead(true);
  auto registry = base::MakeRefCounted<PrefRegistrySimple>();
  RegisterProfilePrefs(registry.get());
  PrefServiceFactory factory;
  factory.set_user_prefs(store);
  factory.set_async(true);
  std::unique_ptr<PrefService> other = factory.Create(registry);
  // Another profile is left alone.
  ApplyRemotePrefsWhenLoaded(
      other.get(), base::FilePath(FILE_PATH_LITERAL("/data/Default")), nullptr);

  auto store_2 = base::MakeRefCounted<TestingPrefStore>();
  store_2->SetBlockAsyncRead(true);
  PrefServiceFactory factory_2;
  factory_2.set_user_prefs(store_2);
  factory_2.set_async(true);
  auto registry_2 = base::MakeRefCounted<PrefRegistrySimple>();
  RegisterProfilePrefs(registry_2.get());
  std::unique_ptr<PrefService> prefs = factory_2.Create(registry_2);
  ApplyRemotePrefsWhenLoaded(
      prefs.get(), base::FilePath(FILE_PATH_LITERAL("/data/Profile 2")),
      nullptr);
  bool remote_when_read = false;
  std::optional<base::Value> seen;
  prefs->AddPrefInitObserver(base::BindOnce(
      [](PrefService* loaded, bool* remote, std::optional<base::Value>* seen,
         bool) {
        *remote = IsRemote(*loaded);
        *seen = loaded->GetValue(kProxy).Clone();
      },
      base::Unretained(prefs.get()), base::Unretained(&remote_when_read),
      base::Unretained(&seen)));
  store_2->SetBlockAsyncRead(false);
  EXPECT_TRUE(remote_when_read);
  ASSERT_TRUE(seen);
  EXPECT_EQ(*seen, base::Value(ExpectedDown()));

  store->SetBlockAsyncRead(false);
  EXPECT_FALSE(IsRemote(*other));
  // Claimed: the profiles' glue does nothing more.
  EXPECT_FALSE(ClaimRemoteProfileSwitch());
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
