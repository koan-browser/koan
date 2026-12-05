// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_PREFS_H_
#define KOAN_BROWSER_KOAN_PREFS_H_

class PrefRegistry;
class PrefRegistrySimple;

namespace user_prefs {
class PrefRegistrySyncable;
}

// Koan's prefs belong to the regular profile. Incognito windows read and
// write them through Profile::GetOriginalProfile()->GetPrefs(), never their
// own PrefService: a write there would land in incognito's in-memory layer
// and hide later changes, so the window would drift from the others and from
// Koan's settings.
namespace koan::prefs {

// The expanded sidebar's default width, and where a double-click on its edge
// puts it back: Zen's kDefaultSidebarWidth on macOS (ZenCustomizableUI).
// Chromium's is tabs::kVerticalTabStripDefaultUncollapsedWidth, 240.
inline constexpr int kSidebarDefaultWidth = 230;

// Koan's look (issue #48), local-state prefs because colours are mixed
// per colour-provider key, which knows no profile. The style is shadcn/ui's
// design system ("shadcn", the default) or Zen's ("zen"); the mode, base
// colour, accent and pasted theme apply to the shadcn style only (the Zen
// style follows the system's light or dark mode). Names are
// koan::look::StyleToString() & co. The style's default is not written to
// the profile, so a user who never chose one follows the default (shadcn
// since 2026-11-11, Zen before); one who picked a style keeps it.
// - kLookMode: "auto" (the system), "light" or "dark" (the default).
// - kLookBase: black (default: Koan's near-black Zinc), or shadcn's base
//   colours neutral, zinc, slate, stone, gray.
// - kLookAccent: none (default), blue, green, orange, red, rose, violet,
//   yellow.
// - kLookCustomCss: a theme pasted from ui.shadcn.com/themes or tweakcn.com,
//   applied over the base colour and accent; empty for none.
inline constexpr char kLookStyle[] = "koan.look.style";
inline constexpr char kLookMode[] = "koan.look.mode";
inline constexpr char kLookBase[] = "koan.look.base";
inline constexpr char kLookAccent[] = "koan.look.accent";
inline constexpr char kLookCustomCss[] = "koan.look.custom_css";
// Zen's zen.theme.acrylic-urlbar (default off): the floating URL bar is a
// glass pane, translucent with the page blurred behind it. Both styles.
inline constexpr char kLookAcrylicUrlBar[] = "koan.look.acrylic_urlbar";

// Zen's zen.haptic-feedback.enabled (default on): the trackpad ticks as a
// dragged tab or Space button moves a slot and as the theme picker's sliders
// pass a step (koan::PlayHapticFeedback()). macOS only; a local-state pref, as
// Zen's is the application's.
inline constexpr char kHapticFeedback[] = "koan.haptic_feedback";

// Updates (koan_updates.h): Koan's tagged GitHub releases. All local-state
// prefs, as Zen's zen.updates.* are the application's.
//
// Check the latest release's signed manifest at most every 12 hours. On by
// default; never from an Incognito window.
inline constexpr char kUpdatesCheckEnabled[] = "koan.updates.check_enabled";
// When the last check ran (whatever its outcome).
inline constexpr char kUpdatesLastCheck[] = "koan.updates.last_check";
// The last manifest that verified, as fetched: verified again before each
// use, so the notice can wait for a window (or for the check to be turned
// back on) across restarts.
inline constexpr char kUpdatesLatestManifest[] = "koan.updates.latest_manifest";
// The version "Update Available!" was last shown for (it shows once per
// version).
inline constexpr char kUpdatesNotifiedVersion[] =
    "koan.updates.notified_version";
// Zen's zen.updates.show-update-notification (default on): the sidebar's
// "Update Complete!" after a launch of a build other than the last launch's.
inline constexpr char kUpdatesShowUpdateNotification[] =
    "koan.updates.show_update_notification";
// The build of the last launch (Zen's zen.updates.last-version and
// last-build-id): Koan's and Chromium's versions, updates::BuildStamp().
inline constexpr char kUpdatesLastBuild[] = "koan.updates.last_build";
// Firefox's app.update.auto, on the Mac (koan_update_installer.h): true (the
// default) is "Automatically download and install updates", false is "Check
// for updates, but let me choose to install them" (nothing downloads until
// the user clicks Update).
inline constexpr char kUpdatesAutoInstall[] = "koan.updates.auto_install";
// A version that was rolled back or failed to install, and isn't installed
// automatically until held_until (null: for good), how often it failed
// (updates::InstallHold). The release page is offered for it instead.
inline constexpr char kUpdatesHeldVersion[] = "koan.updates.held_version";
inline constexpr char kUpdatesHeldUntil[] = "koan.updates.held_until";
inline constexpr char kUpdatesHeldCount[] = "koan.updates.held_count";
// Obsolete: the check of develop's newest commit (before #549). Cleared at
// startup. Remove after 2027-03.
inline constexpr char kUpdatesLatestCommitObsolete[] =
    "koan.updates.latest_commit";
inline constexpr char kUpdatesLatestCommitTimeObsolete[] =
    "koan.updates.latest_commit_time";
inline constexpr char kUpdatesNotifiedCommitObsolete[] =
    "koan.updates.notified_commit";

// Whether compact mode (auto-hiding sidebar and toolbar) is on. Applies to
// every window of the profile.
inline constexpr char kCompactModeEnabled[] = "koan.compact_mode.enabled";

// What compact mode hides (Zen's "Compact Mode" submenu and settings,
// `zen.view.compact.hide-tabbar` / `hide-toolbar`): one of the values below,
// by default the sidebar, like Zen. With single toolbar there is no top
// toolbar, so compact mode hides just the sidebar.
inline constexpr char kCompactModeHide[] = "koan.compact_mode.hide";
inline constexpr char kCompactModeHideSidebar[] = "sidebar";
inline constexpr char kCompactModeHideToolbar[] = "toolbar";
inline constexpr char kCompactModeHideBoth[] = "both";

// Zen's "Briefly make the toolbar popup when switching or opening new tabs in
// compact mode" (`zen.view.compact.toolbar-flash-popup`): the hidden sidebar
// pops up for 800 ms when the active tab changes. Off by default, like Zen.
inline constexpr char kCompactModeToolbarFlashPopup[] =
    "koan.compact_mode.toolbar_flash_popup";

// Zen's zen.view.compact.show-background-tab-toast: the "New background tab
// opened!" toast while compact mode hides the sidebar. On by default, like
// Zen.
inline constexpr char kCompactModeShowBackgroundTabToast[] =
    "koan.compact_mode.show_background_tab_toast";

// Zen's "Tabs on the right" (`zen.tabs.vertical.right-side`): the sidebar is
// on the right of the window, everything mirrored.
inline constexpr char kTabsOnRight[] = "koan.tabs.on_right";

// Zen's "Show New Tab Button on Tab List" (`zen.tabs.show-newtab-vertical`):
// the "+ New Tab" row above the unpinned tabs. On by default, like Zen.
inline constexpr char kShowNewTabVertical[] = "koan.tabs.show_newtab_vertical";

// Zen's "Move the new tab button to the top"
// (`zen.view.show-newtab-button-top`): the "+ New Tab" row sits above a Space's
// unpinned tabs and new tabs open at the top of the Space. Off: the row sits
// after the last tab and new tabs open at the end of the Space. On by default,
// like Zen.
inline constexpr char kShowNewTabButtonTop[] =
    "koan.view.show_newtab_button_top";

// Whether the "Sidebar hidden!" toast was shown, after a drag of the
// sidebar's edge hid the sidebar (`zen.view.compact.drag-collapse-hint-seen`).
// Zen shows it once.
inline constexpr char kCompactModeDragCollapseHintSeen[] =
    "koan.compact_mode.drag_collapse_hint_seen";

// Zen's single-toolbar layout: no top toolbar; navigation and a URL pill at
// the top of the sidebar. On by default, like Zen.
inline constexpr char kSingleToolbarEnabled[] = "koan.single_toolbar";

// How the URL bar opens when the address is edited (Zen's
// zen.urlbar.behavior): "normal" edits it in place (in the sidebar's URL
// pill), "floating-on-type" (Zen's default) floats over the page when the bar
// is opened with the keyboard (Cmd+L, Cmd+T) and edits in the pill after a
// click on it (typing then never floats it), "float" floats over the page
// right away.
inline constexpr char kUrlBarBehavior[] = "koan.urlbar.behavior";
inline constexpr char kUrlBarBehaviorNormal[] = "normal";
inline constexpr char kUrlBarBehaviorFloatingOnType[] = "floating-on-type";
inline constexpr char kUrlBarBehaviorFloat[] = "float";

// Zen's zen.urlbar.replace-newtab: Ctrl+T and the sidebar's new-tab button
// open the URL bar instead of a tab; a tab opens only with what the user
// opens from it. On by default, like Zen.
inline constexpr char kUrlBarReplaceNewTab[] = "koan.urlbar.replace_newtab";

// Zen's zen.urlbar.single-toolbar-show-copy-url: a copy-URL button in the
// sidebar's URL pill on hover. On by default, like Zen.
inline constexpr char kUrlBarShowCopyUrl[] = "koan.urlbar.show_copy_url";

// Whether windows show their active Space's theme (Zen's per-Space
// gradient themes).
inline constexpr char kWorkspaceTint[] = "koan.workspaces.tint";

// Zen's dark theme styles: 0 default, 1 night (AMOLED), 2 colorful.
inline constexpr char kDarkThemeStyle[] = "koan.theme.dark_style";

// Whether the theme picker shows the custom colour list
// (zen.theme.gradient.show-custom-colors, off by default like Zen's).
inline constexpr char kShowCustomColors[] =
    "koan.theme.gradient.show_custom_colors";

// How the user moves between Spaces (Zen's about:config prefs, with Zen's
// defaults):
// - kWorkspacesWrapAround: past the last Space comes the first, and the
//   other way (zen.workspaces.wrap-around-navigation, on).
// - kWorkspacesNaturalScroll: the wheel and the touchpad swipe go the other
//   way round (zen.workspaces.natural-scroll, off).
// - kWorkspacesScrollModifierKey: the key that makes a vertical wheel over
//   the sidebar switch Space (zen.workspaces.scroll-modifier-key): "ctrl"
//   (the default), "alt" (Option on macOS), "shift" or "meta" (Cmd on macOS).
//   A horizontal wheel needs none.
// - kWorkspacesSwipeEdgeActions: a two-finger swipe past the Space next to the
//   Library opens the Library, and one past the Space at the other end
//   offers to create a Space, instead of wrapping around
//   (zen.workspaces.swipe-actions.edge-actions, on; about:config only in Zen,
//   so no setting here either). Shortcuts and the wheel still wrap.
inline constexpr char kWorkspacesWrapAround[] =
    "koan.workspaces.wrap_around_navigation";
inline constexpr char kWorkspacesNaturalScroll[] =
    "koan.workspaces.natural_scroll";
inline constexpr char kWorkspacesScrollModifierKey[] =
    "koan.workspaces.scroll_modifier_key";
inline constexpr char kWorkspacesSwipeEdgeActions[] =
    "koan.workspaces.swipe_actions.edge_actions";

// Zen's zen.workspaces.separate-essentials (on): the Essentials grid shows
// only the Essentials of the active Space's profile, and Spaces with the same
// profile share a grid (#479, koan_essentials_profiles.h). Off, every Space
// shows every Essential.
inline constexpr char kWorkspacesSeparateEssentials[] =
    "koan.workspaces.separate_essentials";

// Keep history apart for each profile (#474,
// .agent/notes/upstream/space-history.md): the URL bar's history suggestions
// and Switch to Tab show the active Space profile's pages only, and the
// Library's History shows that profile unless asked for another. On by
// default. Off, they show every profile's, as before. Visits record their
// profile either way.
inline constexpr char kSpacesSeparateHistory[] =
    "koan.workspaces.separate_history";

// Arc's ConfirmInterProfileMoveDialog (#756): Koan asks before a user's move
// of a tab into a Space of another profile (Move To, a drop on a Space, a
// split by drag, a route, Set Profile), since the tab reopens there. On by
// default; the question's "Don't ask again" (or Settings > Tab Management >
// Profiles) turns it off.
inline constexpr char kAskBeforeProfileMove[] =
    "koan.workspaces.ask_before_profile_move";

// Obsolete: until the tint became per window (a window's user colour
// override, KoanWorkspaceController::ApplySpaceColor()), Koan set the Space's
// colour as the profile's user colour and kept the user's own here (0: none).
// Read once to give a profile its own colour back, then cleared
// (MigrateWorkspaceTint()). Remove after 2027-03.
inline constexpr char kWorkspaceTintApplied[] = "koan.workspaces.tint_applied";
inline constexpr char kWorkspaceTintSavedColor[] =
    "koan.workspaces.tint_saved_color";
inline constexpr char kWorkspaceTintSavedVariant[] =
    "koan.workspaces.tint_saved_variant";

// The Spaces of the window the user was in last, so a window that opens
// without a session restore and without another window (startup set to the
// New Tab page or to pages; macOS's new window after the last one closed)
// gets them back (KoanWorkspaceController::RecreateStoredSpaces()): a list of
// {"title": "<icon> <name>", "color": tab_groups::TabGroupColorId,
// "active": bool, "pinned": [koan::StoredTab]}, in order: "pinned" is the
// Space's pinned tabs (not its folders' tabs, which kFolderList keeps), which
// come back unloaded with it (Zen restores only the pinned tabs when it
// doesn't resume the session). The session holds the Spaces otherwise (their
// tab groups).
inline constexpr char kWorkspaceList[] = "koan.workspaces.list";

// Zen's window sync (zen.window-sync.enabled, ZenWindowSync.sys.mjs): every
// normal window of the profile shows the same Spaces, Essentials and pinned
// tabs (KoanWindowSync). Read when a window opens: a window open already
// stays as it is.
inline constexpr char kWindowSyncEnabled[] = "koan.window_sync.enabled";
// Zen's zen.window-sync.sync-only-pinned-tabs: only Essentials and pinned
// tabs sync, normal tabs stay in their window. Zen 1.24b's default is false
// (every tab syncs); Koan's is true until normal tab sync exists, and false
// changes nothing yet.
inline constexpr char kWindowSyncOnlyPinned[] =
    "koan.window_sync.sync_only_pinned";
// The synced state itself (koan::window_sync::WindowSyncModel::ToValue()):
// {"spaces": [...], "items": [...]}. A window that opens with nothing to
// restore takes it, and a restored window is reconciled to it.
inline constexpr char kWindowSyncState[] = "koan.window_sync.state";
// Zen's zen.window-sync.open-link-in-new-unsynced-window: a link opened in a
// new window (while synced windows are open) opens a New Blank Window.
inline constexpr char kWindowSyncOpenLinksInBlankWindow[] =
    "koan.window_sync.open_links_in_blank_window";
// Zen's zen.window-sync.prefer-unsynced-windows (off): New Window opens a
// New Blank Window, and New Blank Window a synced window.
inline constexpr char kWindowSyncPreferBlankWindows[] =
    "koan.window_sync.prefer_blank_windows";

// Zen's Glance settings (zen.glance.enabled, zen.glance.activation-method):
// whether Glance is on, and which modifier+click previews a link: "alt"
// (Zen's default on every platform, Option on macOS), "ctrl", "shift" or
// "meta" (Cmd on macOS). Renderers get them on their command line when they
// start and pushed on a change (koan_renderer_switches.h), so a change
// reaches the pages already open, as in Zen; the browser side reads them on
// each click.
inline constexpr char kGlanceEnabled[] = "koan.glance.enabled";
inline constexpr char kGlanceActivationMethod[] =
    "koan.glance.activation_method";
// Zen's zen.glance.open-essential-external-links: a link from a pinned tab
// or Essential that opens a new tab on another site opens in Glance instead.
inline constexpr char kGlanceOpenPinnedExternalLinks[] =
    "koan.glance.open_essential_external_links";
// Zen's zen.glance.enable-contextmenu-search: the context menu's "Search
// ... for" opens its results in Glance.
inline constexpr char kGlanceContextMenuSearch[] =
    "koan.glance.enable_contextmenu_search";

// The user's own keyboard shortcuts, set in Koan's settings: a
// dictionary from a shortcut's id (koan_shortcut_table.h) to its key, or to
// no key if the user cleared it. Actions not listed keep their default keys.
inline constexpr char kShortcuts[] = "koan.shortcuts";

// Zen's Tab Management settings (zen-default-prefs.js, with Zen's defaults).
// Closing the active tab selects the most recently used tab, not a
// neighbour, when the closed tab's opener doesn't decide
// (zen.tabs.select-recently-used-on-close).
inline constexpr char kSelectRecentlyUsedOnClose[] =
    "koan.tabs.select_recently_used_on_close";
// Back in a tab with no history closes it and returns to the tab that opened
// it (zen.tabs.close-on-back-with-no-history).
inline constexpr char kCloseOnBackWithNoHistory[] =
    "koan.tabs.close_on_back_with_no_history";
// What the URL bar opens from a pinned tab or Essential on another site goes
// to a new tab, so the pinned tab keeps its site
// (zen.tabs.open-pinned-in-new-tab).
inline constexpr char kOpenPinnedInNewTab[] =
    "koan.tabs.open_pinned_in_new_tab";
// Ctrl+Tab cycles within the Essentials (pinned tabs) or within the
// workspace's tabs, whichever the active tab belongs to
// (zen.tabs.ctrl-tab.ignore-essential-tabs).
inline constexpr char kCtrlTabWithinKind[] = "koan.tabs.ctrl_tab_within_kind";
// Ctrl+Tab skips tabs that haven't loaded yet (discarded or not yet
// restored; zen.tabs.ctrl-tab.ignore-pending-tabs).
inline constexpr char kCtrlTabSkipPending[] = "koan.tabs.ctrl_tab_skip_pending";
// Koan's own (Arc's auto-archive, #482; Zen has none): close normal tabs
// not used for this many hours (0, the default: never; 12, 24, 168 or 720).
// koan_tab_auto_close.h has the rules.
inline constexpr char kAutoCloseTabsAfterHours[] =
    "koan.tabs.auto_close_after_hours";
// When the one-time notice before the first automatic close was shown (a
// time; unset: not yet). Tabs close only once it has been up a while
// (koan::auto_close::NoticeLongEnoughAgo()).
inline constexpr char kAutoCloseNoticeTime[] =
    "koan.tabs.auto_close_notice_time";
// The tabs closed automatically, newest first, for the Library's closed tabs
// (koan::auto_close::ClosedTab).
inline constexpr char kAutoClosedTabs[] = "koan.tabs.auto_closed";

// Command palette: whether typing in the URL bar suggests matching actions
// (Zen's zen.urlbar.suggestions.quick-actions). The ">" list works either
// way.
inline constexpr char kCommandPaletteSuggestions[] =
    "koan.command_palette.suggestions";

// Command palette: how often each action was run (up to 5) or passed over
// (down to -5), by command id (Zen's zen.urlbar.suggestions-learner).
inline constexpr char kCommandPaletteUsage[] = "koan.command_palette.usage";

// What closing a pinned tab or an Essential does (Ctrl+W, its close button,
// a middle click), Zen's zen.pinned-tab-manager.close-shortcut-behavior:
// "close", "reset", "switch", "reset-switch", "unload-switch" or, the
// default, "reset-unload-switch" (back to the pinned URL, unload the tab and
// switch to the next one).
inline constexpr char kPinnedTabCloseShortcutBehavior[] =
    "koan.pinned_tabs.close_shortcut_behavior";

// Whether pinned tabs and Essentials come back at their pinned URL on
// startup, Zen's zen.pinned-tab-manager.restore-pinned-tabs-to-pinned-url
// (off by default).
inline constexpr char kPinnedTabRestoreToPinnedUrl[] =
    "koan.pinned_tabs.restore_to_pinned_url";

// The folders of the window the user is in, with their tabs (folder tabs are
// pinned tabs): restored, unloaded, in a window that opens without a session
// restore (startup set to the New Tab page or to pages), as Zen restores the
// pinned tabs and folders then. KoanFolderController keeps it.
inline constexpr char kFolderList[] = "koan.folders.list";
// The Library section shown last, opened next ("downloads", "spaces",
// "history"; Zen's zen.library.last-tab).
inline constexpr char kLibraryLastSection[] = "koan.library.last_section";
// Whether the Library's History lists closed tabs instead of history (Zen's
// zen.library.history.closed-tabs).
inline constexpr char kLibraryHistoryClosedTabs[] =
    "koan.library.history_closed_tabs";

// Zen's media controller in the sidebar (zen.mediacontrols.enabled).
inline constexpr char kMediaControlsEnabled[] = "koan.media_controls.enabled";

// Zen's download animation (zen.downloads.download-animation).
inline constexpr char kDownloadAnimation[] =
    "koan.downloads.download_animation";

// Dragging the window from empty space at the top of the page
// (zen.view.drag-window-from-content).
inline constexpr char kDragWindowFromContent[] =
    "koan.view.drag_window_from_content";

// Zen's Space routing (ZenSpaceRoutingManager.sys.mjs, its
// zen-space-routing.jsonlz4): the routes, a list of {"reference", "match_type"
// ("contains", "equal-to" or "regex"), "space" (a Space's name, "" for the
// most recent one)} in order (koan_space_routes.h), and the Space links from
// other apps open in when no route matches ("" for the most recent one).
inline constexpr char kSpaceRoutes[] = "koan.space_routing.routes";
inline constexpr char kSpaceRoutingExternalDefault[] =
    "koan.space_routing.external_default";
// Where links from other apps open when no route takes them (#472): in a
// Space (kExternalLinksInSpace, the routing above) or in a quick window
// (kExternalLinksInQuickWindow, Arc's Little Arc; koan_quick_window.h).
inline constexpr char kExternalLinksOpenIn[] =
    "koan.space_routing.external_links_open_in";
inline constexpr char kExternalLinksInSpace[] = "space";
inline constexpr char kExternalLinksInQuickWindow[] = "quick-window";
// Renaming any sidebar tab by double-clicking its label, and "Change Label…"
// in its menu (zen.tabs.rename-tabs).
inline constexpr char kRenameTabs[] = "koan.tabs.rename_tabs";
// The page-load progress bar above the selected tab's page
// (zen.view.enable-loading-indicator).
inline constexpr char kLoadingIndicator[] = "koan.view.loading_indicator";
// Whether sidebar tabs keep their favicon while loading instead of
// Chromium's spinner (zen.theme.hide-tab-throbber).
inline constexpr char kHideTabThrobber[] = "koan.theme.hide_tab_throbber";

// Whether the bookmarks bar may show at all. Zen has none, so Koan's default
// is no bar anywhere (also on the new tab page, and after an import, which
// would turn Chromium's own setting on); Koan's settings turn it on. Gated in
// BookmarkBarController::ShouldShowBookmarkBar() by a hook patch that reads
// this pref by name: keep the name in
// patches/chrome/browser/ui/bookmarks/bookmark_bar_controller.cc.patch.
inline constexpr char kBookmarksBarShow[] = "koan.bookmarks_bar.show";
// Zen's bookmarks per Space (koan/browser/ui/views/koan_bookmark_spaces.h):
// the bookmarks bar, the bookmark menus and the URL bar's bookmark
// suggestions show the active Space's bookmarks and those of no Space. Zen
// has no setting; on by default, as Zen. Off, every bookmark shows (their
// Spaces are kept).
inline constexpr char kBookmarksPerSpace[] = "koan.bookmarks.per_space";
// What a new tab page shows: "koan" (the default) is Koan's blank page in the
// theme's colours, like Zen's new tab; "chromium" is Chromium's own new tab
// page. Koan's own setting. A new tab page set by policy or by an extension
// wins over both.
inline constexpr char kNewTabPage[] = "koan.newtab.page";
inline constexpr char kNewTabPageKoan[] = "koan";
inline constexpr char kNewTabPageChromium[] = "chromium";

// Whether the welcome screen was shown (zen.welcome-screen.seen).
inline constexpr char kWelcomeScreenSeen[] = "koan.welcome_screen.seen";

// Settings > Import's "Spaces and pinned tabs" checkbox (#363), as Chromium's
// import_dialog_* prefs keep its other checkboxes: on by default, set by the
// welcome's import step. Named in the hook patch to
// import_data_dialog.html.ts: keep the name there.
inline constexpr char kImportDialogSpaces[] = "koan.import_dialog.spaces";
// Its "Settings and site permissions" checkbox (#647), the same way.
inline constexpr char kImportDialogSettings[] = "koan.import_dialog.settings";
// Its "Open tabs" checkbox (#646), the same way. Named in the hook patch to
// import_data_dialog.html.ts: keep the name there.
inline constexpr char kImportDialogOpenTabs[] = "koan.import_dialog.open_tabs";
// Its "Cookies and site data (stay signed in)" checkbox (#644; upstream's
// COOKIES item), the same way.
inline constexpr char kImportDialogCookies[] = "koan.import_dialog.cookies";
// The browser the last import was from (#648; koan_import_sources.h,
// SavedImportSource()): written by every import from a browser, for #655's
// "Replace with <browser>'s data". Not synced.
inline constexpr char kImportSource[] = "koan.import.source";
// A replace (#655) swapped in a fresh profile, which imports from
// kImportSource by itself (the welcome's kReplaceImport) until it succeeds.
inline constexpr char kImportReplacePending[] = "koan.import.replace_pending";
// The replace's import has been shown once: if it is still pending at a later
// start, it didn't finish, and the welcome offers to restore the previous
// data (#655).
inline constexpr char kImportReplaceStarted[] = "koan.import.replace_started";
// The one-time card offering the rest from the old browser (#655) was shown.
inline constexpr char kImportRestOffered[] = "koan.import.rest_offered";

// Settings > Import's "Extensions and their settings" checkbox (#645), as
// kImportDialogSpaces. Named in the hook patch to import_data_dialog.html.ts.
inline constexpr char kImportDialogExtensions[] =
    "koan.import_dialog.extensions";

// The imported extensions still to install (koan_extension_import.h): those
// the Chrome Web Store couldn't be reached for, and uBlock Origin's settings
// while Koan has no built-in uBO. Tried again at the next start.
inline constexpr char kImportPendingExtensions[] =
    "koan.import.pending_extensions";

// How many crashes in a row were restored silently (koan_crash_restore.h):
// 0 after a clean launch; and when the last silent restore was a while ago.
inline constexpr char kResumedCrashes[] = "koan.session.resumed_crashes";
// When the last silent crash restore happened.
inline constexpr char kLastResumedTime[] = "koan.session.last_resumed_time";

// Agent control (.agent/notes/agent-control.md section 6.1), local state.
// "Agent ready": the gateway listens. On by default in the default
// user-data-dir; off in Incognito, Guest and a non-default --user-data-dir
// launch unless the user turns it on there. Enterprise policy
// RemoteDebuggingAllowed=false keeps it off.
inline constexpr char kAgentControlEnabled[] = "koan.agent_control.enabled";
// The limits (koan/browser/agent/koan_agent_limits.h has the ranges): read
// with koan::agent::ReadLimit(), never directly.
inline constexpr char kAgentControlMaxLeasedTabs[] =
    "koan.agent_control.max_leased_tabs";
inline constexpr char kAgentControlLowPowerHalves[] =
    "koan.agent_control.low_power_halves";
inline constexpr char kAgentControlMaxPromptsPerMinute[] =
    "koan.agent_control.max_prompts_per_minute";
inline constexpr char kAgentControlMaxAuthFailures[] =
    "koan.agent_control.max_auth_failures";
// "When you stop using a tab, the agent continues after [5] s" (design
// section 9.2, auto-resume; user, 2026-11-20): on by default; off is "Wait
// for Hand back". The seconds are 2 to 60 (koan_agent_auto_resume.h
// kAutoResumeSecondsLimit): read both with ReadAutoResumeSettings().
inline constexpr char kAgentControlAutoResume[] =
    "koan.agent_control.auto_resume";
inline constexpr char kAgentControlAutoResumeSeconds[] =
    "koan.agent_control.auto_resume_seconds";

// Whether Agent ready is on by default for this launch: the default
// user-data-dir, not --incognito, not --guest. Computed once, at registration.
bool AgentReadyByDefault();

// Agent control's strict mode (koan/browser/containers): a task that asks for
// no saved container runs in a hidden profile of its own, deleted when it
// ends. Profile pref; off by default.
inline constexpr char kAgentControlStrict[] = "koan.agent_control.strict";

// Agent control's saved containers (koan/browser/containers): their names
// and container ids, {name: id}. A throwaway container is never listed.
inline constexpr char kAgentSavedContainers[] =
    "koan.agent_control.saved_containers";

// The user's own containers, Zen's "profiles" for Spaces (#318,
// koan/browser/containers/koan_user_containers.h): [{id, name, color}], in
// the order they were made. Each is a saved user container on disk.
inline constexpr char kUserContainers[] = "koan.containers.user";

// The user's containers deleted in Settings whose visits may still be in the
// history (#477, koan::ForgetSpaceProfileHistory()): their Serialize()d ids,
// each kept until a start finds none of its visits left.
inline constexpr char kDeletedContainersHistory[] =
    "koan.containers.deleted_history";

// Koan's real profiles (#749, kKoanRealProfiles,
// koan/browser/profiles/koan_profile_list.h): [{dir, name, color}], in the
// order they were made; `dir` is the profile's folder in "User Data"
// ("Profile N"). Local-state pref: the profiles are the whole install's.
inline constexpr char kRealProfiles[] = "koan.profiles.real";

// The migration of the user's containers to real profiles (#757,
// koan/browser/profiles/koan_profile_migration.h): {"version": the
// migration's version once it is done, "containers": {Serialize()d container:
// the folder of the profile it became}, "failed_attempts": starts that rolled
// it back}. Local-state pref, as kRealProfiles.
inline constexpr char kProfileMigration[] = "koan.profiles.migration";

// Koan installed the built-in uBlock Origin in this profile, or found it there
// (#643, koan/browser/ublock/koan_ublock_installer.h). Once true, Koan never
// installs it again: the user may have removed it. Not synced.
inline constexpr char kUBlockOriginInstalled[] = "koan.ublock_origin.installed";

// Registers Koan's profile prefs. Called from
// chrome/browser/ui/tabs/tab_strip_prefs.cc.
void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry);

// Changes the defaults of upstream profile prefs to Zen's: no remote search
// suggestions (Zen's browser.search.suggest.enabled is off, which also stops
// Chromium's remote zero-prefix suggestions, Google's trending searches), no
// AI Mode button in the omnibox, AI Mode switched off by its policy pref, and
// Global Privacy Control on, and with Koan's sidebar, Zen's sidebar width
// (kSidebarDefaultWidth).
// A value the user sets still wins. Called from
// chrome/browser/prefs/browser_prefs.cc at the end of RegisterProfilePrefs(),
// after upstream registered them.
void OverrideUpstreamProfilePrefDefaults(
    user_prefs::PrefRegistrySyncable* registry);

// Linux: a profile starts on Chromium's classic theme, not the GTK or Qt
// one (prefs::kSystemTheme, registered by ThemeService), so the frame, the
// sidebar, the toolbar and the gutter take Koan's colours for the look and the
// colour mode, as on the Mac, whatever toolkit theme the desktop (or, in the
// Flatpak, the sandbox's fallback) has. Part of
// OverrideUpstreamProfilePrefDefaults(); KoanSystemThemeLock moves a profile
// that is on a toolkit theme off it. Does nothing on other platforms.
void OverrideSystemThemeDefault(PrefRegistry* registry);

// The same for upstream profile prefs that keyed-service factories register,
// which happens after chrome::RegisterProfilePrefs() (crash note 8): no
// sign-in interception bubble. Called from
// chrome/browser/profiles/pref_service_builder_utils.cc after
// RegisterProfilePrefsForServices().
void OverrideServiceProfilePrefDefaults(
    user_prefs::PrefRegistrySyncable* registry);

// Registers Koan's local-state prefs (the look), and changes the defaults of
// upstream local-state prefs for Koan's memory behaviour (see
// docs/PERFORMANCE.md); a value the user sets in Settings > Performance
// still wins. Called from
// chrome/browser/prefs/browser_prefs.cc after upstream registered them.
void RegisterLocalStatePrefDefaults(PrefRegistrySimple* registry);

}  // namespace koan::prefs

#endif  // KOAN_BROWSER_KOAN_PREFS_H_
