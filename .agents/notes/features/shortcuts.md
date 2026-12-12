# Shortcuts

> Status: built (Linux gaps: #496, #497, #502) · Platforms: macOS, Linux · Updated: 2026-12-06
> Code: new shell: `src/browser/koan_accelerators.*`; old build: `src/browser/koan_shortcut_table.*`, `src/browser/ui/views/koan_shortcuts.*`, `src/browser/ui/views/koan_keyboard_state*`, `src/browser/koan_welcome_shortcuts.*`
> Related: [command-palette](command-palette.md), [settings](settings.md), [welcome](welcome.md), [url-bar](url-bar.md), [window-chrome](window-chrome.md), [Zen keyboard research](../research/zen/behaviour/keyboard-shortcuts.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Koan's keyboard layer: Zen's default shortcuts (ZenKeyboardShortcuts.mjs, shortcuts version 21) on top of Chromium's,
one data table shared by the key handler, the shortcut editor, the menus and the command palette, plus Zen's Ctrl+Tab
options. Koan has it so a Zen user's hands work unchanged in a Chromium browser.


## New shell (rethink/v1, 2026-12-06)

**Zen's default keys where Koan has the feature** (owner,
[2026-12-06](../decisions/2026-12-06-owner-answers-shell-base.md)), on top of Chromium's own table
(`accelerator_table.cc`, which Webium's `WebUIBrowserWindow` registers). Source: zen-browser/desktop `dev` at
`2a7b86c` (2026-12-06): `src/browser/base/content/zen-keysets.inc.xhtml` (Zen's keyset),
`browser-sets-inc-xhtml.patch` (Firefox keys Zen moves or unbinds) and
`src/devtools/startup/locales/en-US/key-shortcuts-ftl.patch` (inspector C → L); read, not copied (MPL-2.0). Zen's
"accel" is Ctrl on Linux, Cmd on macOS.

| Key (Linux; macOS) | Koan | Zen's binding | Chrome had | Cost |
| --- | --- | --- | --- | --- |
| Ctrl+S; Cmd+S | Compact mode ([compact-mode](compact-mode.md)), per window | `zen-compact-mode-toggle` | Save Page | a site that takes Ctrl+S keeps it (see below) |
| Ctrl+Alt+Shift+S; Cmd+Opt+Shift+S | Save Page | Firefox's `key_savePage`, moved by Zen | - | |
| Ctrl+Shift+C; Cmd+Shift+C | Copy the page's URL (`IDC_COPY_URL`); the shell shows "Copied" | `zen-copy-url` | Inspect element (Linux) | |
| Ctrl+Shift+L; Cmd+Opt+C (Chrome's) | Inspect element (`IDC_DEV_TOOLS_INSPECT`) | Firefox's inspector key, moved C → L by Zen | compact mode (Koan, until today) | macOS keeps Chrome's ⌥⌘C: ⌥⌘L is Chrome's Downloads there ([decision](../decisions/2026-12-06-mac-keys-after-aside.md)) |
| Ctrl+Shift+D; Cmd+Shift+D | Pin or unpin the active tab | `zen-toggle-pin-tab` | Bookmark all tabs | |
| Ctrl+Shift+B; Cmd+Shift+B | Bookmarks panel, open or close ([bookmarks](bookmarks.md)) | none (owner's pick; Zen keeps Firefox's bookmarks toolbar key here) | Show bookmarks bar | |
| Ctrl+Alt+V / H / U; Cmd+Shift+\\ / Cmd+Shift+- / Ctrl+Shift+- | Split side by side / stacked / unsplit ([split-view](split-view.md)) | `zen-split-view-vertical` / `-horizontal` / `-unsplit` (Ctrl+Alt; Cmd+Opt on Zen's Mac) | - | macOS: Aside's and Arc's keys, not Zen's: ⌥⌘H is Hide Others, ⌥⌘U View Source ([decision](../decisions/2026-12-06-mac-keys-after-aside.md)) |
| Ctrl+T | Opens the floating URL bar (`webui_browser_window.cc` hook) | Firefox's, `replace-newtab` | new tab | |
| Ctrl+Q (Linux only) | Quit (`IDC_EXIT`), as the app menu's Exit: the session comes back on the next start, and a running download asks first (Chrome's dialog, `koan_downloads.cc`) | Firefox's `key_quitApplication` | nothing (Chromium binds no quit key on Linux; its Ctrl+Q is Android's) | reserved, so a page can't keep it; Ctrl+Shift+Q stays unbound (#838) |

**Quit on macOS** (read, not run; #838): ⌘Q isn't in Webium's key table. `ChromeCommandDispatcherDelegate`'s
`prePerformKeyEquivalent` finds `IDC_EXIT` in the menu bar and, as a reserved command, runs it on the window before the
page sees the key (`WebUIBrowserNativeWidgetMac::ExecuteCommand`; Koan's shell hook there passes `IDC_EXIT` on):
`chrome::Exit()` → `AttemptUserExit()` → `BrowserProcessPlatformPart::AttemptExit()` (Chromium's hold-to-quit panel
when "Warn before quitting" is on) → `[NSApp terminate:]` → `AppController tryToTerminateApplication`. With a download
running, AppController asks with its own alert (`shouldQuitWithInProgressDownloads`, every profile, Incognito
included); `BrowserCloseManager` skips its download check on the Mac, and closing a regular profile's window doesn't
ask, so Koan's `ConfirmCloseWithDownloads` isn't on this path. Answering "wait" opens Downloads and cancels the quit.

Every other key is Chromium's, unchanged: Ctrl+N/W/Shift+W/Shift+T/Shift+N, Ctrl+L/K, Ctrl+Tab, Ctrl+1-9,
Ctrl+H/J, Ctrl+D, Ctrl+F/G, Ctrl+P, Ctrl+R, zoom, F11, F12, Ctrl+Shift+I/J, Ctrl+U, Esc (closes Find, else stops
loading). Earlier
checks on this base: Ctrl+H/J open History/Downloads in a tab, Ctrl+Shift+N renders an Incognito window (marked since
2026-12-06), Ctrl+F's bar sits at the page's top right, zoom shows a chip in the URL pill, print preview hangs from
the page card's top ([window-chrome](window-chrome.md)).

Zen keys with no Koan feature behind them, so not bound: Spaces (Alt+1-0, Ctrl+Alt+←/→), Close unpinned tabs
(Ctrl+Shift+K), split view's grid and empty split (Ctrl+Alt+G, Ctrl+Shift+*), Glance (Ctrl+O, so
Chrome's Open File stays), Library (Alt+Shift+L), the compact sidebar pin (Ctrl+Alt+S), Little window (Alt+L), Copy
URL as Markdown (Ctrl+Alt+Shift+C).

**Tech.** `src/browser/koan_accelerators.{h,cc}`: `koan::Accelerators()` takes upstream's list, drops every entry on a
key Koan takes and every upstream key of a command Koan moves, and adds Koan's; `LoadAccelerators()` iterates it
(patch). `koan::RunShellAccelerator()` answers the keys the shell shows (Ctrl+T → "koan-new-tab", Ctrl+Shift+B →
"koan-toggle-bookmarks") before `chrome::ExecuteCommand`. Menus read keys from the window's table, so the app menu
shows Save Page on its new key. The URL bar's command rows show keys from a copy in `shell/src/omnibox_commands.ts`;
keep the two in step.

**The page goes first, as in Chrome** (fixed 2026-12-06). Webium ran every table key before the page
(`PreHandleKeyboardEvent()`, its TODO), so no site could claim Ctrl+S, Ctrl+F or Ctrl+Shift+C. Now, as Chrome's
`BrowserView`: with a tab's page focused, a key that isn't reserved goes to the page first (`NOT_HANDLED_IS_SHORTCUT`)
and runs in `HandleKeyboardEvent()` only if the page doesn't `preventDefault()` it; reserved keys (Chrome's
`BrowserCommandController::IsReservedCommandOrKey()`: Ctrl+W/T/N/Shift+N/Shift+T, Ctrl+Tab and Ctrl+PgUp/PgDn, Ctrl+Q;
in fullscreen only F11 and quit) never reach the page. Keys typed in the shell (URL bar, sidebar) stay core-first, so a
busy shell can't swallow them. Code: `koan::PageGetsKeyFirst()` / `koan::HandleKeyPageLeft()`
(`koan_accelerators.cc`), called from `WebUIBrowserWindow` (patch; REBASE keys row). The Copy URL key and the URL bar's
Copy URL command run through `koan::CopyUrl()` (`koan_shell_events.cc`), which tells the shell ("koan-url-copied"): a
"Copied" chip fades in over the top of the page for 1.6 s (`app.ts` `showCopied_()`, opacity and transform; a hidden
live text announces it). Verified 2026-12-06 (Linux, CDP keys with native key codes to the page and the shell): a page
that claims Ctrl+S and Ctrl+F keeps them (compact mode doesn't toggle; no find bar); a plain page sees Ctrl+S and then
compact mode toggles; Ctrl+T reaches the URL bar and never the page; F11 enters fullscreen after the page sees it, and
in fullscreen it is reserved; zoom keys and Ctrl+Shift+C reach the page and then run; the shell's Ctrl+S toggles
compact mode core-first. Not verified: macOS (unbuilt; see below); that Ctrl+F's find bar opens on a plain page (a native widget, invisible to CDP and to
AT-SPI here; same path as Ctrl+S, which was seen).

Verified 2026-12-06 (Linux, Wayland, CDP key events with native key codes, sent to the page target and to the shell
target with focus on a shell button): Ctrl+S toggles compact mode, Ctrl+Shift+L opens DevTools and no longer
toggles compact, Ctrl+Shift+D pins and unpins, Ctrl+Shift+B opens and closes the panel (in compact mode the sidebar
comes out with it and goes back on Esc), Ctrl+Shift+C copies the URL (pasted back into the page's input; no
DevTools), Ctrl+Shift+N opens an Incognito window, Ctrl+T floats the URL bar, Ctrl+Shift+I still opens DevTools.
Not verified: Ctrl+Alt+Shift+S (would open a native file dialog on the desktop), anything on macOS (unbuilt: the
macOS menu bar has its own keys, e.g. Save Page As ⌘S and Downloads ⌥⌘L, and may win over the table), held-key
repeat (upstream's `IsCommandRepeatable` should drop it).

Audit 2026-12-06 (every table key, page and URL-bar focus): [findings/shortcuts-audit-2026-12-06](../findings/shortcuts-audit-2026-12-06.md).

**macOS (2026-12-06, unbuilt).** Cmd keys reach Webium past the menu bar two ways: reserved keys with a menu item
(Cmd+T, Cmd+W) run from `prePerformKeyEquivalent` through the native widget's `ExecuteCommand()` before the page or
shell sees them, and a key a page leaves goes back to the menu bar through the Mac `HandleKeyboardEvent()`. Upstream,
that made Cmd+T open a tab and, with a page focused, Cmd+S run Save Page As (Chrome's menu keys won). Koan's patch on
`webui_browser_window_mac.mm` runs the shell's commands first in `ExecuteCommand()` (key and menu bar) and Koan's table
first in `HandleKeyboardEvent()` (REBASE "Koan's keys on macOS"). Since #841 the menu bar shows and runs Koan's keys:
`AcceleratorsCocoa` goes through `koan::ApplyKoanMenuKeys()` (`koan_menu_keys.h`, the same rule as `Accelerators()`),
so View > Collapse Vertical Tabs (compact mode) is ⌘S, Save Page As ⌥⇧⌘S, Pin Tab ⇧⌘D, Bookmark All Tabs has no key,
and ⇧⌘L does nothing; the View items for what Koan doesn't have (bookmarks bar, toolbar in full screen, full URLs,
Lens, AI Mode, search shortcuts, vertical tabs) are gone, and so are Tab > Search Tabs (Webium has no tab search
bubble) and the Tab menu's Option "target tab" items (always disabled: they need the Views tab strip) (REBASE "macOS
menu bar"). Not run on a Mac yet. Zen's
Cmd+Opt+H/L/U took macOS's Hide Others, Chrome's Downloads and View Source; since 2026-12-06 the Mac uses Aside's
split keys (⇧⌘\\, ⇧⌘-), Arc's close split (⌃⇧-) and Chrome's own Inspect (⌥⌘C), so all three go back to macOS and
Chrome ([decision](../decisions/2026-12-06-mac-keys-after-aside.md)).
Ctrl+K / Ctrl+E from the page focus the URL bar since 2026-12-06 (Koan's `FocusSearch()` in the stub location bar patch). Broken: F6 from the page. CDP keys need
`nativeVirtualKeyCode` or the core ignores them.

Owner decisions:

- **2026-12-06: Mac keys that clash get Aside's** ("fix. see what aside does";
  [decision](../decisions/2026-12-06-mac-keys-after-aside.md)): split ⇧⌘\\ side by side, ⇧⌘- stacked (Aside), ⌃⇧-
  unsplit (Arc's close split; Aside documents none), Inspect on Chrome's ⌥⌘C. Linux keys unchanged.

Agent decisions, owner to review (2026-12-06):

- **Zen's own keys, not Firefox's.** Where Zen just inherits a Firefox key (Ctrl+Shift+Y downloads, Ctrl+Shift+P
  private window, Ctrl+B bookmarks sidebar, Ctrl+Shift+H library), Koan keeps Chrome's key: the owner's "Zen's
  shortcuts" read as the keys Zen chose, which Zen users learned for Zen's features; the rest is Firefox's, and
  Chrome users know Chrome's. Exception: the inspector key, which Zen itself moved from C to L to make room for Copy
  URL.
- **Ctrl+Shift+N stays Incognito.** Zen's Ctrl+Shift+N is a "new unsynced window", a window outside Zen's window
  sync, which Koan doesn't have (every Koan window is already separate; Ctrl+N). Giving the key a plain new window
  would make Chrome users who press it for privacy browse in a normal window without noticing.
- **Esc still stops loading.** Zen unbinds it (Glance and its URL bar use Esc); Koan has neither conflict, and
  keeping it costs no patch.
- **Bookmarks panel on Ctrl+Shift+B, not Zen's Ctrl+B** (see [bookmarks](bookmarks.md)).
- **docs/USAGE.md not changed**: it documents the released old build's keys (0.0.4 alpha), which are still what
  users of that build get. This note is the table for the new base until it ships.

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
