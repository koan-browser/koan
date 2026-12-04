# Settings

> Status: built · Platforms: macOS, Linux · Updated: 2026-12-05
> Code: `src/browser/ui/webui/koan_settings_*`, `src/browser/ui/webui/resources/koan_settings_page.js`, `src/browser/koan_prefs.*`, `patches/chrome/browser/resources/settings/**`, `patches/chrome/browser/ui/webui/settings/settings_ui.cc.patch`
> Related: [themes-look](themes-look.md), [shortcuts](shortcuts.md), [importer](importer.md), [agent-control](agent-control.md), [space-profiles](../upstream/space-containers.md), [updates](updates.md), [upstream audit](../upstream/settings.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Koan's settings are panes inside Chromium's own `chrome://settings`, as Zen's are panes inside Firefox's
about:preferences: one Settings page, one search box. Every Koan setting is a row in one C++ table bound to a pref,
so adding a setting is one table entry and features pick changes up by observing their prefs.

## Product

- One page. Koan's four panes come first in the menu; Chromium's sections follow. Never a second settings page.
- One search over Koan's rows, the shortcut list and Chromium's sections; "No results" only when all are empty.
- Layout follows Zen's preferences (pane > section heading > group with header and description > rows); group and
  row text ported from Zen's `zen-preferences.ftl` where Zen has the setting.
- A change applies at once to every window, private windows included (they share the regular profile's settings);
  the page follows changes made elsewhere (a shortcut, the macOS menu, policy).
- Rows that do nothing in Koan are hidden, not left dead: Chromium's Appearance rows Koan's layout replaces, the
  rows Zen hides in Firefox (AI section, Theme, Show home button while the URL bar replaces the new tab page,
  browser sign-in). Per-row audit: `docs/SETTINGS_AUDIT.md`.
- Rows for features switched off in `chrome://flags`, or not available on the platform, are hidden. Rows greyed out
  while a parent switch is off (Zen's dependent checkboxes), when the setting belongs to the other look, or when
  policy sets the pref.
- Every Koan feature also has a `chrome://flags` switch (search "Koan"); some Zen-equivalent prefs have no row yet
  (media controls, download animation, rename tabs, loading bar, tab throbber), as Zen keeps them in about:config.
- Koan differs from Zen: Agent Control pane (Zen has no agents); Chromium's sections restyled in the shadcn look.

## Flow

- Open: ⌘, (Linux: Ctrl+,), macOS menu Koan > Settings…, ⋮ Settings, command palette "Settings", any link
  to a Chromium setting (page info Site settings, `chrome://settings/privacy`). ⌘, reuses the one settings tab and
  goes to Look and Feel; from a private window it opens in a regular one.
- `chrome://settings/` opens on Look and Feel. Old `chrome://koan-settings[/<pane>]` still opens the panes.
- Panes (`chrome://settings/koan/<pane>`):

| Pane | Contents |
|---|---|
| `looks` Look and Feel | Style (Zen / shadcn), shadcn colours (mode, base, accent, pasted theme), bookmarks bar, browser layout cards, side panel position, Customize the toolbar, vertical tabs, compact mode, dark theme style, translucent window, title bar (Linux), window dragging, haptics (macOS), Glance, URL bar, new tab page, Koan Updates, "Switch to Koan" block |
| `tabs` Tab Management | Workspaces (Space theme, wrap-around, natural scroll, scroll modifier, separate history, bookmarks per Space, external links), pinned tabs, Browsing (Ctrl+Tab, close behaviour, split-view drag; macOS: warn before ⌘Q, Tab to links), background tabs (freeze, auto-close), Space profiles list |
| `shortcuts` Keyboard Shortcuts | Zen's shortcut editor: click, type keys, Esc/Enter saves, Backspace clears, Tab leaves; conflicts refused; Reset to Default |
| `agents` Agent Control | Agent ready, strict mode, "What agents can use", limits, "Set up agents", saved containers. Whole pane says "Your organization has turned these settings off" under `RemoteDebuggingAllowed=false` |

- Chromium's Appearance survives only as "Fonts and zoom" ("Home button, fonts and zoom" while that row is offered).
- Platform-only rows: Translucent window (macOS 26+), haptics (macOS), Warn before quitting and Tabs to links (macOS),
  Title bar and window borders (Linux, only where the desktop draws server-side decorations: X11, KDE; not GNOME),
  update install mode (macOS, Linux Flatpak). Labels off the Mac never name Mac keys.

## Tech

- Upstream: reuses `SettingsUI`; Koan's panes are one `SettingsPlugin` element `<koan-settings-page>` in view `#koan`,
  so Chromium's `searchContents()` search covers it. Lock / override / redirect / reuse table and rejected options
  (framing, re-implementing) in [upstream/settings.md](../upstream/settings.md).
- Row table: `koan_settings_rows.{h,cc}` — `kPanes` (looks, tabs, shortcuts, agents), `kGroups`, `kRows`. `Row`
  fields: `control` (`kCheckbox`, `kMenu`, `kTextArea`, `kLayoutPicker`, `kButton` runs an `IDC_` command),
  `depends_on`, `look` (greys out in the other look), `is_available` (hides), `local_state`, `note`/`note_pref`.
  Groups without visible rows aren't shown. To add a setting: add a `Row`.
- `KoanSettingsHandler` (`koan_settings_handler.*`): messages `koanGetSettings`, `koanSetPref`, `koanRunCommand`,
  `koanSetShortcut`, `koanResetShortcuts`, `koanSetEditing`; events `koan-pref-changed`, `koan-shortcuts-changed`.
  `koanSetPref` writes only prefs with a row, only if available, user-modifiable, the right type and one of the
  row's options. Observes every row's `pref`/`depends_on`/`note_pref` on profile prefs or local state.
  `koanSetEditing` suspends the window's FocusManager shortcuts while a key is recorded.
- All message / listener names prefixed `koan…` / `koan-…`: the WebUI is shared with Chromium's handlers and
  `RegisterMessageCallback` keeps the first handler per name.
- `koan_settings_ui.*` `ExtendSettingsUI()`: adds the handlers (`KoanSettingsHandler`, `KoanProfilesHandler`,
  `KoanSwitchHandler`, POSIX: `KoanAgentContainersHandler`, `KoanAgentSetupHandler`), pane titles
  `koanPane<Id>`, `showAiPage=false`, sign-in strings when `kSigninAllowed` is off, `koanShowHomeButtonRow`,
  `appearancePageTitle`, Import dialog strings, and a request filter serving `koan_settings_page.js`,
  `koan_settings.css`, `koan_tokens.css` (`LookStylesheet()`, look tokens), `koan_chromium.css` (shadcn only),
  Geist woff2s. Also `AddImportDialogItems` / `GetImportDialogItems` for [importer](importer.md).
- Resources embedded in the binary by GN action `resources` (`embed_resources.py` → `koan_settings_resources.h`):
  no grit, no .pak change. `koan_settings_page.js` renders panes from `koanGetSettings`, and adopts
  `koan_chromium.css` into every shadow root (wraps `attachShadow` / `adoptedStyleSheets`) for the shadcn restyle.
- Legacy URL: `koan_settings_url.{h,cc}` (`SettingsURLForLegacyURL`, `IsSettingsURL`, pure) +
  `koan_settings_url_handler.cc` (`BrowserURLHandler` pair, regular profiles only).
- Entry point: `Action::kOpenSettings` in `koan_shortcuts.cc` → `ShowSingletonTabOverwritingNTP(kSettingsURL)`
  (`src/common/koan_url_constants.h`, `chrome://settings/koan/looks`) on the original profile.
- Prefs: registered in `src/browser/koan_prefs.{h,cc}` (each feature owns its pref's meaning); look prefs are local
  state.
- Hook patches owned (see `docs/REBASE.md` "Settings page" rows):
  - `chrome/browser/ui/webui/settings/settings_ui.cc` (+ `BUILD.gn`): calls `ExtendSettingsUI()` at constructor end.
  - `chrome/browser/resources/settings/route.ts`: `/koan/<pane>` sections; `getTopLevelRoute()` → `/koan/looks`.
  - `.../settings_menu/settings_menu.html`: Koan's menu items; `settings_menu.ts`: at `/` select the top-level item;
    `settings_menu.css`: `--koan-nav-item-*` selected/hover colours.
  - `.../settings_main/settings_main.html`: the plugin's view; `settings_main.ts`: imports
    `chrome://settings/koan_settings_page.js`; `.../settings/BUILD.gn`: its `.d.ts` and optimize exclude.
  - `.../page_visibility.ts`: hides Theme and (conditionally) Show home button.
  - `.../appearance_page/appearance_page.html.ts`: hides Appearance rows moved to or dead in Koan (#685).
  - `chrome/browser/chrome_content_browser_client.cc`: registers the koan-settings URL handler pair.
  - Not owned here: `import_data_*` and `prefs_util.cc` ([importer](importer.md)), `browser_lifetime_handler.cc`
    ([updates](updates.md)).
- Tests: `koan_unittests` `KoanSettingsRowsTest` (no Mac words off Mac, buttons have a command and no pref),
  `KoanSettingsUrlTest`; `scripts/tests/test_settings_shell.py` (pane ids agree across C++, patches, JS; JS calls
  only registered messages); e2e `scripts/e2e/settings*.mjs` (`settings_effects_visual.mjs`,
  `settings_effects_behaviour.mjs`, `settings_controls.mjs`, `settings_profiles.mjs`, `settings.mjs`).

## Decisions

- 2026-10-20: First page was a separate `chrome://koan-settings` WebUI driven by the C++ row table, embedded
  resources, no grit (superseded 2026-11-11). https://github.com/koan-browser/koan/issues/39
- 2026-10-20: Shortcut editor suspends window shortcuts while recording, as chrome://extensions/shortcuts does.
  https://github.com/koan-browser/koan/pull/46
- 2026-11-11: Panes move into `chrome://settings` as a `SettingsPlugin`; one page, one search; koan-settings becomes
  a redirect; framing and re-implementing Chromium settings rejected. https://github.com/koan-browser/koan/pull/297
- 2026-11-12: Hide the Chromium rows Zen hides (AI, Theme, home button, sign-in).
  https://github.com/koan-browser/koan/issues/300
- 2026-11-12: Restyle Chromium's sections with shadcn tokens/components in the shadcn look; Zen look keeps Chromium's.
  https://github.com/koan-browser/koan/issues/301
- 2026-11-12: Settings audit: every row must do what it says, else fixed, hidden or noted; look-gated rows.
  https://github.com/koan-browser/koan/pull/312, https://github.com/koan-browser/koan/pull/313
- 2026-11-27: No Mac wording in Linux settings text, guarded by a unit test.
  https://github.com/koan-browser/koan/pull/522
- 2026-11-28: Space profiles managed in Tab Management. https://github.com/koan-browser/koan/pull/520
- 2026-11-30: Fold Chromium's Appearance into Koan's panes on the same prefs; leftover section is "Fonts and zoom";
  Mode row hidden, kept in step with the look's mode. https://github.com/koan-browser/koan/issues/685
- 2026-12-02: "Switch to Koan" block in Look and Feel re-runs import/onboarding.
  https://github.com/koan-browser/koan/issues/655

## Open questions

- Linux: Keyboard Shortcuts accepts keys the desktop keeps for itself. https://github.com/koan-browser/koan/issues/502
- Linux Flatpak: Settings > Relaunch quits and doesn't restart. https://github.com/koan-browser/koan/issues/694
- Developer settings per Space profile (hostname map, secure origins). https://github.com/koan-browser/koan/issues/476
