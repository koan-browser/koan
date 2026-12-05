# Shortcuts

> Status: built (Linux gaps: #496, #497, #502) · Platforms: macOS, Linux · Updated: 2026-12-06
> Code: `src/browser/koan_shortcut_table.*`, `src/browser/ui/views/koan_shortcuts.*`, `src/browser/ui/views/koan_keyboard_state*`, `src/browser/koan_welcome_shortcuts.*`
> Related: [command-palette](command-palette.md), [settings](settings.md), [welcome](welcome.md), [url-bar](url-bar.md), [window-chrome](window-chrome.md), [Zen keyboard research](../research/zen/behaviour/keyboard-shortcuts.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Koan's keyboard layer: Zen's default shortcuts (ZenKeyboardShortcuts.mjs, shortcuts version 21) on top of Chromium's,
one data table shared by the key handler, the shortcut editor, the menus and the command palette, plus Zen's Ctrl+Tab
options. Koan has it so a Zen user's hands work unchanged in a Chromium browser.


## New shell (rethink/v1, 2026-12-06)

The Lit shell uses Chromium's own key table (`accelerator_table.cc`, registered by `WebUIBrowserWindow`); Koan's Zen
table is not ported. Checked on Linux with CDP key events that carry a native key code (only those reach browser
accelerators; without one DevTools marks them `skip_if_unhandled`):

| Key | Result |
| --- | --- |
| Ctrl+T | Koan: opens the floating URL bar (`webui_browser_window.cc` hook) |
| Ctrl+H, Ctrl+J | Open History / Downloads in a tab, shown in the shell |
| Ctrl+Shift+T, Ctrl+W | Reopen and close tabs |
| Ctrl+Tab, Ctrl+1, Ctrl+9 | Next tab (wraps), first tab, last tab |
| Ctrl+Shift+N | Incognito window; the shell renders (no Incognito marking in the sidebar yet) |
| Ctrl+Shift+L | Compact mode ([compact-mode](compact-mode.md)), per window |
| F11 | Browser fullscreen, shell keeps its layout (`fullscreen-mode="browser"`) |
| Ctrl+F | Find bar; was over the sidebar's tabs, now top right of the page (`koan_find_bar.cc`) |
| Ctrl+= / Ctrl+- | Zoom works; no zoom indicator (Webium anchors the zoom bubble to a page action it lacks) |
| Ctrl+P | Print preview opens; its top sits at the window's top edge, not the page's |

Keys handled by the core reach it even when the shell has focus, as long as the shell renderer answers: a key in the
shell goes to the shell first and only unhandled keys reach the accelerator table. A hung shell holds keys until the
input ack times out (Chromium's hang path).

## Product

- Where Zen deliberately gives a Chrome key another job (⌘S compact mode, ⌘⇧C copy URL, ⌘⇧D pin, ⌘⇧N blank window,
  ⌘⌥←/→ Spaces, ⌘⌥H/U split), Zen wins. Every key Koan doesn't bind behaves as in Chrome.
- Zen's "accel" is ⌘ on macOS, Ctrl on Linux. macOS also gets Zen's Mac-only ⌃1…⌃0 (Space N) and Firefox's Mac keys
  (⌃M mute, ⌘⌥L / ⌘⇧L inspector, ⌘J downloads, ⌘Y / ⌘⇧H history). Linux gets Firefox's Ctrl+Q quit.
- Koan-only keys: create a Space (⌃⌥N / Ctrl+Alt+N), single / multiple toolbars (⌃⌥B), New Quick Window (⌘⌥N /
  Ctrl+Alt+Shift+N, Arc's Little Arc).
- Every Koan shortcut is rebindable or clearable; no key belongs to two shortcuts; a custom key needs Ctrl, Alt or ⌘,
  or is an F-key (Koan's keys also fire in the URL bar, where a bare letter would break typing; Zen accepts any key).
  On macOS keys macOS keeps (⌘Q, ⌘H, ⌘Space, ⌘Tab, ⌃arrows, ⇧⌘3/4/5 …) are refused.
- Ctrl+Tab / Ctrl+PgUp/PgDn can't be custom keys: they carry Zen's Ctrl+Tab settings (cycle within Essentials or
  within the Space; skip unloaded tabs). Chromium's "Ctrl+Tab in recently used order" wins for Ctrl+Tab and walks the
  list while Ctrl is held, like Firefox's ctrlTab.
- A shortcut for a feature off in `chrome://flags` isn't listed and lets the key through. A contextual shortcut that
  doesn't apply (⌘O without a Glance, Space 7 with 3 Spaces) passes the key on to Chrome.
- A held key never repeats an action that creates something (new tab, window, Space, split, quit).
- Menus show the key in effect: a Chrome item whose key Koan took shows none, or Koan's key when Koan does the same
  thing (Save Page ⌘⌥⇧S, New Private Window ⌘⇧P, Inspect, Mute, Downloads).
- Differs from Zen: Koan's editor lists only Koan's own shortcuts, not every Firefox key; Chromium's other keys are
  not editable. ⌘Q keeps Chromium's hold-to-quit (no Zen dialog).

## Flow

- Full key tables (Mac and Linux, with "Chrome had"): `docs/USAGE.md` > Shortcuts and > Linux development builds.
  This note doesn't repeat them; the code table is `DefaultBindings()`.
- **Settings > Keyboard Shortcuts** (`chrome://settings/koan/shortcuts`): Zen's 11 groups and labels. Click a row,
  type the keys, Esc or Enter saves, Backspace clears, Tab leaves unchanged. Conflicts refused ("Conflicts with …");
  "Replaces Chromium's shortcut" note for a key taken from Chrome's menus. Reset to Default (confirmed). Settings
  search finds shortcuts. Changes apply at once to every window, private ones included.
- **Settings > Tab Management**: the two Ctrl+Tab rows, with a note when Chromium's recently-used row overrides them.
- **Welcome, Shortcuts step** (macOS only): six rows (⌘S, Inspect, Downloads, Private window, ⌥⌘←/→, ⇧⌘D), each Zen's
  side (default) or Chrome's. Chrome's side writes user keys, so the editor shows the choice afterwards.
- **macOS menu bar**: Koan items run their shortcut and show its current key; Chrome items give up or move keys
  (above); View Source ⌘U and Show All Bookmarks ⇧⌘O are Firefox's fixed keys. Keys refresh after any edit.
- **Linux app menu button** (sidebar top row): Chromium's app menu with Koan's keys; Exit shows Ctrl+Q.
- **Command palette**: each Zen action shows its key in Zen notation (`⌘ ⇧ C` / `Ctrl+Alt+⇧+C`); see
  [command-palette](command-palette.md).
- Esc doesn't stop loading (Zen unbinds it); it only closes the find bar. ⌘. and the stop button stop.
- Linux: no Space 1–10 keys by default; no welcome step; no desktop-reserved-key check.

## Tech

- Upstream: Views `FocusManager` accelerators. Koan adds its own target; it never edits Chromium's
  `accelerator_table.cc`. Normal-priority targets are tried most-recently-registered first, so Koan's (registered on
  `OnAddedToWidget()`, after BrowserView's) win. On macOS Chrome runs reserved commands in `prePerformKeyEquivalent`
  before normal accelerators: bindings on `IsReservedOnMac()` keys, the cycle keys, and Library History / Downloads
  (Chrome menu keys) register `kHighPriority`.
- Data: `koan::shortcuts` (`koan_shortcut_table.h`): `Action` enum, `Actions()` (id, Zen group, Zen label,
  `is_available` flag check), `DefaultBindings()`, `Bindings(overrides)` (user key wins, defaults on the same key
  dropped, malformed entries ignored), `IsValidCustomAccelerator()`, `IsSystemShortcutOnMac()`, `CycleKeys()`,
  `DisplayText()` (Zen notation; mirrored in `koan_settings_page.js`).
- Pref: `koan.shortcuts` (`prefs::kShortcuts`, dict id → `{key, modifiers}`; `key: 0` = cleared; absent = default),
  read from the original profile so incognito shares it. `koan.tabs.ctrl_tab_within_kind`,
  `koan.tabs.ctrl_tab_skip_pending` (Zen's `zen.tabs.ctrl-tab.ignore-*`).
- Runner: `KoanShortcutController` (`koan_shortcuts.cc`, one per window, owned by `KoanBrowserViewController`):
  `Run()` / `CanRun()` per action, `CycleTabs()`, `CycleToRecentTab()` over `RecentTabWalk`
  (`koan_recent_tab_walk.h`), `CloseUnpinnedTabs()` (Zen's Clear). `OnShortcutsChanged()` re-registers and, on macOS,
  calls `RefreshMainMenuKeys()`. `CanHandleAccelerators()` only in normal windows.
- Ctrl held: `ControlKeyState` (`koan_keyboard_state.h`): macOS reads `NSEvent.modifierFlags`
  (`koan_keyboard_state_mac.mm`); Linux an `aura::Env` system-priority pre-target handler, reset on window deactivation.
- Editor: `KoanSettingsHandler` `koanSetShortcut` / `koanResetShortcuts` (re-checks conflicts, removes the entry
  when the key is a default); `SuspendShortcuts()` sets the FocusManager's `shortcut_handling_suspended` while
  recording, as `chrome://extensions/shortcuts` does.
- Welcome: `koan_welcome_shortcuts.cc` `WelcomeRows()` / `SetWelcomeSide()` / `HasChromeSide()`, called from
  `KoanWelcomeHandler::HandleSetShortcuts`; rows are `#if BUILDFLAG(IS_MAC)`.
- Consumers of the bindings: `koan_main_menu_mac.mm` (`refreshKeysIn:`, `kRelocated`, `kFixedKeys`),
  `KoanAppMenuButton::ActionForCommand()`, `koan_commands.cc` `ShortcutCommand()`, `koan_sad_tab_tip.cc` (private
  window key on the crash page, #677).
- Hook patches (none owned outright; the key path is no-patch, see `docs/REBASE.md` rows "Space shortcuts first on
  macOS", "Ctrl+Tab options", "Settings page: shortcut capture", "Empty tab out of Ctrl+Tab and Cmd+1-9"):
  - `patches/chrome/browser/ui/browser_command_controller.cc.patch`: the `UpdateCloseFindOrStop` hunk (Esc doesn't
    stop) is this feature's; the other hunks are the command policy and fullscreen reserved keys.
  - `patches/chrome/browser/ui/views/toolbar/app_menu.cc.patch`, `.../app_menu/action_app_menu.cc.patch`: Linux app
    menu anchoring for Exit / Ctrl+Q (#488), shared with [window-chrome](window-chrome.md).
  - `patches/chrome/browser/ui/cocoa/main_menu_builder.mm.patch`: `koan::ExtendMainMenu`, where the menu keys live.
- Tests: `koan_shortcut_unittests` (`KoanShortcutTable.*`: Zen defaults, no double binding, Mac reserved/system keys,
  `TabCyclingKeysAreReservedOnMac`, `QuitKeyOnLinuxOnly`, display text, pref round trip; `KoanWelcomeShortcutsTest.*`),
  `koan_recent_tab_walk_unittest.cc`, browser tests in `koan_spaces_browsertest.cc`, `koan_split_view_browsertest.cc`,
  `koan_sidebar_top_row_browsertest.cc` (`AppMenuButtonOffersExit`), `koan_welcome_browsertest.cc`; e2e
  `scripts/e2e/shortcuts.mjs` (CDP keys to the page, so unhandled keys take the real accelerator path; also in
  `scripts/mac/suite/e2e.list`), `settings_effects_behaviour.mjs` (Ctrl+Tab options need real input on macOS: CDP
  keys skip `prePerformKeyEquivalent`).

## Decisions

- 2026-10-19: Zen's defaults win over Chrome's where keys collide, from one table registered after BrowserView's
  accelerators; contextual keys fall through. https://github.com/koan-browser/koan/issues/3, https://github.com/koan-browser/koan/pull/11
- 2026-10-20: Shortcut editor in Koan's settings; custom keys need a modifier or F-key; recording suspends the
  window's shortcuts. https://github.com/koan-browser/koan/issues/39, https://github.com/koan-browser/koan/pull/46
- 2026-11-05: macOS uses Zen's accel = ⌘ plus Firefox's Mac keys; reserved-key bindings high priority; menu bar keys
  follow the bindings; ⌃1…⌃0 Space keys on macOS only. https://github.com/koan-browser/koan/issues/71, https://github.com/koan-browser/koan/pull/90
- 2026-11-10: Recently-used Ctrl+Tab walks the list while Ctrl is held (Firefox ctrlTab); Chromium's MRU pref wins
  over Koan's Ctrl+Tab rows. https://github.com/koan-browser/koan/pull/230
- 2026-11-11: Welcome shortcut step writes Chrome's side into `koan.shortcuts`, not a separate pref; macOS only.
  https://github.com/koan-browser/koan/issues/181, https://github.com/koan-browser/koan/pull/174
- 2026-11-27: Ctrl+Q quits on Linux as a rebindable Koan action; on macOS ⌘Q stays the menu bar's.
  https://github.com/koan-browser/koan/issues/488, https://github.com/koan-browser/koan/pull/506
- 2026-11-29: Linux tracks Ctrl through an aura pre-target handler so the MRU walk continues while held.
  https://github.com/koan-browser/koan/issues/501, https://github.com/koan-browser/koan/pull/508

## Open questions

- Linux: editor accepts keys the desktop keeps (Super, Alt+Tab …). https://github.com/koan-browser/koan/issues/502
- Linux: no Space 1–10 keys (Zen: Alt+1…Alt+0, which collide with Chromium's select-tab). https://github.com/koan-browser/koan/issues/496
- Linux: welcome skips the shortcut step. https://github.com/koan-browser/koan/issues/497
- Ctrl+Tab walk marks passed tabs as recently used (Zen: only the one you stop on). https://github.com/koan-browser/koan/issues/539
- Linux parity tracker. https://github.com/koan-browser/koan/issues/490
