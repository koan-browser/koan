// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// Contains material ported from Zen Browser, Copyright the Zen Browser
// contributors (https://github.com/zen-browser/desktop), MPL-2.0:
//   zen-preferences.ftl
// Koan's changes, Copyright 2026 The Koan Authors, are under the same
// licence.

#include "koan/browser/ui/webui/koan_settings_rows.h"

#include "base/command_line.h"
#include "base/feature_list.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/ui/ui_features.h"
#include "chrome/common/pref_names.h"
#include "components/bookmarks/common/bookmark_pref_names.h"
#include "components/performance_manager/public/features.h"
#include "components/performance_manager/public/user_tuning/prefs.h"
#include "components/prefs/pref_service.h"
#include "koan/browser/agent/koan_agent_platform.h"
#include "koan/browser/containers/koan_agent_access_prefs.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/updates/koan_about_status.h"
#include "koan/browser/updates/koan_update_logic.h"
#include "koan/browser/updates/koan_update_source.h"
#include "ui/base/ui_base_features.h"

#if BUILDFLAG(IS_LINUX)
#include "ui/ozone/public/ozone_platform.h"
#endif

namespace koan::settings {

namespace {

// Haptic feedback is macOS's (koan::PlayHapticFeedback()).
bool IsMacOS() {
  return BUILDFLAG(IS_MAC);
}

// Where Koan installs updates itself (koan_update_installer.h): the Mac, and
// the Linux Flatpak (#638).
bool InstallsUpdates() {
#if BUILDFLAG(IS_MAC)
  return true;
#else
  return koan::agent::RunsInFlatpak();
#endif
}

// The update channel's note (#764): what the channel chosen means for this
// build, and in the Linux Flatpak the command that moves it to the other
// channel's repository.
OptionNote UpdateChannelNote(std::string_view value) {
  const std::optional<updates::UpdateChannel> channel =
      updates::ChannelFromName(value);
  if (!channel) {
    return {};
  }
#if BUILDFLAG(IS_LINUX)
  const bool flatpak = koan::agent::RunsInFlatpak();
#else
  const bool flatpak = false;
#endif
  // The updater's own source for the nightly channel: its key, or a test
  // hook build's --koan-update-public-key (koan_update_source.h).
  const bool nightly_available =
      updates::GetUpdateSource(*base::CommandLine::ForCurrentProcess(),
                               updates::UpdateChannel::kNightly)
          .public_key.has_value();
  updates::ChannelNote note = updates::GetChannelNote(
      *channel, updates::BuildChannel(), nightly_available, IsMacOS(), flatpak);
  return {std::move(note.text), std::move(note.command)};
}

// Whether Koan can make windows translucent on this platform at all: macOS
// 26 or later (Chromium's glass frame, which koan_window_glass.h builds on).
// The setting (Chromium's local-state pref glass_frame.enabled) is shown only
// then.
bool IsWindowGlassSupported() {
  return ::features::IsGlassFrameEnabled();
}

// Chromium's "Switch between two most recently used tabs with Ctrl+Tab"
// (on by default).
bool IsCtrlTabMruAvailable() {
  return base::FeatureList::IsEnabled(::features::kCtrlTabMru);
}

#if BUILDFLAG(IS_LINUX)
// Whether the desktop can draw the window's title bar and borders (X11, and
// Wayland compositors with server-side decorations such as KDE's; not
// GNOME's), as Chromium's settings ask before they offer it.
bool SupportsSystemTitleBar() {
  return ui::OzonePlatform::GetInstance()
      ->GetPlatformRuntimeProperties()
      .supports_server_side_window_decorations;
}
#endif

constexpr Pane kPanes[] = {
    {"looks", "Look and Feel"},
    {"tabs", "Tab Management"},
    {kShortcutsPane, "Keyboard Shortcuts"},
    // Koan's own: Zen has no agent control.
    {"agents", "Agent Control"},
};

// Zen's groups (zen-preferences.ftl), in Zen's order.
constexpr Group kGroups[] = {
    // Koan's own (Zen has no such setting): the shadcn look (#48).
    {"look", "looks", "Appearance", "Style",
     "Koan's default look is shadcn/ui's design system (dark, with Geist). "
     "Zen's look is available too. Changes apply at once; the font changes "
     "after a restart."},
    {"look-colors", "looks", "Appearance", "shadcn colours",
     "For the shadcn style: light or dark, a base colour, an accent colour, "
     "or a theme of your own from ui.shadcn.com/themes or tweakcn.com."},
    // Koan's own: Zen's bookmarks toolbar is off (never shown) unless turned
    // on from its View menu. Linux has no View menu, only the key
    // (IDC_SHOW_BOOKMARK_BAR in accelerator_table.cc).
    {"bookmarks-bar", "looks", "Appearance", "Bookmarks bar",
     "Like Zen, none unless you turn it on, also on the new tab page and "
#if BUILDFLAG(IS_MAC)
     "after importing bookmarks. Turned on, it shows above every page; View > "
     "Always Show Bookmarks Bar (\u21e7\u2318B on a Mac) switches it too."},
#else
     "after importing bookmarks. Turned on, it shows above every page; "
     "Ctrl+Shift+B switches it too."},
#endif
    {"layout", "looks", "Sidebar and tabs layout", "Browser Layout",
     "Choose the layout that suits you best"},
    // Chromium's (it had them under Appearance, #685). Zen has neither: its
    // sidebar is the tab list, and its toolbar is customised from its menu.
    {"side-panel", "looks", "Sidebar and tabs layout", "Side panel and toolbar",
     "Where the side panel opens (Reading list, Bookmarks, History ...), and "
     "the top toolbar's buttons"},
    {"vertical-tabs", "looks", "Sidebar and tabs layout", "Vertical Tabs",
     "Manage your tabs in a vertical layout"},
    {"compact", "looks", "Theme Settings", "Show in compact view",
     "Only show the toolbars you use!"},
    {"dark-theme", "looks", "Theme Settings", "Dark Theme Styles",
     "Customize the dark theme to your liking"},
    {"window-material", "looks", "Theme Settings", "Window material",
     "Let the desktop show through the window, blurred"},
    // Chromium's (under Appearance before #685), off macOS only.
    {"window-frame", "looks", "Theme Settings", "Title bar",
     "Use the desktop's title bar and window borders instead of Koan's"},
    {"window-drag", "looks", "Theme Settings", "Window dragging",
     "Move the window by dragging empty space at the top of websites, just "
     "like the titlebar."},
    // Zen has the pref (zen.haptic-feedback.enabled) but no setting for it;
    // #80 asks for one beside the other Look and Feel options.
    {"haptics", "looks", "Theme Settings", "Haptic feedback",
     "A light tick on the trackpad as you drag tabs and Spaces, and as the "
     "theme picker's sliders pass a step"},
    {"glance", "looks", "Glance", "General settings for glance",
     "Get a quick overview of your links without opening them in a new tab"},
    {"urlbar", "looks", "URL Bar", "General settings for the URL bar",
     "Customize the URL bar to your liking"},
    // Koan's own: Zen's extracted source has no setting for this (Firefox's
    // about:preferences#home has one).
    {"newtab", "looks", "New Tab Page", "New tabs",
     "Choose what a new tab page shows"},
    // Koan's own: the check of Koan's GitHub releases (koan_updates.h).
    // Zen's update notification is zen.updates.*.
    {"updates", "looks", "Updates", "Koan Updates",
     "Koan checks its GitHub releases for a newer version twice a day at "
     "most: the request carries no cookies and nothing about you"},
    {"workspaces", "tabs", "Workspaces", "General settings for workspaces",
     "With workspaces, you can have multiple browsing sessions at once!"},
    {"pinned-tabs", "tabs", "Pinned Tabs", "General settings for pinned tabs",
     "Manage additional behavior of pinned tabs"},
    // Chromium's (under Appearance before #685): Firefox keeps the same
    // switches in General > Tabs and Browsing.
    {"browsing", "tabs", "Browsing", "Tabs, windows and pages",
#if BUILDFLAG(IS_MAC)
     "How split view, quitting and the keyboard behave"},
#else
     // Off the Mac the group has only the split view row.
     "How dragging a tab into split view behaves"},
#endif
    // Koan's own: Zen has no setting for this.
    {"background-tabs", "tabs", "Performance", "Background tabs",
     "Save memory and battery with the tabs you aren't using. Memory Saver "
     "and Energy Saver are in Chromium's settings (Performance)."},
    // Koan's own (.agent/notes/agent-control.md section 6.1).
    {"agent-control", "agents", "Agents", "Agent ready",
     "Lets agents you approve open and work in background tabs, in a Space "
     "of their own. Tabs stay awake only while an agent is using them. Every "
     "new program asks you first, naming the program. Your cookies and "
     "sign-in tokens are never sent to it. "
     "Turned off by your organisation's policy if remote debugging is."},
    {"agent-access", "agents", "Agents", "What agents can use",
     "Agents use the browser as you do. Turn off what they shouldn't have. "
     "A change applies to the next task (Your logins) or the next page; "
     "Strict mode shares none of it."},
    {"agent-limits", "agents", "Agents", "Limits",
     "A change applies to new connections and new awake tabs; nothing running "
     "is cut off."},
};

// Enterprise policy RemoteDebuggingAllowed=false turns agent control off; its
// rows are then hidden (the group says why).
bool IsAgentControlAllowed() {
  PrefService* local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  return local_state &&
         local_state->GetBoolean(::prefs::kDevToolsRemoteDebuggingAllowed);
}

// Chromium's "Ctrl+Tab in recently used order" (::prefs::kCtrlTabMru, the
// row above them) takes Ctrl+Tab over Koan's settings.
constexpr char kCtrlTabMruNote[] =
    "Ctrl+Tab will cycle by recently used order, as it is enabled above; "
    "Ctrl+Page Up/Down still follow this setting";

// The infinite-tabs freezing that the freeze switch controls (on in Koan,
// chrome://flags/#koan-freeze-background-tabs).
bool IsTabFreezingAvailable() {
  return base::FeatureList::IsEnabled(
      performance_manager::features::kInfiniteTabsFreezing);
}

// The look (prefs::kLookStyle) a row applies to (Row::look).
constexpr char kShadcnLook[] = "shadcn";
constexpr char kZenLook[] = "zen";
// Zen's Space themes, and so their dark styles, are the Zen look's
// (KoanThemeController::IsEnabled()); the shadcn look is flat.
constexpr char kZenLookOnlyNote[] =
    "Only in the Zen look (Look and Feel > Appearance > Style): the shadcn "
    "look has no Space themes";

constexpr Option kLayouts[] = {
    {"true", "Only Sidebar", "single"},
    {"false", "Sidebar and Top Toolbar", "multiple"},
};

// Where updates come from (#764; prefs::kUpdatesChannel).
constexpr Option kUpdateChannels[] = {
    {updates::kReleaseChannelName, "Releases"},
    {updates::kNightlyChannelName, "Nightly"},
};

// How updates install (Firefox's app.update.auto, as Zen shows it).
constexpr Option kUpdateInstallModes[] = {
    {"true", "Automatically download and install updates"},
    {"false", "Check for updates, but let me choose to install them"},
};

// What compact mode hides (zen-preferences.ftl zen-compact-mode-styles-*).
constexpr Option kCompactModeHides[] = {
    {prefs::kCompactModeHideSidebar, "Hide Tab bar"},
    {prefs::kCompactModeHideToolbar, "Hide Top bar"},
    {prefs::kCompactModeHideBoth, "Hide Both"},
};

// Chromium's side panel alignment (::prefs::kSidePanelHorizontalAlignment).
constexpr Option kSidePanelSides[] = {
    {"false", "Left"},
    {"true", "Right"},
};

#if BUILDFLAG(IS_LINUX)
// Chromium's browser.custom_chrome_frame: true draws Koan's own.
constexpr Option kWindowFrames[] = {
    {"true", "Koan's own"},
    {"false", "The desktop's title bar and borders"},
};
#endif

// Zen's dark theme styles (zen-preferences.ftl).
constexpr Option kDarkThemeStyles[] = {
    {"0", "Default Dark Theme"},
    {"1", "Night Theme"},
    {"2", "Colorful Dark Theme"},
};

// Zen's Glance trigger methods (zen-glance-trigger-*), in Zen's order. On
// macOS Ctrl+click is a right-click, so it can't trigger anything. Off macOS
// "meta" is the Super key, which GNOME and KDE often keep for moving windows.
constexpr Option kGlanceTriggers[] = {
#if !BUILDFLAG(IS_MAC)
    {"ctrl", "Ctrl + Click"},
#endif
    {"alt", "Alt + Click"},
    {"shift", "Shift + Click"},
#if BUILDFLAG(IS_MAC)
    {"meta", "Meta (Command) + Click"},
#else
    {"meta", "Super + Click (the desktop may use it to move windows)"},
#endif
};

// Zen's zen.urlbar.behavior choices.
constexpr Option kUrlBarBehaviors[] = {
    {prefs::kUrlBarBehaviorNormal, "Normal"},
    {prefs::kUrlBarBehaviorFloatingOnType, "Floating only when typing"},
    {prefs::kUrlBarBehaviorFloat, "Always floating"},
};

// Like Firefox's "New tabs" choices: a blank page, which is what Zen shows,
// or the browser's own page (here Chromium's).
constexpr Option kNewTabPages[] = {
    {prefs::kNewTabPageKoan, "Blank page"},
    {prefs::kNewTabPageChromium, "Chromium's new tab page"},
};
constexpr char kNewTabPageNote[] =
    "A new tab page set by your administrator or by an extension is shown "
    "instead.";

// Where links from other apps open (#472): Space routing, or Arc's Little
// Arc.
constexpr Option kExternalLinkTargets[] = {
    {prefs::kExternalLinksInSpace, "A Space (Space routing)"},
    {prefs::kExternalLinksInQuickWindow, "A quick window"},
};
constexpr char kExternalLinkTargetsNote[] =
    "A link that matches a Space route still opens in its Space.";

// Zen's close-shortcut behaviours for pinned tabs, in Zen's order.
constexpr Option kPinnedTabCloseBehaviors[] = {
    {"reset-unload-switch", "Reset URL, unload and switch to next tab"},
    {"unload-switch", "Unload and switch to next tab"},
    {"reset-switch", "Reset URL and switch to next tab"},
    {"switch", "Switch to next tab"},
    {"reset", "Reset URL"},
    {"close", "Close tab"},
};

// "Close tabs I haven't used for" (koan::auto_close::kAllowedHours), Arc's
// auto-archive times.
constexpr Option kAutoCloseTimes[] = {
    {"0", "Never"},    {"12", "12 hours"}, {"24", "24 hours"},
    {"168", "7 days"}, {"720", "30 days"},
};

// Agent control's limits (koan/browser/agent/koan_agent_limits.h). Only these
// values can be set, so 0 and "unlimited" cannot. Above 8 awake tabs the
// option says what it costs (T-limits-5).
constexpr Option kAgentLeasedTabs[] = {
    {"1", "1"},
    {"2", "2"},
    {"3", "3"},
    {"4", "4 (default)"},
    {"5", "5"},
    {"6", "6"},
    {"7", "7"},
    {"8", "8"},
    {"9", "9 (each awake tab uses its own memory and power)"},
    {"10", "10 (each awake tab uses its own memory and power)"},
    {"11", "11 (each awake tab uses its own memory and power)"},
    {"12", "12 (each awake tab uses its own memory and power)"},
    {"13", "13 (each awake tab uses its own memory and power)"},
    {"14", "14 (each awake tab uses its own memory and power)"},
    {"15", "15 (each awake tab uses its own memory and power)"},
    {"16", "16 (each awake tab uses its own memory and power)"},
};
constexpr Option kAgentPrompts[] = {
    {"1", "1"}, {"2", "2"}, {"3", "3 (default)"}, {"4", "4"}, {"5", "5"},
    {"6", "6"}, {"7", "7"}, {"8", "8"},           {"9", "9"}, {"10", "10"},
};
// "When you stop using a tab, the agent continues after [5] s": 2 to 60
// (koan_agent_auto_resume.h kAutoResumeSecondsLimit).
constexpr Option kAgentAutoResumeSeconds[] = {
    {"2", "2 s"},   {"3", "3 s"},   {"5", "5 s (default)"},
    {"10", "10 s"}, {"15", "15 s"}, {"20", "20 s"},
    {"30", "30 s"}, {"45", "45 s"}, {"60", "60 s"},
};
constexpr Option kAgentFailures[] = {
    {"1", "1"},           {"2", "2"},   {"3", "3"},   {"4", "4"},
    {"5", "5 (default)"}, {"6", "6"},   {"7", "7"},   {"8", "8"},
    {"9", "9"},           {"10", "10"}, {"11", "11"}, {"12", "12"},
    {"13", "13"},         {"14", "14"}, {"15", "15"}, {"16", "16"},
    {"17", "17"},         {"18", "18"}, {"19", "19"}, {"20", "20"},
};

// Zen's zen.workspaces.scroll-modifier-key values (ZenSpaceManager's
// activationKeyMap).
constexpr Option kSpaceScrollModifiers[] = {
#if BUILDFLAG(IS_MAC)
    {"ctrl", "Control"},
    {"alt", "Option"},
    {"shift", "Shift"},
    {"meta", "Command"},
#else
    {"ctrl", "Ctrl"},
    {"alt", "Alt"},
    {"shift", "Shift"},
    {"meta", "Super"},
#endif
};

// The shadcn look (koan::look names).
constexpr Option kLookStyles[] = {
    {"shadcn", "shadcn/ui (default)"},
    {"zen", "Zen"},
};
constexpr Option kLookModes[] = {
    {"dark", "Dark"},
    {"light", "Light"},
    {"auto", "Automatic (follow the system)"},
};
constexpr Option kLookBases[] = {
    {"black", "Black (default)"}, {"neutral", "Neutral"}, {"zinc", "Zinc"},
    {"slate", "Slate"},           {"stone", "Stone"},     {"gray", "Gray"},
};
constexpr Option kLookAccents[] = {
    {"none", "None (the base colour's own)"},
    {"blue", "Blue"},
    {"green", "Green"},
    {"orange", "Orange"},
    {"red", "Red"},
    {"rose", "Rose"},
    {"violet", "Violet"},
    {"yellow", "Yellow"},
};

constexpr Row kRows[] = {
    // Look and Feel.
    {.group = "look",
     .control = Control::kMenu,
     .pref = prefs::kLookStyle,
     .label = "Look",
     .options = kLookStyles,
     .local_state = true},
    {.group = "look-colors",
     .control = Control::kMenu,
     .pref = prefs::kLookMode,
     .label = "Mode",
     .options = kLookModes,
     .look = kShadcnLook,
     .local_state = true},
    {.group = "look-colors",
     .control = Control::kMenu,
     .pref = prefs::kLookBase,
     .label = "Base colour",
     .options = kLookBases,
     .look = kShadcnLook,
     .local_state = true},
    {.group = "look-colors",
     .control = Control::kMenu,
     .pref = prefs::kLookAccent,
     .label = "Accent colour",
     .options = kLookAccents,
     .look = kShadcnLook,
     .local_state = true},
    {.group = "look-colors",
     .control = Control::kTextArea,
     .pref = prefs::kLookCustomCss,
     .label =
         "Paste a theme (:root and .dark variables, as ui.shadcn.com/themes "
         "or tweakcn.com make them)",
     .look = kShadcnLook,
     .local_state = true},
    {.group = "layout",
     .control = Control::kLayoutPicker,
     .pref = prefs::kSingleToolbarEnabled,
     .label = "Browser Layout",
     .options = kLayouts,
     .is_available = features::IsCompactModeEnabled},
    {.group = "side-panel",
     .control = Control::kMenu,
     .pref = ::prefs::kSidePanelHorizontalAlignment,
     .label = "Side panel position",
     .options = kSidePanelSides},
    {.group = "side-panel",
     .control = Control::kButton,
     .pref = nullptr,
     .label = "Customize the toolbar",
     // Shown in both layouts: a kButton has no pref, so it can't follow
     // koan.single_toolbar, and the buttons can be chosen ahead of switching.
     .note = "Chooses the top toolbar's buttons, which only the Sidebar and "
             "Top Toolbar layout shows. The Only Sidebar layout has no top "
             "toolbar, and its sidebar keeps its own buttons.",
     .command = IDC_SHOW_CUSTOMIZE_CHROME_TOOLBAR},
    {.group = "compact",
     .control = Control::kCheckbox,
     .pref = prefs::kCompactModeEnabled,
     .label = "Enable Koan's compact mode",
     .is_available = features::IsCompactModeEnabled},
    {.group = "compact",
     .control = Control::kMenu,
     .pref = prefs::kCompactModeHide,
     .label = "What compact mode hides",
     .options = kCompactModeHides,
     .is_available = features::IsCompactModeEnabled,
     .indent = true,
     .note = "With the Only Sidebar layout there is no top bar: compact mode "
             "hides the sidebar"},
    {.group = "compact",
     .control = Control::kCheckbox,
     .pref = prefs::kCompactModeToolbarFlashPopup,
     .label = "Briefly make the toolbar popup when switching or opening new "
              "tabs in compact mode",
     .is_available = features::IsCompactModeEnabled,
     .indent = true},
    // Zen's zen.view.compact.show-background-tab-toast (about:config only).
    {.group = "compact",
     .control = Control::kCheckbox,
     .pref = prefs::kCompactModeShowBackgroundTabToast,
     .label = "Show a toast when a tab opens in the background in compact mode",
     .is_available = features::IsCompactModeEnabled,
     .indent = true},
    {.group = "bookmarks-bar",
     .control = Control::kCheckbox,
     .pref = prefs::kBookmarksBarShow,
     // Also ⇧⌘B, View > Always Show Bookmarks Bar on macOS, Ctrl+Shift+B
     // elsewhere (koan_command_policy.cc).
     .label = "Show the bookmarks bar"},
    // Chromium's: its saved tab groups, which only an old Chrome profile
    // has (Koan's Spaces are never saved groups).
    {.group = "bookmarks-bar",
     .control = Control::kCheckbox,
     .pref = bookmarks::prefs::kShowTabGroupsInBookmarkBar,
     .label = "Show tab groups in the bookmarks bar",
     .depends_on = prefs::kBookmarksBarShow,
     .indent = true},
    {.group = "vertical-tabs",
     .control = Control::kCheckbox,
     .pref = prefs::kShowNewTabVertical,
     .label = "Show New Tab Button on Tab List",
     .is_available = features::IsSidebarEnabled},
    {.group = "vertical-tabs",
     .control = Control::kCheckbox,
     .pref = prefs::kShowNewTabButtonTop,
     .label = "Move the new tab button to the top",
     .is_available = features::IsSidebarEnabled,
     .indent = true},
    // Zen has no row for this (its palette and the sidebar's menu do).
    {.group = "vertical-tabs",
     .control = Control::kCheckbox,
     .pref = prefs::kTabsOnRight,
     .label = "Tabs on the right",
     .is_available = features::IsSidebarEnabled},
    // Zen's zen.widget.macos.window-vibrancy (default on), here Chromium's
    // pref; macOS's Reduce Transparency turns it off as well. Shown on macOS
    // only (IsWindowGlassSupported()), so it has no text for elsewhere.
    {.group = "window-material",
     .control = Control::kCheckbox,
     .pref = ::prefs::kGlassFrameEnabled,
     .label = "Translucent window",
     .is_available = IsWindowGlassSupported,
     .local_state = true,
#if BUILDFLAG(IS_MAC)
     .note = "Off while macOS's Reduce Transparency is on"
#endif
    },
#if BUILDFLAG(IS_LINUX)
    {.group = "window-frame",
     .control = Control::kMenu,
     .pref = ::prefs::kUseCustomChromeFrame,
     .label = "Title bar and window borders",
     .options = kWindowFrames,
     .is_available = SupportsSystemTitleBar},
#endif
    {.group = "window-drag",
     .control = Control::kCheckbox,
     .pref = prefs::kDragWindowFromContent,
     .label = "Allow dragging the window from web pages",
     .is_available = features::IsWindowDragEnabled},
    {.group = "haptics",
     .control = Control::kCheckbox,
     .pref = prefs::kHapticFeedback,
     .label = "Haptic feedback on the trackpad",
     .is_available = IsMacOS,
     .local_state = true},
    {.group = "dark-theme",
     .control = Control::kMenu,
     .pref = prefs::kDarkThemeStyle,
     .label = "Dark theme style",
     .options = kDarkThemeStyles,
     .depends_on = prefs::kWorkspaceTint,
     .look = kZenLook,
     .is_available = features::IsWorkspacesEnabled,
     .note = kZenLookOnlyNote},
    {.group = "glance",
     .control = Control::kCheckbox,
     .pref = prefs::kGlanceEnabled,
     .label = "Enable Glance",
     // Applies at once in every page, as in Zen: the renderers get it pushed
     // (koan::UpdateRendererSettings()), and the browser checks it on each
     // click.
     .is_available = features::IsGlanceEnabled},
    {.group = "glance",
     .control = Control::kMenu,
     .pref = prefs::kGlanceActivationMethod,
     .label = "Trigger method",
     .options = kGlanceTriggers,
     .depends_on = prefs::kGlanceEnabled,
     // Applies at once in every page, as Enable Glance.
     .is_available = features::IsGlanceEnabled},
    // Zen's about:config prefs zen.glance.open-essential-external-links and
    // zen.glance.enable-contextmenu-search (both on).
    {.group = "glance",
     .control = Control::kCheckbox,
     .pref = prefs::kGlanceOpenPinnedExternalLinks,
     .label = "Open links from Essentials and pinned tabs to other sites in "
              "Glance",
     .depends_on = prefs::kGlanceEnabled,
     .is_available = features::IsGlanceEnabled},
    {.group = "glance",
     .control = Control::kCheckbox,
     .pref = prefs::kGlanceContextMenuSearch,
     .label = "Open \"Search for\" from the context menu in Glance",
     .depends_on = prefs::kGlanceEnabled,
     .is_available = features::IsGlanceEnabled},
    // Zen shows only the behaviour; the other two are its about:config
    // prefs zen.urlbar.replace-newtab and
    // zen.urlbar.single-toolbar-show-copy-url.
    {.group = "urlbar",
     .control = Control::kMenu,
     .pref = prefs::kUrlBarBehavior,
     .label = "Behavior",
     .options = kUrlBarBehaviors,
     .is_available = features::IsUrlBarEnabled},
    {.group = "urlbar",
     .control = Control::kCheckbox,
     .pref = prefs::kUrlBarReplaceNewTab,
#if BUILDFLAG(IS_MAC)
     .label = "Open the URL bar instead of a new tab page (\u2318T, New Tab)",
#else
     .label = "Open the URL bar instead of a new tab page (Ctrl+T, New Tab)",
#endif
     .is_available = features::IsUrlBarEnabled},
    {.group = "urlbar",
     .control = Control::kCheckbox,
     .pref = prefs::kUrlBarShowCopyUrl,
     .label = "Show the copy URL button in the sidebar's URL bar",
     .is_available = features::IsUrlBarEnabled},
    // Zen's about:config pref zen.theme.acrylic-urlbar (default off). Off
    // macOS it blurs the page only (there is no desktop to see through).
    {.group = "urlbar",
     .control = Control::kCheckbox,
     .pref = prefs::kLookAcrylicUrlBar,
     .label = "Glass URL bar (translucent, with the page blurred behind it)",
     .is_available = features::IsUrlBarEnabled,
     .local_state = true,
#if BUILDFLAG(IS_MAC)
     .note = "For the URL bar floating over the page (not in the top "
             "toolbar); off while macOS's Reduce Transparency is on, and in "
             "a window that isn't active"
#else
     .note = "For the URL bar floating over the page (not in the top "
             "toolbar); off in a window that isn't active"
#endif
    },
    {.group = "newtab",
     .control = Control::kMenu,
     .pref = prefs::kNewTabPage,
     .label = "New tab page",
     .options = kNewTabPages,
     .is_available = features::IsNewTabEnabled,
     .note = kNewTabPageNote},
    {.group = "updates",
     .control = Control::kCheckbox,
     .pref = prefs::kUpdatesCheckEnabled,
     .label = "Check for updates",
     .local_state = true},
    // Only where Koan installs updates itself (koan_update_installer.h).
    {.group = "updates",
     .control = Control::kMenu,
     .pref = prefs::kUpdatesAutoInstall,
     .label = "When a new version is out",
     .options = kUpdateInstallModes,
     .depends_on = prefs::kUpdatesCheckEnabled,
     .is_available = InstallsUpdates,
     .indent = true,
     .local_state = true},
    // Koan's own (Zen has no channels in its settings): releases or
    // nightlies, in every build.
    {.group = "updates",
     .control = Control::kMenu,
     .pref = prefs::kUpdatesChannel,
     .label = "Update channel",
     .options = kUpdateChannels,
     .depends_on = prefs::kUpdatesCheckEnabled,
     .indent = true,
     .local_state = true,
     .option_note = UpdateChannelNote},
    {.group = "updates",
     .control = Control::kCheckbox,
     .pref = prefs::kUpdatesShowUpdateNotification,
     .label = "Show a notification after Koan was updated",
     .local_state = true},
    // Tab Management.
    {.group = "workspaces",
     .control = Control::kCheckbox,
     .pref = prefs::kWorkspaceTint,
     .label = "Show the active Space's theme",
     .look = kZenLook,
     .is_available = features::IsWorkspacesEnabled,
     .note = kZenLookOnlyNote},
    // Zen keeps its tab behaviours in the workspaces group too.
    {.group = "workspaces",
     .control = Control::kCheckbox,
     .pref = prefs::kCloseOnBackWithNoHistory,
     .label = "Close tab and switch to its owner tab (or most recently used "
              "tab) when going back with no history"},
    // Chromium's (under Appearance before #685); Firefox's "Ctrl+Tab cycles
    // through tabs in recently used order" (General > Tabs). Koan walks its
    // own recently used list (koan_shortcuts.cc).
    {.group = "workspaces",
     .control = Control::kCheckbox,
     .pref = ::prefs::kCtrlTabMru,
     .label = "Ctrl+Tab cycles through tabs in recently used order",
     .is_available = IsCtrlTabMruAvailable},
    {.group = "workspaces",
     .control = Control::kCheckbox,
     .pref = prefs::kCtrlTabSkipPending,
     .label = "Ignore Pending tabs when cycling with Ctrl+Tab",
     .note = kCtrlTabMruNote,
     .note_pref = ::prefs::kCtrlTabMru},
    {.group = "workspaces",
     .control = Control::kCheckbox,
     .pref = prefs::kCtrlTabWithinKind,
     .label = "Ctrl+Tab cycles within Essential or Workspace tabs only",
     .note = kCtrlTabMruNote,
     .note_pref = ::prefs::kCtrlTabMru},
    {.group = "workspaces",
     .control = Control::kCheckbox,
     .pref = prefs::kSelectRecentlyUsedOnClose,
     .label = "When closing a tab, switch to the most recently used tab "
              "instead of the next tab"},
    // Zen's about:config prefs zen.workspaces.wrap-around-navigation (on),
    // natural-scroll (off) and scroll-modifier-key (ctrl).
    {.group = "workspaces",
     .control = Control::kCheckbox,
     .pref = prefs::kWorkspacesWrapAround,
     .label = "Go from the last Space to the first (and back) when switching "
              "Spaces",
     .is_available = features::IsWorkspacesEnabled},
    {.group = "workspaces",
     .control = Control::kCheckbox,
     .pref = prefs::kWorkspacesNaturalScroll,
     .label = "Natural scrolling: the mouse wheel and the swipe over the "
              "sidebar switch Spaces the other way",
     .is_available = features::IsWorkspacesEnabled},
    {.group = "workspaces",
     .control = Control::kMenu,
     .pref = prefs::kWorkspacesScrollModifierKey,
     .label = "Key to hold to switch Spaces with the mouse wheel over the "
              "sidebar (a sideways wheel needs none)",
     .options = kSpaceScrollModifiers,
     .is_available = features::IsWorkspacesEnabled},
    // Koan's own (#474): Zen keeps one history for every container.
    {.group = "workspaces",
     .control = Control::kCheckbox,
     .pref = prefs::kSpacesSeparateHistory,
     .label = "Keep history apart for each profile",
     .is_available = features::IsWorkspacesEnabled,
     .note = "The URL bar suggests only the active Space's profile's pages "
             "and tabs, and the Library's History shows that profile first. "
             "Bookmarks, passwords and autofill stay shared."},
    // Zen's bookmarks per Space (always on in Zen).
    {.group = "workspaces",
     .control = Control::kCheckbox,
     .pref = prefs::kBookmarksPerSpace,
     .label = "Bookmarks per Space: the bookmarks bar, the bookmark menus and "
              "the address bar's suggestions show the active Space's "
              "bookmarks and those in no Space",
     .is_available = features::IsWorkspacesEnabled},
    {.group = "workspaces",
     .control = Control::kMenu,
     .pref = prefs::kExternalLinksOpenIn,
     .label = "Links from other apps open in",
     .options = kExternalLinkTargets,
     .note = kExternalLinkTargetsNote},
    {.group = "pinned-tabs",
     .control = Control::kCheckbox,
     .pref = prefs::kPinnedTabRestoreToPinnedUrl,
     .label = "Restore pinned tabs to their originally pinned URL on startup",
     .is_available = features::IsPinnedTabsEnabled},
    // Zen's "Enable container-specific essentials"
    // (zen.workspaces.separate-essentials, on), in the same group.
    {.group = "pinned-tabs",
     .control = Control::kCheckbox,
     .pref = prefs::kWorkspacesSeparateEssentials,
     .label = "Enable profile-specific Essentials (each Space shows the "
              "Essentials of its profile)",
     .is_available = features::IsWorkspacesEnabled},
    // Zen's about:config pref zen.tabs.open-pinned-in-new-tab (on).
    {.group = "pinned-tabs",
     .control = Control::kCheckbox,
     .pref = prefs::kOpenPinnedInNewTab,
     .label = "Open other sites from a pinned tab's URL bar in a new tab"},
    {.group = "pinned-tabs",
     .control = Control::kMenu,
     .pref = prefs::kPinnedTabCloseShortcutBehavior,
     .label = "Close Tab Shortcut Behavior",
     .options = kPinnedTabCloseBehaviors,
     .is_available = features::IsPinnedTabsEnabled},
    // Chromium's (under Appearance before #685).
    {.group = "browsing",
     .control = Control::kCheckbox,
     .pref = ::prefs::kSplitViewDragAndDropEnabled,
     .label = "Allow dragging a tab to the edge of the window to open it in "
              "split view"},
#if BUILDFLAG(IS_MAC)
    {.group = "browsing",
     .control = Control::kCheckbox,
     .pref = ::prefs::kConfirmToQuitEnabled,
     .label = "Warn before quitting with \u2318Q"},
    {.group = "browsing",
     .control = Control::kCheckbox,
     .pref = ::prefs::kWebkitTabsToLinks,
     .label = "Pressing Tab on a webpage highlights links, as well as form "
              "fields"},
#endif
    {.group = "background-tabs",
     .control = Control::kCheckbox,
     .pref = performance_manager::user_tuning::prefs::kTabFreezingEnabled,
     .label = "Freeze background tabs you haven't used recently (they wake "
              "for a few seconds each minute; pinned tabs and tabs that "
              "played audio, are in a call or show notifications keep "
              "running)",
     .is_available = IsTabFreezingAvailable,
     .local_state = true},
    // Koan's own (Arc's auto-archive, #482).
    {.group = "background-tabs",
     .control = Control::kMenu,
     .pref = prefs::kAutoCloseTabsAfterHours,
     .label = "Close tabs I haven't used for",
     .options = kAutoCloseTimes,
     .note = "Never closes Essentials, pinned tabs, tabs in a folder, the tab "
             "each Space shows, agent tabs, or tabs in use (playing sound, in "
             "a call, sharing the screen, open in DevTools, with a form you "
             "started, downloading, in picture-in-picture, or on a page that "
             "asks before you leave). Closed tabs are in the Library: "
             "History, Closed tabs."},
    // Agents.
    {.group = "agent-control",
     .control = Control::kCheckbox,
     .pref = prefs::kAgentControlEnabled,
     .label = "Agent ready",
     .is_available = IsAgentControlAllowed,
     .local_state = true},
    {.group = "agent-control",
     .control = Control::kCheckbox,
     .pref = prefs::kAgentControlStrict,
     .label = "Strict: each task in a hidden profile of its own (slower to "
              "start; shares none of your settings, extensions or "
              "permissions)",
     .depends_on = prefs::kAgentControlEnabled,
     .is_available = IsAgentControlAllowed,
     .indent = true},
    // "What agents can use" (koan_agent_access_prefs.h; user, 2026-11-11).
    {.group = "agent-access",
     .control = Control::kCheckbox,
     .pref = containers::kAgentMayUseLogins,
     .label = "Your logins: agent tabs share your cookies and sessions (off: "
              "each task gets a container of its own)",
     .is_available = IsAgentControlAllowed},
    {.group = "agent-access",
     .control = Control::kCheckbox,
     .pref = containers::kAgentMayUsePasswords,
     .label = "Saved passwords: fill and save them in agent tabs",
     .is_available = IsAgentControlAllowed},
    {.group = "agent-access",
     .control = Control::kCheckbox,
     .pref = containers::kAgentMayUseAutofill,
     .label = "Addresses and cards: fill them in agent tabs",
     .is_available = IsAgentControlAllowed},
    {.group = "agent-access",
     .control = Control::kCheckbox,
     .pref = containers::kAgentMayUseExtensions,
     .label = "Your extensions: run them in agent tabs",
     .is_available = IsAgentControlAllowed,
     .note = "With Your logins on, agent tabs share your tabs' processes, so "
             "turning this off can't stop your extensions' content scripts "
             "there. Koan still keeps extensions from finding, debugging or "
             "watching the requests of agent tabs."},
    {.group = "agent-access",
     .control = Control::kCheckbox,
     .pref = containers::kAgentMayUseHistory,
     .label = "History: agent visits go into your history and suggestions",
     .is_available = IsAgentControlAllowed},
    {.group = "agent-access",
     .control = Control::kCheckbox,
     .pref = containers::kAgentLimitTakeOverToSite,
     .label = "Limit a taken-over tab to its site (off: once you allow it, "
              "the agent keeps control wherever the tab goes)",
     .is_available = IsAgentControlAllowed},
    // Auto-resume (agent-control.md section 9.2; user, 2026-11-20).
    {.group = "agent-access",
     .control = Control::kCheckbox,
     .pref = prefs::kAgentControlAutoResume,
     .label = "When you stop using a tab, the agent continues (off: wait for "
              "Hand back)",
     .is_available = IsAgentControlAllowed,
     .local_state = true,
     .note = "It waits for Hand back after Take over or Keep paused, while "
             "a password or card field has focus, and while the page asks "
             "you something."},
    {.group = "agent-access",
     .control = Control::kMenu,
     .pref = prefs::kAgentControlAutoResumeSeconds,
     .label = "Continues after",
     .options = kAgentAutoResumeSeconds,
     .depends_on = prefs::kAgentControlAutoResume,
     .is_available = IsAgentControlAllowed,
     .indent = true,
     .local_state = true},
    {.group = "agent-limits",
     .control = Control::kMenu,
     .pref = prefs::kAgentControlMaxLeasedTabs,
     .label = "Awake agent tabs at a time",
     .options = kAgentLeasedTabs,
     .is_available = IsAgentControlAllowed,
     .local_state = true},
    {.group = "agent-limits",
     .control = Control::kCheckbox,
     .pref = prefs::kAgentControlLowPowerHalves,
#if BUILDFLAG(IS_MAC)
     .label = "Fewer awake tabs in Low Power Mode on battery (half, at least "
              "one)",
#else
     .label = "Fewer awake tabs in power saver mode (half, at least one)",
#endif
     .is_available = IsAgentControlAllowed,
     .indent = true,
     .local_state = true},
    {.group = "agent-limits",
     .control = Control::kMenu,
     .pref = prefs::kAgentControlMaxPromptsPerMinute,
     .label = "Approval requests per minute",
     .options = kAgentPrompts,
     .is_available = IsAgentControlAllowed,
     .local_state = true},
    {.group = "agent-limits",
     .control = Control::kMenu,
     .pref = prefs::kAgentControlMaxAuthFailures,
     .label = "Failed connection attempts before a 5-minute block",
     .options = kAgentFailures,
     .is_available = IsAgentControlAllowed,
     .local_state = true},
};

}  // namespace

base::span<const Pane> Panes() {
  return kPanes;
}

base::span<const Group> Groups() {
  return kGroups;
}

base::span<const Row> Rows() {
  return kRows;
}

const Row* FindRow(std::string_view pref) {
  for (const Row& row : kRows) {
    if (row.pref && pref == row.pref) {
      return &row;
    }
  }
  return nullptr;
}

const Row* FindButtonRow(int command) {
  for (const Row& row : kRows) {
    if (row.control == Control::kButton && row.command == command) {
      return &row;
    }
  }
  return nullptr;
}

}  // namespace koan::settings
