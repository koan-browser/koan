// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_REMOTE_KOAN_REMOTE_PROFILES_H_
#define KOAN_BROWSER_REMOTE_KOAN_REMOTE_PROFILES_H_

#include <memory>

namespace extensions {
class PrefTransformerInterface;
}

// SSH remote profiles (#445): a profile whose setting names an ssh host loads
// everything through an SSH SOCKS tunnel Koan runs itself, localhost
// included, and nothing directly while the tunnel is down. This header is
// what upstream's hooks include; the definitions link through
// //chrome/browser/ui/webui_browser:impl. The prefs and their rules are
// koan_remote_prefs.h, one profile's tunnel koan_remote_profile_controller.h.
// Note: .agents/notes/features/remote-profiles.md
namespace koan {

// --koan-remote-profile=<ssh destination>: a dev switch until the shell can
// connect a profile (#445 slice 2). Marks the profile Koan starts with (the
// one --profile-directory names, else the last used) remote with that
// destination, and it stays remote after the run; an empty value makes it
// not remote again.
inline constexpr char kRemoteProfileSwitch[] = "koan-remote-profile";

// Runs a RemoteProfileController for every remote profile: tunnels, tab
// counts, failed-tab reloads, and the dev switch. Called once from
// ChromeBrowserMainParts::PreMainMessageLoopRunImpl().
void StartRemoteProfiles();

// The transformers of chrome.proxy's proxy pref and chrome.privacy's
// webRTCIPHandlingPolicy: upstream's (an identity transform for WebRTC),
// except that neither is modifiable by an extension in a remote profile or
// its Incognito (remote::ExtensionsMayChangeProxyPrefs()), so chrome.*.set()
// answers "not controllable". Called from
// RegisterTransformers() in chrome_extensions_browser_client.cc.
std::unique_ptr<extensions::PrefTransformerInterface>
CreateProxyPrefTransformer();
std::unique_ptr<extensions::PrefTransformerInterface>
CreateWebRtcPrefTransformer();

}  // namespace koan

#endif  // KOAN_BROWSER_REMOTE_KOAN_REMOTE_PROFILES_H_
