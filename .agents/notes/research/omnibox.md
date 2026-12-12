# A best-in-class omnibox for Koan

> Date: 2026-12-05 · Status: research, not a decision
> Related: [roadmap](../product/roadmap.md), [url-bar (old build)](../features/url-bar.md),
> [command-palette (old build)](../features/command-palette.md), [omnibox lockdown](../upstream/omnibox-lockdown.md),
> [Zen Cmd+T/L sessions](zen/behaviour/cmd-t-cmd-l-session.md), [shell/AGENTS.md](../../../shell/AGENTS.md)

Question: what makes the best command/URL bars good, what Chromium 159 already gives Koan's Webium searchbox, and
what to build, in which order.

## Where Koan stands (2026-12-05)

| What | State | Source |
| --- | --- | --- |
| Shell URL bar | `webui-browser-searchbox` (Chromium 159 Webium copy), in sidebar `#addressBox` | `shell/src/webui_browser_searchbox.ts`, `app.html.ts:51` |
| Backend | `SearchboxBrowserProxy` = NTP's `RealboxHandler` over `searchbox.mojom`; clicking and typing work | `findings/shell-dev-loop-2026-12-05.md` |
| Dropdown | `cr-searchbox-dropdown`; rendered in a separate OS window via the experimental Unbounded Element API while open (`showUnboundedElement`), so it can leave window bounds | `webui_browser_searchbox.ts:33-50, 214-245` |
| Disabled in Koan copy | AIM button (`isAimButtonVisible` false), context entrypoint (false) | `webui_browser_searchbox.ts:55-61` |
| Ctrl+L | Works: core `setFocusToLocationBar` → shell `focusInput()` + `selectAll()`; compact mode peeks the sidebar | `app.ts:376-392` |
| Ctrl+T | Not designed yet in new shell (old build: opened bar, no tab until pick) | `decisions/2026-10-21-ctrl-t-opens-url-bar-without-tab.md` |
| Commands in bar | None in new shell (old build: `KoanCommandProvider`, an autocomplete provider patched into `AutocompleteController`) | `features/command-palette.md` |
| Motion tokens | `--koan-ease-out` `cubic-bezier(0.22,1,0.36,1)`, `--koan-ease-spring` `cubic-bezier(0.34,1.4,0.64,1)`, 120/200/320 ms, reduced motion → 0 | `shell/src/motion.css` |

Lessons from the old build (Views omnibox, 2026-10 to 2026-12):

- Typing lag with realistic history, [#740](https://github.com/koan-browser/koan/issues/740) (2026-12-04): 20k URLs
  / 2k hosts → `Omnibox.CharTypedToRepaintLatency` mean 18.8 → 35.4 ms, p95 57-68 ms; `QueryTime2` 7 ms,
  `ProviderTime2.HistoryQuick` 3.9 ms; most of the cost was main-thread work outside providers (Koan's layout hooks
  suspected). Lesson: budget per keystroke, measure with Chromium's own `Omnibox.*` histograms on a seeded profile.
- Cost of owning the omnibox: ~20 hook patches (rows, popup frame, providers, `SortAndCull`, six `SanitizeString`
  fixes) in `features/url-bar.md`. Most of that existed to restyle Views; the WebUI shell removes that whole class.
- Desktop zero-suggest sorts into Google's sections and dropped local matches; needed a `SortAndCull` patch (O8).

## 1. What the best bars do

### Zen (source, read 2026-12-05)

zen-browser/desktop `main` @ `8b89278` (2026-12-05, on Firefox 161.0.1). MPL-2.0: read, re-implement, never copy.
Paths relative to repo. Older live measurements: [zen/behaviour/cmd-t-cmd-l-session.md](zen/behaviour/cmd-t-cmd-l-session.md)
(Zen 1.24b); still accurate except where noted.

| Aspect | Zen | Ref |
| --- | --- | --- |
| When it floats | `zen.urlbar.behavior` = `floating-on-type` (default) / `float` / `normal`. Floats on keyboard focus (Cmd+L, Cmd+T); mouse click on pill grows it in place, never floats. Fullscreen and little window always float | `UrlbarInputBase-mjs.patch:217-250`; test `browser_floating_urlbar.js:27` |
| Implementation | Top-layer `popover="manual"` | `UrlbarInputBase-mjs.patch:236-250` |
| Geometry | width `min(innerWidth/1.5, 750px)`; top `innerHeight/2 - max(333, barHeight)/2` (fixed anchor, grows downward); `left:50%; translate:-50% 0`; z-index 1000 | `ZenUIManager.mjs:13-14,381-416`; `zen-omnibox.css:469-484` |
| Scrim | **None** (no dim, no blur behind) | grep, whole tree |
| Surface | radius 15px; shadow `0 30px 140px -15px` black .8 light / .6 dark; 0.5px outline; glass on by default since `zen.theme.acrylic-urlbar`=true: `rgba(255,255,255,.94)` / `rgba(26,26,26,.85)` + `blur(40px)`; opaque when window inactive or reduced transparency | `zen-omnibox.css:265-287`; `urlbar.tokens.json:21`; `prefs/zen/theme.yaml:23` |
| Input row | 62px high; font 1.15em (1.5em macOS), medium | `zen-omnibox.css:471-481` |
| Results | max-height 244px (~5 rows visible, scroll); rows min 45px + 2px borders (~49px); title/URL 14px; favicon 16px in 24px tile, radius 4; hover 5% tint; selected = accent 60%, white text | `zen-omnibox.css:513-690` |
| Row extras | "Switch to Tab" label scale .93 opacity .7 with 28px arrow; shortcut keycaps 10px uppercase | `zen-omnibox.css:534-618` |
| Open/close motion | **None**: appears in one frame (≤17 ms measured). Firefox's grow rules patched out | `urlbar-css.patch`; live check |
| Mode-switch motion | scale `[1,.98,1]` 250 ms + 1 s glow `0 0 20px` → `0 0 250px` transparent, ease-out; skipped on reduced motion | `ZenUrlbarController.mjs:398-407`; `zen-animations.css:72-91` |
| Cmd+T | No tab created; current tab loses selected look, "+ New Tab" highlighted; restores last text if < 45 s (`wait-to-clear`); Cmd+T again closes; Enter opens new tab (reuses empty one) | `ZenUrlbarController.mjs:182-233`; `UrlbarChildController-mjs.patch@824` |
| Cmd+L | Selects whole URL, even over an earlier partial selection; sidebar pill blanked while open | test `:44`; `ZenUrlbarController.mjs:379-393` |
| Empty state | Open tabs then top sites (live); no search suggestions (`browser.search.suggest.enabled=false`) | `UrlbarProviderTopSites-sys-mjs.patch`; `prefs/firefox/urlbar.yaml` |
| Close | Esc one press; focus back to page; window blur does not close; tab switch discards text, other closes keep it 45 s | `ZenUrlbarController.mjs:312-323` |
| Commands | `ZenUBActionsProvider`: 40 commands (compact, split, new space/folder, copy URL, settings, windows, pin, close, reopen, duplicate, reload, screenshot, essentials, find, extensions, appearance, print, "Focus on <Space>", "Extension <name>"); only offered when relevant; row shows shortcut | `ZenUBGlobalActions.sys.mjs:36-350` |
| Command activation | Tab on empty input = commands mode (all); `` ` `` = workspace mode; else query 3+ chars and not URL-like | `ZenUBActionsProvider.sys.mjs:161-172` |
| Command score | exact 1e6; prefix 1e5+len; fuzzy 10/char, +15 word start, +20×run, −gap (cap 10); threshold > 92 (> 30 in mode); top 5 (all in mode) | `ZenUBActionsProvider.sys.mjs:21-22,276-349` |
| Learning | per command −5..+5 (`zen.urlbar.suggestions-learner`); used +1, shown-not-used −1; positive ones go in a group **above** Firefox's top result without using slots; others at position \|score\| (just under top) | `ZenUBResultsLearner.sys.mjs`; `UrlbarMuxerStandard-sys-mjs.patch@1614` |
| Sidebar provider | Matches active Space's tabs and folders by label (incl. custom names); score = token len / label len; shown as Switch to Tab | `ZenUBSidebarProvider.sys.mjs:51-58` |
| Dropped from Firefox | tab-to-search, one-offs, group labels, quicksuggest, trending, weather. Kept: quick actions, `@ * % ^` restrict tokens (inferred) | muxer `@928`; prefs |
| Keys | Ctrl+N / Ctrl+P move selection on every platform | `UrlbarChildController-mjs.patch@386` |

Take from Zen: Cmd+T without tab, keyboard-floats/mouse-doesn't, no scrim, fixed top anchor so the bar never jumps
as results change, commands mixed in only when relevant, learned commands above top result. Leave: no open motion
(Koan's values want motion that carries continuity), 244px results cap (too short for tab search).

### Arc Command Bar

Arc stops on 2026-12-22, replaced by Dia ([Arc Sunset FAQ](https://resources.arc.net/hc/en-us/articles/44413577819159-Arc-Sunset-Frequently-Asked-Questions),
read via search snippet 2026-12-05): any live check of Arc must happen before then. Best sources are two Nov 2026
reverse-engineering docs from Arc's binary + screen tests, marked **3P**: [brk ranking research](https://github.com/cyang2020/brk/blob/HEAD/docs/research/arc-command-bar-ranking/README.md)
(Arc 1.170, 2026-11-10) and [margin ARC-COMMAND-BAR.md](https://github.com/uniboxed/margin/blob/HEAD/docs/ARC-COMMAND-BAR.md) (Arc 1.174).
Release notes: [2021](https://resources.arc.net/hc/en-us/articles/20498463803799-Arc-for-macOS-2021-Release-Notes),
[2023](https://resources.arc.net/hc/en-us/articles/20498377604887-Arc-for-macOS-2023-Release-Notes),
[2024-26](https://resources.arc.net/hc/en-us/articles/20498293324823-Arc-for-macOS-2024-2026-Release-Notes) (dated per entry).

| Aspect | Arc | Source |
| --- | --- | --- |
| Cmd+T | Floating centred bar, "new tab" mode; no tab until Enter; sidebar shows placeholder "New Tab" row while open; Esc closes at once even with text; click outside closes | margin §7 (3P) |
| Cmd+L | Same bar placed over sidebar URL field, current URL, replaces current tab; Cmd+L, Enter = reload; pressing Cmd+T/L again closes | RN 2023-06-08, 2024-02-29 |
| Position | Centred since 2021-05-05; width 766pt (720 const) on 1512pt window; top edge at 32.2% of height (not vertically centred) | RN 2021; margin (3P, seen) |
| Rows | Exactly 5 drawn (6-15 built behind); row 1 selected; no section headings; row = icon · title — grey domain · "Switch to Tab" or Space pill · arrow; rows 46pt, 4pt gaps; header ~64pt; radius ~12-14pt; 0.5pt hairline; big soft shadow; selected row = Space colour | brk §5, margin (3P) |
| Motion | **No open/close animation**; selection moves instantly; only banners spring (damping 1.0, response 0.3) | margin (3P, seen) |
| Inline completion | Only when row 1 is a site whose host starts with typed text ("yout" → youtube.com); input icon follows row 1 (magnifier / globe / command) | brk §5 (3P) |
| Actions | ~100 ([start.arc.net/command-bar-actions](https://start.arc.net/command-bar-actions), undated): Copy URL, Pin to [Space], New Space, Toggle Sidebar, Focus On [Space], Reopen Closed Tab, Settings, any extension by name, Add Extension, New Notion/Figma/Doc, Dark Mode | that page |
| Action scope | Tab right after Cmd+T, or "/ ", limits to actions | RN 2023-05-25, 2024-03-28 |
| Site search | keyword + Tab → brand-coloured pill, list empties; "gpt"+Tab → ChatGPT (2023-10-19); Backspace at start leaves | RN 2023; margin §4 |
| Keys | ↑/↓; Tab = site search or row's alternative action ("Tab →" keycap on row); ⇧⌘C copies highlighted row's URL; Enter modifiers → split / Peek (mapping unverified); Shift+Enter "Instant Links" (Arc Max) | margin §4; RN 2024 |
| Misc | Hover X deletes a suggestion; result order remembers your picks (2024-10-17); sidebar stays clickable while open | RN 2023/24 |
| Little Arc | ⌘⌥N anywhere; small window, no sidebar; links from other apps open there; ⌘O moves to main window; auto-archive 6 h | [master-multitasking](https://start.arc.net/master-multitasking) |

Arc ranking (brk, read from binary, 3P): hand-tuned scorer, not ML (a CoreML ranker is compiled in, never called).
21 features z-scored across the query's candidates, weighted mean; category weights archetype 35, chromium 25,
recency 15, save level 15, importance 10, match 2. Base per type: assistant 106 > command 104 > note 103.5 > tab 101
> typed search/URL and history 100 > search history 99 > top domain 96.1 > search suggestion 95. Boosts that decide
row 1: exact base domain, exact hot word (commands), high fuzzy confidence (100/15 each); command prefix on 3+ chars
(40/3); Favorite, tab visited in last hour, custom tab title starts with query, command run more than once (15/3
each). Current page pushed down; same title+host merged for a few apps. Usage store: run count + last 15 timestamps
per command, query → chosen row type, tab switch times.

Observed (brk, 2026-11-10): "githu" → GitHub Favorite (Switch to Tab) first; partial tab title "visual fix" →
search first, tab second; whole word of tab title "fixture" → tab first; "dark mode" → command first; questions →
search only.

### Dia (Browser Company, 2025-26)

| Behaviour | Source |
| --- | --- |
| Local classifier in nav bar picks website / Google / LLM / LLM+web in ms; misroutes title-like queries | [Dia design strategy](https://browsercompany.substack.com/p/the-strategy-behind-dias-design) (~2025-06, date inferred); [Allen Pike, 2025-12-31](https://allenpike.com/2025/a-box-of-many-inputs) |
| ⌃⌘↩ forces chat, ⇧⌘↩ forces Google | [1.22.0](https://www.diabrowser.com/changelog/mac/1-22-0) (undated) |
| Skips search-vs-chat decision under load; warms favicon and DB caches at startup for faster suggestions | [1.24.0](https://www.diabrowser.com/release-notes/1-24-0-dia-got-faster) |
| @ mentions tabs, history, bookmarks, tab groups as context | [1.14.0](https://www.diabrowser.com/changelog/mac/1-14-0), [1.0.1](https://www.diabrowser.com/changelog/mac/1-0-1) |
| Skills by slash command or by name + Return (0.48) | [0.48.0](https://www.diabrowser.com/changelog/mac/0-48-0) |
| Bookmarks ranked like history; ⌘⇧A searches tabs across profile | [1.7.0](https://www.diabrowser.com/release-notes/1-7-0-flow-state), [1.20](https://www.diabrowser.com/changelog/mac/1-20-0) |
| Arc-style Cmd+T command bar: Sunset FAQ says "Command Bar: Same"; [SupaSidebar](https://www.supasidebar.com/blog/arc-browser-vs-dia-browser) and [XDA](https://www.xda-developers.com/replaced-primary-browser-with-dia) say none. **Unresolved** | |

Lesson for Koan: the bar is where agents will be addressed too; keep one input with explicit modifiers to force a
route (Dia's ⌃⌘↩), never a guessing classifier that sends a URL-ish query to the wrong place.

### Raycast, Spotlight, Linear

| Product | Behaviour | Source |
| --- | --- | --- |
| Raycast ranking | 1) exact alias 2) alias prefix 3) fuzzy title 4) subtitle/keywords 5) frecency; learns per query ("cal" → whichever you pick); per-command Reset Ranking | [manual: Search Bar](https://manual.raycast.com/search-bar) (undated) |
| Raycast aliases | Strict prefix, never fuzzy; alias + space jumps to first argument (≤3, ←/→ between) | [manual: Aliases](https://manual.raycast.com/command-aliases-and-hotkeys) |
| Raycast Action Panel | ↵ primary; ⌘K lists all actions of the selected row, fuzzy, sectioned, each with shortcut; Esc back | [manual: Action Panel](https://manual.raycast.com/action-panel) |
| Raycast misc | Fallback commands when nothing matches; compact mode shows only input until typing; "sub-50 ms" claims unverified | manual; [3P guide](https://blakecrosley.com/guides/design/raycast) |
| Spotlight (macOS 26) | Actions via App Intents, menu items of frontmost app; quick keys (initials, "SM" = Send Message, customisable); Tab/⇧Tab fill action parameters; ⌘1-4 browse modes | [Apple Newsroom 2025-06-09](https://www.apple.com/newsroom/2025/06/macos-tahoe-26-makes-the-mac-more-capable-productive-and-intelligent-than-ever); [MacMost](https://macmost.com/how-to-use-spotlight-actions-in-macos-tahoe.html) (n.d.) |
| Linear ⌘K | Acts on the current selection (select issues, ⌘K, action); commands findable by name; menus show shortcuts so people learn them | [docs](https://linear.app/docs/creating-issues), [invisible details](https://linear.app/now/invisible-details) |
| Linear ranking | Unpublished; cmdk + `command-score` (prefix and contiguous score higher), inferred | [3P](https://www.buildmvpfast.com/blog/how-to-add-cmd-k-command-palette-saas-2026) |

### Vivaldi Quick Commands

([help](https://help.vivaldi.com/desktop/shortcuts/quick-commands), [guide](https://vivaldi.com/blog/quick-commands-guide), both undated)

- F2 / ⌘E; empty lists open tabs with count. Searches open, synced, closed tabs, workspaces, bookmarks, notes
  ("Create Note…"), typed URLs, suggestions, history, commands, Command Chains, page actions, calculator (Enter copies).
- ↑/↓; Shift or → accepts completion; Alt+↑/↓ jumps sections. Prefixes `tab:` `bookmark:` `history:` `command:`
  `note:` `action:` `workspace:` (short `tb:` `bkm:` `cmd:`).
- Order user-set (Settings › Search Types and Priority), types toggleable, result cap, keep last query.
- Address bar: `@tabs/@bookmarks/@history`; since 7.6 an engine nickname + space becomes an icon pill
  ([forum](https://forum.vivaldi.net/topic/111908/add-option-to-not-hide-search-engine-nickname-in-address-field)).

### Others and reviewer evidence

- Edge Command Palette (Ctrl+Shift+Space, Edge 105) removed in Edge 123, 2024-03
  ([MS Learn](https://learn.microsoft.com/en-us/microsoft-edge/devtools-guide-chromium/whats-new/2024/03/devtools-123#command-palette-experimental-feature-has-been-removed)).
  Chrome's Commander / Quick Commands (2021) never shipped past a flag
  ([gHacks 2021-03-02](https://www.ghacks.net/2021/03/02/google-plans-to-bring-vivaldi-quick-commands-to-chrome-calls-it-commander)).
  Separate palettes die; commands inside the URL bar survive (Arc, Zen, Vivaldi's address bar nicknames). Inferred.
- Forgiveness: fuzzy matching ("fecebook" → Facebook) named as most of what made Arc's bar feel fast
  ([SupaSidebar](https://supasidebar.com/blog/arc-command-bar-alternative), ≥2026-11).
- Anti-pattern: Zen users needed 15+ arrow presses past "This time, search with" rows to reach an open tab
  ([zen#1116](https://github.com/zen-browser/desktop/discussions/1116), 2024-10-04). Tabs must rank high, rows few.
- Arc's changelog returns to ranking and typing speed fixes again and again across 2022-24: speed is the feature.

### Firefox address bar (source: firefox `main` HEAD 2026-12-05, `browser/components/urlbar/`)

| Aspect | Firefox | Source |
| --- | --- | --- |
| Timeline | Quick Actions beta Fx116 (2023-07); trending/recent on focus Fx128 (2024-07-09); "Address Bar Refresh 2025" (Scotch Bonnet) Fx137 (2025-04-01): unified search button, search terms persist, secondary actions, contextual search, @keywords | [ghacks 2023-07-06](https://www.ghacks.net/2023/07/06/firefox-116-beta-adds-quick-actions-to-address-bar); [Fx128](https://www.firefox.com/en-US/firefox/128.0/releasenotes); [Fx137](https://www.firefox.com/en-US/firefox/137.0/releasenotes); [blog 2025-05-23](https://blog.mozilla.org/en/firefox/address-bar) |
| Search modes | Restrict tokens `^` history, `*` bookmarks, `+` tags, `%` tabs, `?` search, `>` actions; typing exactly `@` lists `@bookmarks @tabs @history @actions`; engine `@aliases`; partial `@bo` autofills; Backspace at caret 0 leaves mode; one-off buttons replaced by unified search button | `UrlbarShared.mjs`, `UrlbarProviderRestrictKeywords`, `UrlbarSearchOneOffs.sys.mjs` |
| Quick Actions | 26 (addons, bookmarks, clear history, downloads, extensions, inspect, logins, mute, print, private, refresh, restart, savepdf, screenshot, settings, themes, translate, update, viewsource…); every prefix of a localized command word matches; also full keyword anywhere in phrase; shown only for 3 ≤ length < 50 and outside restricted modes; hidden when not applicable | `QuickActionsLoaderDefault.sys.mjs`, `ActionsProviderQuickActions.sys.mjs` |
| Contextual search | "Search with <engine>" action button: installed engine matching typed text ("duck"), else page's OpenSearch engine; offers install after 2 uses | `ActionsProviderContextualSearch.sys.mjs`; Fx137 notes |
| Ranking | One heuristic slot (engine alias > bookmark keyword > autofill > … > fallback search), then extension results, then main group by flex: suggestions first by default (flex 2 vs general 1); general = adaptive input history, remote tabs, frecency-ordered history/bookmarks; max 10 rows | `UrlbarPrefs.sys.mjs` `makeDefaultResultGroups` |
| Switch to tab | Open-tab rows `TAB_SWITCH`; history rows duplicating an open tab dropped; container-aware dedup | `UrlbarMuxerStandard.sys.mjs` |
| Autofill | Single token only; about: > adaptive history > origin/URL; origin needs recent typed visit + frecency ≥ threshold, or bookmark; blocked 2 days after 3 backspaces, 7 days after dismiss | `UrlbarProviderAutofill.sys.mjs` |
| Keys | Tab / Shift+Tab cycle results; empty input Tab goes to next toolbar item; Shift+Delete removes; Ctrl+N/P; PageUp/Down | `UrlbarChildController.mjs` |
| Performance | Heuristic providers start at once; others after `browser.urlbar.delay`=50 ms; results pushed in 16 ms chunks, flushed early when heuristics finish | `UrlbarProvidersManager.sys.mjs` |

### Chrome omnibox (source at 159; Google Chrome turns many features on by Finch, Koan gets source defaults only)

| Aspect | Chrome | Source |
| --- | --- | --- |
| Rows | Desktop 8 typed / 8 on focus / 9 in `@` mode; `kDynamicMaxAutocomplete` raises to 10 while URL count within cutoff; URLs capped at 7 | `autocomplete_result.cc` `GetMaxMatches` |
| Starter pack | `@bookmarks @history @tabs @gemini @page @aimode` (`@page`, `@aimode` off by default); Space or Tab enters | `template_url_starter_pack_data.cc`; [blog.google 2022-12-06](https://blog.google/products/chrome/search-your-tabs-bookmarks-and-history-in-the-chrome-address-bar/) |
| Site search | keyword + Tab; admin `SiteSearchSettings` (M128) featured on `@`; `EnterpriseSearchAggregatorSettings` (M135) | policy yamls |
| Actions (pedals) | 40 ids by synonym-phrase match; attached only to top 3 matches | `omnibox_pedal_provider.cc`; [help](https://support.google.com/chrome/answer/10957616) |
| Switch to tab | Button on matches already open; `@tabs` searches open tabs | `tab_switch_action.cc`; [help](https://support.google.com/chrome/answer/2391819) |
| Inline autocomplete | URL inlines if typed ≥1 (host) or ≥2 (longer URL); best inlineable 1413; title autocompletion (`kRichAutocompletion`) only for Shortcuts matches, ≥3 chars | `history_url_provider.cc`, `shortcuts_provider.cc`; [blog.google 2023-10-18](https://blog.google/products/chrome/google-chrome-address-bar-updates/) |
| AI | AI Mode button + Tab-Enter (2025-09-18, US first); contextual "ask about this page" mostly off at 159 | [blog.google 2025-09-18](https://blog.google/products/chrome/new-ai-features-for-chrome/); `omnibox_feature_configs.cc` |
| Timing | stop timer 1500 ms; notify debounce 200 ms except first sync pass and final; stale copied matches expire 500 ms after last key | `autocomplete_controller_config.h`, `autocomplete_controller.cc` |

### What the best share

| Trait | Evidence | Koan takeaway |
| --- | --- | --- |
| Opens in the same frame, no open animation | Arc, Zen (both measured ≤1 frame) | Input must be live on frame 0; any motion is decoration that never delays typing |
| Few rows, row 1 right | Arc 5 rows; Chrome 8; Zen 244px; zen#1116 complaint | 6-8 rows; tabs and exact domains win row 1 |
| Open tabs first-class | Arc tab base 101 > history 100; Zen sidebar provider; Vivaldi empty = tabs | Switch-to-tab rows from the tab model, not only history dedupe |
| Commands in the same box, only when relevant | Arc, Zen, Firefox Quick Actions, Vivaldi; separate palettes (Edge, Chrome Commander) died | One box; commands after 3 chars or in `>` mode; never steal Enter from a URL |
| Learning | Arc usage store; Raycast per-query; Zen learner; Chrome Shortcuts provider | Reuse Chromium Shortcuts for navigation; small learner for commands |
| Forgiving match | Arc fuzzy; Chromium HistoryFuzzy | Already in Chromium |
| Scopes by prefix | Firefox `@`/`%`/`>`; Chrome `@tabs`; Vivaldi `tab:` | Chromium starter pack + `>` for commands |
| Speed is maintained, not achieved once | Arc changelog; Koan #740 | Budget + histograms + big-history fixture in CI |

## 2. What Chromium 159 already gives Koan

Read at tag 159.0.8154.59 in the dev container, 2026-12-05. Paths relative to `chromium/src`.

### The wiring today

- Webium builds the NTP's `RealboxHandler` for its searchbox (`chrome/browser/ui/webui_browser/webui_browser_ui.cc:211`),
  with `TODO(crbug.com/445510209)`: "Pass `metrics_reporter_` after installing a WebUIOmniboxHandler" (`:152, :209`).
  Upstream's plan is to swap in `WebuiOmniboxHandler` (the handler behind `chrome://omnibox-popup`).
- `RealboxOmniboxClient::GetPageClassification` = `NTP_REALBOX` (`chrome/browser/ui/webui/searchbox/realbox_handler.cc:78`);
  `client()->GetURL()` empty (`omnibox_client.cc:26`). So zero-suggest behaves like the NTP and knows nothing of the
  current page (no "on-clobber"/current-URL suggestions).
- Provider set = full desktop `AutocompleteClassifier::DefaultOmniboxProviders()` via `OmniboxController`
  (`searchbox_handler.cc:1326`, `chrome/browser/ui/omnibox/omnibox_controller.cc:44`, `autocomplete_classifier.cc:55-140`).
- Dropdown is in-page `cr-searchbox-dropdown`; Unbounded Element (Blink `UnboundedElement`, stable,
  `runtime_enabled_features.json5:7200`) lifts it into an OS window while open. No `chrome://omnibox-popup`.
- Ctrl+T runs `IDC_NEW_TAB` → `AddAndReturnTabAt(GURL())` (`browser_commands.cc:1392`) → `chrome://newtab`; shell shows
  empty bar but doesn't focus it (`ShouldFocusLocationBarByDefault` is a TODO, `webui_browser_web_contents_delegate.cc:60`).

### Providers (desktop defaults, `autocomplete_provider.h:160-187`)

| Provider | On in Webium? | Use for Koan |
| --- | --- | --- |
| HistoryQuick (HQP), HistoryURL, HistoryFuzzy | yes | history + inline autocomplete; fuzzy ("fecebook") already exists |
| Bookmark | yes | bookmarks |
| Shortcuts | yes | learns typed text → chosen match (Chromium's "frecency per query", the Raycast/Arc learning) |
| OpenTab + `ConvertOpenTabMatches` | yes | any match whose URL is open gets a `TabSwitchAction` (`autocomplete_result.cc:1131`, `TabMatcherDesktop`) |
| FeaturedSearch (`@tabs @bookmarks @history`) | yes | scopes for free; starter-pack rows hidden in WebUI (`searchbox_handler.cc:1090`) |
| Keyword | yes | site search by keyword + space works; **Tab-to-search chip does not** (below) |
| Search, ZeroSuggest (+LocalHistory) | yes | suggestions; Koan's base turns remote suggest off by default |
| Builtin | yes | `chrome://` pages |
| Calculator | yes (needs Search provider, `autocomplete_controller.cc:1388`) | inline maths |
| ContextualSearch, EnterpriseSearchAggregator | yes | Google/enterprise; candidates to turn off |
| MostVisitedSites, RecentlyClosedTabs | behind `OmniboxUrlSuggestionsOnFocus` | empty-bar rows: top sites, reopen closed tab |
| HistoryCluster | Journeys config | skip |
| Document, OnDeviceHead, CrossDeviceTab, UnscopedExtension | own features | UnscopedExtension = extension suggestions with `OmniboxExtensionAction` (2025) |
| Clipboard | no (mobile only) | Koan's old build rebuilt it |
| TabSearch, TabGroup | no (Android hub only, `:1195`) | tab-group matching would be new |
| HistoryEmbeddings, QueryTile | enum only, no provider class at this tag | n/a |

- **Pedals** (Chromium actions) attach to typed matches (`AttachPedalsToMatches`, `autocomplete_controller.cc:1905`) and
  become separate `kPedal` rows on desktop (`autocomplete_result.cc:921`). 40 ids (`omnibox_pedal_concepts.h`), about
  half Google-account ones (create Doc/Sheet, manage Google account, Dino); browser ones: clear browsing data,
  passwords, incognito, translate, settings, downloads, history, site settings, themes, search engines, share page.
- **Starter pack / keyword** narrows providers (`ShouldRunProvider`, `autocomplete_controller.cc:1215-1290`).

### Open tabs: only through `@tabs` or history dedupe

Found 2026-12-05: outside `@tabs`, `OpenTabProvider` runs only if `AutocompleteControllerConfig::unscoped_open_tab_suggestions`
(`autocomplete_controller.cc:1316-1317`, default false, `autocomplete_controller_config.h:26`); only ChromeOS's launcher
sets it (`chrome/browser/ash/app_list/search/omnibox/omnibox_provider.cc:66`). `OmniboxController` builds its config
itself (`chrome/browser/ui/omnibox/omnibox_controller.cc:43-47`), so turning it on needs a patch or Koan's own controller.
So in Webium today an open tab appears while typing only when a history/bookmark match has the same URL
(`ConvertOpenTabMatches` adds the chip); a tab whose URL isn't in HQP's "significant" index, or a Koan-renamed tab, never
shows. OpenTab scoring (when it runs): every query word must prefix-match a title or URL word, score up to 10000 from
match positions (`open_tab_provider.cc:52-118`); on desktop it returns nothing for empty input (`:120-128`).

### searchbox.mojom (`components/omnibox/browser/searchbox.mojom`)

- `AutocompleteMatch` (:109-166): `allowed_to_be_default_match`, `actions[]` (hint, contents, icon, a11y),
  `destination_url`, `inline_autocompletion`, `fill_into_edit`, `additional_text` (rich autocompletion), `icon_path`,
  `icon_url`, `suggest_template` (all text incl. answers), `secondary_text_is_url`, `is_search_type`, `type`,
  `supports_deletion`, `suggestion_group_id`, `tail_suggest_common_prefix`, `keyword_model?`, `url_emphasis?`,
  `a11y_label`. No `has_tab_match`: switch-to-tab arrives as an action chip.
- `PageHandler` (:458-718): `QueryAutocomplete(…, keyword)`, `StopAutocomplete`, `OpenAutocompleteMatch`,
  `OpenPopupSelection(WithDisposition)`, `SetPopupSelection`, `OnNavigationLikely`, `DeleteAutocompleteMatch`,
  `ActivateKeyword`, `ExecuteAction`, `GetRecentTabs`, `OnFocusChanged`. `Page.SetAvailableKeywordModels`,
  `SetKeywordSpaceTriggeringEnabled` (:758-762) drive keyword + space.

### Handler behaviour (`chrome/browser/ui/webui/cr_components/searchbox/searchbox_handler.cc`)

| Capability | Works in Webium? | Where |
| --- | --- | --- |
| Inline autocomplete + URL emphasis | yes | `:972-981, :1121` |
| Switch to tab | path exists: TabSwitch action / `@tabs` → `kSwitchToTab` (`omnibox_edit_model.cc:2674-2688`) → `OpenURL` → `Browser::OpenURL` (`webui_browser_web_contents_delegate.cc:45-52`); **untested** | |
| Pedals / actions | yes, `ExecuteAction` (`:1978`); actions dropped on keyword matches (`:1131`) | |
| Delete match (Shift+Delete, X) | yes | `searchbox_mixin.ts:1228` |
| Keyword chip, Tab to search | **no**: `SupportsKeywordMode()` false in base and RealboxHandler (`:1040`, `:1162`); `ActivateKeyword` `NOTREACHED()` (`:1968-1976`); true only in `WebuiOmniboxHandler` (`chrome/browser/ui/webui/searchbox/webui_omnibox_handler.cc:506`) | |
| HTTPS default for typed hosts, paste-and-go | **no**: `ShouldDefaultTypedNavigationsToHttps()` and `IsPasteAndGoEnabled()` false (`searchbox_omnibox_client.cc:51, :89`) | |
| Horizontal rows (some rich) | filtered (`:1068-1087`) | |
| `Omnibox.WebUI.CharTypedToRepaintLatency` metrics | commented out pending `WebuiOmniboxHandler` (`webui_browser_ui.cc:152`) | |

`WebuiOmniboxHandler` takes an external `OmniboxController*` (`webui_omnibox_handler.h:36-44`); today only
`omnibox_popup_ui.cc:455` creates one, from a Views location bar. Webium has no such controller (stub location bar), so
using it means Koan's core owns one `OmniboxController` per window with a client that reports `OTHER` and the active
tab's URL/title. That is the one C++ piece the omnibox needs.

### cr-searchbox UI (`ui/webui/resources/cr_components/searchbox/`)

- Row (`searchbox_match.html.ts`): icon / favicon / entity image, tail prefix, primary + secondary text from
  `suggestTemplate` (answers render here), keyword chip (`kChip` only), action chips ("Switch to tab", journeys),
  remove X when `supportsDeletion`.
- Keys (`searchbox_mixin.ts`): arrows/PageUp/PageDown move + `onNavigationLikely` (:1024, :1339); Tab →
  `keywordModeManager.acceptTab` (needs `keywordModel`, :1174); Shift+Delete deletes (:1228); Esc (:1206); Backspace
  leaves keyword mode (:1158). Inline completion = selected inline text + `additionalText` (:981-995). No row cap of
  its own.

### Performance limits

| Item | Value | Ref |
| --- | --- | --- |
| Rows on desktop (typed / zero-suggest / @keyword) | 8 / 8 / 9; hard cap 30 | `autocomplete_result.cc:138-143`, `.h:468` |
| Per provider (default / keyword mode) | 3 / 7 | `omnibox_field_trial.cc:176`, `autocomplete_provider.h:394` |
| HQP | **synchronous on UI thread** over in-memory index | `history_quick_provider.cc:79` |
| HQP index | "significant" URLs only (typed ≥1, ≥4 visits, or last 3 days); 20k at startup; 500 candidates scored per key; 10 visits cached per URL; rebuild on DB thread | `url_database.cc:915-917`, `omnibox_field_trial.cc:317-330`, `url_index_private_data.cc:513`, `.h:54`, `in_memory_url_index.h:118` |
| HistoryURL | async on history DB thread | `history_url_provider.cc:539` |

So HQP cost is capped (20k / 500), but it runs on the UI thread every keystroke; with #740's 20k-URL profile it was
3.9 ms mean. The shell must keep its own per-keystroke work near zero and should not add a second matcher on the UI
thread (shell/AGENTS.md: scoring runs neither on the shell's main thread nor the browser UI thread).

## 3. Design for Koan's omnibox

Principle: Chromium owns matching and ranking of the web (history, bookmarks, search, keywords, Shortcuts learning,
inline autocomplete, calculator); Koan owns presentation, open-tab rows, commands, and the session (Ctrl+T without a
tab). Sizes: S < 1 day, M a few days, L a week or more. "Shell" = TS in `shell/src`, no Chromium build; "core" = C++
in `src/` plus hook patches.

### (a) Quick wins on the existing providers and cr-searchbox UI

| # | Change | Where | Size | Value | Risk |
| --- | --- | --- | --- | --- | --- |
| a1 | Koan look for input + dropdown: tokens for radius/row height/selection, Zen-like rows (~44px, 16px favicon in 24px tile, grey URL, keycap hints) via `--cr-searchbox-*` vars and `::part` (`searchbox-input`, `searchbox-dropdown`, `dropdown-content` already exported) | shell CSS | S | high: first thing felt | `//resources` components only expose some parts; deeper restyle needs a copy (see c0) |
| a2 | Empty bar useful, local only: turn on `OmniboxUrlSuggestionsOnFocus` with `show_recently_closed_tabs` (most visited + recently closed) | core feature override in `koan_feature_overrides.cc` | S | medium | Desktop ZPS sectioning dropped local rows in the old build (O8); check on `NTP_REALBOX` |
| a3 | Verify switch-to-tab end to end (Enter on a row with `TabSwitchAction` switches, never duplicates) and style the chip | shell + manual test | S | high | Untested path through `Browser::OpenURL` |
| a4 | Turn off what Koan doesn't want: ContextualSearch / AI / Lens / voice entry points, Google-account pedals if they show | core overrides (as old O5-O7) | S | trust, calm | Some only filterable by patch |
| a5 | Measure first: enable `Omnibox.WebUI.CharTypedToRepaintLatency` (the commented `reportMetrics` block) and a seeded 20k / 100k-URL history fixture; budget p95 char-to-paint < 16 ms | core (one hunk with c0's handler) + `scripts/` | S-M | guards #740 regression | none |
| a6 | Ctrl+T opens the bar, no tab until a pick; Enter opens `NEW_FOREGROUND_TAB` via `OpenPopupSelectionWithDisposition` (exists in mojom :509); Esc / Ctrl+T again creates nothing; keep text 45 s (Zen); exclude welcome | core: route `IDC_NEW_TAB` to `SetFocusToLocationBar(new_tab=true)` (Webium accelerator path; old build swapped the `kActionNewTab` callback, no `chrome::NewTab()` hook); shell: session state | M | high: the Arc/Zen signature | `chrome::NewTab()` callers that need a returned tab (`CreateNewTabGroup`) must keep the old path; extensions' `chrome.tabs.create` unaffected |

### (b) Floating centred bar on Ctrl+L / Ctrl+T

Render in the shell document as a top-layer `popover` over the SurfaceEmbed page (the compact sidebar already paints
over the page, `app.css:198`). Inside the window, so no Unbounded OS window: that also drops the separate-window
dismissal hacks (`webui_browser_searchbox.ts:252-337`) and the XFCE compositor problem from the dev loop finding. Mouse
click in the sidebar pill edits in place (Zen rule: keyboard floats, mouse doesn't).

| Property | Spec | From |
| --- | --- | --- |
| Width | `min(66vw, 720px)`, min `min(90vw, 480px)` | Zen 750 / 1.5; Arc 720-766 |
| Top | Fixed anchor: top edge at 28% of window height, ≥ 48px; results grow downward, the bar never re-centres as rows change | Arc 32.2%; Zen fixed top from a 333px block |
| Surface | radius `--koan-radius-card`+4 (~14px); hairline 0.5-1px; shadow `0 30px 120px -15px rgb(0 0 0 / .5)`; glass optional (blur only while open, opaque on inactive window / reduced transparency) | Zen 15px, `0 30px 140px -15px` |
| Scrim | None; page stays visible and live | Zen, Arc |
| Input row | 56-62px; 17px text (macOS), 16px Linux | Zen 62px |
| Rows | 6-8 visible, ~44px, no section headers; row 1 selected; Switch to Tab label right-aligned, dim until selected | Arc 5×46pt; Chrome 8 |
| Open | Input focused and caret painted in the first frame after the core's event; card `opacity .6→1`, `scale(.98)→1`, 120 ms `--koan-ease-out` (transform/opacity only). From Ctrl+L with sidebar visible: FLIP from the pill's rect to the card (translate+scale, 160 ms ease-out) so the bar visibly comes from the pill | Koan values: motion carries continuity; Arc/Zen show none, so keep it short and never block typing |
| Close | Esc / click outside: `opacity→0`, `scale→.99`, 90 ms; WAAPI so a re-open mid-close reverses from where it is. Enter on a row: close with no exit animation; the page change is the feedback | Arc: Enter closes instantly |
| Results | No row or height animation; keep previous rows until the new result arrives (Chromium keeps stale matches 500 ms) so nothing flickers; selection moves instantly | Arc instant selection |
| Reduced motion | No transform; 0 ms | `motion.css` |
| Keys | ↑/↓ and Ctrl+N/P; Enter; Alt+Enter new tab, Shift+Enter new window (Chrome's); Esc closes in one press; Ctrl+L again re-selects; Ctrl+T again closes a new-tab session; window blur keeps the bar | Zen, Chrome |

Size M (shell), plus a6 for Ctrl+T. Risks: the embedded page keeping keyboard focus (SurfaceEmbed TODO
crbug.com/508638062, Koan's `ClearFocus()` fix); top-layer popover over `<embed>` paint order unverified; first-frame
paint depends on the shell not being busy, so the core handles the accelerator and the shell only paints.

### (c) Commands and actions in the results

c0 is the enabler; c1-c3 build on it.

| # | Change | Where | Size | Value | Risk |
| --- | --- | --- | --- | --- | --- |
| c0 | Koan-owned omnibox element that talks to `searchbox.mojom` directly and renders one merged list: Chromium rows + Koan tab rows + command rows, with Koan's selection model. Copy only what's needed of `cr_components/searchbox` (BSD) into the shell. Core: replace `RealboxHandler` with `WebuiOmniboxHandler` (upstream's own plan, crbug.com/445510209) on a Koan-owned `OmniboxController` whose client reports `OTHER`, gives the active tab's URL/title, `ShouldDefaultTypedNavigationsToHttps()` true. Unlocks keyword chip / Tab to search, current-page zero-suggest, HTTPS typing, metrics | shell L; core M, one hunk in Koan's existing `webui_browser_ui.cc.patch` (`CreatePageHandler`) | L | high: every later feature needs it | `searchbox.mojom` changes every milestone; a fork of the UI breaks at runtime, not compile: pin the generated `.d.ts` and type-check in CI. `WebuiOmniboxHandler` expects a Views omnibox around it (unverified which calls assume one) |
| c1 | Commands: TS registry in the shell (`{id, label, keywords, when(state), run}`), ~40 commands like Zen's list minus Spaces: close/duplicate/pin tab, reopen closed, new window/private, split, toggle compact, copy URL (⇧⌘C), settings, history, downloads, extensions, DevTools, find, print, reload hard, zoom reset, task manager, theme. `run` = Koan core `ExecuteCommand(id)` over an allow-list of `IDC_*` (via `chrome::ExecuteCommand`) or a shell action | shell M; core S (one Mojo method, allow-list) | high | Mojo change = core build; batch with c0 |
| c2 | Matching and placement (Zen + old Koan rules): commands only for 3+ chars and not URL-like, max 3 rows, placed right after row 1; `>` prefix or Tab in empty bar = commands mode (all applicable); a command wins Enter only on exact label and after earlier use; learner −5..+5 per command stored in a core pref via Mojo (never `localStorage`); dedupe against Chromium pedals (keep browser pedals, drop Google-account ones) | shell | S-M | high | Fuzzy scoring of ~100 commands on the shell main thread (well under 0.1 ms, unmeasured) conflicts with shell/AGENTS.md "scoring runs neither on the shell's main thread…": owner to accept or move to a Worker |
| c3 | Row actions (Arc "Tab →", Raycast ⌘K): Tab on a selected row reveals alternatives: tab row → close, split with current, copy URL; history row → remove (Shift+Delete already), open in new window | shell | M | medium | Tab already means keyword mode in cr-searchbox; give keyword chip priority when present |

### (d) What would make it best-in-class

| # | Idea | Where | Size | Value | Risk |
| --- | --- | --- | --- | --- | --- |
| d1 | Open tabs first-class: match the shell's tab model (titles incl. Koan's own names, URLs, pinned) in a Worker on per-frame deltas; Switch to Tab rows ranked above history when the query prefix-matches a title word or the host (Arc: tab 101 > history 100, + visited-in-last-hour boost); current tab pushed down; agent-owned tabs excluded (trust); all windows via core snapshot | shell (Worker) | M | high: the most-used Arc behaviour | Ranking two sources: keep Chromium's row 1 when it is an inline-autocompleted URL the user typed before |
| d2 | Alternative to d1 that stays upstream: a hook setting `unscoped_open_tab_suggestions` (one line in `OmniboxController` ctor) | core patch | S | medium | Doesn't see Koan tab names; patch cost |
| d3 | Keyword chips: Tab to search with site colour pill (Arc), `@tabs @bookmarks @history` listed when typing `@` (Firefox) | from c0 | S after c0 | medium | none |
| d4 | Enter modifiers: Shift+Ctrl+Enter opens in split with current tab (Arc); ⇧⌘C copies selected row's URL (Arc) | shell + core split API | S-M | medium | split model not designed yet |
| d5 | Empty-state composition, all local: last 5 tabs (cross-window), recently closed, top sites; no search-engine call until typing; clipboard URL row only if copied in the last minute (Arc's Paste and Go) | shell + a2 | S-M | medium | clipboard read is a privacy surface: read only on open, never store |
| d6 | Search-vs-ask route for agents, later: explicit only (`@agent` scope or a modifier like Dia's ⌃⌘↩), never a classifier guessing | later | ? | future | trust: agent never sees what wasn't sent |
| d7 | Perf guard in CI: seeded history (20k, 100k URLs), 5000 tabs; fail on p95 char-to-paint regression; shell keystroke work < 2 ms | scripts | M | protects "fast and calm" | CI-only builds |

Not recommended: a separate palette window (Edge and Chrome removed theirs); remote suggestions or trending on
focus by default (calm, privacy); fixed-duration fades that finish before input is accepted; reordering Chromium's
rows in the shell beyond inserting Koan rows (breaks default-match and inline-autocomplete semantics).

### Recommended order

1. a5 measure, a1 look, a3 switch-to-tab check, a2/a4 config: days, shell + overrides, no new Mojo.
2. b floating bar + a6 Ctrl+T session: the feel users judge first; shell M, core small.
3. c0 Koan omnibox element on `WebuiOmniboxHandler` with Koan client: the one real C++ piece, batched with c1's
   `ExecuteCommand` Mojo.
4. d1 tab rows, c1-c2 commands, d3 keyword chips; then c3, d4, d5.

Open questions for the owner:

- Motion: Arc and Zen open in one frame with no animation; the spec above adds 120-160 ms transform-only entry from the
  pill. Keep, or match Arc's instant open?
- Accept command scoring on the shell main thread (~100 items) as an exception, or require a Worker?
- Fork `cr_components/searchbox` rendering into the shell (c0) versus staying on upstream components and giving up
  merged tab/command rows.
