# Rebuilding Koan's browser shell for fast iteration

> Date: 2026-12-05 · Status: research, not a decision

Question: how should the shell (sidebar, tabs, Spaces, URL bar, command palette, Glance, split view, settings,
welcome) be built so a UI change does not wait on a Chromium build? UNVERIFIED = not checked against a primary source.

**Short answer:** Lit WebUI shell over a thin C++ core API, modelled on Chromium's own experimental "Webium" whole-window
WebUI browser (in Koan's M158 pin already). Shell edits reload in seconds against the nightly `.dmg` via a Koan dev
source switch; only core API changes take the ~44 min CI loop. Gate on a one-build perf spike. Details:
[Recommendation](#recommendation).

## Today (checked in the tree at 2f66b65, 2026-12-05)

| Fact | Number | Source |
| --- | --- | --- |
| Koan C++ (`src/**/*.{cc,h,mm}`) | 210.9k lines | `wc -l` |
| `src/browser/ui` (all files) | 97.2k lines: `views` 88.0k (179 `.cc`/`.mm`), `vector_icons` 12.3k, `webui` 9.9k, `color` 4.1k | `wc -l` |
| Non-UI Koan code that stays whatever the shell | `agent` 37.7k, `importer` 14.9k, `containers` 8.4k, `remote` 6.3k, `updates` 6.1k | `wc -l` |
| Patches | 328 files, 3,308 changed lines. ~150 on UI paths (`chrome/browser/ui/views` 68, other `chrome/browser/ui` 53, WebUI/settings resources 23, `ui/` toolkit 6); ~178 elsewhere (extensions 30, content 22, omnibox 11, perf manager 10, devtools 4, rest) | path classification of `patches/` |
| Rebase cost | 158.0.8127.109 fails 5 patches, M159 fails 72, M160 Beta 92 | [overview.md](../architecture/overview.md) |
| Koan WebUI pages | resources embedded as C++ string constants (`embed_resources.py`), so even a CSS change in settings is a C++ rebuild | `src/browser/ui/webui/` |
| Mac loop after a Koan-only change | CI incremental: ~44 min end to end (fetch 20 min + 38 steps 23 min), measured 2026-11-25; local estimate 30-90 min (relink). `mac-compile` (compile only, no app): 11-16 min | [macos-ci.md](../architecture/macos-ci.md), [mac.md](../architecture/mac.md) |
| Full Mac build | ~15-16 h, chained 6 h jobs | [macos-ci.md](../architecture/macos-ci.md) |
| Native is not free | Koan non-official build: 11% idle CPU vs Arc 1.9% (bench2, 2026-11-19; cause not isolated) | [mac.md](../architecture/mac.md) |
| Prior decisions | Native Views for hot path, Lit WebUI only for occasional pages, "never React" (2026-10-18); reaffirmed 2026-11-02; everything now up for rethink (2026-12-05) | [decision](../decisions/2026-10-18-chromium-fork-native-views-ui.md), [review](../findings/architecture-review-2026-11-02.md), [rethink](../decisions/2026-12-05-rethink-features-from-scratch.md) |

So the loop problem is two problems: (1) every pixel lives in C++ that links into a 100+ MB framework, and (2) even
the WebUI that exists is compiled in. The 44 min incremental CI loop is the floor for any C++ change; the goal is a
loop where most shell work never enters it.

## Key finding: Chromium is building a WebUI browser shell upstream ("Webium")

Checked in the `chromium/chromium` GitHub mirror, main at 161.0.8202.0 (commit dates via `gh api`, 2026-12-05):

| What | Where | State |
| --- | --- | --- |
| **WebUI Browser / Webium**: the whole window's chrome (tab strip with drag, searchbox/location bar, side panel, bookmarks bar, extensions bar, find bar, fullscreen, window controls incl. `webui_browser_window_mac.mm`) as one Lit/TS WebUI; `browser.mojom` is a ~140-line API (`Page`, `PageHandler`, `GuestHandler`: navigate, back/forward, reload, menus, minimize/maximize, `LaunchDevToolsForBrowser`) | `chrome/browser/ui/webui_browser/`, `chrome/browser/resources/webui_browser/` (`tab_strip/tab_drag_host.ts` etc.) | Flag `kWebium`, off by default. First commit 2025-07-28, ~410 commits to 2026-12-04. **Present in M158** (Koan's pin: 38 files at `158.0.8127.109`) |
| **SurfaceEmbed**: tab `WebContents` shown inside the WebUI through an `<embed>` plugin that carries only the compositor surface and input, no scripting channel (fallback: GuestContents) | `components/surface_embed/README.md` | `kSurfaceEmbed` default on (only used by Webium) |
| **Initial WebUI / WaaP ("Webium-as-a-Product")**: piecewise WebUI top chrome inside the Views window: reload, back/forward, home, app menu, avatar, split-tabs, extensions container, pinned actions; `kWebUILocationBar` (crbug.com/470042732); `kWebUIToolbar` turns all on | `chrome/common/chrome_features.cc`, `content_features.cc` (`kInitialWebUI`: "Enables rendering the top chrome in WebUI"), `chrome/browser/ui/waap/` | All off by default |
| Perf infrastructure for it: dedicated top-chrome renderer spawned early (`kTopChromeWebUISharedRenderer`), prewarmed/prerendered toolbar per profile (`kTopChromeWebUIPrerendering`), resources served synchronously from memory, compositor sync so the WebUI paints in the same frame as the Views frame, crash recovery (3 restarts, then retry after 1 min), paint-timing telemetry | `chrome/browser/ui/webui/webui_toolbar/README.md` ("Life of a WebUI ReloadButton", updated 2026-11-30) | Experimental |
| **Browser APIs**: embedder-agnostic WebUI mojom APIs "so that [WebUI clients] do not need to define their own bespoke APIs": `tab_strip`, `tab_drag`, `bookmarks`, `browser_controls`, `ui_controllers`; desktop impl in `chrome/browser/ui/tabs/tab_strip_api` | `components/browser_apis/README.md` | Used by Webium. This is option B, upstream |
| `webui_examples --webshell`: a `//content` embedder that "paints the browser UI in a WebUI", without building all of Chrome | `ui/webui/examples/README.md` | Dev tool |
| Omnibox popup as WebUI (`kOmniboxWebUIPopup*`, "Full WebUI" variants) | `components/omnibox/common/omnibox_features.cc` | Shipping pieces (AI Mode popup); full popup experimental |

Google's stated reason (toolbar README): *"the goal of accelerating engineering velocity has prompted an experimental
effort to transition Top Chrome toolbar controls from native C++ Views to WebUI ... cross-platform UI code reuse,
enable dynamic layouts, and facilitate rapid frontend iteration."* Same problem as Koan's, same direction. The
constraints they list (zero-latency feel, same-frame paint with native frame, process isolation, not wasting memory on
preloads) are the ones Koan would hit; they are building the fixes in the engine Koan already ships.

Caveat: experimental and off by default; APIs will churn each milestone. Unknown whether Google ships it (UNVERIFIED:
no public launch statement found).

### Precedent: native shell in front of a prebuilt Chromium (Atlas, Arc/Dia)

| Browser | How | Iteration claim | Platforms / fate |
| --- | --- | --- | --- |
| ChatGPT Atlas ("OWL") | Swift/AppKit app = OWL Client; Chromium browser process = separate OWL Host; Mojo with OpenAI's own Swift + TypeScript bindings. Tab pixels: Chromium `CALayer` context ID hosted in an `NSView` via private `CALayerHost`; NSEvents converted to Blink `WebInputEvent`s by the client; permission prompts redrawn in Swift | *"Most engineers never need to build Chromium locally. OWL ships internally as a prebuilt binary, so Atlas builds take minutes not hours."* ([OpenAI, ~2025-10-30](https://openai.com/index/building-chatgpt-atlas/), quote verified 2026-12-05) | macOS arm64 only; Windows never shipped; retired, shut 2026-08-09 ([Help Center](https://help.openai.com/en/articles/20001371-chatgpt-atlas-retirement), verified). Team: "we had to rebuild a lot of different things" ([Every podcast, 2026-02-12](https://every.to/podcast/transcript-inside-openai-s-agentic-browser-atlas)) |
| Arc / Dia (ADK) | AppKit/Swift app over private `ArcCore.framework` = their Chromium branch (reverse-engineered, [Fatbobman #118, 2026-02-28](https://weekly.fatbobman.com/p/fatbobmans-swift-weekly-118)); ADK "lets ex-iOS engineers prototype native browser UI quickly, without touching C++" ([TBC letter, 2025-04](https://browsercompany.substack.com/p/letter-to-arc-members-2025)) | "prototype browser features in days instead of months"; ADK took ~5 years ([Dia video, 2024-12](https://www.youtube.com/watch?v=C25g53PC5QQ)) | Mac + Windows (own Swift-on-Windows toolchain); no Linux. Dia dropped SwiftUI/TCA for perf. Arc sunset 2026-12-22 (announced 2026-10-22, [Arc help](https://resources.arc.net/hc/en-us/articles/25584417359639-Is-The-Browser-Company-Hiring); UNVERIFIED by me). ~80 staff (UNVERIFIED) |
| Comet (Perplexity) | Plain Chromium fork; AI panel is web UI; automation via built-in extensions using `chrome.debugger` ([Zenity Labs, 2026-02-11](https://labs.zenity.io/post/perplexity-comet-a-reversing-story)) | n/a | Fork model like Koan |
| CefSwift | Swift over official prebuilt CEF (Chrome style), in-process; "No Chromium checkout, no fork to rebase" ([repo](https://github.com/Rajaniraiyn/CefSwift), created 2026-06, 22 stars) | n/a | Mac only, toy-scale |

Lesson: the split delivers the loop (minutes, no Chromium checkout), but every Chrome surface (permission prompts,
autofill, extension UI, downloads) is rebuilt per platform, the cross-process display path is Mac-private API
(`CALayerHost`), and no one has done it on Linux. Both flagship examples needed funded teams and are now retired.

### Precedent: Electron, CEF, Rust (checked 2026-12-05 via GitHub API, release feeds, docs)

| Stack | Who uses it as a browser | What Koan would lose or gain | Lag behind Chrome Stable |
| --- | --- | --- | --- |
| Electron | Min (9.3k★, active; no extensions, [issue #1](https://github.com/minbrowser/min/issues/1) open since 2015), Agregore, Vieb; Wexond and Beaker archived (2023, 2022). No mainstream daily driver | Sits on `//content`, not `//chrome`: no password manager, autofill, sync, settings/history/extensions pages. Extensions: built-in unpacked-only short API list ([docs](https://github.com/electron/electron/blob/main/docs/api/extensions.md)); [electron-chrome-extensions](https://github.com/samuelmaddock/electron-browser-shell) v4.10.0 still lists "Full support of chrome.* APIs" as not done. Widevine only via castLabs fork + paid VMP signing ([EVS](https://github.com/castlabs/electron-releases/wiki/EVS)). CDP per tab in-process (`webContents.debugger`) fits agent control | Electron 45.6.1 (2026-12-03) is on Chrome 156; Chrome Stable is 159 (3 milestones) |
| CEF, Chrome style | Embedded apps (Spotify etc.); no major consumer browser found | Since M128 everything runs on the Chrome bootstrap; Chrome-style windows get `//chrome` features (autofill, extensions, permission UI, settings) but need CEF's Views windows ([CEF architecture](https://chromiumembedded.github.io/cef/architecture)). CDP via `SendDevToolsMessage`. Prebuilt macOS arm64 binaries exist (158.0.7 on 158.0.8127.108) | ~15-16 days; skips odd milestones (no 157/159) |
| Rust: `tauri-apps/cef-rs`, Tauri 3 `tauri-runtime-cef` | cef-rs 504★, tracks CEF (158, 2026-11-27); Tauri CEF runtime 3.0.0-alpha.7 (2026-11-06), app-tuned defaults (password prompts, remote debugging off) ([guide](https://v3.tauri.app/develop/cef)) | Rust buys nothing over CEF's C API for a browser shell; still CEF underneath. wry = WKWebView/WebKitGTK (not Chromium, no extensions/Widevine) | As CEF + alpha |
| Servo / Verso / Ladybird | Servo 0.8.0 (2026-11-07) embedding API, not browser-ready; Verso archived 2025-10; Ladybird first alpha 2026-11-23, own engine | Not Chromium: no extensions, no Widevine. Out of scope | n/a |

Overhead: Electron 45 idle on macOS 86 MiB across processes vs Tauri 59.5 MiB, first frame 326 ms
([Woliński, 2026-11-11](https://wolinski.com/blog/tauri-vs-electron-ipc-memory.html)). Koan already pays for Chromium, so
a web shell's marginal cost is about one renderer (+ Node for Electron): ~20-60 MiB (estimate, not measured).

### Precedent: web-tech shells on Chromium (Vivaldi, Edge, Brave, Opera) and Firefox's loop

| Browser | Shell tech | Perf evidence | Iteration loop |
| --- | --- | --- | --- |
| Vivaldi | Whole UI is React in an internal extension (`chrome-extension://mpognobbkildjkofajifpdfhcoklimli/`), DevTools via `vivaldi://inspect/#apps`. 6.2 "Portal Windows": one document per profile, windows are React portals; took "several years"; window open 37% faster than 6.1 ([Vivaldi, 2023-08-30](https://vivaldi.com/blog/vivaldi-on-desktop-6-2)) | Tab open 400-500 ms vs ~16 ms in Chrome (HN anecdote, [2021-06-09](https://news.ycombinator.com/item?id=27449748), UNVERIFIED); forum mods: UI "will always suffer from some lag" ([forum](https://forum.vivaldi.net/topic/73879/vivaldi-slow-and-laggy), undated) | UI ships as plain `bundle.js` + `window.html` in `resources/vivaldi`; users mod with `custom.js` + restart, no Chromium build. Internal hot reload UNVERIFIED. Rebase: days to build, weeks to stabilise; they follow only the 8-week Extended Stable ([Yngve, 2022-07-06](https://yngve.vivaldi.net/sooo-you-say-you-want-to-maintain-a-chromium-fork)) |
| Edge | 50-100 WebUIs, 2/3 React; "used React in probably one of the worst ways possible" ([The New Stack, 2024-10-11](https://thenewstack.io/how-microsoft-edge-is-replacing-react-with-web-components)). "WebUI 2.0" = markup-first web components, small bundles | Browser Essentials 42% faster (76% on low-end), Favorites 40% ([Edge blog, 2024-05-28](https://blogs.windows.com/msedgedev/2024/05/28/an-even-faster-microsoft-edge)); 14 more surfaces 40% faster ([2025-02-18](https://blogs.windows.com/msedgedev/2025/02/18/more-edge-features-get-a-performance-boost)); feature UIs first paint < 300 ms ([2025-07-07](https://blogs.windows.com/msedgedev/2025/07/07/microsoft-edge-sets-a-new-standard-for-speed-and-responsiveness)) | Tab strip/omnibox native (UNVERIFIED, no statement) |
| Brave | React for NTP, wallet, rewards, Leo, shields; sidebar and top chrome native | n/a | Storybook dev server for React UI; otherwise `pnpm run build` (hours first time). Fork: 1,584 patches + 1,982 `chromium_src` overrides (brave-core master, 2026-12-04) |
| Opera | Native C++ since Opera 15; Opera One added a UI compositor thread ([2023-04-25](https://blogs.opera.com/desktop/2023/04/opera-one-multithreaded-compositor)); settings being rewritten in React (flag `#opera-one-react-settings`, Opera 137, [2026-09](https://blogs.opera.com/desktop/2026/09/opera-137-developer)) | n/a | n/a |
| Chrome | Webium / Initial WebUI, Lit (section above). Earlier: WebUI tab strip, touch mode only (Canary 81, 2020), removed 2026-04-24 (`4e272219dc`) | Needed prewarmed dedicated renderer, sync in-memory resources, skipped GPU-channel round trip, no extensions in that renderer, compositor deadline sync | **`load_webui_from_disk = true` (GN) + `--load-webui-from-disk`**: edit TS/CSS, rebuild only `<target>:build_ts`, refresh the page; no relink, no relaunch; `build_webui_watcher.js` automates it. Experimental; "requires a local checkout and build": file paths are baked into the grit resource maps ([webui_in_chrome.md](https://chromium.googlesource.com/chromium/src/+/main/docs/webui/webui_in_chrome.md), updated 2026-12-03; `ui/webui/webui_features.gni`) |
| Firefox / Zen | Front end is HTML/JS/CSS on Gecko | n/a | **Artifact builds**: download prebuilt C++, `mach build faster` rebuilds only JS/CSS ([docs](https://firefox-source-docs.mozilla.org/contributing/build/artifact_builds.html)); "a minute or two" ([erahm, 2016-12-29](https://erahm.org/2016/12/29/firefox-compile-times-on-windows-are-horrible)). Zen: `surfer build --ui`. Chromium has no equivalent; Google RBE for outsiders is invite-only and has no Mac pool ([mac_build_instructions.md](https://chromium.googlesource.com/chromium/src/+/main/docs/mac_build_instructions.md)) |

Lesson: web shells iterate fast and look the same on Mac and Linux; the perf risk is real but comes from heavy
frameworks and big bundles (Vivaldi, early Edge), not from WebUI as such. Edge fixed it with lean web components;
Chrome is solving the hard part (same-frame paint, prewarm, crash recovery) for Lit top chrome.

## Options

Loop numbers for Koan: a C++ change = CI incremental ~44 min to a `.dmg` (measured); "reload" = a shell-only change
picked up by a running Koan in seconds (estimate, based on Vite HMR / `--load-webui-from-disk` behaviour, not measured
in Koan). Line and patch figures are estimates from the path classification above.

| | A. WebUI top chrome (Webium-style, whole window) | B. Thin C++ core + narrow API | C. Separate-process native shell (OWL/Arc) or CEF/Electron | D. Hybrid: native frame + WebUI panels (Initial-WebUI style) | E. Extension shell on near-stock browser |
| --- | --- | --- | --- | --- | --- |
| What it is | One Lit/TS WebUI document per window draws all chrome; tabs embedded via SurfaceEmbed; layout (sidebar, split, Glance card, compact overlay) is CSS | Not a shell by itself: the Mojo interface A/D/C need. Core owns state and native services, shell owns pixels | Shell is its own app (Swift, or Electron/CEF) driving Chromium over IPC or an embedding API | Views `BrowserView` keeps frame, content area, split and Glance placement; sidebar, URL bar dropdown/palette, settings, welcome are WebUI `WebView`s | Shell as a (component) extension: side panel, NTP, popups, commands |
| Needs a Chromium build | Mojo API change, new native capability, frame/gesture work | Only when the API changes | OWL: host API change. CEF/Electron: never for shell, but Koan's non-UI patches (agent control, containers) then live in a CEF/Electron fork | Any layout change of content vs panels, new panel, API change | Private API additions only |
| Reload-only | Everything visual incl. layout, animation, Glance, split chrome | (as A/D) | All shell UI (Swift rebuild = seconds-minutes) | Panel contents | Extension UI (reload extension) |
| Perf (expected) | +1 renderer for the shell (~20-60 MiB, estimate); clicks on chrome take renderer hop; Chrome built prewarm, same-frame paint, crash recovery for this. SurfaceEmbed input/latency to tab content UNVERIFIED: measure | n/a | OWL: native-fast UI, Chromium boots async. Electron +Node; CEF ~same as Chromium | Same renderer cost; z-order over web content needs separate widgets per overlay | Side panel = extension renderer; no control of layout |
| Upstream cost | Tracks an experimental upstream (Webium churn each milestone) but drops most Views hooks; UI patches (~150) mostly go, a few to install the WebUI window | Lower: API is Koan-owned | OWL: maintain own host embedding layer (Atlas: funded team, Mac only). Electron/CEF: their release lag (Electron 3 milestones; CEF ~2 weeks, skips odd milestones) | Views hooks stay for frame/layout (maybe 60-80 of the ~150) | Lowest patch count, but product ceiling |
| Koan code replaced | ~88k Views lines → TS shell + small C++ API (size UNVERIFIED; Webium's `browser.mojom` is ~140 lines for basic chrome) | | All 88k + much of `//chrome` UI (prompts, autofill, extension UI) rebuilt | Roughly half of the Views code (panels); layout/frame code stays C++ | |
| Agent control | Unchanged: tabs stay `WebContents` in `TabStripModel` (`WebUIBrowserWindow` implements `BrowserWindow`), filtered CDP via `DevToolsAgentHost` as today; agent policy already refuses WebUI frames, so the shell is out of agents' reach. Indicator/pill become shell UI fed by Mojo. Bonus: e2e tests can drive the shell over CDP instead of UI DevTools | same | OWL: agent path rebuilt (Atlas sent agent input straight to renderer). Electron/CEF: CDP per tab works; Koan's approval/containers model must be re-implemented on their APIs | Unchanged | `chrome.debugger` only; can't be Koan's approval UI |
| Platforms | Mac + Linux same code; `webui_browser_window_mac.mm` exists upstream | | OWL: Mac only (`CALayerHost` private API), Linux unsolved publicly | Mac + Linux | Mac + Linux |
| Main risk | Bet on unshipped upstream; perf of tab drag, 1000 tabs, idle repaint; Google may abandon it | API design churn early | Rebuild all of Chrome's UI; two shells for two OSes; both precedents retired | Keeps the slow loop for the layout-heavy features (Glance, split, compact) that change most | Cannot hide native tab strip/toolbar or own layout (see E) |

### B in detail: what the core API must cover

Upstream already started it (`components/browser_apis`: tab strip, tab drag, bookmarks, browser controls). Koan adds
its own `koan.mojom` on top; it must not be a second state store (state stays in `TabStripModel`, tab groups, prefs,
`koan_session_data`).

| Area | Calls / events the shell needs | Where it lives today |
| --- | --- | --- |
| Tabs | list/observe (title, favicon, audio, loading, discarded, agent-controlled), activate, close, move, pin, group, mute, discard; context menu model | `tab_strip` API upstream; Koan tab menu hook (`koan_tab_menu.h`) |
| Spaces, Essentials, folders | create/rename/reorder/switch Space (tab group + Koan data), Essentials (pinned tabs) per profile, folder tree | `koan_spaces*`, `koan_pinned*`, `koan_folder*`, session data |
| Windows | new/close, minimize/maximize/fullscreen, traffic-light inset, focus/active state, compact mode state | Webium `PageHandler`; `koan_lights_geometry` |
| Content placement | tab view rects (single, split 2-4, Glance card over a tab), corner radius, z-order of shell overlays above content | Webium: CSS + SurfaceEmbed; D: C++ `MultiContentsView` |
| URL bar / palette | `AutocompleteController` start/stop/results (Koan's rows, actions), command registry list + run, fuzzy score | `components/omnibox` + Koan patches; `koan_command_registry` |
| Drag | tab drag within shell (HTML), out to new window / other window (native, `tab_drag` API), files/links in | upstream `tab_drag` |
| Input | accelerators (Koan shortcut table, Zen collisions), trackpad swipe between Spaces, scroll capture, haptics | `koan_shortcut_table`, `koan_space_swipe`, `koan_haptics_mac.mm` (stay native, exposed as events) |
| Menus, dialogs | native context menus from models, permission prompts, extension popups, downloads bubble | stay upstream/native |
| Look | theme/Space colours, glass/vibrancy region rects (native `NSVisualEffectView` behind transparent WebUI) | `koan_glass*`, colour mixer |
| Agent control | agents connected, paused, waiting, take-over requests; Stop | `src/browser/agent` (stays core) |
| Library, settings, welcome, importer | history/downloads queries, prefs read/write, import runs | existing WebUI handlers |

### E in detail: why an extension shell is not enough (checked 2026-12-05)

- Side panel minimum 360 px content, no width API; narrower is Won't Fix ([crbug 40926440](https://issues.chromium.org/issues/40926440), closed 2026-11-03; `side_panel_entry.h`). Zen-style 56 px rail or 240 px sidebar impossible.
- Side panel side is a user setting (extension can only read `getLayout()`), Chrome's header always shown, `open()` needs a user gesture ([sidePanel API](https://developer.chrome.com/docs/extensions/reference/api/sidePanel), 2026-10-29).
- No API to hide the tab strip/toolbar, own content layout, window frame, compact mode or a Glance overlay; omnibox API is keyword-only; ≤ 4 suggested shortcuts, some never overridable ([commands](https://developer.chrome.com/docs/extensions/reference/api/commands)).
- Stock Chrome now has vertical tabs (pref `vertical_tabs.enabled`, 56 px collapsed / 126-400 px expanded) and split view with extension API (`tabs.createSplit`, Chrome 155+) ([tabs API](https://developer.chrome.com/docs/extensions/reference/api/tabs), 2026-11-09).
- Arc-like extensions (Leap, Volet, Spaces Plus) fake Spaces with collapsed tab groups; the 360 px floor is their top complaint (incl. [helium#673](https://github.com/imputnet/helium/issues/673)).
- Useful leftovers: a component extension with a fixed manifest `key` keeps its private APIs when loaded unpacked (`--load-extension` works in unbranded builds), so it is a valid dev-loop trick; Vivaldi's UI is exactly this (an internal extension) taken to the whole window.

## WebUI cost and dev loop, measured upstream

Numbers from Chromium commit messages (no public blog numbers found); `chromium/chromium` commits by short sha.

| Measure | Value | Source |
| --- | --- | --- |
| WebUI renderer init | "can easily spend > 500ms to initialize"; Chrome added surface sync + paint holding so the window never shows a blank toolbar | `98d27c8ab0` (2026-05-14) |
| Gap, window first paint → WebUI reload button first paint | ~21 ms (with prewarm) | `1dced5d5e7` (2025-11-05) |
| Toolbar bundle | 950 KB minified → 599 KB + 358 KB lazy: window first paint P50 −9.5 ms, button FCP −8.5 ms (Linux, N=90) | `6927442ac0` (2026-11-05) |
| Shared top-chrome renderer memory | malloc 39.8 → 34.3 MB when backgrounded | `d92899cd0d` (2026-10-12) |
| V8 code cache for NTP | load −32 ms (−13.9%) Linux, −19 ms Mac M1 | `f1d384fe40` (2026-11-25) |
| Input latency of WebUI chrome controls | none published | UNVERIFIED |
| C++ per surface (excl. tests) | Reading list panel 997 C++ / 896 TS; Tab Search 2.4k / 3.7k; WebUI toolbar ~11k (incl. 3.4k Views host) / 14.8k; Webium prototype 5.3k / 2.8k; shared top-chrome framework 3.8k | line counts at `75868bbd50` (2026-12-04) |

Dev loop pieces upstream:

- `load_webui_from_disk = true` + `optimize_webui = false` (GN) and `--load-webui-from-disk`: the data source reads
  `<exe dir>/<resource path>` (Mac: relative to the bundle) instead of the `.pak`; edit, `build_ts`, refresh
  (`content/browser/webui/web_ui_data_source_impl.cc`). Needs `build_webui()` + `SetupWebUIDataSource`. Koan's pages use
  neither (C++ string constants), so they get nothing from it today.
- No dev-server proxy upstream. `WebUIDataSource::SetRequestFilter` can serve bytes from anywhere, so a Koan debug
  filter could read a folder or proxy `http://localhost:5173` (CSP override needed; UNVERIFIED, no upstream example).
- An `http://` page can never get WebUI Mojo bindings (`RenderFrameHostImpl::AllowBindings`), so the shell must be
  served *as* `chrome://`, whatever the bytes' origin.
- DevTools on top-chrome WebUI is blocked unless `kDebugTopChromeWebUI` (`top_chrome_webui_profile_impl.cc`);
  `--disable-crash-on-webui-js-error` exists.

## Can a prebuilt Koan core + locally developed shell give a minutes loop on a Mac with no checkout?

Yes, for shell-only changes; it is the Firefox artifact-build / Atlas model. What it takes:

1. Core artifact = the existing nightly `.dmg` (CI already builds it; incremental ~44 min). It ships the Koan mojom's
   generated TS bindings (as `chrome://resources/koan/*.js` + `.d.ts` in a sidecar tarball) and a **dev source switch**
   (`--koan-shell-source=<folder | http://localhost:port>`), implemented once as a `SetRequestFilter` on the shell's data
   source. Not `--load-webui-from-disk`: that wants Chromium's `build_ts` and out-dir layout.
2. Shell repo dir (e.g. `shell/`, TS + Lit, Vite or esbuild, Node only): `pnpm dev`, Koan with the switch, edit → reload
   or HMR in seconds. Shell DevTools via `kDebugTopChromeWebUI` turned on in the switch.
3. Faster still: run shell components in an ordinary browser tab against a mocked Koan API (Storybook-style, as Brave
   does for React UI) and test with Playwright; the real Koan only for integration.
4. Release: CI bundles the shell into the `.pak` (or Koan's embed step) so release builds never read from disk.
5. Version lock: shell declares the core build (mojom hash) it needs; a mojom change is the only thing that sends
   shell work back into the 44 min loop.

Open question for the maintainer: ship the dev switch in every build (simple, one binary; a local attacker who can
pass flags already owns the profile) or only in a dev variant (a second out dir = a second full CI build).

## Recommendation

**D now, converging on A: a Lit WebUI shell over a thin Koan core API, following upstream Webium + `browser_apis`.**

- Core (C++, CI-built, changes rarely): Chromium/Helium + Koan's non-UI code (agent control, containers, importer,
  updates, remote, window sync), Koan state on Chromium models, `koan.mojom` shell API (table in B), native-only pieces
  (window frame/traffic lights, vibrancy behind a transparent WebUI, trackpad swipes, haptics, native menus/prompts).
- Shell (TS/Lit, reload loop): sidebar, tabs, Spaces, Essentials, folders, URL bar dropdown + palette, Glance chrome,
  split headers, compact mode, settings, welcome, library, agent indicator.
- Start with whole-window Webium (A) as the target, because Koan's most-changed features are layout (Glance card over
  content, split, compact overlay) and only A makes layout CSS; keep D (Views frame + WebUI panels) as the fallback if
  the spike's numbers are bad.
- Lit, not React: Chrome's tooling (`build_webui`, code cache, Lit components in `cr_elements`) and Edge's WebUI 2.0
  result both point to small web-component bundles; Vivaldi and early Edge show what heavy React costs.
- Not C (Atlas/Arc model): Mac-only display path, rebuild of all Chrome UI, funded teams, both retired. Not Electron
  (no passwords/sync/full extensions, DRM via castLabs, 3 milestones behind). CEF/Rust adds a second fork for
  agent control and containers. Not E (360 px side panel floor, can't hide native strip).

Spike before deciding (one CI build): enable `kWebium` on the Koan pin (M158 has it), add the dev source switch, and
measure on the Mac against today's build: cold start to first paint, memory, idle CPU (today 11%), click and keystroke
latency in the shell, scroll/input latency into SurfaceEmbed'd tabs, tab drag between windows, 1000 tabs, Glance
overlay above a tab, agent control unchanged.

## Risks

| Risk | Why | Mitigation |
| --- | --- | --- |
| Upstream abandons or reshapes Webium | Experimental, off by default, ~410 commits since 2025-07; `guest_contents` README says not for production (SurfaceEmbed is the default path now) | Own the mojom; treat Webium as reference code to copy, not a dependency; fallback D |
| Perf vs native | >500 ms renderer init, +~35-40 MB renderer, renderer hop on every chrome click; Chrome needed prewarm, surface sync, crash recovery | Copy Chrome's prewarm/paint-holding; Lit, small bundles, code cache; spike numbers gate the choice |
| Mac feel | Vibrancy, traffic lights, swipes, haptics, native drag out | Keep those native in the core, expose as events/rects |
| API churn early | Every API gap is a 44 min trip | Design the mojom per feature during the rethink; mock API for shell-only dev |
| Security | `chrome://` shell has privileged Mojo; a dev source switch loads arbitrary bytes into it | Switch gated (see open question); agent policy already denies WebUI frames |
| Rebase | Webium code moves each milestone | Fewer Views hooks (~150 UI-path patches mostly gone) offsets it; non-UI ~178 patches unaffected (Helium decision) |
