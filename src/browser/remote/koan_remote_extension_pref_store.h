// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_REMOTE_KOAN_REMOTE_EXTENSION_PREF_STORE_H_
#define KOAN_BROWSER_REMOTE_KOAN_REMOTE_EXTENSION_PREF_STORE_H_

#include "base/memory/scoped_refptr.h"

class ExtensionPrefValueMap;
class PrefStore;

namespace content {
class BrowserContext;
}

// SSH remote profiles (#445): the extension pref store of every profile and
// of each of its off-the-record profiles. It is upstream's ExtensionPrefStore
// (the copy of ExtensionPrefValueMap's effective values that a PrefService
// reads as its extension store), except that while the original profile is
// remote (remote::HidesExtensionProxyValues()) it holds no value of
// remote::ExtensionBlockedRemotePrefs(): proxy, webrtc.ip_handling_policy and
// proxy_override_rules. So no extension's value of those reaches a remote
// profile's PrefService, and so its network contexts, WebRTC or anything
// else that reads the prefs, at any time: not at start-up, before
// RemoteProfileController removes the extension's control, and not when an
// extension is enabled again later. The profile reads Koan's own value in
// the user store. Only //base, //components/prefs, //content and
// //extensions/browser, so chrome/browser/profiles:profile can depend on it.
// Note: .agents/notes/features/remote-profiles.md
namespace koan::remote {

// Profile::CreateExtensionPrefStore() returns this store in place of
// upstream's ExtensionPrefStore (patch). `original_context` is the profile
// whose setting decides; every caller at 159 passes the original profile,
// also for an off-the-record store.
scoped_refptr<PrefStore> CreateExtensionPrefStore(
    content::BrowserContext* original_context,
    ExtensionPrefValueMap* extension_pref_value_map,
    bool incognito_pref_store);

// Reads ExtensionBlockedRemotePrefs() from the value map again in every
// store of `original_context`, its off-the-record profiles' included. The
// stores follow the setting only through this: call it right after the
// profile became remote, with Koan's DOWN value already in the user store,
// so that DOWN, not the user's old value, becomes the effective one when the
// extension's value goes; and right after it stopped being remote, with the
// user's values already put back.
void UpdateExtensionPrefStores(content::BrowserContext* original_context);

}  // namespace koan::remote

#endif  // KOAN_BROWSER_REMOTE_KOAN_REMOTE_EXTENSION_PREF_STORE_H_
