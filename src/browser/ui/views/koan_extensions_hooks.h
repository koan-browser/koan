// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_EXTENSIONS_HOOKS_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_EXTENSIONS_HOOKS_H_

#include <string_view>

#include "base/functional/callback_forward.h"

class BrowserWindowInterface;
class Profile;
class TabListInterface;

namespace content {
class BrowserContext;
class RenderFrameHost;
class WebContents;
struct ContextMenuParams;
}  // namespace content

namespace extensions {
class Extension;
class MenuItem;
}  // namespace extensions

namespace views {
class View;
}

// Extensions in Zen's single toolbar (issue #73). Chromium's extensions
// container stays in the toolbar, which Koan hides there; its popups and its
// extensions menu point at what is on screen instead.
namespace koan {

// Where the popup of the extension `action_id` (or, for an empty id, the
// extensions menu) points while Koan hides the toolbar: the extension's
// button in the sidebar's URL pill if it is showing, else what the page's
// bubbles point at (GetBubbleAnchorView() in koan_url_bar.h, the pill's site
// icon). Null where the toolbar is there: the anchor is upstream's.
// `container` is the toolbar's extensions container. Called from
// ExtensionsToolbarDesktop::GetReferenceButtonForPopup(),
// GetExtensionsButtonAnchor() and GetPopupArrow().
views::View* GetExtensionsAnchorView(const views::View* container,
                                     std::string_view action_id);

// A popup of an extension closed: the sidebar's buttons that it kept shown
// may hide (there is no observer for it, and polling for it wakes the
// browser up while it is idle). Called from
// ExtensionsToolbarDesktop::OnPopupClosed(), after the popup's state is gone.
void OnExtensionPopupClosed(const views::View* container);

// Whether the toolbar shows no button for the extension `action_id` in
// `browser`: the active tab's Space profile has it off (#473,
// koan_container_extensions.h), or, with real profiles, `browser` is another
// profile's than the active tab's (the moment before the container follows
// the tab, koan_profile_extensions.h). Called from
// ExtensionsToolbarDesktop::UpdateIconVisibility(), which UpdateAllIcons()
// runs for every icon on each tab switch. Defined in koan_space_extensions.cc.
bool HidesExtensionAction(BrowserWindowInterface* browser,
                          std::string_view action_id);

// The filter of the page context menu's extension items: upstream's
// extensions::context_menu_helpers::MenuItemMatchesParams(`params`), and no
// item of an extension that is off in `frame`'s Space profile (#473), so it
// gets no onClicked with the page's address, selection or tab, and no
// activeTab. The list is taken now, for the menu's lifetime. Called from
// RenderViewContextMenu's constructor. Defined in koan_space_extensions.cc.
base::RepeatingCallback<bool(const extensions::MenuItem*)>
ExtensionMenuItemFilter(content::RenderFrameHost& frame,
                        const content::ContextMenuParams& params);

// Real profiles (#753, tracker #742, .agent/notes/upstream/real-profiles.md,
// koan_profile_extensions.h): with features::kKoanRealProfiles on, a Koan
// window holds tabs of several Chromium profiles, and its extensions UI is the
// active tab's profile's. Off, each of these is upstream's behaviour. Defined
// in koan_profile_extensions.cc.

// The window Navigate() works in: `window`, or the Koan window a profile's
// view of it (KoanProfileWindow, koan_profile_window.h) stands for, so a tab
// opened from the extensions UI lands like any other (#750). Called first in
// Navigate().
BrowserWindowInterface* UnwrapProfileWindow(BrowserWindowInterface* window);

// Whether `tab` is of another real profile than `context` (an off-the-record
// profile counts as its original). Called from HasPopupOnActiveTab()
// (extension_action_api.cc): chrome.action.openPopup() of an extension of
// another profile than the active tab's opens nothing.
bool IsOtherProfilesTab(content::BrowserContext* context,
                        content::WebContents* tab);

// Whether the shortcuts of the extensions of `context` are off in the window
// of `tab_list`: its active tab is another real profile's. Called from
// ExtensionKeybindingRegistry::ExecuteCommands(), which then passes the key
// on, to the registry of the active tab's profile.
bool IsCommandOffInWindow(content::BrowserContext* context,
                          TabListInterface* tab_list);

// Whether `extension` isn't the one enabled in `contents`' profile (it is
// another profile's, or not there). Called from
// ExtensionActionRunner::RunAction(), which then runs nothing: the action of
// an extension the tab's profile doesn't have has no ExtensionAction there
// (the audit's crash row 4).
bool IsOtherProfilesExtension(content::WebContents* contents,
                              const extensions::Extension& extension);

// The Koan window for the post-install UI of an extension installed in the
// real profile `profile`, which has no window of its own: the last active one
// whose active tab is the profile's, else one with a tab of it, else the last
// active Koan window. Null with the flag off or for a profile Koan doesn't
// list (upstream finds or makes the profile's window). Called from
// FindOrCreateVisibleBrowser() in extension_install_ui_desktop.cc.
BrowserWindowInterface* FindWindowForProfile(Profile* profile);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_EXTENSIONS_HOOKS_H_
