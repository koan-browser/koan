# Spaces as profiles, and the swipe between them

> Date: 2026-12-05 · Status: research, not a decision

Question: Arc-style Spaces where each Space is its own Chrome profile, one window shows one Space, two-finger swipe
(and keys) slides between Spaces, any Space can split out to its own window and join back. Chromium 159.0.8154.59,
Webium shell (`chrome/browser/ui/webui_browser/`). Paths below are relative to that tree unless noted.

**Short answer:** keep one `Browser` per Space (its own profile), but put several Space Browsers in **one OS window**:
split `WebUIBrowserWindow` into a per-Browser *pane* and a shared *frame* (architecture C, section 3.4). Copy Dia's
motion: only the sidebar slides, the page swaps instantly at commit. Do the swipe in the shell with a native
horizontal scroll-snap strip over the sidebar (no C++ gesture code). Spike first: cross-profile sidebar data, atomic
pane swap without a stale frame. Details: [Recommendation](#recommendation).

UNVERIFIED = not checked against a primary source. Third-party Arc/Dia internals come from AI-built clone projects
and reverse-engineering wikis (Oct-Dec 2026): leads, not facts.

## 1a. Arc and Dia: Spaces as profiles

| Claim | Source (date) |
| --- | --- |
| Arc profile scopes logins, history, cookies/cache, extensions, Favorites, arc://settings; one profile serves one or many Spaces; a profile in use can't be deleted; profiles don't sync, Spaces/tabs do | [Arc Help: Profiles](https://web.archive.org/web/2025/https://resources.arc.net/hc/en-us/articles/19227964556183-Profiles-Separate-Work-Personal-Browsing) (snapshot 2025-12-03) |
| Arc profiles shipped 2022-10-06 (Mac) | [release notes](https://start.arc.net/release-notes) |
| Arc Space switch: footer icon, two-finger swipe over the sidebar, Ctrl+number | [Arc Help: Spaces](https://web.archive.org/web/2025/https://resources.arc.net/hc/en-us/articles/19228064149143-Spaces-Distinct-Browsing-Areas) (snapshot 2025-11-28) |
| On disk: plain Chromium profile dirs (`User Data/Default`, `Profile 1`...), sidebar model in `StorableSidebar.json` | [zen discussion #2770](https://github.com/zen-browser/desktop/discussions/2770) (nodate) |
| Arc/Dia = Swift UI on "ADK", Chromium packaged as an SDK (`ArcCore.framework`): "prototype native browser UI quickly, without touching C++" | [Letter to Arc members](https://browsercompany.substack.com/p/letter-to-arc-members-2025) (2025-05); [The Register](https://theregister.com/2025/05/27/arc_browser_development_ends) (2025-05-27) |
| ADK exposes pages as its own objects (`ArcWebContents`, `ADK.WebContentChromium`, `ArcBrowserApplicationConfiguration -init:argv:profilePath:`); the Swift window hosts them directly, Chrome's `Browser`/`BrowserView` not involved | [DiaTweaks wiki](https://github.com/JaceThings/DiaTweaks/wiki) (2026-10/12), reverse engineering, UNVERIFIED |
| Dia window holds several profiles; "a swipe shows two [sidebar pages] at once" | same wiki, UNVERIFIED |
| Dia used to open a window per profile (users complained); 1.22.0: "Profile windows switch in place, no extra windows", unused profiles unload | [Dia 1.22.0 changelog](https://www.diabrowser.com/changelog/mac/1-22-0) (2026-03, date via secondary source) |
| Dia swipeable Profiles launched; a profile can share another's logins/cookies | [Dia release notes](https://diabrowser.com/release-notes/context-switching) (2026-08) |
| Dia designers: page "has no animation. It changes instantly and that's very much on purpose"; whole-bar slide rejected (too much motion, felt >0.5 s); top bar morphs element by element with slight horizontal motion | [Designer roundtable](https://browsercompany.substack.com/p/designer-roundtable-building-swipeable) (2026-08-05), [video](https://www.youtube.com/watch?v=M-BiYMOmR-w). Quote via subagent; article body paywalled to my fetch, not re-read |
| Arc 1.170 swipe, frame-by-frame: critically damped spring settle ~0.19 s (omega ~33 rad/s) carrying release velocity; tint crossfade tau ~30 ms; track ~0.5x finger, rubber band at ends; max one Space per swipe | [ilo ux-spec](https://github.com/MartinPTielemans/ilo/blob/HEAD/docs/ux-spec.md) (2026-10/11), third-party measurement, UNVERIFIED |
| Arc: does the page slide or swap? | UNVERIFIED; ilo notes "swap instantly when switching tabs/Spaces" |
| Arc: one Chromium browser per (window, profile)? | Claimed by [airc](https://github.com/red545/airc) (2026-11) without evidence, UNVERIFIED |

Takeaway: Arc and Dia never used Chrome's `Browser` window; they rebuilt the window around content-level pages.
Their motion is sidebar-only with an instant page swap, which removes the need to render two Spaces' pages live.

## 1b. Zen: workspace swipe (source)

Read zen-browser/desktop `dev` @ `8b892784a61e` (2026-12-05) and mozilla-firefox/firefox `main` @ `e3e659aa9487`
(2026-12-04). `Swipe` = `src/zen/spaces/ZenSpacesSwipe.mjs`, `Mgr` = `src/zen/spaces/ZenSpaceManager.mjs`.
Zen workspaces share one profile (optional Firefox container per workspace), so it is a *one tab strip* design.

| Aspect | Zen | Source |
| --- | --- | --- |
| Input | Firefox swipe tracker events `MozSwipeGestureMayStart/Start/Update/MozSwipeGesture/End`, capture phase on `gNavToolbox` (**sidebar only**) | Swipe:32-38, 53, 79-83 |
| Not stealing from pages | Listeners only on sidebar; over web content Firefox's own back/forward swipe runs. Excluded targets: floating urlbar, workspace button, download list | Swipe:120-126 |
| During swipe | `swipe-gesture` attr: `pointer-events:none` on tab scrollbox, hidden scrollbar; patched `arrowscrollbox.on_wheel` stops eating wheel | `zen-browser-ui.css:224-227`, `zen-workspaces.css:435` |
| macOS | Pref `zen.widget.macos.override-system-swipe-gestures=true` skips `isSwipeTrackingFromScrollEventsEnabled` so it works with the system "swipe between pages" off | `nsCocoaUtils-mm.patch`, `prefs/zen/macos.yaml:35`, issue #10687 |
| Commit rule | `amount + velocity*0.5 >= 0.25`; amount unit = `widget.swipe.pixel-size` (550 px macOS, 1100 elsewhere), so ~137 px on Mac. Zen patches Firefox's tracker to take its threshold per event and drop the +-1 clamp | Swipe:29-30, 62-71; `SwipeTracker-cpp.patch` |
| Follow finger | Not 1:1: `t = lastDelta + delta*100`, damping `f = min(1, 1-|t|/(stripWidth*4.5))`, strip moves `t/2` % (~1.5x amount, soft) | Swipe:206-218 |
| Edges | No rubber band; layout wraps so the other end's space peeks in, release cancels; with edge actions on, edge swipe = "add space" (threshold 0.8) | Mgr:2242-2259, 3442-3448; `ZenSpaceAddSwipe.mjs:24-25,94-106`; #15525 won't-fix |
| Direction | `forward = (dir==RIGHT) != isRTL`, inverted if `zen.workspaces.natural-scroll` (default false) | Swipe:277-293 |
| DOM | **All workspaces' tab lists live side by side** in `#tabbrowser-arrowscrollbox`, each `translateX(diff*100%)`; inactive hidden unless swiping/animating | Mgr:2252-2265; `zen-workspaces.css:483-484` |
| Essentials | Fixed if both spaces share a container, else slide with the strip | Mgr:2266-2297 |
| Background | Live crossfade `opacity = 1-|t|/200` to next space's gradient + grain | Mgr:2308-2342 |
| **Web content** | **Does not move or fade.** Next space's selected tab swaps in at commit | Mgr:2560-2562 |
| Settle | Motion `{type:"spring", bounce:0, duration:0.25}` from the dragged position; bg uses the same spring sampled to a 33-point CSS `linear()`; safety timeout +50 ms | Mgr:2539-2556, 2404-2449, 2625-2634 |
| Cancel | Firefox tracker springs amount back to 0 (stiffness 250, damping ratio 1.0, critically damped), Update events keep driving the strip | `widget/SwipeTracker.cpp:21-22,44,182-230` |
| Keys / buttons | Same `changeWorkspace` -> `#animateTabs`, same 250 ms spring from rest; Ctrl+wheel (line-mode only) with 200 ms cooldown | Mgr:676-734 |
| Prefs | `zen.workspaces.swipe-actions=true`, `.delta-multiplier=100`, `.edge-actions=true`, `switch-animation-duration=250`, `wrap-around-navigation=true` | `prefs/zen/workspaces.yaml:21-39` |

Firefox tracker (what Zen rides): swipe starts only if `|dx| > 8*|dy|` on touchpad (3.7 touchscreen); default
success `amount + velocity*0.05 >= 0.25`; velocity min dt 8 ms; success = event fires, no tracker animation;
failure = spring back (`SwipeTracker.cpp:85-97,128-140,170-180,285-305`).

Known bugs worth not copying: interrupted swipe leaves strip offset (#14984, open), stuck between spaces (#13703),
fast swipes ignored mid-animation (#16573, fixed by finishing the running animation on Start), lag with many tabs
(#12020, #16110), freezes over scrollbar/mute icon (#13792, #13793). All at github.com/zen-browser/desktop/issues.

## 2. Multiple profiles (or identities) in one window elsewhere

| Product | Several identities in one window? | How | Source (date) |
| --- | --- | --- | --- |
| Arc, Dia | Yes, real Chromium profiles | Own Swift window over ADK pages (above) | above |
| Ardia (Chromium fork) | Swipe between profiles | "Every profile has its own window underneath"; swipe goes to that profile's Chrome window. Fixed bugs: flash of empty grey window, old page under new sidebar | [ardia.dev release notes](https://ardia.dev/release-notes) (2026) |
| Brave | Yes, Containers (1.92, default on) | `StoragePartition` per container inside one profile; extensions, history, passwords shared | [Brave blog](https://brave.com/blog/containers/) (2026-07); [brave-core#37493](https://github.com/brave/brave-core/pull/37493) (merged 2026-06-24) |
| Wavebox | Yes: "Spaces" = cookie containers in one window; Wavebox "Profile" is separate | Partition internals UNVERIFIED | [Wavebox hub](https://hub.wavebox.io/what-are-browser-containers-and-what-is-a-container-first-browser) (nodate) |
| Vivaldi, Edge, Opera | No. Workspaces = tab sets in one profile; profiles = separate windows | Tab grouping | [Vivaldi help](https://help.vivaldi.com/desktop/tabs/workspaces), [Edge](https://support.microsoft.com/en-us/edge/getting-started-with-microsoft-edge-workspaces), [Opera forum](https://forums.opera.com/topic/63793) (nodate) |
| Shift, Sidekick (dead end 2024) | Multiple accounts per app | UNVERIFIED | [gHacks](https://www.ghacks.net/2020/12/06/sidekick-is-a-chromium-based-browser-for-work-with-interesting-features) (2020-12-06) |
| Ferdium (Electron) | Yes | `session.fromPartition('persist:service-<id>')` per service | [ferdium index.ts](https://raw.githubusercontent.com/ferdium/ferdium-app/develop/src/index.ts) |
| SigmaOS (WebKit) | "Separate profiles" toggle per workspace | WebKit cookie store | [sigmaos.com](https://sigmaos.com/bens-bites) (nodate) |
| Zen (Gecko) | Container per workspace, one profile | Firefox `userContextId` | Koan audit [space-containers.md](../upstream/space-containers.md) |

Chromium position: "you can't have tabs from multiple identities in the same browser window"; per-tab profiles
"person-years of effort... the link between profile and window is deeply ingrained" (Greg Thompson, Peter Kasting
(likely), [chromium-dev](https://groups.google.com/a/chromium.org/g/chromium-dev/c/IZ7peQHHWiE), 2018-06-04/05).
`Browser::profile_` is `const` (`chrome/browser/ui/browser.h`). Nobody ships multi-profile inside one Chrome
`Browser`; the two working patterns are (1) own window over pages (Arc/Dia), (2) one Chrome window per profile
swapped in place (Ardia, likely Dia 1.22, UNVERIFIED).

## 3. Chromium internals: can one Webium window show tabs of several profiles?

Read in the local checkout (`koan-dev` container, `/koan/chromium/src`, 159.0.8154.59, Koan patches applied), 2026-12-05.

### 3.1 What the code checks (and does not)

| Step | Code | Profile / BrowserContext check? |
| --- | --- | --- |
| Shell asks for a tab's embed token | `WebUIBrowserPageHandler::GetGuestIdForTabId` (`webui_browser_page_handler.cc:191-220`): `NodeId` -> `tabs::TabHandle::Get()` -> `SurfaceEmbedHandle::CreateForWebContents` -> token | **None.** `TabHandle` is process-wide; nothing checks the tab is in this window's `Browser` or profile. Bad id = `ReportBadMessage` only |
| Token -> WebContents | `GuestContentsHandle::FromID` (`components/guest_contents/browser/guest_contents_handle.cc:36-42`): static process-global `std::map<UnguessableToken, handle*>` | **None** |
| Attach | `SurfaceEmbedHost::AttachConnector` (`components/surface_embed/browser/surface_embed_host.cc:114-176`): detaches any previous host, crash check, `SurfaceEmbedConnector::Attach` | **None.** Steals the child from another host if attached elsewhere (`:144-147`) |
| Connector | `SurfaceEmbedConnector::Attach` / ctor (`content/browser/surface_embed/surface_embed_connector_impl.cc:125-189`): CHECKs only non-null, not already attached, embedder RFH belongs to parent, child RFH is outermost main frame | **None.** Input goes through the *parent's* `RenderWidgetHostInputEventRouter`, text input through the parent's `TextInputManager`, `GetFirstWebContentsDelegate()` returns the parent's delegate (`:203-221`) |
| Ownership | `guest_view_vs_surface_embed.md:44,68-71`: child `WebContents` owned by the client (tab strip), not the outer frame; no frame-tree link (unlike GuestView `AttachUnownedInnerWebContents`) | n/a |
| Tab strip data | `WebUIBrowserUI::BindInterface(TabStripService)` -> `TabStripServiceFeature::From(browser_)` (`webui_browser_ui.cc:240-251`); `browser_` fixed at ctor (`:107`) | One `Browser` per shell document |
| Favicons | `tab_strip_api_data_model.mojom:13,23`: data URL | Profile-neutral (good) |
| Shell profile | Shell `views::WebView` created with `browser_->GetProfile()` (`webui_browser_window.cc:183`); incognito shell runs in the OTR profile | Shell = its Browser's profile |

So **the embed path is profile-blind**: a shell in profile A can already attach a tab of profile B if it gets the
tab's `NodeId`. What is profile-bound is everything *around* the tab: 12 `browser_` uses in `webui_browser_ui.cc`, 33
`GetProfile()`/`Profile::FromWebUI` in `webui_browser/*.cc`: omnibox (`RealboxHandler` gets `Profile::FromWebUI`,
`:210-216`), bookmarks, extensions bar, side panel, location-bar model (`GuestHandler::GetSecurityIcon` reads
`window_->browser()`'s `LocationBarModel`, `webui_browser_page_handler.cc:117`), find bar, theme.

UNVERIFIED (needs a 1-day spike): no cross-BrowserContext embed exists in-tree (GuestView `<webview>` changes
StoragePartition, never BrowserContext). Viz `FrameSinkId`s and the input router look context-agnostic, but
nobody has tested input, IME, a11y stitching, drag-and-drop, or popups across contexts.

### 3.2 Why "one Browser holding several profiles' tabs" is out

`TabModel` builds `TabFeatures` from the contents' profile (`chrome/browser/ui/tabs/tab_model.cc:69`) and CHECKs same
`BrowserContext` on contents swap (`:444`); tab drag refuses cross-profile (`tab_drag_controller.cc:3199`). Worse,
everything that walks a `Browser`'s tabs (session service, `chrome.tabs` for that profile's extensions, tab sync)
would leak profile B tabs into profile A. Each Space must stay its own `Browser` of its own profile.

### 3.3 Window ownership today

`BrowserWindow::CreateBrowserWindow` makes one `WebUIBrowserWindow` per `TYPE_NORMAL` `Browser`
(`chrome/browser/ui/views/frame/browser_window_factory.cc:31-39`). `WebUIBrowserWindow` (1,375 lines + 189 `_mac.mm`,
~100 `BrowserWindow` overrides) owns its `views::Widget` (`webui_browser_window.cc:159-202`, `.h:295`), sets the
shell `WebView` as client view, and tags the native window (`kWebUIBrowserWindowKey`, `:77,174`).
`FromBrowser()` goes Browser -> native window -> that property (`:262-290`); 12 call sites in `chrome/browser` look up
browsers by native window. Both assume one Browser per native window.

### 3.4 Architectures

| | A. One shell multiplexes several Browsers | B. Window per Space, swap windows | C. One OS window hosts several Browser panes |
| --- | --- | --- | --- |
| Shape | Host Browser (profile A) owns the widget and the shell document. Other Spaces' Browsers get a proxy `BrowserWindow` forwarding to the host. Shell binds N `TabStripService`s and attaches cross-profile guests | Every Space = normal Browser + own `WebUIBrowserWindow` + own OS window. Switch = show B at A's bounds, hide A. Swipe = shell animates a cached screenshot of B | Split `WebUIBrowserWindow` into *pane* (per Browser: shell `WebView`, features, accelerators) and *frame* (shared `Widget`). Frame holds one pane per Space; swipe translates the two pane layers; split-out = reparent pane into a new frame, join = reparent back |
| Swipe fidelity | Live: shell can render both sidebars and attach the neighbour's active tab in a second `<embed>` | Fake: stale snapshot (hidden widgets don't paint), real swap at the end; flicker risk on Mac | Live, compositor-driven (`ui::Layer` transform), both panes real; whole pane (sidebar + content) slides |
| Split out / join | Hard: proxy windows must be re-pointed; new host shell | Trivial: just stop hiding the window / hide it again | Medium: `views::View` reparent between widgets (supported), update lookups |
| Patch | Large: every Browser-scoped binding in `WebUIBrowserUI` becomes per-Space (omnibox, bookmarks, extensions, side panel, find, location model, theme); proxy `BrowserWindow` (~100 methods); cross-profile embed spike; est. 3-5k LOC, touches many upstream files | Small: Koan window-group controller + snapshot; est. 0.5-1k LOC, mostly outside `webui_browser/` | Medium: pane/frame split in `WebUIBrowserWindow` + `_mac.mm`, Browser->window map instead of native-window property, active-pane routing for activation / `BrowserList` / accelerators; est. 1.5-2.5k LOC, concentrated in `webui_browser/` (experimental, low upstream churn outside it) |
| Main risks | Wrong-profile leaks (omnibox history, bookmarks, extensions of A shown in Space B); untested cross-context embed; dialogs/permission bubbles anchored to proxy windows | Mac fullscreen windows live in their own macOS Space (swap = OS animation); Mission Control / Cmd-` / taskbar show N windows; z-order and focus flashes; Wayland can't position windows (no client-side placement) | Native-window -> Browser lookups ambiguous (must return active pane); session restore saves each Browser as a window (needs Koan grouping in window extra data); one shell renderer + profile per Space (memory) |
| Upstream fit | Fights `BrowserWindowInterface`'s 1 Browser = 1 window | Fits upstream exactly | Fits 1 Browser = 1 BrowserWindow; only the widget is shared |

Est. LOC are guesses from file sizes above, not measured.

## 4. Trackpad swipe in Chromium 159 (macOS, Linux) and the Webium shell

Read in the local checkout, 2026-12-05 (subagent; `CanOverscrollContent` and `WheelEvent.momentum` re-checked by me).

| Path | What arrives | Source |
| --- | --- | --- |
| macOS, all scrolls | Go to the **shell's** `RenderWidgetHostViewCocoa` first (tabs are `RenderWidgetHostViewChildFrame`, no NSView); `scrollWheel:` asks `_responderDelegate handleEvent:` (YES = swallowed), else `RouteOrProcessWheelEvent` hit-tests shell vs child | `content/app_shim_remote_cocoa/render_widget_host_view_cocoa.mm:1908-1935` |
| macOS phases | Blink wheel keeps NSEvent phase + momentumPhase (`components/input/web_input_event_builders_mac.mm:187,618`). Views `ui::ScrollEvent` has no phase; folded into `momentum_phase` (`ui/events/cocoa/events_mac.mm:243-272`) | |
| macOS history swipe | `chrome_render_widget_host_view_mac_history_swiper.mm:20-32`: `kHistorySwipeThreshold=0.08`, `kConsumeEventThreshold=0.01`, `kCancelEventVerticalThreshold=0.24` (fractions of trackpad, `NSTouch`). Starts only after first scroll update **unconsumed by the renderer** + X overscroll allowed by `overscroll-behavior` + can go back/forward (:185-207, 523-605) | |
| **Webium on Mac** | Swiper sits on the shell's view (`chrome_web_contents_view_delegate_views_mac.mm:63`) and navigates the *shell's* WebContents (`chrome_render_widget_host_view_mac_delegate.mm:174-200`) => tab back/forward swipe likely dead | UNVERIFIED (not run) |
| Aura overscroll | `overscroll_configuration.cc:23-28`: start 60 DIP touchpad / 50 touchscreen, complete 0.3 / 0.25 of display's larger side; `overscroll_controller.cc`: `kMinRatio=2.5` (:490), fling 1100 (:419), consumed scroll blocks overscroll until scroll ends (:212), momentum never starts one (:454). UI `GestureNavSimple` (`kAffordanceActivationOffset=146`). `kTouchpadOverscrollHistoryNavigation` default on Win/Linux/ChromeOS (`content/common/features.cc:911`) | |
| **Webium on Aura** | No overscroll controller: needs `CanOverscrollContent()` true (`web_contents_view_aura.cc:1113,1137`), default false (`web_contents_delegate.cc:65`), `WebUIBrowserWebContentsDelegate` doesn't override; child views: "managed by the outer view" no-op (`web_contents_view_child_frame.cc:187`) => no back/forward swipe for tabs | checked |
| Linux X11 | XI2 smooth scroll -> `kScroll` (2 fingers), **no phase, no momentum**; `MouseWheelPhaseHandler` fakes phases, ends after 500 ms idle (`mouse_wheel_phase_handler.h:20`) | `events_x_utils.cc:453-459,824-830` |
| Linux Wayland | axis source finger -> `kScroll`; `axis_stop` -> `kScrollFlingStart` with regressed velocity (`kFlingStartTimeoutMs=200`); hold -> FlingCancel; FlingController emits momentum. Real finger-lift + momentum; begin = first event | `ui/ozone/platform/wayland/host/wayland_event_source.cc:943-969,1199-1262` |
| Shell DOM over sidebar | Normal `wheel` with `deltaX`; no phase; `WheelEvent.momentum` (`wheel_event.idl:36`, `RuntimeEnabled=WheelEventMomentum`, stable per subagent); begin/end events never reach DOM (`mouse_wheel_event_manager.cc:54-58,94`); only first wheel of a sequence is blocking (`mouse_wheel_event_queue.cc:250,320-324`) | |
| Over a tab | Routed straight to the child through the shell's input router (`surface_embed_connector_impl.cc:206-209,841-848`); if the child doesn't consume scroll begin, the whole sequence bubbles to the shell view as gesture scrolls, decided once at begin (`components/input/child_frame_input_helper.cc:288-305,356-396`). Shell DOM sees no wheel | bubbling into a shell scroller UNVERIFIED (no test) |
| Native vertical strip precedent | `VerticalTabStripFocusSwipeController` at 159: `kAxisLockThreshold=15`, `kSwipeThreshold=75`, `kGestureResetTimeout=300ms`, one-shot, views-only | `chrome/browser/ui/views/tabs/vertical/vertical_tab_strip_focus_swipe_controller.h:20-23` |

How the shell takes over horizontal swipes without stealing from pages:

| Option | Gives | Cost |
| --- | --- | --- |
| **a. Native scroll-snap strip in the shell** (`overflow-x:auto; scroll-snap-type:x mandatory; overscroll-behavior-x:contain`, one sidebar per Space side by side, `scrollend` = commit) | 1:1 finger tracking, OS momentum, axis latching, snapping on Mac and Wayland; pages untouched since sidebar input never reaches them | No C++. X11: no momentum, snap after idle. Snap feel is the engine's, not a tunable spring (UNVERIFIED how close to Arc/Zen) |
| a'. JS `wheel` listener with axis lock (15 px), threshold, `preventDefault` first event, own spring | Tunable Zen/Arc numbers | End = idle timeout 100-300 ms (UNVERIFIED tuning); `momentum` flag helps |
| b. C++ pre-target handler (Aura root window; Mac `handleEvent:` on RWHV delegate / NSEvent monitor) inside a sidebar rect sent over mojo | Exact phases, finger lift | Duplicates (a); only for exact feel |
| c. Swipe at page edge (unconsumed) | Arc-like swipe over content | Mac: repurpose the shell's HistorySwiper; Aura: content patch for a custom overscroll delegate. Collides with back/forward, which Webium must fix anyway |

## Recommendation

**Pick C: one OS window (frame) holding one pane per Space; each pane = one `Browser` of its own profile + its own
shell document.** Why:

- Every profile-scoped surface (omnibox history, bookmarks, extensions, side panel, find, theme, session, sync,
  `chrome.tabs`) stays correct for free, because each pane is an ordinary Browser with its own shell. A (multiplexed
  shell) must rebind all of those per Space and is where leaks would come from.
- One OS window: works on Wayland (B can't place swapped windows), no macOS fullscreen-Space dance, no N windows in
  Mission Control/taskbar, pane swap is a compositor layer change, not a window show/hide (Ardia's grey flash).
- Split out = reparent the pane's `WebView` into a new frame; join = reparent back. No tab moves across profiles.
- Motion copied from Dia (and Zen): page swaps instantly at commit; only the sidebar slides. So no live
  cross-profile page rendering is needed during the swipe.

Swipe in C: the active pane's shell renders a scroll-snap strip with its own sidebar plus read-only previews of the
neighbour Spaces' sidebars (option a above). Previews need sibling Browsers' tab data: a Koan mojo method to bind
`TabStripService` of another Space Browser (`TabStripServiceFeature::From(other_browser)`), favicons already data
URLs. On `scrollend` the frame shows the target pane (whose shell already rests at the same scroll position) and
hides the current one. Settle numbers to start from: Zen 250 ms zero-bounce spring, Arc ~190 ms critically damped
carrying velocity; commit at ~25% width or velocity; one Space per swipe; rubber band at ends (Zen's wrap-peek is a
known complaint). Keys use the same animation from rest.

Patch shape (estimates, not measured): pane/frame split in `webui_browser_window.{cc,h}` + `_mac.mm`; Browser ->
pane map replacing the native-window property in `FromBrowser`/`FromNativeWindow`; frame routes activation,
`BrowserList` last-active, accelerators, bounds/fullscreen to the visible pane; native-window -> Browser lookups
(12 sites) return the visible pane; session restore groups panes via window extra data. ~1.5-2.5k LOC, mostly in
the experimental `webui_browser/` dir.

Spikes before committing (each ~1 day):

1. Pane swap: two Browsers' shell `WebView`s in one widget, hide/show at commit; check for a stale or blank frame
   when the hidden pane reappears (evicted surface), and keep the next pane warm if needed.
2. Cross-profile embed (only if previews should show a page thumbnail or A is reconsidered): attach a profile-B tab
   in profile A's shell; test input, IME, a11y, popups, drag-drop.
3. Memory: N profiles + N shell renderers; Dia unloads unused profiles, copy that.

Not picked: **B** (window per Space, swap in place) is the cheapest (~0.5-1k LOC, Ardia/maybe Dia 1.22 do it) and the
fallback if C's spike 1 fails, but it breaks on Wayland and fakes the swipe with snapshots. **A** (one shell
multiplexing Browsers) is closest to Arc/Dia's model but means re-plumbing every Browser-scoped binding and ~100
proxy `BrowserWindow` methods; it fights Chromium's 1 Browser = 1 window assumption hardest.

Side finding: tab back/forward swipe is likely broken in Webium on both Mac and Aura (section 4). Needs its own fix
regardless of Spaces.
