# URL bar and new tab page

> Status: partly on the new base: shell URL bar, Brave default, blank new tab, commands with ranking yes (Linux); old Views bar, pill looks, Koan NTP no, old build only · Platforms: macOS, Linux · Updated: 2026-12-10
> Code: `src/browser/ui/views/koan_url_bar*`, `koan_url_pill_buttons.h`, `koan_omnibox_*`, `koan_zero_suggest.*`, `koan_history_matches.*`, `koan_blank_page.*`, `src/browser/omnibox/koan_omnibox_hooks.h`, `src/browser/koan_new_tab_page.*`, `src/browser/ui/webui/koan_new_tab_ui.*`
> Related: [command-palette](command-palette.md), [shortcuts](shortcuts.md), [sidebar-tabs](sidebar-tabs.md), [compact-mode](compact-mode.md), [glance](glance.md), [split-view](split-view.md), [quick-window](quick-window.md), [space-profiles](../upstream/space-containers.md), [themes-look](themes-look.md), [settings](settings.md), [upstream audit §2](../upstream/tab-groups-omnibox-fullscreen.md), [omnibox lockdown](../upstream/omnibox-lockdown.md), [trailing space](../upstream/omnibox-trailing-space.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

**New base (clean M159, 2026-12-06):** Brave Search is the default search engine with its suggestions, and there is
no new tab page: chrome://newtab is `about:blank`. Both are profile pref defaults in
`src/browser/koan_privacy_defaults.cc` (`default_search_provider_data.template_url_data` from Chromium's own Brave
entry, `newtab_page_location` = `about:blank`, the NewTabPageLocation policy's pref); GN `choice_screen_in_chrome =
false` keeps Chromium's EEA choice screen away. Incognito keeps Chromium's local Incognito page. Measured in the
[finding](../findings/base-network-traffic-2026-12-06.md). The empty URL bar reads "Search Brave or type a URL":
the Views omnibox's string (`IDS_OMNIBOX_PLACEHOLDER_TEXT`, load-time `koanSearchBoxHint`) with the default engine's
short name, which the core sends at load (`koanSearchEngine`) and on every change ("koan-search-engine",
`TemplateURLServiceObserver` in `koan_shell_events.cc`); no engine, no text, as upstream. Upstream's searchbox string
named Google whatever the engine. A blank tab's row reads "New Tab" ([sidebar-tabs](sidebar-tabs.md)).

**Close-tab key over the new-tab bar (#862, 2026-12-10):** Ctrl+W / Cmd+W, Ctrl+F4 on Linux and File > Close Tab on
macOS while the bar floats for a tab not made yet (Ctrl+T, File > New Tab, "+ New Tab") close the bar as Esc does and
close no tab. (`>close tab` typed in the bar runs through `koanRunCommand` -> `chrome::ExecuteCommand`, not
`RunShellAccelerator`, so it sinks the bar and closes the active tab.) The key is a reserved browser accelerator:
`PreHandleKeyboardEvent` runs it before the shell's renderer sees it, so the shell can't cancel it. When load-time
`koanNewTabBarCore` is set, the shell tells the core at ready that it reports the bar ("koanShellReady" [true]; an
older core ignores the argument) and sends "koanNewTabBar" [open] on every open, close and `koan-new-tab` answer
(`setNewTabMode_()` / `reportNewTabMode_()` in `shell/src/app.ts`). Only when that ready flag is set does
`OpenNewTabBar()` (`koan_shell_events.cc`) optimistically mark the bar open on `koan-new-tab` so a fast Ctrl+T then
Ctrl+W before the shell answers closes the bar instead of the tab; a 3 s `OneShotTimer` (`kNewTabBarConfirmTime`)
drops an unconfirmed guess if the event is dropped or the shell hangs, and `HandleReady` / `OnJavascriptDisallowed`
clear both flags. `RunShellAccelerator` gives `IDC_CLOSE_TAB` to `CloseNewTabBar()`, which fires
"koan-close-new-tab-bar" while open and otherwise lets the tab close. Ctrl+L's bar over an existing tab is not new-tab
mode, so Ctrl+W still closes that tab. Accepted limit: a close-tab key arriving in the one-hop window after the shell
closes the bar (Esc, click) and before its "koanNewTabBar" [false] reaches the core is swallowed and does nothing.
E2e: `scripts/e2e/close_tab_new_tab_bar.mjs`; Mac menu check:
`scripts/mac/close_tab_new_tab_bar/close_tab_new_tab_bar.mjs`.

**New shell, 2026-12-06 (Command ranking):** the bar learns which commands get used (research/omnibox.md c2 and
"Learning", after Zen's `ZenUBResultsLearner` and the old build's learner, [command-palette](command-palette.md)).

- **Score.** One integer per command id, −5..+5, in the profile pref `koan.urlbar.command_ranking` (dict, no zeros,
  at most 64 entries, lowest evicted). Core owns it: `src/browser/koan_command_ranking{,_logic}.{h,cc}`
  (`ApplyEngagement`, pure, `koan_command_ranking_unittests`); `koan_shell_events.cc` keeps no copy of it,
  sends it as load-time data (`koanCommandRanking`, JSON) and as "koan-command-ranking" on every change (a
  `PrefChangeRegistrar`, so every window follows), and takes "koanRecordCommandUse" [used, [passedOver]]. Hook: one
  line in the existing Koan block of `RegisterProfilePrefs` (`docs/REBASE.md`).
- **When it changes: once per engagement, never per keystroke.** An engagement is the bar being used: a command run
  (Enter or click) or a result opened (Enter, click, Enter on an open-tab row). The command run gets +1; every other
  command on screen at that moment gets −1 (Zen's "shown, not used"). In `>` mode only the rows above the one run count
  (the full list isn't a choice the user saw), and none before 2 characters follow `>` (Zen, old build). Commands that
  showed while typing and were gone by Enter count nothing; leaving the bar (Esc, click away) counts nothing.
  `passedOverCommands` in `shell/src/omnibox_commands.ts`.
- **Placement.** Typed in (3+ chars), learned commands (score > 0) show in a group **above** Chrome's results, the
  rest under them as before; within each, the whole label typed first, then score, then match quality, 3 rows at
  most. A command takes Enter (pre-selected) only when the text is its whole label of two words or more, its score
  is > 0 and it opts in as `harmless` (Zen gives it to any match). The flag is opt-in, so a new command can't take
  Enter by default; commands that close, quit, stop, clear, reset or grant something (Close tab, Quit Koan, Back to
  pinned page, Let agent use this tab, Reset command ranking, Reset zoom, Unsplit) never set it and run only from `>`
  mode (#842; `shell/tools/test_omnibox_commands.mjs` checks the ids). One-word commands (History, Settings,
  Downloads, Bookmarks, Extensions, Print) never take Enter from typed text however often they are used, since the
  word is as likely a search: they stay one `>` or one arrow press away, and their learning only orders the rows
  (owner's call, a departure from Zen). In `>` mode the list is sorted the same way, so used commands lead and
  passed-over ones trail; the first row is pre-selected, except one that isn't `harmless` while fewer than two
  characters follow `>` (`>`, `>c`, Tab on an empty bar): then nothing is, Enter does nothing, and the arrows reach
  it. Arrows walk the rows in screen order (Up from the first result reaches the group above).
- **Decay and reset.** No time decay: the −5..+5 bound is the decay (a command used 5 times sinks to 0 after 5
  pass-overs). "Reset command ranking" (shown only once something was learned, never in Incognito) clears the pref and
  is never learned itself. Clear browsing data doesn't touch it.
- **Incognito** reads the regular profile's ranking (the off-the-record pref overlay) and writes nothing: no learning,
  no reset.
- **Cost.** `matchCommands` with a ranking: 14 µs per call in the shell (DCHECK build). A/B on the same binary, clean
  profile seeded with a ranking, 59 keys incl. "settings", "reload", "history", "copy url", 3 runs each: key to first
  dropdown update 22.8 → 23.4 ms mean, key to paint 39.6 → 40.3, shell script time 205 → 212 ms per run, no long
  tasks: within run-to-run noise ([method](../findings/omnibox-latency-2026-12-05.md)).

**Window blur (new shell, #842).** The window losing focus is not leaving the bar: the text, the `>` list and its
selection stay, and focus comes back to the bar with the window. Both focusout handlers (the app's and the
searchbox's, which would run upstream's and empty a bar queried empty) return when `document.hasFocus()` is false and
Blink kept the focused element in the bar; the commands are rebuilt from the text when focus comes back, and a `>`
text is never sent to autocomplete. A title or load update of the active tab doesn't replace typed text (decided by
the focused element; `:focus-within` never matches in an unfocused window). An unfocused window fires no focusout, so
window `blur`/`focus` and `document.hasFocus()` track an open bar (including one opened while the window is already
unfocused, such as a new window opened behind another app): an unfocused tab switch closes it immediately, window
`focus` resets the blur flag and closes the bar if focus is no longer inside `#addressBox`. Clicking directly on the
guest web page in an unfocused window was checked on Linux Wayland (unpacked build): the click activates the shell
window (`window` `focus`) and transfers focus to `#contentRegion` (`focusout` with `document.hasFocus()` true), which
closes the kept bar and focuses the page (macOS uses the same single-WebContents SurfaceEmbed host; not yet checked
on Mac hardware).

Verified (Linux, CDP, dark): "rel" showed Reload page under the results; run 3 times from the bar it moved above them;
"reload page" pre-selected it and Enter ran it (score 4); typing past it ("relaxx") and searching left it at 4; 5
searches with it on screen took it to −1, under the results again; restart kept the pref (load-time data and
`Preferences`); in an Incognito window the regular ranking showed, 3 uses and a pass-over changed nothing; "Reset
command ranking" emptied it and hid itself. Not checked: light theme by eye (only existing colour variables used),
mouse path through the group above, a window opened before another window's change (event, not load-time, covers it).

Agent decisions, owner to review: learned commands above the results rather than just under the top one (the
commands list is the shell's own element, outside upstream's dropdown); `>`-mode pass-over counts only rows above
the one run; abandonment counts nothing; no time decay; Incognito reads but doesn't learn; Clear browsing data keeps
the ranking.

**New shell, 2026-12-06 (click and Esc):** a click into the unfocused bar selects the whole address, a drag selects
part, a click in the focused bar places the caret (Chrome's omnibox). Esc first steps the selection back to the
default result (upstream), then puts the page's address back, selected, and closes the results; upstream's searchbox
mixin, written for the NTP box, emptied the bar there. The next Esc gives focus back to the page, from the sidebar
pill as from the floating bar (agent decision, owner to review: Chrome's omnibox keeps focus). Code:
`onInputMousedown_/Mouseup_` and `url-reverted` in `shell/src/webui_browser_searchbox.ts`, `onUrlReverted_` and
`onAddressKeydown_` in `app.ts`. The site-info button hides the searchbox's own icon under it (`::part(searchbox-icon)`).
[Feel pass](../findings/shell-feel-pass-2026-12-06.md).

**New shell, 2026-12-10 (a new window opens the bar, [#863](https://github.com/koan-browser/koan/issues/863)):**
a window whose active tab is the new tab page (Ctrl+N, Ctrl+Shift+N, a fresh profile's first window, the Mac's Cmd+T
or File > New Tab with no window open, which `AppController` answers with `chrome::NewEmptyWindow()`) opens the
floating bar with focus in it; what is picked opens in that tab (not the new-tab mode). A window that opens or is
restored with real pages keeps focus on the page. Cause: Webium never asks Chromium's
`ShouldFocusLocationBarByDefault()` (its `Show()` calls `SetInitialFocus()` on the shell's own contents), so the only
initial focus was `TabWebviewElement.updated()` focusing the page when its guest id arrived, about 50 ms after the
tab was added; a bar floated earlier lost focus to it and `onAddressFocusout_` closed it (the attempt in #856). Now
that focus is a cancelable "koan-page-attach" event from the webview: `onKoanPageAttach_` in `app.ts` cancels it for
an active `chrome://newtab` tab (Chrome's rule; Incognito's page is `chrome://newtab` too) and calls
`setFocusToLocationBar(false)` only if the bar is not already open (`:popover-open`, `newTabMode`, or
`shadowRoot.activeElement === address`, not `:focus-within`, so a window blur between Ctrl+T and attach never wipes
typed text), so the page never takes focus and the bar stays until Esc or a click on the page.
The same applies to a new tab page opened later in a window (an extension's `chrome.tabs.create()`, New Tab to the
right), as Chrome focuses its omnibox there. Agent decisions, owner to review: Chrome's new-tab-page rule rather than
"only at window start"; the bar is the plain floating bar on the blank tab, not the Ctrl+T new-tab mode. Not changed:
any floating bar closes when its window loses focus (focusout with no related target), which the page taking native
focus on a click also relies on. e2e: `scripts/e2e/new_window_url_bar.mjs`.

**New shell, 2026-12-06 (zoom, reload):**

- **Zoom chip.** While the active page's zoom isn't the default, the pill shows its percentage left of the star's
  place ("110%"); a click resets it (`zoom-reset`), as Chrome's zoom page action does. A zoom the user just made gives
  the chip a small spring nudge (Web Animations, `transform` only, skipped under reduced motion); a tab switch
  doesn't. The address ends before the chip (`padding-inline-end` on the searchbox's `searchbox-input` part), not
  under it. Core: `koan_shell_events.cc` subscribes to upstream's `BrowserWindowZoomObserver` (zoom changes on the
  active tab and active tab switches, the same source as Chrome's zoom bubble) and sends "koan-zoom" {percent,
  isDefault, changed} on each and when the shell connects; no patch. Chrome's zoom bubble still doesn't show
  (Webium has no zoom page action). Agent decision, owner to review: a chip in the pill, no bubble over the page.
- **The pill shows the active tab's address on shell load.** After a shell reload it showed the placeholder until the
  tab navigated: the tab strip sent `tab-added` only. It now also fires `tab-updated` for the active tab from the
  first snapshot (`tab_strip.ts` `loadTabStripModel_`).

Verified (Linux, CDP, light and dark): Ctrl+= / Ctrl+- / Ctrl+0 show 110%, 90%, nothing; the chip follows tab
switches and comes back after a shell reload; a click resets to 100% (chip goes at once). The pill showed the
placeholder after a shell reload without the fix and the page's URL with it.

**New shell, 2026-12-06 (typing latency, [#740](https://github.com/koan-browser/koan/issues/740)):** measured in
the [finding](../findings/omnibox-latency-2026-12-05.md).

- **Autocomplete without the edit model.** Upstream's `WebUISearchboxWithoutModelController` is on
  (`koan_feature_overrides.cc`): the URL bar's handler runs its own `AutocompleteController`, so a key no longer
  runs a second, synchronous autocomplete through `OmniboxEditModel::SetUserText` → `AutocompleteClassifier`. That
  controller is built from upstream's default config, which lacks Koan's unscoped open-tab matches (the
  `omnibox_controller.cc` patch only reaches the edit model's controller), so `koan_searchbox_handler.cc` rebuilds it
  with `unscoped_open_tab_suggestions` in its constructor, before any query. No new patch.
- **Only the autocomplete calls reach the handler** (#843). The handler is upstream's `RealboxHandler` (Webium's
  `realbox_handler_` member has that type), which also carries the New Tab Page's Lens, AI Mode, Drive, screen
  capture and tab-context entry points, some `NOTREACHED()` (fatal in a release build), the tab ones taking a
  process-wide tab id. The shell uses only query, stop, open, delete, actions, keyword, focus and navigation hints;
  Koan's subclass answers the others with nothing (`AddFileContext`/`AddTabContext` with an error,
  `GetRecentTabs` empty, previews and screenshots none, `SubmitQuery` ignored) and drops selections in the
  WebUI-only button states. A shell that starts using one must remove its override first.
- **Rows are Koan's.** `shell/src/searchbox_match.ts` forks `cr-searchbox-match`: the same DOM, ids, attributes,
  events and handler calls, and upstream's CSS (its own tag name in selectors swapped for `koan-searchbox-match`),
  but the text's fragments are Lit bindings instead of HTML run through `sanitizeInnerHtml` on every update.
  `shell/src/searchbox_dropdown.ts` subclasses upstream's `cr-searchbox-dropdown` (selection, groups, sides
  unchanged) to draw those rows in a keyed list. Diff both against upstream's files when Chromium updates. The row
  shape sheet that `searchbox_rows.ts` adopted into each row is now in the row's own styles.
- **At most one result per frame.** `webui_browser_searchbox.ts` draws the first result after a quiet frame at once
  and holds a later one in the same frame (a newer one replaces it), drawn in its own task after that frame.

Verified (Linux, CDP, flag on and off, same script, clean profile): typed URL and search Enter, Enter before the
results arrive, Shift+Enter (new window), Ctrl+T then Enter (new tab), Enter and click on a "Switch to this tab"
row, the open-tab row for a query matching an open tab, a click on a row, the remove button, Tab into keyword mode
(`bing.com`) and Enter, commands (Tab on an empty bar). Same tabs and windows both ways. The rows' pixels match
the old ones exactly (dark; the colours are unchanged CSS variables). Not checked: light theme by eye, the
narrow-pill description cut with a long query, IME composition, paste.

Agent decisions, owner to review:

- Fork `cr-searchbox-match` rather than style it: upstream's sanitizer runs inside the element's `willUpdate`
  with no hook, and it was the biggest single cost per key. The fork stays upstream's file minus the HTML path.
- Rows are keyed by address for pages and by order for searches (a search's address holds the query, which every
  key changes; keying it built every search row again per key, which cost more than the sanitizer saved).
- In keyword mode the bar now lists the keyword engine's suggestions (Bing for `bing.com`), as Chrome's omnibox
  does; through the edit model it listed only the one "Search Bing" row. Kept, since entering the keyword already
  sends the query there on Enter.
- Not re-measured on a release build: a separate non-DCHECK out dir is a full ~2 h build; the comparison is
  relative, on the DCHECK build.

Not changed, seen while checking: Ctrl+Enter opens the default match in a background tab (`ui::DispositionFromClick`)
instead of adding www./.com, the same with the flag off; the shell's searchbox doesn't opt into upstream's
`shouldAppendDotComOnCtrlEnter`.

Zen's URL bar on top of Chromium's real omnibox: the address is edited over the sidebar's URL pill or in a floating
card centred on the window; ⌘T opens the bar instead of a tab; the empty bar lists open tabs and top sites with no
search-engine request; a new tab page is an empty card. Koan has it because the single-toolbar layout hides Chromium's
toolbar, and Zen's bar is the product's core navigation surface.

## Product

- **Two placements**: in the pill (grows over the page while typing) or floating card (Zen look: min(2/3 window, 750)
  wide, 62pt input row, soft shadow; shadcn look: command-dialog card, 55% wide). One surface for input and
  suggestions; card keeps its look with no suggestions.
- **Behavior** (Zen's `zen.urlbar.behavior`): Normal (always pill), Floating only when typing (default: keyboard
  floats, pill click edits in pill and never floats, even while typing), Always floating. No pill to edit in (compact,
  sidebar hidden) floats.
- **⌘T replaces new tab** (Zen's `replace-newtab`): bar opens empty; a pick opens a new tab next to current; Esc,
  click outside or ⌘T again creates nothing; unfinished text returns within 45 s (`wait-to-clear`).
- **Empty bar = local only**: copied http(s) link (twice per link), up to 5 recent open tabs from every window and
  Space (Switch to Tab), then visited top sites, 8 rows total. Search suggestions off by default (Zen's default).
- **Open tab rows always switch**, never duplicate; label "Switch to Tab" (Zen's text).
- **No Google AI** anywhere in the omnibox (AI Mode, Lens, Gemini, `@gemini`/`@aimode`, Compose), no page actions,
  no bookmark star, no security chip text in the bar.
- Esc closes in one press. Window blur keeps the card and its suggestions. A tab-modal dialog hides the bar until it
  closes. Invisible focus (a page's own search box) never opens it.
- **New tab page** (`chrome://newtab` → `chrome://koan-newtab`): empty page in the window's look, no logo, search box,
  tiles or script; reloads when the window's colours change. Policy / extension NTP wins. Private windows keep
  Chromium's page.
- **New window on the empty tab opens the New Tab bar** (Zen's `open-on-startup`); not during welcome or session
  restore.
- Differs from Zen: click outside only closes (Zen also delivers the click); empty-list counts 5/8 are Koan's;
  zero-suggest is all Spaces, Zen's top sites are per Space; NTP in Zen look is an opaque theme colour, not Zen's
  gradient/glass.

## Flow

| Action | Mac | Linux |
|---|---|---|
| Focus address (floats) | ⌘L | Ctrl+L |
| New tab bar (toggle) | ⌘T, File > New Tab, sidebar "+ New Tab" | Ctrl+T, same rows |
| Search tabs (`@tabs`, empty lists open tabs) | ⇧⌘A | Ctrl+Shift+A |
| Copy URL / as Markdown | ⌘⇧C / ⌘⇧⌥C | Ctrl+Shift+C / Ctrl+Shift+Alt+C |
| Palette `>` mode | Tab in empty bar (see [command-palette](command-palette.md)) | same |

- Pill: click edits in place with the whole address selected. Hover sidebar reveals copy button and pinned extension
  buttons (max 55% of pill, draggable order) and the sliders (site panel). Site icon opens the site panel (Share on
  macOS, Screenshot, Reader Mode, Bookmark, then page info); on a blank page it is a magnifier and the pill says
  "Search...".
- Copy toast "Copied current URL!" (Share button on macOS); tracking params stripped (Firefox list).
- ⌘L over a [Glance](glance.md) edits the Glance page in the pill; New Quick Window ([quick-window](quick-window.md))
  and the empty split pane ([split-view](split-view.md)) open the bar as a new-tab session.
- Settings, Look and Feel > URL Bar: Behavior, "Open the URL bar instead of a new tab page", "Show the copy URL
  button". Look and Feel > New tab page: Blank page (default) / Chromium's.
- Multiple-toolbars layout: edits in Chromium's toolbar; ⌘T still opens it instead of a tab. Horizontal tabs' "+"
  still opens a new tab page.
- Flags: `chrome://flags/#koan-url-bar`, `#koan-new-tab`.
- Glass card (Zen's acrylic-urlbar, pref `kLookAcrylicUrlBar`) honours macOS Reduce Transparency; owned by
  [themes-look](themes-look.md).

## Tech

**Model** (audit §2.1, still accurate): no second omnibox. `KoanUrlBarController` (one per window, owned by
`KoanBrowserViewController`) lifts `BrowserView::top_container()` out of the hidden toolbar, hides the toolbar's other
children, and lays it out over the pill or as the card (`Layout`, `CardBounds`). Opens only through focus
(`OnFocusChanged` from `KoanCompactModeController`); `DesiredPlacement()` decides `kNone` / `kInPill` / `kFloating`;
`edit_in_pill_` (set by `NoteEditInPill()` from the pill click) is the only path to the pill in floating-on-type.
Decided once per opening (`floated_` sticks).

Lock / override / redirect decisions: [omnibox-lockdown.md](../upstream/omnibox-lockdown.md) (O1-O15, Z23, Z36). Key:
Views popup forced (`kWebUIOmniboxPopup` off in `koan_feature_overrides.cc`), AI features off there,
`AiStarterPackFilter` in `koan_browser_view_controller.cc`, pref defaults via
`koan::prefs::OverrideUpstreamProfilePrefDefaults` (`koan_prefs.cc`, `search.suggest_enabled`=false).

Hook patches owned (all in `docs/REBASE.md`):

| Patch | Hooks |
|---|---|
| `chrome/browser/ui/browser_commands.cc` | `FocusLocationBar` → `OnFocusLocationBarCommand` (Cmd+L floats when already in pill). Other hunks are other features' |
| `chrome/browser/ui/browser_web_contents_delegate/browser_web_contents_delegate.cc` | `ShouldFocusLocationBarByDefault` → `SuppressesDefaultUrlBarFocus` (shared file) |
| `chrome/browser/ui/omnibox/chrome_omnibox_client.cc` | `OnAutocompleteAccept` → `MaybeAdjustOmniboxDisposition`, `MaybeOpenOmniboxMatchInGlance` |
| `chrome/browser/ui/views/location_bar/location_bar_view.cc` | `OnChanged`, `ShouldHidePageActionIcons`, `ShouldUsePopupOpenAppearance`, `RefreshBackground`; bubble anchors shared with [window-chrome](window-chrome.md) |
| `chrome/browser/ui/views/location_bar/location_icon_view.cc` | `GetText` (no chip text), `UpdateIcon` (magnifier while typing) |
| `chrome/browser/ui/views/bookmarks/bookmark_page_action_controller.cc` | `HidesBookmarkStar` |
| `chrome/browser/ui/views/omnibox/omnibox_view_views.cc` | "Search..." placeholder text, visibility, colour |
| `omnibox_match_cell_view.cc`, `omnibox_result_view.cc`, `omnibox_text_view.cc` | Zen row height 49, radius 8, font, colour (`koan_omnibox_rows.*`) |
| `omnibox_suggestion_button_row_view.cc` | "Switch to Tab" label and look |
| `rounded_omnibox_results_frame.cc`, `omnibox_popup_view_views.cc` | popup paints no surface inside Zen card; bounds under input row; close without fade |
| `components/omnibox/browser/autocomplete_controller.cc` | `AddAutocompleteProviders` (palette, [command-palette](command-palette.md)), `FilterSpaceHistoryMatches` ([space-profiles](../upstream/space-containers.md)) |
| `components/omnibox/browser/autocomplete_result.cc` | `SortAndCull`: Koan `ZpsSection` for `GROUP_OTHER_NAVS` (O8) |
| `open_tab_provider.cc`, `search_provider.cc` | empty `@tabs` lists open tabs (`IsEmptyTabSearch`, `EmptyTabSearchRelevance`) |
| `bookmark_provider.cc` | `HidesBookmarkSuggestion` (bookmarks per Space, #480) |
| `verbatim_match.cc`, `history_url_provider.cc`, `history_quick_provider.cc`, `zero_suggest_verbatim_match_provider.cc`, `recently_closed_tabs_provider.cc`, `open_tab_provider.cc` | `SanitizeString(contents)`: upstream `%20` DCHECK bug (#166); drop when upstream fixes |
| `chrome/browser/search/search.cc` | `NewTabURLDetails::ForProfile` → `GetNewTabPageURL` |
| `chrome/browser/ui/webui/chrome_web_ui_configs.cc` | registers `KoanNewTabUIConfig` (shared with [welcome](welcome.md)) |
| `chrome/browser/ui/webui/ntp/new_tab_ui.cc` | drops refused-NTP `LOG(ERROR)` spam |

Shared, not owned: `browser_prefs.cc` (pref defaults), `chrome/browser/autocomplete/tab_matcher_desktop.cc` (empty
tab and agent tabs out of open-tab matches), `browser_command_controller.cc` (`KeepsReservedCommandsInFullscreen`).
`IDC_NEW_TAB` reaches `MaybeOpenUrlBarForNewTab` through the command policy table (`koan_command_policy.cc`), not a
patch; sidebar "+ New Tab" calls `url_bar()->OpenForNewTab()` (`koan_sidebar_tabs.cc`).

Koan pieces:

- `koan_url_bar.h`: every hook entry point (comments name the caller). `koan_url_bar_controller.{h,cc}`: placement,
  new-tab session (`StartNewTabSession`, `last_search_`, `kKeepLastSearch` 45 s), Esc (`OnKeyEvent`), invisible focus
  (`CloseIfFocusInvisible`), window blur (`left_with_window_`, `ReopenSuggestions`), dialog yield (`OnWillShow`,
  `dialog_gone_timer_`), empty-list retry (`kZeroSuggestRetries` 10 × 150 ms), startup bar (`OpenOnStartup`), glass
  (`UpdateGlassCard`), `CopyCurrentUrl` / `CopySelectedTabUrls` (with `src/browser/koan_copy_urls.*`,
  `koan_strip_on_share.*`).
- `koan_zero_suggest.cc`: provider (5 tabs / 8 total, clipboard 1600 > tabs 1500 > top sites 1000, sanitized,
  title cap 1024, no blank/NTP tabs). `koan_omnibox_disposition.h`, `koan_omnibox_action_label.h`: pure rules.
  `koan_history_matches.*`: which matches count as history (#474).
- Pill: `koan_sidebar_nav_view.*` (pill view, copy button, placeholder via `IsBlankPage`), `koan_url_pill_buttons.h`
  (pure reveal rules), `koan_site_panel_actions.*`.
- Prefs (`koan_prefs.h`): `koan.urlbar.behavior` (`normal` / `floating-on-type` / `float`),
  `koan.urlbar.replace_newtab`, `koan.urlbar.show_copy_url`, `koan.newtab.page`. Features: `kKoanUrlBar`,
  `kKoanNewTab` (`koan_features.cc`), both on.
- Metrics: `koan_sidebar_metrics.h` `kFloatingUrlBar*`.

Tests:

- `koan_omnibox_unittests` (`src/browser/ui/views/BUILD.gn`): zero-suggest, disposition, action label, history
  matches, tab search, `koan_omnibox_upstream_unittest.cc` (upstream assumptions the empty-list request relies on).
- `koan_views_unittests`: `koan_url_pill_buttons_unittest.cc`. `koan_copy_urls_unittest.cc`.
- Browser tests: `KoanToolbarBrowserTest.NoUrlBarExtras`; URL bar use in `koan_fullscreen_`, `koan_split_view_`,
  `koan_quick_window_`, `koan_command_palette_browsertest.cc`.
- e2e (`scripts/e2e/`): `urlbar.mjs`, `urlbar_empty.mjs`, `omnibox_lockdown.mjs`, `omnibox_trailing_space.mjs`,
  `newtab.mjs`, `newtab_custom.mjs`, `empty_tab.mjs`, `copy_urls.mjs`. Mac steps (`scripts/mac/steps/`):
  `omnibox_empty_list.md`, `omnibox_trailing_space.md`, `new_tab_page.md`, `glass_urlbar.md`.
- Behaviour guards: O15 `LOG(ERROR)` if the WebUI / AI Mode popup comes back (grepped by harness).

## Decisions

- 2026-12-06: new base: Brave Search by default, with suggestions; no new tab page, `about:blank` wherever Chromium would load one (owner, [answers](../decisions/2026-12-06-owner-answers-shell-base.md)).

- 2026-10-19: floating URL bar is the real toolbar lifted and narrowed, no second omnibox (https://github.com/koan-browser/koan/issues/22).
- 2026-10-21: ⌘T opens the bar instead of a tab; no hook in `chrome::NewTab()`, disposition flipped in `OnAutocompleteAccept` (https://github.com/koan-browser/koan/pull/58).
- 2026-11-05: sanitize match contents in six upstream providers rather than relax the DCHECK (https://github.com/koan-browser/koan/issues/166).
- 2026-11-10: omnibox lockdown: Views popup, Google AI off, suggest off by default, Cmd+L floats, Koan ZPS section (https://github.com/koan-browser/koan/pull/158).
- 2026-11-10: pill click never floats, typing included (Zen decides once); reverses #58's float-on-first-key (https://github.com/koan-browser/koan/pull/96).
- 2026-11-10: Koan's own empty NTP `chrome://koan-newtab` behind `search.cc`, policy/extension NTP still wins (https://github.com/koan-browser/koan/pull/96).
- 2026-11-10: keep card across window blur, copied-link row, bar yields to tab-modal dialogs (https://github.com/koan-browser/koan/pull/225).
- 2026-11-11: one card paints input row and suggestions; popup paints no surface inside it (https://github.com/koan-browser/koan/pull/282).
- 2026-11-11: open tab rows labelled "Switch to Tab" and always switch (https://github.com/koan-browser/koan/pull/303).
- 2026-11-12: pill click selects whole address; top sites only visited ones (https://github.com/koan-browser/koan/pull/328, https://github.com/koan-browser/koan/pull/354).
- 2026-11-19: pinned extension buttons live in the pill, revealed on sidebar hover (https://github.com/koan-browser/koan/pull/400).
- 2026-11-23: window return restores the Cmd+L card; 2026-11-30 also its whole selected address (https://github.com/koan-browser/koan/pull/429, https://github.com/koan-browser/koan/pull/664).
- 2026-11-27: history suggestions filtered per Space profile (https://github.com/koan-browser/koan/pull/525).
- 2026-11-30: card keeps its shape with no suggestions (https://github.com/koan-browser/koan/pull/688).
- 2026-12-02: sliders button opens the site panel (https://github.com/koan-browser/koan/pull/702).

## Open questions

- Typing lags with realistic history on Mac 0.0.4 (https://github.com/koan-browser/koan/issues/740): shell rows and
  the second autocomplete fixed 2026-12-06; row building on open, whole-document frames and history matching on the
  UI thread remain ([finding](../findings/omnibox-latency-2026-12-05.md)).
- Floating bar opens over the welcome when first run starts on `about:blank` (https://github.com/koan-browser/koan/issues/665).
- Should dragging page content behind the open bar move the window (Mac) (https://github.com/koan-browser/koan/issues/428).
- Bookmarks per Space in suggestions still open as an enhancement (https://github.com/koan-browser/koan/issues/480).
- Zen look NTP: opaque theme colour vs Zen's gradient/glass, not matched (no issue; ZEN_PARITY "Partial").
- Zero-suggest scope: all Spaces vs Zen's per-Space top sites; pending Zen capture (no issue).
