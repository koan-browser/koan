// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_EXTENSION_TABS_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_EXTENSION_TABS_H_

#include <optional>
#include <set>
#include <string>

#include "components/tab_groups/tab_group_id.h"

class BrowserWindowInterface;
class Profile;
class TabListInterface;
class TabStripModel;

namespace content {
class BrowserContext;
class WebContents;
}  // namespace content

namespace extensions {
class Extension;
class WindowController;
}  // namespace extensions

namespace tabs {
class TabInterface;
}  // namespace tabs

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
// tabs.move() of a tab to a window with Spaces but none of the tab's profile:
// it would land in another profile's Space.
inline constexpr char kNoProfileSpaceError[] =
    "That window has no Space of this tab's profile.";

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

// --- Tab indexes (#796) ---
//
// A tab's `index` for an extension is its place among the tabs of its window
// that the extension sees: its profile's, and never Zen's hidden empty tab
// nor an agent's tab hidden from it (HidesTabFromExtensionsOf(), #798), so
// the tabs it doesn't see leave no gaps and no index names one. Indexes an
// extension passes are read the same way. Only for an extension with the flag
// on: with it off, and for a WebUI page that may use the tabs API (no
// extension), every index is the window's, as upstream.

// The index `context`'s extensions see for the place `index` of `list`,
// counted as if `without` (a tab of `list`, or null) weren't in it: the
// number of tabs they see before it. The tabs event router's onMoved,
// onAttached (`without` the tab itself, at its new place).
int ExtensionTabIndex(content::BrowserContext* context,
                      TabListInterface& list,
                      const tabs::TabInterface* without,
                      int index);

// ExtensionTabIndex() of the tab at `index` of `list` for `extension`, where
// upstream knows only the extension: ExtensionTabUtil::CreateTabObject(), so
// every tab object (tabs.query/get, the windows API, the tabs events) has
// it. `index` as is with no `list` or extension, or for no tab (-1).
int ExtensionTabIndexFor(const extensions::Extension* extension,
                         TabListInterface* list,
                         int index);

// onDetached's old position: `index` was the tab's place in the window
// `window_id` (a window id for extensions) before it left.
int ExtensionTabIndexInWindow(content::BrowserContext* context,
                              int window_id,
                              int index);

// The window's index of the tab `extension`, whose function runs in
// `context`, sees at `index` (tabs.query({index})): -1 as is, and
// `list.GetTabCount()` (no tab) when it sees no tab there.
int ModelTabIndex(content::BrowserContext* context,
                  const extensions::Extension* extension,
                  TabListInterface& list,
                  int index);

// tabs.highlight(): `indices` and `active`, the extension's, become the
// window's. Returns the first index at which it sees no tab, if any (the
// caller's "No tab at index" names it), and then changes nothing.
std::optional<int> ToModelTabIndices(content::BrowserContext* context,
                                     const extensions::Extension* extension,
                                     TabListInterface& list,
                                     std::set<int>& indices,
                                     int& active);

// Whether indexes are read among the extension's profile's tabs at all: an
// extension (not a WebUI page) with the flag on.
bool MapsTabIndexes(content::BrowserContext* context,
                    const extensions::Extension* extension);

// tabs.move() of the tab at `tab_index` of `window` to the extension's
// `index` (-1, or past its last tab: after its last tab): moves it right
// before the tab the extension sees at `index`, or right after its last one,
// of the same pinned state, and returns its window index. In a window with
// Spaces it goes into that tab's Space (upstream's move would put a tab at a
// Space's edge in no Space, and Koan back into its own); with none of its
// own there (a move from another window), to the end of its Space, or of the
// first Space of its profile. So it never lands in another profile's Space,
// nor into or out of an agent's Space (IsAgentSpace()), and is never placed
// next to a tab the extension doesn't see.
// Stays put when the extension sees no other place for it. With the flag off
// or no extension it moves nothing and gives back `index`, for upstream's
// move.
int MoveTabForExtension(content::BrowserContext* context,
                        const extensions::Extension* extension,
                        BrowserWindowInterface* window,
                        int tab_index,
                        int index);

// tabs.move() of `contents` to another window, `window`: false, with
// `error`, when the window has Spaces and none of the tab's profile (an
// agent's Space doesn't count), which the tab would land outside of.
// Otherwise the tab goes to the end of the window first (`index` becomes
// -1), and MoveTabForExtension() puts it in place: upstream would refuse an
// index inside a Space (group contiguity) and leave the tab out of every
// Space, which puts it into the shown one.
bool PrepareTabMoveToWindow(content::BrowserContext* context,
                            const extensions::Extension* extension,
                            content::WebContents* contents,
                            BrowserWindowInterface* window,
                            int& index,
                            std::string* error);

// --- Recently closed tabs (chrome.sessions) ---

// The profile whose Recently Closed (TabRestoreService) `profile`'s
// extensions read and restore from: the host's for a Koan profile, whose
// tabs close in the host's windows and are recorded there with their profile
// (#752's `koan.tab_profile`; koan_extension_events.h's HidesClosedEntry()
// leaves the others' out). `profile` otherwise.
Profile* ClosedTabsProfileFor(Profile* profile);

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

// What the tabGroups event router of `context` does with a change of `group`
// in `model` (#796). Upstream reports a new group before Koan has written
// its Space, so its profile isn't known yet: a Space Koan is making waits,
// and its onCreated is sent with the change that writes it (its visuals,
// after its tabs carry its profile), to its profile's extensions only;
// nothing about it is sent before. Otherwise HidesGroupFromExtensionsOf().
enum class GroupChangeRoute {
  kSend,          // Send the change's event.
  kHide,          // Send nothing.
  kCreatedFirst,  // Send onCreated, then the change's event.
};
GroupChangeRoute RouteGroupChange(content::BrowserContext* context,
                                  TabStripModel* model,
                                  const tab_groups::TabGroupId& group,
                                  bool created,
                                  bool closed);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_EXTENSION_TABS_H_
