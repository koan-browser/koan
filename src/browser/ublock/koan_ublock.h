// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_H_
#define KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_H_

class PrefRegistrySimple;

// uBlock Origin built into every profile, on from the first start
// (.agents/notes/features/ublock.md has the rules and why it is built this
// way). Koan ships gorhill's release zip unmodified next to the browser and
// installs it into each profile as an ordinary extension under Koan's own ID
// (koan_ublock_ids.h), once; the user's off and remove stick
// (koan_ublock_logic.h).
namespace koan::ublock {

// Watches every regular profile, those loaded now and those created later,
// and once its extensions are loaded installs or updates uBlock Origin in it.
// Called from ChromeBrowserMainParts::PreMainMessageLoopRunImpl(). Does
// nothing with --disable-default-apps (browser tests).
void Start();

// prefs::kUBlockOriginInstalled. Called from the profile's
// RegisterProfilePrefs().
void RegisterProfilePrefs(PrefRegistrySimple* registry);

}  // namespace koan::ublock

#endif  // KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_H_
