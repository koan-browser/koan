// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_REMOTE_KOAN_REMOTE_PREFS_H_
#define KOAN_BROWSER_REMOTE_KOAN_REMOTE_PREFS_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "base/values.h"

namespace base {
class CommandLine;
}

class PrefRegistrySimple;
class PrefService;

// The prefs of an SSH remote profile (#445): the setting, and the profile's
// `proxy` and `webrtc.ip_handling_policy` prefs, which Koan derives from it
// and from the tunnel's state while the profile is remote. Over PrefService
// only (no //chrome/browser), so the rules below are unit tested.
//
// The rules (the issue's section 2):
// - The proxy pref is always fixed_servers, one server
//   socks5://127.0.0.1:<port>, bypass list exactly "<-loopback>". Never an
//   empty server, never PAC, never per-scheme rules: each of those can send a
//   request direct.
// - <port> is the tunnel's only once it is proved to be ssh's own listener;
//   in every other state, and at rest on disk, it is kDownPort.
// - WebRTC's policy is disable_non_proxied_udp while the profile is remote.
// - When the setting goes, both prefs get back what the user store held
//   before Koan wrote them (or are cleared if it held nothing).
// Note: .agents/notes/features/remote-profiles.md
namespace koan::remote {

// The setting, a profile pref: {"ssh": "<destination as typed>"}. A non-empty
// dict makes the profile remote, whatever it holds: an "ssh" Koan can't parse
// still holds the DOWN port (fail closed).
inline constexpr char kRemotePref[] = "koan.remote";
inline constexpr char kRemoteSshKey[] = "ssh";

// What the user store held for the proxy and WebRTC prefs before Koan took
// them: {"proxy": <dict>, "webrtc": <string>}, each key only when the user
// store had a value. Present exactly while Koan owns the two prefs.
inline constexpr char kRemoteSavedPref[] = "koan.remote_saved";
inline constexpr char kSavedProxyKey[] = "proxy";
inline constexpr char kSavedWebRtcKey[] = "webrtc";

// The port the proxy pref names while the tunnel isn't proved: nothing
// listens on 127.0.0.1:1, and an unprivileged process can't bind a port below
// 1024 on a default Linux. Whether one can on macOS is unverified (#445).
inline constexpr uint16_t kDownPort = 1;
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

// The proxy pref's value for a SOCKS5 tunnel on 127.0.0.1:`port`. Port 0 is
// no port: it gives the DOWN value.
base::DictValue RemoteProxyValue(uint16_t port);

// Writes the proxy and WebRTC prefs of a remote profile into the user store:
// the tunnel's proved `live_port`, or kDownPort for nullopt (or 0). Saves the
// user store's previous values first, once (kRemoteSavedPref). Writes only
// what differs from the user store, so it can run on every change.
void WriteRemoteProxy(PrefService& prefs, std::optional<uint16_t> live_port);

// Puts back what WriteRemoteProxy() saved and forgets it. Nothing if nothing
// was saved.
void RestoreProxyPrefs(PrefService& prefs);

// Called when a profile's prefs have loaded, before anything reads them: a
// remote profile gets the DOWN port (the file may name a live port from a
// run that crashed); a profile whose setting went while Koan owned its prefs
// gets its old values back.
void ApplyRemotePrefsAtLoad(PrefService& prefs);

// Runs ApplyRemotePrefsAtLoad() once `prefs`, a profile's PrefService just
// created, has loaded: at once if it has, else first among its init
// observers, so before ProfileImpl::OnPrefsLoaded() and so before the
// profile's network contexts read the proxy pref. Called from
// CreateProfilePrefService() (pref_service_builder_utils.cc).
void ApplyRemotePrefsWhenLoaded(PrefService* prefs);

// The PrefService's DOWN or live port as Koan wrote it: the port of the user
// store's proxy value if it is exactly RemoteProxyValue(port), else nullopt.
std::optional<uint16_t> WrittenProxyPort(const PrefService& prefs);

// Who keeps a remote profile's effective proxy or WebRTC policy from being
// Koan's (rule 5). Koan can't stop a policy, a command-line flag or override
// rules; it stops extensions with a transformer, but one may have set its
// value before the profile became remote.
enum class ProxyOverride {
  kNone,
  // An enterprise or MDM policy (the managed store), or a supervised user's
  // custodian.
  kPolicy,
  // An extension (chrome.proxy, chrome.privacy).
  kExtension,
  // --proxy-server, --no-proxy-server, --proxy-pac-url, --proxy-auto-detect
  // or --proxy-bypass-list, or another store above the user's.
  kCommandLine,
  // A non-empty proxy_override_rules (evaluated before the manual rules).
  kOverrideRules,
};

// Which source, if any, overrides `prefs` (a remote profile's, or one of its
// off-the-record profiles'), with Koan's own value already written.
// `command_line` is the browser process's.
ProxyOverride FindProxyOverride(const PrefService& prefs,
                                const base::CommandLine& command_line);

// "policy", "extension", "command line", "override rules"; empty for kNone.
std::string_view ProxyOverrideName(ProxyOverride source);

}  // namespace koan::remote

#endif  // KOAN_BROWSER_REMOTE_KOAN_REMOTE_PREFS_H_
