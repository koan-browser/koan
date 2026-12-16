# Settings

> Status: built · Platforms: Linux (new base; macOS unbuilt) · Updated: 2026-12-16
> Code: `patches/chrome/browser/resources/settings/page_visibility.ts.patch`,
> `patches/chrome/browser/resources/settings/appearance_page/appearance_page.html.ts.patch`,
> `patches/chrome/browser/resources/settings/about_page/about_page.{ts,html.ts}.patch`,
> `patches/chrome/browser/extensions/api/settings_private/prefs_util.cc.patch`,
> `patches/chrome/browser/resources/settings/performance_page/performance_page.html.ts.patch`,
> `shell/src/omnibox_commands.ts` (`settings`), `src/browser/koan_shell_events.cc` (`settings` → `IDC_OPTIONS`)
> Related: [decision](../decisions/2026-12-06-settings-new-base.md), [sidebar-tabs](sidebar-tabs.md), [updates](updates.md),
> [upstream audit (old build)](../upstream/settings.md)

Settings are Chrome's own chrome://settings, in a tab like any page, with the rows Koan's shell doesn't back hidden,
Koan's `Sidebar position` row in Appearance, and Koan's `Include nightly updates` toggle in About Koan.

## Product

- Open: the URL bar's "Settings" command (or typing "settings", which offers the open tab), the app menu's Settings,
  any chrome://settings link. Both commands run `IDC_OPTIONS`, which reuses an open settings tab.
- Every row left does something in Koan. Hidden, because the Webium shell doesn't draw what they control:
  - the AI innovations page;
  - Appearance: Customize your toolbar, Show home button, Bookmarks bar, Show tab search button, tab groups in the
    bookmarks bar (both rows), Tab strip position and its vertical-tab options, side panel position, tab hover
    preview card, split view drag-and-drop to window edges;
  - Performance: performance issue alerts, inactive tabs appearance, the tab hover preview link.
- Hidden rows don't show in search either ("bookmarks bar" finds nothing).
- Appearance keeps Theme (GTK / Classic / QT; Classic or a theme offers Mode: Light, Dark, Device), Sidebar position
  (Left / Right, bound to `koan.sidebar.on_right` via `settingsPrivate`), Ctrl+Tab order, fonts and zoom. Mode and the
  profile's theme colour (You and Google > Your Koan) recolour the shell and its pages.
- Kept on purpose, with reasons, in the [decision](../decisions/2026-12-06-settings-new-base.md): You and Google
  (profile, Import, Google services' suggestion switch), Safety Check (says Safe Browsing is off: true, the user's
  call), Security, Search engine (Brave), Memory Saver, On startup.
- About Koan (`chrome://settings/help`) adds **Include nightly updates** (`#koanNightlyUpdates`, bound to Local State `koan.updates.include_nightlies` via `settingsPrivate`, on by default): when on, Koan notifies about both nightlies and releases; when off, releases only.
- No Koan section: sidebar side lives directly inside Appearance (`#koanSidebarPositionRow`) and nightly updates live directly inside About Koan (`#koanNightlyUpdates`). Add a separate Koan section only if future settings warrant it.

## Tech

- `page_visibility.ts`: a non-guest profile gets Koan's `PageVisibility` (upstream returns `undefined`):
  `ai: false`, Appearance `homeButton`, `bookmarksBar`, `hoverCard`, `sidePanel` false. Routes, menu and search
  follow it.
- Rows `pageVisibility` doesn't cover (M159's template ignores `sidePanel`) get `hidden` in
  `appearance_page.html.ts` and `performance_page.html.ts`. No settings C++ hook on the new base; no load-time flag
  exists for these rows. REBASE row: "Settings rows Koan's shell doesn't back are hidden".
- Not hidden by prefs or policies: a policy shows the row greyed out as managed, a pref default leaves it visible.

## Known gaps

- Safety Check's passwords card says "Your organization turned off saving passwords" when saving is simply off
  (Koan's default); "No search results found" links to "Google Chrome help". Need string overrides.
- Not checked on screen: Ctrl+Tab MRU in the shell (a CDP key event to the shell didn't switch tabs at all), the
  Translate bubble, the app menu's Settings item (a native menu; same `IDC_OPTIONS` as the URL bar command), macOS.

## Before the rethink

The old build (`develop`) put four Koan panes (Look and Feel, Tab Management, Keyboard Shortcuts, Agent Control)
inside chrome://settings as a `SettingsPlugin`, driven by a C++ row table (`src/browser/ui/webui/koan_settings_*`,
`koan_settings_page.js`), restyled Chromium's sections with shadcn tokens, and patched `settings_ui.cc`, `route.ts`,
the settings menu and main, `page_visibility.ts` and `appearance_page.html.ts`. It worked, but every feature grew a
row, a pref and a test, and the panes were most of the settings patch layer. Its note, decisions (#39, #297, #300,
#301, #312, #313, #685) and open issues (#502, #694, #476) are in `git show develop:.agents/notes/features/settings.md`.
