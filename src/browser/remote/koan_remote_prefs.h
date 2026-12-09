// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_REMOTE_KOAN_REMOTE_PREFS_H_
#define KOAN_BROWSER_REMOTE_KOAN_REMOTE_PREFS_H_

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "base/values.h"

namespace base {
class CommandLine;
class FilePath;
}  // namespace base

class PrefRegistrySimple;
class PrefService;

// The prefs of an SSH remote profile (#445): the setting, and the profile's
// `proxy` and `webrtc.ip_handling_policy` prefs, which Koan derives from it
// and from the tunnel's state while the profile is remote. Over PrefService
// only (no //chrome/browser), so the rules below are unit tested.
//
// The rules (the issue's section 2):
// - The proxy pref is always fixed_servers with bypass list exactly
//   "<-loopback>" and one server: socks5://127.0.0.1:<port> while the tunnel
//   is proved, else kDownServer. Never an empty server, never PAC, never
//   per-scheme rules: each of those can send a request direct.
// - <port> is the tunnel's only once it is proved to be ssh's own listener;
//   in every other state, and at rest on disk, the server is kDownServer,
//   which names no port at all.
// - WebRTC's policy is disable_non_proxied_udp while the profile is remote.
// - When the setting goes, both prefs get back what the user store held
//   before Koan wrote them (or are cleared if it held nothing).
// Note: .agents/notes/features/remote-profiles.md
namespace koan::remote {

// The setting, a profile pref: {"ssh": "<destination as typed>"}. A non-empty
// dict makes the profile remote, whatever it holds: an "ssh" Koan can't parse
// still gets DOWN, the value that names no port (fail closed).
inline constexpr char kRemotePref[] = "koan.remote";
inline constexpr char kRemoteSshKey[] = "ssh";

// What the user store held for the proxy and WebRTC prefs before Koan took
// them: {"proxy": <dict>, "webrtc": <string>}, each key only when the user
// store had a value. Present exactly while Koan owns the two prefs.
inline constexpr char kRemoteSavedPref[] = "koan.remote_saved";
inline constexpr char kSavedProxyKey[] = "proxy";
inline constexpr char kSavedWebRtcKey[] = "webrtc";

// The proxy server of DOWN, while the tunnel isn't proved. It is not empty,
// so the value stays fixed_servers and is never made direct, and it does not
// parse as any proxy (its scheme is unknown), so at 159
// net::ProxyConfig::ProxyRules::ParseFromString() gives a PROXY_LIST with no
// proxy in it (ProxyList::AddProxyChain() drops the malformed entry), Apply()
// hands every URL that empty list, and every request fails with
// ERR_NO_SUPPORTED_PROXIES before any connection is made. There is no port,
// so no other program can listen where DOWN points. A browser test must pin
// that behaviour once a build exists (the feature note).
inline constexpr char kDownServer[] = "koan-tunnel-down://no-tunnel";
// Subtracts Chromium's implicit loopback bypass, so localhost goes through
// the proxy (net::ProxyHostMatchingRules' kSubtractImplicitBypasses).
inline constexpr char kRemoteBypassList[] = "<-loopback>";

// The profile prefs above. Called from the profile's RegisterProfilePrefs().
void RegisterRemoteProfilePrefs(PrefRegistrySimple* registry);

// Whether the profile is remote: its setting is a non-empty dict.
bool IsRemote(const PrefService& prefs);
// The setting's ssh destination, as the user typed it; empty if none.
std::string GetRemoteSshText(const PrefService& prefs);
// Makes the profile remote with `typed` (trimmed) as its ssh destination.
// False, and nothing changes, if it isn't one ParseSshDestination() accepts.
bool SetRemoteSsh(PrefService& prefs, std::string_view typed);
// Makes the profile not remote. RestoreProxyPrefs() is the caller's next
// step (RemoteProfileController's destructor does it).
void ClearRemote(PrefService& prefs);

// The proxy pref's value for a SOCKS5 tunnel on 127.0.0.1:`live_port`, or
// the DOWN value (kDownServer) for nullopt or 0. Never an empty server.
base::DictValue RemoteProxyValue(std::optional<uint16_t> live_port);

// Writes the proxy and WebRTC prefs of a remote profile into the user store:
// the tunnel's proved `live_port`, or DOWN for nullopt (or 0). Saves the user
// store's previous values first, once (kRemoteSavedPref). Writes only what
// differs from the user store, so it can run on every change.
void WriteRemoteProxy(PrefService& prefs, std::optional<uint16_t> live_port);

// Puts back what WriteRemoteProxy() saved and forgets it. Nothing if nothing
// was saved.
void RestoreProxyPrefs(PrefService& prefs);

// Called when a profile's prefs have loaded, before anything reads them: a
// remote profile gets DOWN (the file may name a live port from a run that
// crashed); a profile whose setting went while Koan owned its prefs gets its
// old values back. CHECKs that the four prefs are registered: a rebase that
// lost a registration must not leave a remote profile direct in silence.
void ApplyRemotePrefsAtLoad(PrefService& prefs);

// Runs ApplyRemotePrefsAtLoad() once `prefs`, a profile's PrefService just
// created, has loaded: at once if it has, else first among its init
// observers, so before ProfileImpl::OnPrefsLoaded() and so before the
// profile's network contexts read the proxy pref. Called from
// CreateProfilePrefService() (pref_service_builder_utils.cc).
void ApplyRemotePrefsWhenLoaded(PrefService* prefs);
// The same, and first, when `profile_path` is the profile the dev switch is
// for (IsRemoteProfileSwitchTarget() with `local_state`, the browser's Local
// State, null in some tests), --koan-remote-profile or
// --koan-clear-remote-profile applied to it (ApplyRemoteProfileSwitch()),
// once per run. So the switch's profile is remote, or not, before its
// extensions' stored values load and before its first network context.
void ApplyRemotePrefsWhenLoaded(PrefService* prefs,
                                const base::FilePath& profile_path,
                                const PrefService* local_state);

// Whether the user store's proxy value is exactly RemoteProxyValue(nullopt).
bool WrittenProxyIsDown(const PrefService& prefs);
// The live port of the user store's proxy value if it is exactly
// RemoteProxyValue(port) for a port, else nullopt (DOWN included).
std::optional<uint16_t> WrittenProxyPort(const PrefService& prefs);

// The prefs no extension may control in a remote profile: proxy,
// webrtc.ip_handling_policy and proxy_override_rules. Koan removes an
// extension's control of them (RemoteProfileController).
std::array<const char*, 3> ExtensionBlockedRemotePrefs();

// Whether `key` is one of ExtensionBlockedRemotePrefs().
bool IsExtensionBlockedRemotePref(std::string_view key);

// Whether an extension's value is the effective one for any of
// ExtensionBlockedRemotePrefs() in `prefs` (a profile's, or an
// off-the-record profile's, which has its own extension store). Koan's
// extension pref store (koan_remote_extension_pref_store.h) hides those
// values from a remote profile, so there this is true only for a value that
// reached the PrefService some other way (the unit tests' extension store).
bool ExtensionControlsRemotePrefs(const PrefService& prefs);

// The rule of Koan's extension pref store: whether the extension pref store
// of a profile, or of one of its off-the-record profiles, keeps every
// extension's value of ExtensionBlockedRemotePrefs() out of the profile's
// PrefService. `original_prefs` is the original profile's. True for a remote
// profile; also true, failing closed, for null and for prefs still loading,
// where Koan can't tell yet (no extension value exists before the prefs have
// loaded: ExtensionPrefs reads its stored values from them). False for a
// PrefService without the setting (not a profile's).
bool HidesExtensionProxyValues(const PrefService* original_prefs);

// The rule of Koan's extension transformers (koan_remote_profiles.cc):
// whether an extension may set the proxy or WebRTC policy of the profile
// whose original profile's prefs are `original_prefs`. False for a remote
// profile and its Incognito; true for null or a PrefService without the
// setting.
bool ExtensionsMayChangeProxyPrefs(const PrefService* original_prefs);

// Who keeps a remote profile's effective proxy or WebRTC policy from being
// Koan's (rule 5). Koan can't stop a policy, a command-line flag or override
// rules a policy set; it stops extensions with a transformer and removes the
// control of one that set its value before the profile became remote.
enum class ProxyOverride {
  kNone,
  // An enterprise or MDM policy (the managed store), or a supervised user's
  // custodian.
  kPolicy,
  // An extension (chrome.proxy, chrome.privacy).
  kExtension,
  // --proxy-server, --no-proxy-server, --proxy-pac-url or
  // --proxy-auto-detect, or another store above the user's.
  // (--proxy-bypass-list alone is not one: upstream reads it only with
  // --proxy-server.)
  kCommandLine,
  // A non-empty proxy_override_rules (evaluated before the manual rules).
  kOverrideRules,
};

// Which source, if any, overrides `prefs` (a remote profile's, or one of its
// off-the-record profiles'). Only a store above the user's, a proxy switch
// and non-empty override rules count, so the answer is the same before and
// after Koan writes its own value to the user store. `command_line` is the
// browser process's.
ProxyOverride FindProxyOverride(const PrefService& prefs,
                                const base::CommandLine& command_line);

// "policy", "extension", "command line", "override rules"; empty for kNone.
std::string_view ProxyOverrideName(ProxyOverride source);

// --koan-remote-profile=<ssh destination>: a dev switch until the shell can
// connect a profile (#445 slice 2). Marks the profile Koan starts with (the
// one --profile-directory names, else the last used) remote with that
// destination when its prefs load (ApplyRemotePrefsWhenLoaded()), and it
// stays remote after the run. It only sets: an empty or
// missing value, or one that isn't UTF-8, is logged and changes nothing
// (base::CommandLine can't tell "--koan-remote-profile=" from the switch
// without "=").
inline constexpr char kRemoteProfileSwitch[] = "koan-remote-profile";
// --koan-clear-remote-profile: makes the same profile not remote and puts
// back its proxy and WebRTC values at once. Wins over --koan-remote-profile
// when both are given (logged).
inline constexpr char kClearRemoteProfileSwitch[] = "koan-clear-remote-profile";

// What --koan-remote-profile and --koan-clear-remote-profile ask for.
struct RemoteProfileSwitch {
  enum class Action {
    // No switch.
    kNone,
    // Make the profile remote with `destination` (SetRemoteSsh() may still
    // refuse it, and then nothing changes).
    kSet,
    // --koan-clear-remote-profile: make the profile not remote.
    kClear,
    // --koan-remote-profile with an empty or missing value, or a value that
    // isn't UTF-8: change nothing.
    kIgnore,
  };
  Action action = Action::kNone;
  // For kSet, the value as UTF-8.
  std::string destination;
};
RemoteProfileSwitch ReadRemoteProfileSwitch(
    const base::CommandLine& command_line);

// Whether the profile in `profile_path` is the one the switches are for: the
// folder --profile-directory names, else the last used profile's, which is
// the one upstream starts with (GetStartupProfilePath() and
// profiles::GetLastUsedProfileBaseName() at 159: Local State's
// profile.last_used, "Default" when it is empty or the system profile).
// False for the guest and system profiles, and, with no --profile-directory,
// when `local_state` is null (the caller then can't tell).
bool IsRemoteProfileSwitchTarget(const base::FilePath& profile_path,
                                 const base::CommandLine& command_line,
                                 const PrefService* local_state);

// Applies the switches in `command_line` to `prefs`, the target profile's,
// loaded: sets or clears the setting (and on clear puts the proxy and WebRTC
// values back), logging what it refused. Nothing for kNone.
void ApplyRemoteProfileSwitch(PrefService& prefs,
                              const base::CommandLine& command_line);

// True the first time it is called in the process, then false: the switches
// apply to one profile, once, whichever path (the load hook, or the
// profiles' glue when the hook could not tell) gets there first.
bool ClaimRemoteProfileSwitch();

}  // namespace koan::remote

#endif  // KOAN_BROWSER_REMOTE_KOAN_REMOTE_PREFS_H_
