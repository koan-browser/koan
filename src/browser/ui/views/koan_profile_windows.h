// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_WINDOWS_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_WINDOWS_H_

#include <optional>
#include <string>

#include "base/files/file_path.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "ui/base/page_transition_types.h"

class BrowserWindowInterface;
class GURL;
class Profile;
struct BrowserWindowCreateParams;
struct NavigateParams;

namespace base {
class CommandLine;
}

namespace content {
class NavigationHandle;
class WebContents;
}  // namespace content

// Real profiles have no windows of their own (#751, tracker #742,
// .agent/notes/upstream/real-profiles.md "Windows"). With
// features::kKoanRealProfiles on, a Koan profile P is a Chromium profile
// whose tabs live in the host profile's (Default's) windows, in the Spaces
// that use P. Whatever would open a normal window of P (a navigation with no
// window, chrome:// pages and downloads opened for P, an extension of P,
// New Window in one of P's app windows, --profile-directory) opens a tab of P
// in a Koan window instead, in a Space of P: the active Space if it uses P,
// else the first one that does, else a new one. P's popup and app windows
// stay real windows of P. With the flag off nothing here does anything.
namespace koan {

// Opens `url` as a new tab of `profile` (a Koan profile, or the host) in the
// last active Koan window (a new one if there is none, or if `new_window`), in
// a Space of that profile, and shows it unless `foreground` is false. Returns
// the tab's page, or null when no Koan window could open. The helper #750's
// "a Space's tabs open in its profile" can share.
content::WebContents* OpenTabInProfileSpace(
    Profile* profile,
    const GURL& url,
    ui::PageTransition transition = ui::PAGE_TRANSITION_AUTO_TOPLEVEL,
    bool foreground = true,
    bool new_window = false);

// Hooks.

// chrome::Navigate() (NavigateImpl(), browser_navigator.cc.patch), first: a
// navigation that would open a tab in a normal window of a Koan profile (no
// window given, a window the hooks below gave for one, a popup or app window
// of one that can't hold the tab, or "Open Link in New Window" from one's
// tab) opens a tab of it in a Koan window instead. Returns the navigation (a
// null handle when nothing navigated) when it did; nullopt leaves the
// navigation to upstream.
std::optional<base::WeakPtr<content::NavigationHandle>> NavigateInHostWindow(
    NavigateParams* params);

// Browser::Create() (browser.cc.patch), first: a normal window of a Koan
// profile is a window of the host instead. Changes `params.profile` to the
// host and returns the Koan profile, or returns null (nothing changed).
Profile* UseHostProfileForWindow(BrowserWindowCreateParams& params);
// Browser::Create(), last: the new tabs this task opens in `window` (with
// UseHostProfileForWindow()'s result; nothing if null) are `profile`'s
// (and in the next task, for a caller that makes the window with the
// callback form of CreateBrowserWindow()).
void WillHostProfileTabs(BrowserWindowInterface* window, Profile* profile);

// ScopedTabbedBrowserDisplayer (scoped_tabbed_browser_displayer.cc.patch)
// and extensions' browser_window_util::
// GetLastActiveNormalBrowserWithProfile() (browser_window_util.cc.patch),
// when `profile` has no normal window: for a Koan profile, the Koan window
// its tabs open in (the last active one), whose new tabs this task are
// `profile`'s. Null for any other profile, or with no Koan window open (the
// caller makes one, which Browser::Create() makes the host's).
BrowserWindowInterface* FindHostWindowForProfile(Profile* profile);

// WillHostProfileTabs() until the result goes: chrome.tabs.create() of an
// extension of `profile` in `window` when the window has no Space of it
// (PlaceExtensionTab(), #754). Nothing for another profile.
[[nodiscard]] base::ScopedClosureRunner HostProfileTabsInScope(
    BrowserWindowInterface* window,
    Profile* profile);

// web_app::ReparentWebContentsIntoBrowserImpl() (web_app_launch_utils.cc.
// patch), whose CHECK wants both windows of one profile: whether moving
// `contents` (a tab of a Koan profile) from `source` to `target` across
// profiles is right. Open in App moves a Koan profile's tab from a Koan window
// into the profile's app window; Open in Koan, or a link that leaves the
// app's scope, moves it from the app window into a Koan window, which then
// shows it in a Space of the profile. False when the windows' profiles are
// the same (upstream's case) or for any other move.
bool PrepareReparentAcrossProfiles(BrowserWindowInterface* source,
                                   content::WebContents* contents,
                                   BrowserWindowInterface* target);

// GetStartupProfilePath() (startup_browser_creator.cc.patch): the profile
// folder --profile-directory names, `dir`, or empty (the last used profile,
// the host) when it is a Koan profile's and this isn't an app's launch (an
// app's shortcut names its profile with --app-id: its windows are the
// profile's).
base::FilePath StartupProfileDirectory(const base::CommandLine& command_line,
                                       const base::FilePath& dir);

// StartupBrowserCreatorImpl::DetermineURLsAndLaunch()
// (startup_browser_creator_impl.cc.patch), around RestoreOrCreateBrowser():
// with --profile-directory naming a Koan profile, the new tabs the launch
// opens in a Koan window (its URLs, from OpenTabsInBrowser() or appended by a
// session restore) are that profile's, in a Space of it. Keep the result
// until the launch's window is filled.
[[nodiscard]] base::ScopedClosureRunner WillOpenStartupTabs(
    const base::CommandLine& command_line);

// Chromium's pinned-tab list (prefs::kPinnedTabs), which a start without
// session restore opens (#808). PinnedTabCodec's EncodePinnedTabs()
// (pinned_tab_codec.cc.patch): `tab`, the entry of the pinned tab (an
// Essential) `contents`, with the tab's Koan profile (its folder, under
// kTabProfileSessionKey) for a tab of one. A tab of the host is stored as
// before.
base::DictValue WithPinnedTabProfile(content::WebContents* contents,
                                     base::DictValue tab);
// PinnedTabCodec::ReadPinnedTabs(): the Koan profile folder stored with the
// entry `tab`, or empty.
std::string PinnedTabProfileOf(const base::DictValue& tab);

// StartupBrowserCreatorImpl::OpenTabsInBrowser()
// (startup_browser_creator_impl.cc.patch), around opening a startup tab in
// `window` whose stored Koan profile (PinnedTabProfileOf()) is `dir`: until
// the result goes, the window's new tab is that profile's (an Essential, so
// in its profile's grid). Nullopt: the profile is gone (deleted since) or the
// window isn't the host's, and the tab is left out rather than opened in the
// window's profile. With no `dir`, or the flag off, nothing changes.
[[nodiscard]] std::optional<base::ScopedClosureRunner> OpenStartupTabInProfile(
    BrowserWindowInterface* window,
    const std::string& dir);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_WINDOWS_H_
