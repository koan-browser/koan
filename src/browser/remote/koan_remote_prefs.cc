// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_remote_prefs.h"

#include <array>
#include <string>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/proxy_config/proxy_config_dictionary.h"
#include "components/proxy_config/proxy_config_pref_names.h"
#include "koan/browser/remote/koan_ssh_command.h"
#include "third_party/blink/public/common/peerconnection/webrtc_ip_handling_policy.h"

namespace koan::remote {

namespace {

// The only server Koan writes: a SOCKS5 proxy on IPv4 loopback.
constexpr char kServerPrefix[] = "socks5://127.0.0.1:";

// Marks kRemoteSavedPref as written (it may hold nothing else).
constexpr char kSavedOwnedKey[] = "owned";

// The proxy switches ChromeCommandLinePrefStore turns into a command-line
// value of the proxy pref, which ranks above the user store.
constexpr std::array<const char*, 5> kProxySwitches = {
    switches::kProxyServer, switches::kNoProxyServer, switches::kProxyPacUrl,
    switches::kProxyAutoDetect, switches::kProxyBypassList};

const base::Value* UserValue(const PrefService& prefs, const char* path) {
  return prefs.FindPreference(path) ? prefs.GetUserPrefValue(path) : nullptr;
}

// Records the user store's values before Koan writes its own, once.
void SaveUserValuesOnce(PrefService& prefs) {
  if (!prefs.GetDict(kRemoteSavedPref).empty()) {
    return;
  }
  base::DictValue saved;
  saved.Set(kSavedOwnedKey, true);
  // A value Koan wrote itself (the setting was lost while Koan owned the
  // prefs) is not the user's: restoring it would leave the profile on a
  // dead port.
  if (const base::Value* proxy = UserValue(prefs, proxy_config::prefs::kProxy);
      proxy && proxy->is_dict() && !WrittenProxyPort(prefs)) {
    saved.Set(kSavedProxyKey, proxy->Clone());
  }
  if (const base::Value* webrtc =
          UserValue(prefs, ::prefs::kWebRTCIPHandlingPolicy);
      webrtc && webrtc->is_string()) {
    saved.Set(kSavedWebRtcKey, webrtc->Clone());
  }
  prefs.SetDict(kRemoteSavedPref, std::move(saved));
}

// Who controls `pref`'s value when it isn't the user store (Koan's).
ProxyOverride ControllingSource(const PrefService::Preference& pref) {
  if (pref.IsUserControlled() || pref.IsDefaultValue() ||
      pref.IsRecommended()) {
    return ProxyOverride::kNone;
  }
  if (pref.IsManaged() || pref.IsManagedByCustodian()) {
    return ProxyOverride::kPolicy;
  }
  if (pref.IsExtensionControlled()) {
    return ProxyOverride::kExtension;
  }
  // The command-line store is the one left above the user store.
  return ProxyOverride::kCommandLine;
}

}  // namespace

void RegisterRemoteProfilePrefs(PrefRegistrySimple* registry) {
  registry->RegisterDictionaryPref(kRemotePref);
  registry->RegisterDictionaryPref(kRemoteSavedPref);
}

bool IsRemote(const PrefService& prefs) {
  return !prefs.GetDict(kRemotePref).empty();
}

std::string GetRemoteSshText(const PrefService& prefs) {
  const std::string* ssh = prefs.GetDict(kRemotePref).FindString(kRemoteSshKey);
  return ssh ? *ssh : std::string();
}

bool SetRemoteSsh(PrefService& prefs, std::string_view typed) {
  const std::string_view trimmed =
      base::TrimWhitespaceASCII(typed, base::TRIM_ALL);
  if (!ParseSshDestination(trimmed)) {
    return false;
  }
  base::DictValue setting;
  setting.Set(kRemoteSshKey, trimmed);
  prefs.SetDict(kRemotePref, std::move(setting));
  return true;
}

void ClearRemote(PrefService& prefs) {
  prefs.ClearPref(kRemotePref);
}

base::DictValue RemoteProxyValue(uint16_t port) {
  if (port == 0) {
    port = kDownPort;
  }
  // A non-empty server, so never CreateDirect().
  return ProxyConfigDictionary::CreateFixedServers(
      base::StrCat({kServerPrefix, base::NumberToString(port)}),
      kRemoteBypassList);
}

void WriteRemoteProxy(PrefService& prefs, std::optional<uint16_t> live_port) {
  SaveUserValuesOnce(prefs);
  base::DictValue proxy = RemoteProxyValue(live_port.value_or(kDownPort));
  const base::Value* user_proxy = UserValue(prefs, proxy_config::prefs::kProxy);
  if (!user_proxy || !user_proxy->is_dict() || user_proxy->GetDict() != proxy) {
    prefs.SetDict(proxy_config::prefs::kProxy, std::move(proxy));
  }
  const base::Value* user_webrtc =
      UserValue(prefs, ::prefs::kWebRTCIPHandlingPolicy);
  if (!user_webrtc || !user_webrtc->is_string() ||
      user_webrtc->GetString() !=
          blink::kWebRTCIPHandlingDisableNonProxiedUdp) {
    prefs.SetString(::prefs::kWebRTCIPHandlingPolicy,
                    blink::kWebRTCIPHandlingDisableNonProxiedUdp);
  }
}

void RestoreProxyPrefs(PrefService& prefs) {
  if (prefs.GetDict(kRemoteSavedPref).empty()) {
    return;
  }
  const base::DictValue saved = prefs.GetDict(kRemoteSavedPref).Clone();
  if (const base::DictValue* proxy = saved.FindDict(kSavedProxyKey)) {
    prefs.SetDict(proxy_config::prefs::kProxy, proxy->Clone());
  } else {
    prefs.ClearPref(proxy_config::prefs::kProxy);
  }
  if (const std::string* webrtc = saved.FindString(kSavedWebRtcKey)) {
    prefs.SetString(::prefs::kWebRTCIPHandlingPolicy, *webrtc);
  } else {
    prefs.ClearPref(::prefs::kWebRTCIPHandlingPolicy);
  }
  prefs.ClearPref(kRemoteSavedPref);
}

void ApplyRemotePrefsAtLoad(PrefService& prefs) {
  // Every profile registers all four; a PrefService that doesn't isn't a
  // profile's.
  if (!prefs.FindPreference(kRemotePref) ||
      !prefs.FindPreference(kRemoteSavedPref) ||
      !prefs.FindPreference(proxy_config::prefs::kProxy) ||
      !prefs.FindPreference(::prefs::kWebRTCIPHandlingPolicy)) {
    return;
  }
  if (IsRemote(prefs)) {
    WriteRemoteProxy(prefs, std::nullopt);
  } else {
    RestoreProxyPrefs(prefs);
  }
}

void ApplyRemotePrefsWhenLoaded(PrefService* prefs) {
  if (!prefs) {
    return;
  }
  if (prefs->GetInitializationStatus() ==
      PrefService::INITIALIZATION_STATUS_WAITING) {
    // The PrefService owns the callback, so `prefs` outlives it. Init
    // observers run in the order they were added, and ProfileImpl adds its
    // OnPrefsLoaded() after CreateProfilePrefService() returns.
    prefs->AddPrefInitObserver(base::BindOnce(
        [](PrefService* loaded, bool) { ApplyRemotePrefsAtLoad(*loaded); },
        base::Unretained(prefs)));
    return;
  }
  ApplyRemotePrefsAtLoad(*prefs);
}

std::optional<uint16_t> WrittenProxyPort(const PrefService& prefs) {
  const base::Value* user = UserValue(prefs, proxy_config::prefs::kProxy);
  if (!user || !user->is_dict()) {
    return std::nullopt;
  }
  const std::string* server = user->GetDict().FindString("server");
  if (!server || !base::StartsWith(*server, kServerPrefix)) {
    return std::nullopt;
  }
  unsigned port = 0;
  if (!base::StringToUint(std::string_view(*server).substr(
                              std::string_view(kServerPrefix).size()),
                          &port) ||
      port == 0 || port > 65535) {
    return std::nullopt;
  }
  if (user->GetDict() != RemoteProxyValue(static_cast<uint16_t>(port))) {
    return std::nullopt;
  }
  return static_cast<uint16_t>(port);
}

ProxyOverride FindProxyOverride(const PrefService& prefs,
                                const base::CommandLine& command_line) {
  for (const char* proxy_switch : kProxySwitches) {
    if (command_line.HasSwitch(proxy_switch)) {
      return ProxyOverride::kCommandLine;
    }
  }
  if (const PrefService::Preference* proxy =
          prefs.FindPreference(proxy_config::prefs::kProxy)) {
    if (ProxyOverride source = ControllingSource(*proxy);
        source != ProxyOverride::kNone) {
      return source;
    }
  }
  if (const PrefService::Preference* rules =
          prefs.FindPreference(proxy_config::prefs::kProxyOverrideRules)) {
    const base::Value* value = rules->GetValue();
    if (value && value->is_list() && !value->GetList().empty()) {
      return ProxyOverride::kOverrideRules;
    }
  }
  if (const PrefService::Preference* webrtc =
          prefs.FindPreference(::prefs::kWebRTCIPHandlingPolicy)) {
    const base::Value* value = webrtc->GetValue();
    const bool proxied_only =
        value && value->is_string() &&
        value->GetString() == blink::kWebRTCIPHandlingDisableNonProxiedUdp;
    if (!proxied_only) {
      if (ProxyOverride source = ControllingSource(*webrtc);
          source != ProxyOverride::kNone) {
        return source;
      }
    }
  }
  return ProxyOverride::kNone;
}

std::string_view ProxyOverrideName(ProxyOverride source) {
  switch (source) {
    case ProxyOverride::kNone:
      return std::string_view();
    case ProxyOverride::kPolicy:
      return "policy";
    case ProxyOverride::kExtension:
      return "extension";
    case ProxyOverride::kCommandLine:
      return "command line";
    case ProxyOverride::kOverrideRules:
      return "override rules";
  }
  return std::string_view();
}

}  // namespace koan::remote
