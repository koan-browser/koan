# Glance

> Status: deferred on the new base (not built on rethink/v1); the old build's Glance below · Platforms: macOS, Linux ·
> Updated: 2026-12-06
> Code: `src/browser/ui/views/koan_glance*`, `src/browser/ui/views/koan_pinned_glance.cc`, `src/common/koan_glance_trigger*`, `src/common/koan_renderer_settings.mojom`, `src/browser/koan_renderer_switches*`, `src/renderer/`, `patches/third_party/blink/renderer/core/loader/navigation_policy.cc.patch`
> Related: [pinned-essentials](pinned-essentials.md), [split-view](split-view.md), [url-bar](url-bar.md), [shortcuts](shortcuts.md), [settings](settings.md), [upstream audit 3 §2](../upstream/split-glance-library-media.md), [Zen Glance behaviour](../research/zen/behaviour/glance.md), [phase 3 research](../research/phase3-glance-split.md)
> **New base (2026-12-06): deferred, agent decision, owner to review
> ([decision](../decisions/2026-12-06-split-view-upstream-glance-deferred.md)).** Chromium M159 has no link preview
> to reuse; Glance on Webium needs a Blink patch, renderer plumbing and a new core API to host a page that isn't a
> tab, more than its stage allowed. The owner decides whether it is worth building; if so, start from a shell card
> over a background tab and Chromium's "Open link in split view", not from the old Blink patch. Everything below is
> the old build: evidence, not the spec.

Zen's Glance: a modifier+click on a link previews it in a floating card over the current page, without opening a
tab. The card can be closed, expanded into a tab or split with the current tab. Chromium 158 has no link preview of
its own (desktop link preview was deleted upstream), so Glance has no upstream rival to lock.

## Product

- One card per window, over the active tab it was opened from. A second Glance click (in the tab or in the card)
  replaces the card's page and regrows it. The card belongs to that tab: switching tabs or closing the tab drops it.
- Only http(s) links open in Glance. A trigger click Glance can't take (not a web link, not the active tab of a normal
  window, Glance off, an inactive split pane) does what the modifier does without Glance (Cmd on macOS / Ctrl on
  Linux: background tab; Shift: new window; Alt or Super: opens in place). Never a bare popup window.
- Synthesized clicks and script `window.open()` never open Glance; a page can't open a card by itself.
- While the card is open, page commands act on the Glance page, as in Zen where the Glance is the selected tab.
- A page that asks "Leave site?" gets to ask before the card closes.
- Zen parity rows: `docs/ZEN_PARITY.md` "Glance and split view". Koan differs from Zen in: a Glance click inside the
  Glance page shows that link (Zen 1.23 ignores it, #37); the card grows from the click point, not the link rect;
  no page shrink to 97%; the confirm-on-Esc step only while typing in an editable field (Zen: any focus).
- Pinned Glance (Zen `zen.glance.open-essential-external-links`): from a pinned tab or Essential, a link that would
  open a new foreground tab on another site opens in Glance. Owned here; [pinned-essentials](pinned-essentials.md)
  owns "a pinned tab keeps its site".
- "Search for ..." on selected text opens in Glance (Zen `zen.glance.enable-contextmenu-search`), except from a Glance
  page (opens a tab) or with a modifier held.
- Agent tabs never open a card: an agent's click opens in the background ([agent-control](agent-control.md)).
- A Glance from a container tab opens in that container ([space-profiles](../upstream/space-containers.md)).

## Flow

| Action | macOS | Linux |
|---|---|---|
| Glance a link | ⌥-click, ⌥↩ on a focused link, link menu "Open Link in Glance" | Alt+click, Alt+Enter, same menu item |
| Close | Esc (twice within 3 s while typing: first turns close button red, "Press Esc again to close"), click dimmed page, close button, ⌘W | Esc, click, button, Ctrl+W |
| Expand to tab | ⌘O or "Expand Glance" button (⌘O is unbound Open File otherwise) | Ctrl+O (Open File otherwise) |
| Split with current tab | "Split Glance" button | same |
| Edit Glance URL | ⌘L: URL bar opens in the sidebar pill with the Glance address; a pick loads in the card (Alt+Enter: new tab; non-web URL: card closes, opens in the tab) | Ctrl+L |
| Copy Glance URL | ⌘⇧C (and Markdown variant, pill copy button) | Ctrl+Shift+C |

- Reload, Back/Forward, Stop and zoom act on the Glance page from keys, menu bar and toolbar; toolbar/sidebar
  Back/Forward/Stop and zoom items follow it.
- Act on the tab under the card (gaps): Find (disabled), Bookmark, Print, Save Page, DevTools, View Source. Reload of a
  POST page is silently cancelled. The pill keeps showing the tab's URL until ⌘L (ZEN_PARITY "Missing").
- Split Glance over a tab that is already split: split-limit toast, page opens as a tab beside it.
- Animation: card grows out of the click (350 ms), page behind fades under the window background at 70%. macOS: card
  appears and goes without grow/shrink.
- Settings (Look and Feel > Glance): Enable Glance; Trigger method (Ctrl / Alt (default) / Shift / Meta; no Ctrl on
  macOS, where Ctrl+click is right-click; Linux label "Super + Click"); Open links from Essentials and pinned tabs to
  other sites in Glance; Open "Search for" from the context menu in Glance. All apply at once in open pages.
- `chrome://flags` "Koan Glance" (`koan-glance`) removes Glance entirely, including the settings rows.
- No CLI or agent surface.

## Tech

Upstream sits: none to lock (audit 3 GL1, reuse). The card is a Koan widget hosting a controller-owned
`WebContents`, not a tab. Detail and verdicts GL1-GL10: [audit 3 §2](../upstream/split-glance-library-media.md).

Activation path (renderer decides the disposition, browser recognises its shape):

1. Blink `NavigationPolicyFromEventModifiers` returns `kNavigationPolicyNewPopup` for a left click with only the
   trigger modifier (`koan::features::IsGlanceActivationClick` → `koan::GetGlanceTrigger()`); link clicks never
   produce that policy otherwise. Synthesized events and script-initiated create-window keep upstream policy.
2. Browser: `BrowserWebContentsDelegate::OpenURLFromTab` → `koan::MaybeOpenGlance` checks renderer-initiated
   `kNewPopup` + user gesture + `kFromTrustedEvent`; opens, or returns `kDeclined` with `FallbackDisposition()`
   (current trigger pref, so a stale renderer still gets a sane disposition).
3. Inside the card, `KoanGlanceController` is the page's `WebContentsDelegate`: activation clicks reload the card;
   other new tabs/windows/popups forward to the source tab's delegate; no-gesture popups are blocked here (the popup
   blocker is a tab helper since M158).

Trigger to renderers: `koan.glance.enabled` + `koan.glance.activation_method` →
`koan::AppendRendererSwitches` puts `--koan-glance-activation-method=<alt|ctrl|shift|meta|off>` on each renderer at
launch; on pref change (`PrefChangeRegistrar` in each `KoanGlanceController`) `koan::UpdateRendererSettings()` walks
`RenderProcessHost::AllHostsIterator()` and calls channel-associated `koan.mojom.RendererSettings.SetGlanceActivationMethod`;
`src/renderer/koan_render_thread_observer.cc` receives it and calls `koan::SetGlanceTrigger`. `//koan/common:glance_trigger`
is a `component` so blink core (reader) and chrome/renderer (writer) share one copy in component builds.

Hook patches owned:

| Patch | Hook |
|---|---|
| `third_party/blink/renderer/core/loader/navigation_policy.cc` | trigger click → popup policy; synthesized-event guard; script create-window keeps app policy (GL10) |
| `chrome/browser/ui/browser_web_contents_delegate/browser_web_contents_delegate.cc` | `MaybeOpenGlance` in `OpenURLFromTab`, declined click reopened with fallback (agent hook runs first) |
| `chrome/browser/chrome_content_browser_client.cc` | `AppendRendererSwitches` in `AppendExtraCommandLineSwitches`; `OpenNewTabInGlance` in `CanCreateWindow` (pinned Glance) |
| `chrome/renderer/chrome_content_renderer_client.cc` | `koan::AddRenderThreadObservers` in `RenderThreadStarted` |
| `chrome/browser/renderer_context_menu/render_view_context_menu.cc` | `AddZenLinkContextMenuItems` (id 55000 "Open Link in Glance", "Split Link to New Tab" label); `OnContextMenuCommand` + `OpenLinkInGlance` first in `ExecuteCommand` |
| `chrome/browser/ui/omnibox/chrome_omnibox_client.cc` | `MaybeOpenOmniboxMatchInGlance` (shared with [url-bar](url-bar.md)) |
| `chrome/browser/metrics/tab_stats/tab_stats_tracker.cc` | adopts a playing Glance page into the strip on Expand/Split (#347; shared with [window-sync](window-sync.md)) |

Command routing (no own patch): rows `Owner::kGlance` in `src/browser/ui/views/koan_command_policy.cc` →
`KoanGlanceController::HandleBrowserCommand` (close tab, reload, stop, back/forward, focus location, find, zoom);
`HoldCommands()` keeps Back/Forward/Stop/zoom/Find enabled state on the Glance page. ⌘O is `Action::kGlanceExpand` in
`koan_shortcuts.cc`. Copy URL: `CopyCurrentUrl` in `koan_url_bar_controller.cc`.

Classes and files:

- `koan_glance.h`: `MaybeOpenGlance`, `OpenNewTabInGlance`, `OnContextMenuCommand`, `OpenContextMenuSearchInGlance`,
  `kGlanceLinkCommandId = 55000`.
- `koan_glance_controller.{h,cc}`: `KoanGlanceController` (one per window, `KoanBrowserViewController::glance()`),
  `KoanGlanceView` (backdrop, card `views::WebView`, button column), `InputTracker` (last press → grow rect; editable
  focus → Esc confirm), `SourceTracker` (tears down when the source `WebContents` dies; `kReplaced` tears down at once,
  GL4). `ExpandToTab`/`OpenInSplit` insert the card's `WebContents` next to the source (`AddToNewSplit`, side by side).
- Overlay widget: Linux a `TYPE_CONTROL` child widget, `Activatable::kYes` so the page gets keys (#611). macOS a
  frameless top-level child `NSWindow` that is key while open; `koan_glance_controller_mac.mm` has `CardKeyDispatcher`
  doing `ChromeCommandDispatcherDelegate`'s steps (reserved keys, Minimize/Zoom, menu bar). macOS has no grow/shrink
  (`CanAnimate()` false: page is an NSView outside the layer tree).
- `koan_pinned_glance.cc`: `OpenNewTabInGlance` (foreground tab, user gesture, opener suppressed, `IsPinnedForUser`,
  `LeavesPinnedSite`, posted because `CanCreateWindow` answers a sync IPC); "Search for" marker as `WebContents` user
  data, 5 s lifetime.
- Prefs (`koan_prefs.h`): `koan.glance.enabled` (true), `koan.glance.activation_method` ("alt"),
  `koan.glance.open_essential_external_links` (true), `koan.glance.enable_contextmenu_search` (true). Feature
  `kKoanGlance` (on). Settings rows: group `glance` in `src/browser/ui/webui/koan_settings_rows.cc`.
- Dialogs: app-modal (`AppModalDialogManager`), not tab-modal (GL7 open).

Tests:

- `koan_unittests`: `GlanceTriggerTest` (`src/common/koan_glance_trigger_unittest.cc`),
  `KoanPinnedSiteTest.OnlyHttpLinksOpenInGlance`.
- `koan_browsertests`: `KoanGlanceSettingsBrowserTest` (live trigger push; excluded on Linux CI, #719),
  `KoanPlayingPageAdoptionBrowserTest.GlancePlaying*` (Expand/Split of a playing page).
- e2e: `scripts/e2e/glance.mjs`, `glance_activation.mjs`, `glance_keys.mjs`, `glance_split.mjs` (Mac suite list
  `scripts/mac/suite/e2e.list`). Mac manual/scripted: `scripts/mac/steps/glance.md`, `scripts/mac/glance/glance.mjs`.
- REBASE.md rows: "Glance trigger", "Glance activation", "Renderer switches", "Renderer settings pushed live",
  "Link context menu", "Search ... for in Glance", "A pinned tab keeps its site", "Glance keys on macOS (no patch)".

## Decisions

- 2026-10-19: Alt+click detected in blink as a popup policy, browser recognises the shape; synthesized clicks and `window.open()` excluded (https://github.com/koan-browser/koan/pull/17, https://github.com/koan-browser/koan/issues/4).
- 2026-10-19: Glance is a widget over the contents area holding a controller-owned `WebContents`, not a hidden tab (Phase 3, 30189e8; GL3 asks to revisit).
- 2026-10-21: trigger method setting, own context menu id 55000 handled before upstream metrics, grow-from-click animation, Split Glance over a split shows the limit toast and expands (https://github.com/koan-browser/koan/pull/54, https://github.com/koan-browser/koan/issues/37).
- 2026-11-10: page commands act on the Glance through the one command-policy table; ⌘L edits the Glance URL in place, no expand (Zen parity); `SourceTracker` replaces the raw parent pointer (https://github.com/koan-browser/koan/pull/165).
- 2026-11-10: links leaving a pinned tab's site and context-menu "Search for" open in Glance (https://github.com/koan-browser/koan/pull/208, https://github.com/koan-browser/koan/issues/74).
- 2026-11-12: Glance settings reach renderers via switch at launch plus channel-associated `koan.mojom.RendererSettings` push, not `blink::RendererPreferences` (per WebContents, mojom+traits patch, no frame in the policy hook) (https://github.com/koan-browser/koan/pull/367, https://github.com/koan-browser/koan/issues/326).
- 2026-11-12: a playing Glance page adopted into the strip notifies `TabStatsTracker` via patch (https://github.com/koan-browser/koan/pull/351, https://github.com/koan-browser/koan/issues/347).
- 2026-11-29: Linux card widget made activatable so keys reach the Glance page (https://github.com/koan-browser/koan/pull/624, https://github.com/koan-browser/koan/issues/611).
- 2026-11-29: macOS Esc closes the card after ⌘L then Esc (https://github.com/koan-browser/koan/pull/630, https://github.com/koan-browser/koan/issues/629).

## Open questions

- `KoanGlanceSettingsBrowserTest.*` flaky on Linux CI, excluded in `scripts/ci/linux_run_tests.sh` (https://github.com/koan-browser/koan/issues/719).
- GL3, no issue: Glance page has no tab helpers (find, permission prompts, autofill, file picker, DOM fullscreen, repost dialog); decide minimal helpers vs a hidden real tab.
- GL5, no issue: no `post_data` check, so an Alt-clicked form submit may open in Glance (unverified live).
- GL6, no issue: Alt-click on a bookmark downloads it (Zen: Glance); no Koan hook in the bookmark open path.
- GL7, no issue: page dialogs are app-modal, not tab-modal.
- No issue: pill URL doesn't follow the Glance; a ⌘L pick in a Glance skips omnibox learning (audit review 2 item 12).
