// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_H_
#define KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_H_

class PrefRegistrySimple;
class Profile;

namespace content {
class NavigationThrottleRegistry;
}  // namespace content

// uBlock Origin built into every profile, on from the first start
// (.agents/notes/features/ublock.md has the rules and why it is built this
// way). Koan ships gorhill's release zip unmodified next to the browser and
// installs it into each profile as an ordinary extension under Koan's own ID
// (koan_ublock_ids.h), once; the user's off and remove stick
// (koan_ublock_logic.h).
namespace koan::ublock {

// Watches every regular profile, those loaded now and those created later,
// holds its page loads until its uBlock Origin is ready, and once its
// extensions are loaded installs or updates uBlock Origin in it.
// Called from ChromeBrowserMainParts::PreMainMessageLoopRunImpl(). Does
// nothing with --disable-default-apps (browser tests).
void Start();

// Holds a profile's web page loads (http and https navigations) from the
// moment the profile is added until its uBlock Origin can filter them, so the
// tabs restored at start-up don't load their ads first
// (koan_ublock_startup_hold.cc). Ready is the moment uBlock Origin registers
// its webRequest.onResponseStarted listener, which it does only once its
// filters are loaded; a hold ends after at most 10 s whatever happens (it
// then logs when uBlock Origin did get ready), and there is none when the
// profile has no enabled uBlock Origin or the kill switch
// koan::features::kKoanUBlockStartupHold is off. Called by Start()'s profile
// watcher.
void HoldPageLoadsUntilReady(Profile* profile);

// Adds the hold's throttle to a navigation of a held profile. Called from
// CreateAndAddChromeThrottlesForNavigation(), after the UserScriptListener's
// throttle.
void MaybeAddStartupHoldThrottle(content::NavigationThrottleRegistry& registry);

// prefs::kUBlockOriginInstalled. Called from the profile's
// RegisterProfilePrefs().
void RegisterProfilePrefs(PrefRegistrySimple* registry);

}  // namespace koan::ublock

#endif  // KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_H_
