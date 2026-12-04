# Welcome

> Status: built (Linux gap: no shortcuts step) · Platforms: macOS, Linux · Updated: 2026-12-05
> Code: `src/browser/ui/views/koan_welcome.*`, `src/browser/ui/webui/koan_welcome_{ui,handler,host}.*`,
> `src/browser/ui/webui/resources/koan_welcome.{html,css,js}`, `src/browser/ui/webui/resources/welcome_icons/`,
> `src/browser/koan_welcome_state.*`, `src/browser/koan_welcome_shortcuts.*`,
> `patches/chrome/browser/ui/webui/chrome_web_ui_configs.cc.patch`,
> `patches/chrome/browser/search_engine_choice/search_engine_choice_dialog_service.cc.patch`,
> `patches/chrome/browser/ui/views/frame/browser_view.cc.patch`
> Related: [importer](importer.md), [themes-look](themes-look.md), [shortcuts](shortcuts.md), [settings](settings.md),
> [url-bar](url-bar.md), [upstream audit](../upstream/welcome.md), [Zen port plan (superseded)](../design/zen-onboarding-port.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Koan's optional first-run setup, `chrome://koan-welcome`, shown over the first window of a new user data directory. It
gets a Chrome or Zen user to a working Koan in a minute: shortcut set, one-click import, search engine. A deliberate
divergence from Zen's welcome (#181): Koan's own short setup in shadcn's look, not a port of Zen's screen.

## Product

- Shows once, on Chromium's first run only (new user data directory, not each new profile), in the first normal window
  of a regular profile. Marked seen as soon as it is on screen, before any choice: a crash mid-setup never brings it
  back (as Zen).
- Every step optional. **Skip setup** (top right) or Esc leaves at any point, from the page's first frame. Nothing
  applies until a step's Next (the import step's own Import button excepted, which imports right there).
- Always shadcn's look (Koan's shadcn tokens, Geist, Lucide icons), light or dark, whatever the browser's Look; no glass.
- Covers the whole window; the window keeps its size (Zen's 1200 x 720 lock dropped). Window buttons stay usable; the
  empty space around the card drags the window. Nothing else in the window draws over it or takes its keyboard.
- Never imports from the user's browsers without a click on **Import from <browser>**; "Start fresh" imports nothing.
- Search engine: Brave Search chosen by default. In choice-screen regions (EEA and others) the step *is* Chromium's
  choice screen: its list, its order, nothing preselected, and Next records the choice so Chromium never asks again.
  Chromium's own choice dialog waits while the setup is pending or showing, in every window.
- Engine logos are bundled: nothing fetched before the user chooses.
- Typed into a tab, `chrome://koan-welcome` shows nothing and changes nothing.
- The setup never waits on slow data (browser detection, a locked keyring): it shows what is ready and fills in later.

Left out vs Zen, on purpose: green video background, glass, Essentials page, "zen basics" folder, uBlock page (Koan ships
[ublock](ublock.md) built in), window size lock. Default-browser page shows only after an import.

## Flow

Steps (first run), with step dots:

| Step | What | Notes |
|---|---|---|
| Welcome | "The only browser you need" | |
| Shortcuts | per key, Zen's keys (default) or Chrome's: ⌘S, Inspect, Downloads, Private window, ⌥⌘← →, ⇧⌘D | macOS only; saved as user keys in Settings > Keyboard Shortcuts |
| Import | browsers found, last used first, with app icons; a Chromium-based one preselected ("All profiles" if several); **Import from <browser>** | waits "Quit <browser> to continue"; progress + summary; may end with one restart (#661). Detail: [importer](importer.md) |
| Default browser | **Make Koan the default** / **Not now** | only after an import, and only if Koan isn't default |
| Colours | "Your space, your colors.": Zen's theme picker over the card, edits the first Space | Zen look only (left out in shadcn, the default); Next/Back, no Skip |
| Search engine | Brave chosen, or the region's choice screen | left out when the import brought the source's settings |
| Done | "You're all set" / **Start browsing** | a bookmarks file or "Import from another browser…" opens Chromium's import dialog after close |

Other modes (same page, `KoanWelcomeMode`), entered from Settings > Look and Feel > **Switch to Koan** (#655):

- **Run setup again** (`kSetupAgain`): the first-run steps again.
- **Replace with <browser>'s data** (`kReplace`) / **Choose another browser…** (`kReplaceChoose`): confirmation,
  then a restart.
- After the replace's restart (`kReplaceImport`): import by itself, then "Koan is like new"; on failure **Restore my
  previous Koan data** / **Try again**.
- One-time card for profiles that switched before #642's parts landed, offering the rest of the old browser's data.

Platforms:

- macOS: window drag via AppKit (`StartNativeWindowMove`), edge tiling works; one keychain prompt for the import.
- Linux: no shortcuts step (#497); window drag through `Widget::RunMoveLoop`; keyring/KWallet for import keys.

To see it again: `--force-first-run` with a new `--user-data-dir`. `--no-first-run` skips it.

## Tech

Upstream decisions (W1-W32) live in [upstream/welcome.md](../upstream/welcome.md); first-run lockdown (DICE intro,
startup infobars) is #169's, recorded in `docs/REBASE.md` ("Chromium's first run and startup prompts").

- Gate: `KoanWelcome::ModeToShow()`: regular profile, `TYPE_NORMAL` window, no other window pending, and either
  `koan.import.replace_pending` (→ `kReplaceImport`) or `!koan.welcome_screen.seen && first_run::IsChromeFirstRun()`.
  Seen pref `prefs::kWelcomeScreenSeen` set in `Show()`.
- Host: `KoanWelcome` (owned by `KoanBrowserViewController`, `welcome()`) adds a `views::WebView` as the BrowserView's
  last child, never a child widget (macOS child NSWindow gets neither keyboard nor clicks). `KeepOnTop()` on
  `OnChildViewAdded/Reordered`; `OnDidChangeFocus` posts the keyboard back when a tab's page steals it; Esc accelerator
  in the window's focus manager as fallback.
- Page bridge: `KoanWelcomeHost` (WebContentsUserData, `koan_welcome_host.h`) carries callbacks (finish, skip, import,
  theme picker, window drag, page_ready) and the mode. No host → handler answers nothing (W7).
- `KoanWelcomeHandler` messages: `getWelcomeData`, `setShortcuts`, `import`, `startImport`, `cancelImport`,
  `getDefaultBrowser`, `setDefaultBrowser`, `setSearchEngine`, `replaceWith`, `cancelReplace`, `restorePrevious`,
  `showThemePicker`, `closeThemePicker`, `finish`, `skip`, `startWindowDrag`, `endWindowDrag`. Arguments validated
  against what the page was given (W26).
- Timeouts: `kWelcomeDataTimeout` 3 s (answer with what's ready; later data as `import-sources-changed` /
  `engines-changed` WebUI events, #493); `kLoadTimeout` 10 s in `koan_welcome.cc` (page never asks → Skip); `DidFailLoad`
  or renderer gone → Skip.
- Engines: Brave = `TemplateURLPrepopulateData::brave` (id 109); choice-screen region from
  `RegionalCapabilitiesService::IsInSearchEngineChoiceScreenRegion`, list from `GetChoiceScreenData()`, recorded with
  `ChoiceMadeLocation::kChoiceScreen`. Policy-set engine → empty list.
- Shortcuts: `koan::shortcuts::WelcomeRows()` / `SetWelcomeSide()` write `prefs::kShortcuts` overrides; no rows off Mac.
- Colours: `KoanThemeController::ThemePickerSize()` (empty in shadcn look / Space themes off / no Space) →
  `data.themePicker`; `ShowThemePickerForWelcome()` places the picker at the page's box in screen coords, inactive,
  follows window moves (`WidgetObserver`).
- Import: `ImporterList` + `koan::importer::OneClickImport` / `SourceQuitWaiter` (owned by [importer](importer.md)).
- Page: plain HTML/CSS/JS, embedded as C++ strings (`welcome_resources` action, `embed_resources.py`); served by
  `KoanWelcomeUIConfig` in `koan_welcome_ui.cc`. Context menu cancelled. Step list: `getSteps()` in `koan_welcome.js`.
- Settings entry: `koan_switch_handler.cc` → `KoanWelcome::ShowNow(mode)`.

Hook patches:

| Patch | Hooks |
|---|---|
| `chrome/browser/ui/webui/chrome_web_ui_configs.cc.patch` | registers `KoanWelcomeUIConfig` (shared with new tab page) |
| `chrome/browser/search_engine_choice/search_engine_choice_dialog_service.cc.patch` (+ `BUILD.gn.patch`) | `ComputeDialogConditions` returns `kSuppressedByOtherDialog` while `koan::IsWelcomePending()` |
| `chrome/browser/ui/views/frame/browser_view.cc.patch` | `NonClientHitTest` first asks `koan::IsWindowCoveredAt()` → `HTCLIENT` over the setup (hunk shared with quick window) |

Tests:

- Unit: `src/browser/koan_welcome_shortcuts_unittest.cc`.
- Browser: `src/test/browser/koan_welcome_browsertest.cc` (`NeverWaitsForTheDetection`, Linux).
- e2e: `scripts/e2e/welcome.mjs` (shadcn: no colours step), `welcome_input.mjs` (keyboard, Zen look colours step),
  `welcome_engine_icons.mjs`; flags files use `--koan-import-test-root` so no real browser is read.
- Mac steps: `scripts/mac/steps/welcome.md`. ZEN_PARITY row still says "Not tested on a Mac yet" (unverified whether
  current).

## Decisions

- 2026-11-02: first welcome was a Views port of Zen's (PR https://github.com/koan-browser/koan/pull/66, issue
  https://github.com/koan-browser/koan/issues/44); superseded.
- 2026-11-06: Koan's own optional shadcn setup, not a Zen port (user decision): https://github.com/koan-browser/koan/issues/181
- 2026-11-11: shipped as `chrome://koan-welcome` WebUI in a WebView over the window, Brave Search default, EEA choice
  screen inside the step, window not resized (https://github.com/koan-browser/koan/pull/174).
- 2026-11-11: headline "The only browser you need" (https://github.com/koan-browser/koan/pull/296).
- 2026-11-12: keyboard stays on the page while it shows (https://github.com/koan-browser/koan/pull/341); Tab wraps within
  the page (https://github.com/koan-browser/koan/pull/362).
- 2026-11-29: Zen's colours step, Koan's real theme picker over the card, Zen look only
  (https://github.com/koan-browser/koan/issues/591, https://github.com/koan-browser/koan/pull/592).
- 2026-11-30: every engine logo bundled, nothing fetched (https://github.com/koan-browser/koan/issues/632,
  https://github.com/koan-browser/koan/pull/633).
- 2026-12-01: one-click import on the import step, waits for the source to quit, default-browser offer after it, one
  restart to finish site data (https://github.com/koan-browser/koan/issues/648,
  https://github.com/koan-browser/koan/pull/663, https://github.com/koan-browser/koan/issues/661).
- 2026-12-02: the page doubles as Settings' "Run setup again" and replace flow (https://github.com/koan-browser/koan/issues/655,
  https://github.com/koan-browser/koan/pull/695).

## Open questions

- Linux skips the shortcuts step though Zen's keys replace Chrome's there too: https://github.com/koan-browser/koan/issues/497
- Floating URL bar opens over the welcome when first run starts on `about:blank`: https://github.com/koan-browser/koan/issues/665
