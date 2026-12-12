// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_remote_prefs.h"

#include <array>
#include <string>
#include <utility>

#include "base/check.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "chrome/common/chrome_constants.h"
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
// value of the proxy pref, which ranks above the user store. Not
// --proxy-bypass-list: ApplyProxyMode() reads it only with --proxy-server.
constexpr std::array<const char*, 4> kProxySwitches = {
    switches::kProxyServer, switches::kNoProxyServer, switches::kProxyPacUrl,
    switches::kProxyAutoDetect};

// The port of `value` if it is exactly RemoteProxyValue(port) for a live
// port, else nullopt (DOWN included).
std::optional<uint16_t> LivePortOf(const base::Value& value) {
  if (!value.is_dict()) {
    return std::nullopt;
  }
  const std::string* server = value.GetDict().FindString("server");
  if (!server || !base::StartsWith(*server, kServerPrefix)) {
    return std::nullopt;
  }
  unsigned port = 0;
  if (!base::StringToUint(std::string_view(*server).substr(
                              std::string_view(kServerPrefix).size()),
                          &port) ||
      port == 0 || port > 65535 ||
      value.GetDict() != RemoteProxyValue(static_cast<uint16_t>(port))) {
    return std::nullopt;
  }
  return static_cast<uint16_t>(port);
}

bool IsDownValue(const base::Value& value) {
  return value.is_dict() && value.GetDict() == RemoteProxyValue(std::nullopt);
}

// Whether `value` is exactly RemoteProxyValue() of DOWN or of a live port.
bool IsKoansProxyValue(const base::Value& value) {
  return IsDownValue(value) || LivePortOf(value).has_value();
}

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
  // prefs) is not the user's: restoring it would leave the profile on DOWN
  // or on a dead port.
  if (const base::Value* proxy = UserValue(prefs, proxy_config::prefs::kProxy);
      proxy && proxy->is_dict() && !IsKoansProxyValue(*proxy)) {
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

base::DictValue RemoteProxyValue(std::optional<uint16_t> live_port) {
  // A non-empty server either way, so never CreateDirect().
  const std::string server =
      live_port.value_or(0) == 0
          ? std::string(kDownServer)
          : base::StrCat({kServerPrefix, base::NumberToString(*live_port)});
  return ProxyConfigDictionary::CreateFixedServers(server, kRemoteBypassList);
}

void WriteRemoteProxy(PrefService& prefs, std::optional<uint16_t> live_port) {
  SaveUserValuesOnce(prefs);
  base::DictValue proxy = RemoteProxyValue(live_port);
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
  // Called only for a profile's PrefService, and every profile registers all
  // four (RegisterProfilePrefs()). A missing one means a rebase moved a
  // registration: stop here rather than leave a remote profile direct.
  for (const char* path :
       {kRemotePref, kRemoteSavedPref, proxy_config::prefs::kProxy,
        ::prefs::kWebRTCIPHandlingPolicy}) {
    CHECK(prefs.FindPreference(path))
        << "Koan remote profiles: the profile pref " << path
        << " is not registered";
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

namespace {

void ApplySwitchAndPrefsAtLoad(PrefService& prefs) {
  ApplyRemoteProfileSwitch(prefs, *base::CommandLine::ForCurrentProcess());
  ApplyRemotePrefsAtLoad(prefs);
}

}  // namespace

void ApplyRemotePrefsWhenLoaded(PrefService* prefs,
                                const base::FilePath& profile_path,
                                const PrefService* local_state) {
  if (!prefs) {
    return;
  }
  const base::CommandLine& command_line =
      *base::CommandLine::ForCurrentProcess();
  // Decided now, while Local State names the profile the run starts with.
  if ((!command_line.HasSwitch(kRemoteProfileSwitch) &&
       !command_line.HasSwitch(kClearRemoteProfileSwitch)) ||
      !IsRemoteProfileSwitchTarget(profile_path, command_line, local_state) ||
      !ClaimRemoteProfileSwitch()) {
    ApplyRemotePrefsWhenLoaded(prefs);
    return;
  }
  if (prefs->GetInitializationStatus() ==
      PrefService::INITIALIZATION_STATUS_WAITING) {
    // As above: the PrefService owns the callback, and it runs before
    // ProfileImpl::OnPrefsLoaded().
    prefs->AddPrefInitObserver(base::BindOnce(
        [](PrefService* loaded, bool) { ApplySwitchAndPrefsAtLoad(*loaded); },
        base::Unretained(prefs)));
    return;
  }
  ApplySwitchAndPrefsAtLoad(*prefs);
}

bool WrittenProxyIsDown(const PrefService& prefs) {
  const base::Value* user = UserValue(prefs, proxy_config::prefs::kProxy);
  return user && IsDownValue(*user);
}

std::optional<uint16_t> WrittenProxyPort(const PrefService& prefs) {
  const base::Value* user = UserValue(prefs, proxy_config::prefs::kProxy);
  return user ? LivePortOf(*user) : std::nullopt;
}

std::array<const char*, 3> ExtensionBlockedRemotePrefs() {
  return {proxy_config::prefs::kProxy, ::prefs::kWebRTCIPHandlingPolicy,
          proxy_config::prefs::kProxyOverrideRules};
}

bool IsExtensionBlockedRemotePref(std::string_view key) {
  for (const char* path : ExtensionBlockedRemotePrefs()) {
    if (key == path) {
      return true;
    }
  }
  return false;
}

bool ExtensionControlsRemotePrefs(const PrefService& prefs) {
  for (const char* path : ExtensionBlockedRemotePrefs()) {
    const PrefService::Preference* pref = prefs.FindPreference(path);
    if (pref && pref->IsExtensionControlled()) {
      return true;
    }
  }
  return false;
}

bool ExtensionsMayChangeProxyPrefs(const PrefService* original_prefs) {
  return !original_prefs || !original_prefs->FindPreference(kRemotePref) ||
         !IsRemote(*original_prefs);
}

bool HidesExtensionProxyValues(const PrefService* original_prefs) {
  if (!original_prefs) {
    return true;
  }
  if (!original_prefs->FindPreference(kRemotePref)) {
    return false;
  }
  if (original_prefs->GetInitializationStatus() ==
      PrefService::INITIALIZATION_STATUS_WAITING) {
    return true;
  }
  return IsRemote(*original_prefs);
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
      return rules->IsExtensionControlled() ? ProxyOverride::kExtension
                                            : ProxyOverride::kOverrideRules;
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

RemoteProfileSwitch ReadRemoteProfileSwitch(
    const base::CommandLine& command_line) {
  RemoteProfileSwitch result;
  const bool set = command_line.HasSwitch(kRemoteProfileSwitch);
  if (command_line.HasSwitch(kClearRemoteProfileSwitch)) {
    if (set) {
      LOG(WARNING) << "--" << kRemoteProfileSwitch << " and --"
                   << kClearRemoteProfileSwitch << " were both given; --"
                   << kClearRemoteProfileSwitch << " wins";
    }
    result.action = RemoteProfileSwitch::Action::kClear;
    return result;
  }
  if (!set) {
    return result;
  }
  // base::CommandLine keeps no difference between "--koan-remote-profile="
  // and "--koan-remote-profile" (both store ""), so neither clears; that is
  // --koan-clear-remote-profile's job. GetSwitchValueUTF8() is empty for a
  // value that isn't UTF-8, so the native value tells that apart.
  const base::CommandLine::StringType native =
      command_line.GetSwitchValueNative(kRemoteProfileSwitch);
  const std::string utf8 =
      command_line.GetSwitchValueUTF8(kRemoteProfileSwitch);
  if (!utf8.empty()) {
    result.action = RemoteProfileSwitch::Action::kSet;
    result.destination = utf8;
    return result;
  }
  if (!native.empty()) {
    LOG(ERROR) << "--" << kRemoteProfileSwitch
               << ": the value isn't UTF-8; the profile is left as it was";
  } else {
    LOG(ERROR) << "--" << kRemoteProfileSwitch
               << " has no value; the profile is left as it was (use --"
               << kClearRemoteProfileSwitch << " to make it not remote)";
  }
  result.action = RemoteProfileSwitch::Action::kIgnore;
  return result;
}

bool IsRemoteProfileSwitchTarget(const base::FilePath& profile_path,
                                 const base::CommandLine& command_line,
                                 const PrefService* local_state) {
  const base::FilePath name = profile_path.BaseName();
  if (name.empty() || name.value() == chrome::kGuestProfileDir ||
      name.value() == chrome::kSystemProfileDir) {
    return false;
  }
  if (command_line.HasSwitch(switches::kProfileDirectory)) {
    return name == command_line.GetSwitchValuePath(switches::kProfileDirectory);
  }
  if (!local_state || !local_state->FindPreference(::prefs::kProfileLastUsed)) {
    return false;
  }
  base::FilePath last_used =
      local_state->GetFilePath(::prefs::kProfileLastUsed);
  if (last_used.empty() || last_used.value() == chrome::kSystemProfileDir) {
    last_used = base::FilePath::FromASCII(chrome::kInitialProfile);
  }
  return name == last_used;
}

void ApplyRemoteProfileSwitch(PrefService& prefs,
                              const base::CommandLine& command_line) {
  const RemoteProfileSwitch request = ReadRemoteProfileSwitch(command_line);
  switch (request.action) {
    case RemoteProfileSwitch::Action::kNone:
    case RemoteProfileSwitch::Action::kIgnore:
      return;  // Logged by ReadRemoteProfileSwitch().
    case RemoteProfileSwitch::Action::kClear:
      // No controller exists yet, so the proxy and WebRTC values are put
      // back here, at once (ProfileEntry would do it too; restoring twice
      // does nothing).
      ClearRemote(prefs);
      RestoreProxyPrefs(prefs);
      LOG(WARNING) << "--" << kClearRemoteProfileSwitch
                   << ": the profile is no longer remote";
      return;
    case RemoteProfileSwitch::Action::kSet:
      if (!SetRemoteSsh(prefs, request.destination)) {
        LOG(ERROR) << "--" << kRemoteProfileSwitch << ": \""
                   << request.destination
                   << "\" isn't an ssh destination (host, user@host, "
                      "host:port or a Host from ~/.ssh/config); the "
                      "profile is left as it was";
      }
      return;
  }
}

bool ClaimRemoteProfileSwitch() {
  static bool claimed = false;
  if (claimed) {
    return false;
  }
  claimed = true;
  return true;
}

}  // namespace koan::remote
