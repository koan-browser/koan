// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_EXTENSION_TABS_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_EXTENSION_TABS_H_

#include "components/tab_groups/tab_group_id.h"

class BrowserWindowInterface;
class Profile;
class TabStripModel;

namespace content {
class BrowserContext;
class WebContents;
}  // namespace content

namespace extensions {
class Extension;
class WindowController;
}  // namespace extensions

// The tabs and windows APIs of a real profile's extensions (#754, tracker
// #742, .agent/notes/upstream/real-profiles.md "Extensions' tabs and
// windows"). With features::kKoanRealProfiles on, every Koan window is the
// host's (Default's) and holds the tabs of every Koan profile, each in the
// Spaces that use it (koan_profile_windows.h). An extension belongs to one
// profile, as in Arc: the tabs and windows APIs show an extension of a Koan
// profile P the Koan windows as its own windows, and only P's tabs in them
// are listed, addressable and evented; the host's extensions see the same
// windows with only the host's tabs. A tab of another profile is to an
// extension what a missing tab is upstream. With the flag off every function
// here says no and gives back what it was given.
namespace koan {

// What an extension gets for the active tab when it is another profile's,
// where upstream has no "No tab with id" to give (tabs.captureVisibleTab,
// tabCapture).
inline constexpr char kOtherProfileTabError[] =
    "The active tab is in another profile.";
// windows.remove() of a Koan window from a Koan profile's extension: the
// window also holds the host's and other profiles' tabs.
inline constexpr char kSharedWindowError[] =
    "This window holds other profiles' tabs, so an extension can't close it.";

// --- Windows ---

// Whether `window` is a Koan window (a normal window of the host) that the
// extensions of `context`, a Koan profile (not its Incognito profile), see as
// theirs. False for the host (its windows are its own upstream), any other
// window, and with the flag off. For each place upstream matches a window to
// the extension's profile: windows_util::CanOperateOnWindow(),
// GetCurrentWindowController(), ExtensionTabUtil::GetTabById(),
// TabsQueryFunction::MatchesWindow(), the tabs, windows, tab groups and
// webNavigation event routers' windows.
bool ShowsWindowToExtensionsOf(BrowserWindowInterface* window,
                               content::BrowserContext* context);
bool ShowsWindowToExtensionsOf(const extensions::WindowController* window,
                               content::BrowserContext* context);

// ExtensionTabUtil::GetControllerFromWindowID() with a window id: the Koan
// window `window_id` names when `context`'s extensions see it, else null
// (upstream then looks among the windows of the extension's profile). Not in
// GetControllerInProfileWithId(), whose other callers (the action and side
// panel APIs) are #753's.
extensions::WindowController* FindWindowForExtensionsOf(
    content::BrowserContext* context,
    int window_id);

// The last active of `last_active` (upstream's last active window of
// `context`'s profile, or null) and the Koan windows `context`'s extensions
// see: tabs.query({lastFocusedWindow}), tabCapture.
BrowserWindowInterface* LastActiveWindowForExtensionsOf(
    content::BrowserContext* context,
    BrowserWindowInterface* last_active);

// The profile a window event about `window` is for when the router or the
// listener is `context`'s (WindowsEventRouter): `context`'s for a Koan window
// its extensions see, else the window's, as upstream.
Profile* WindowEventProfileFor(content::BrowserContext* context,
                               const extensions::WindowController* window);

// --- Tabs ---

// Whether `contents`, a tab in a window `context`'s extensions see, is hidden
// from them: it is another profile's tab (neither `context`'s profile nor its
// Incognito profile), or an agent's tab of their own profile that runs
// without its extensions ("What agents can use" > Your extensions off when
// it was made, containers::HasAgentProcessesWithoutExtensions(), #798). For
// the extension functions (they know their browser context) and the event
// routers (each is one profile's).
bool HidesTabFromExtensionsOf(content::BrowserContext* context,
                              content::WebContents* contents);

// HidesTabFromExtensionsOf() for ExtensionTabUtil::GetTabById(), which also
// serves the lookups by a tab's own context (messaging, webNavigation): not
// while a WebUI page's function runs (no extension), which sees every tab as
// in the listings.
bool HidesTabFromLookupOf(content::BrowserContext* context,
                          content::WebContents* contents);

// The same for `extension`, where upstream has only the extension
// (BrowserExtensionWindowController::CreateTabList(),
// ExtensionTabUtil::GetScrubTabBehavior()): its profile is the one whose
// registry holds this Extension object (each profile loads its own copy of
// an extension installed in several). An extension no loaded profile holds
// sees no tab. Null (a WebUI page calling the API) hides nothing, as
// upstream.
bool HidesTabFromExtension(const extensions::Extension* extension,
                           content::WebContents* contents);

// `contents`, or null when it is hidden from `extension`, whose function runs
// in `context`: the tabs functions that act on the current window's active
// tab when given no tab id (tabs.update, reload, goBack, getZoom,
// detectLanguage), so they answer "No selected tab" as without one. A WebUI
// page that may use the tabs API (no `extension`: chrome://bookmarks, the
// bookmarks side panel) sees every tab, as with #473's lists
// (space-extensions.md, "Callers with no extension").
content::WebContents* TabUnlessHiddenFrom(
    const extensions::Extension* extension,
    content::BrowserContext* context,
    content::WebContents* contents);

// --- Tab groups (Spaces) ---

// Whether the tab group `group` in `model` (a Space of a Koan window) is
// hidden from `context`'s extensions: the Space is another profile's (its
// real profile, or the window's for a Space of Default and any other group).
// tabGroups.get/query/update/move, tabs.group({groupId}) and the tabGroups
// events. A Space's profile is read from its tabs, so an empty group (the
// moment it is made, and when it closes) has the profile it last had with
// tabs; one never seen with tabs is the window's. An agent's Space whose tabs
// are hidden from its profile's extensions (HidesTabFromExtensionsOf()) is
// hidden from every extension (#798).
bool HidesGroupFromExtensionsOf(content::BrowserContext* context,
                                TabStripModel* model,
                                const tab_groups::TabGroupId& group);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_EXTENSION_TABS_H_
