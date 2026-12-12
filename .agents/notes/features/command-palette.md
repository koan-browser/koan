# Command palette

> Status: partly on the new base: commands as URL-bar rows with learned ranking yes (`shell/src/omnibox_commands.ts`, [url-bar](url-bar.md)); this Views palette and command policy no, old build only · Platforms: macOS, Linux · Updated: 2026-12-06
> Code: `src/browser/ui/views/koan_command_palette.*`, `koan_command_registry.*`, `koan_commands.*`, `koan_command_policy.*`, `src/browser/koan_fuzzy_score.*`, `patches/components/omnibox/browser/autocomplete_controller.cc.patch`, `patches/chrome/browser/ui/browser_command_controller.cc.patch`, `patches/chrome/browser/ui/views/frame/browser_native_widget_mac.mm.patch`
> Related: [url-bar](url-bar.md), [shortcuts](shortcuts.md), [spaces](spaces.md), [folders](folders.md), [glance](glance.md), [upstream audit: command policy](../upstream/tab-groups-omnibox-fullscreen.md), [Zen overrides](../upstream/zen-firefox-overrides.md), [behaviour guards](../upstream/behaviour-guards.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Zen's command palette: browser actions are suggestions of the URL bar, so typing an action's name and pressing
Enter runs it. No separate overlay. Same files also hold Koan's browser command policy (the one table of Chromium
commands Koan redirects or hides), which the palette's Chrome actions run through.

## Product

- Actions are URL-bar rows, not a separate window. Works in every URL bar look (floating, pill, toolbar).
- Typing never steals navigation: the start of an address or a search still wins Enter. A typed action becomes
  the Enter default only when the text is its whole label, the label has two words or more ("History" or "Print"
  is as likely a search), the user has run it from the palette before, and it is marked `harmless` (opt-in): what
  closes, quits, stops, clears, resets or grants something (Close tab, Quit, Back to pinned page, Let agent use this
  tab, ...) runs only from `>` mode, and is not pre-selected there before two characters are typed (#842).
- Only actions that apply now are offered (Unpin Tab on a pinned tab, Next Space with two Spaces, Collapse All
  Folders while one is expanded, Switch to Dark Mode unless already dark).
- Labels and order are Zen's (`zen-command-palette.ftl`, `ZenUBGlobalActions.sys.mjs`). Each row shows the
  key in effect, so a shortcut changed in Settings shows ([shortcuts](shortcuts.md)).
- Learns: used actions rise and win Enter on exact label; passed-over actions sink below search suggestions.
- Differs from Zen: at most 3 typed suggestions (Zen 5) so history/search keep room in Chromium's popup; typed
  `>` / `` ` `` instead of Zen's mode chip; used action is default only on exact label (Zen: any match).
- Koan additions: New Quick Window (Arc's Little Arc, #472). Missing vs Zen: New Boost (no Boosts).
- Zen parity stopped being a goal on 2026-11-21 (owner decision, see #83 closing comment); new actions go in on
  Koan's own merits.

## Flow

| Surface | Behaviour |
|---|---|
| Type 3+ chars in URL bar | Up to 3 fuzzy-matched actions, right below the first suggestion, with icon and dimmed shortcut |
| Tab in empty URL bar (⌘L / Ctrl+L, Backspace, Tab) or type `>` | Actions mode: every available action; type to filter; Enter runs first once 2 chars typed; Tab again clears `>` |
| Type `` ` `` | Spaces mode: "Focus on" each other Space, filtered by Space name (emoji prefix ignored) |
| Arrow + Enter or click | Runs action; page takes focus first (floating bar closes), then the action |
| Screen reader | Row name = label + target + ", " + shortcut; Tab into actions mode announces "Actions" |

Actions (id order = Zen's): Toggle Compact Mode, Open Theme Picker, Open Library, New Split View, Expand current
view (unsplit), New Space, New Folder, Collapse / Expand All Folders, Copy Current URL, Settings, Open Private
Window, Open New Window, New Blank Window, New Quick Window, Pin / Unpin Tab, Open Space Routing, Next / Previous
Space, Close Tab, Reopen Closed Tab, Duplicate Current Tab, Reset Pinned Tab, Reload Tab, Reload Tab Without Cache,
Next / Previous Tab, Capture Screenshot, Toggle Tabs on right, Add to / Remove from Essentials, Find in Page,
Manage Extensions, Switch to Automatic Appearance / Light Mode / Dark Mode, Print, Focus on <Space>.

Opt-outs: pref `koan.command_palette.suggestions` (no settings row; stops typed suggestions, `>` still lists);
flag `chrome://flags/#koan-command-palette` (stops everything). Not offered in a search engine's keyword mode or
the NTP realbox. Same on macOS and Linux; Mac e2e runs `palette`.

## Tech

- **Upstream**: reuses the omnibox. `KoanCommandProvider` is an `AutocompleteProvider` of type `kBuiltin`
  (Chromium has no Koan type; shares chrome:// builtin metrics). Matches are `kPedal` with URL
  `chrome://koan-command/<id>` (never opened; keeps de-dup apart) and a `takeover_action` (`KoanCommandAction`,
  posts the run). `shortcut_boosted` puts rows right after the default match. Icon = PNG data URL in `icon_url`.
- **Relevance**: `>` mode 1600; typed default 1301 (beats search-what-you-typed 1300, below URL inline
  autocomplete 1400+); other typed 1250 − 100 × passed-over count. Thresholds from Zen: score > 92 typed,
  > 30 prefixed; query 3..254 chars; protocol-like text (`^[A-Za-z+.-]+:`) skipped.
- **Learner** (old build; the new shell's is in [url-bar](url-bar.md), "Command ranking"): `OmniboxEventGlobalTracker` callback; pref dict `koan.command_palette.usage` (+1 used, cap 5;
  −1 passed over, floor −5; max 64 entries, negatives evicted). Full `>` / `` ` `` list with < 3 chars typed
  doesn't count as passing over. Profile replace wipes it (`koan_profile_replace.cc` `kDataPrefs`).
- **Registry**: `KoanCommandRegistry` per window (owned by `KoanCommandPalette`, owned by
  `KoanBrowserViewController`); features add `Source` callbacks listing current commands; sorted by `order`.
  Sources: `AddGlobalCommands`, `AddWorkspaceCommands`, `AddFolderCommands` (`koan_commands.cc`).
- **Commands**: `ShortcutCommand` runs a `KoanShortcutController::Action` and shows its current accelerator;
  `ChromeCommand` runs an `IDC_*` via `chrome::ExecuteCommand` and shows Chrome's accelerator unless Koan bound
  that key to a Zen shortcut. Order from `kZenOrder`; unknown id → `DUMP_WILL_BE_CHECK`, goes last (was a crash).
- **Fuzzy score**: `koan::FuzzyScore` (`//koan/browser:fuzzy_score`, pure //base), port of Zen's
  `ZenUBActionsProvider` VS Code-style score (exact 1e6, prefix 1e5+len, word-start / run / gap bonuses).
- **Tab key**: `KoanCommandPalette::OnKeyEvent`, omnibox pre-target handler, runs before
  `KoanUrlBarController::OnKeyEvent`; the URL bar must not also handle Tab (second Tab bug, #384).
- **Window pick**: provider finds the controller via `GlobalBrowserCollection` (profile's prefs, focused omnibox
  first, else most recently active).
- **Command policy** (`koan_command_policy.cc`, one table `kRows`): with `kUseActionsForBrowserCommands` forced on
  (`koan_feature_overrides.cc`), re-points per-window `ActionItem` callbacks. Owners: Glance (page commands),
  Spaces (tab group commands), NewTab (⌘T → URL bar), CloseFindOrStop (Esc never Stop, #90), Sidebar (vertical
  tab strip commands; ⇧⌘A → URL bar tab search), NewWindow (prefer blank windows), BookmarksBar (Koan pref),
  Updates (relaunch asks while an agent runs), FullscreenToolbar (Mac). Also hides reading-mode and cookie page
  actions with the URL bar on. Design: [audit §0.1-0.2](../upstream/tab-groups-omnibox-fullscreen.md).
- **Hook patches**:
  - `components/omnibox/browser/autocomplete_controller.cc.patch`: ctor calls `koan::AddAutocompleteProviders`
    (also adds the zero-suggest provider, see [url-bar](url-bar.md)). Hook decl `src/browser/omnibox/koan_omnibox_hooks.h`.
  - `chrome/browser/ui/browser_command_controller.cc.patch`: `koan::HandlesBrowserCommand` first in
    `HandleCommandWithDisposition` (legacy route, same rows).
  - `chrome/browser/ui/views/frame/browser_native_widget_mac.mm.patch`: `koan::HidesMenuCommand` and
    `koan::MenuCommandCheckState` after `ValidateUserInterfaceItem`'s switches.
  - REBASE rows: "Command palette provider", "Command policy, action route", "Command policy, legacy route",
    "Koan's macOS menu table".
- **Feature / prefs**: `kKoanCommandPalette` (enabled), `koan.command_palette.suggestions` (true),
  `koan.command_palette.usage` (dict).
- **Tests**: `koan_unittests` `KoanFuzzyScoreTest.*`; `koan_browsertests`
  `KoanCommandPaletteBrowserTest.SecondTabLeaves`; `scripts/tests/test_command_order.py` (every id in
  `kZenOrder`, no build); e2e `scripts/e2e/palette.mjs` (+ `prefs/palette.json`), in Mac suite
  (`scripts/mac/suite/e2e.list`). No unit test of the provider or command availability. Guard: [behaviour-guards](../upstream/behaviour-guards.md) "Command palette provider".

## Decisions

- 2026-10-21: palette is an omnibox `AutocompleteProvider` (pedal matches + takeover action), not an overlay; max 3 typed rows; used action is default only on exact label. https://github.com/koan-browser/koan/pull/55 (issue https://github.com/koan-browser/koan/issues/40)
- 2026-11-10: one command policy table for every redirected browser command and Mac menu hide. https://github.com/koan-browser/koan/pull/165
- 2026-11-10: Toggle Tabs on right added to palette. https://github.com/koan-browser/koan/pull/217
- 2026-11-10: Spaces mode via typed `` ` ``, no chip. https://github.com/koan-browser/koan/pull/225
- 2026-11-10: fuzzy score split into pure `//koan/browser:fuzzy_score` with unit tests. https://github.com/koan-browser/koan/pull/93
- 2026-11-11: id missing from `kZenOrder` no longer crashes (dump, sort last) + `test_command_order.py` in CI. https://github.com/koan-browser/koan/pull/277
- 2026-11-19: Tab/Tab-again owned only by palette's handler, not URL bar's. https://github.com/koan-browser/koan/pull/384
- 2026-11-21: Zen parity no longer tracked; features judged on Koan's merits. https://github.com/koan-browser/koan/issues/83
- 2026-11-30: New Quick Window action (Arc's Little Arc). https://github.com/koan-browser/koan/pull/524 (issue https://github.com/koan-browser/koan/issues/472)

## Open questions

- No open GitHub issues for the palette or command policy (checked 2026-12-05).
- Unverified: how many `>` rows Chromium's popup shows (ZEN_PARITY says about eight); Spaces mode not tried on a Mac per ZEN_PARITY.
