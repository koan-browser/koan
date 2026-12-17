# Library

> Status: built on the new base (rethink/v1), Linux verified · Platforms: macOS, Linux · Updated: 2026-12-16
> Code: `shell/src/downloads/` (`download_activity.ts`, `download_indicator.{ts,html.ts,css}`, `downloads_button.{ts,html.ts,css}`), `shell/src/app.*` (footer button, spatial download indicator, "koan-downloads" listener), `src/browser/koan_downloads.{h,cc}`, `src/browser/koan_shell_events.{h,cc}` (`koanDownloadCommand`), `patches/chrome/browser/ui/webui_browser/webui_browser_window.cc.patch` (`ConfirmBrowserCloseWithPendingDownloads`)
> Related: [decision: history and downloads](../decisions/2026-12-06-library-downloads-history.md) (agent decision,
> owner to review), [sidebar-tabs](sidebar-tabs.md), [compact-mode](compact-mode.md), [shortcuts](shortcuts.md),
> [shell/AGENTS.md](../../../shell/AGENTS.md), [upstream audit 3 §3](../upstream/split-glance-library-media.md)

History and downloads are things a daily browser can't lack, and Chrome's own pages already do them well: search,
dates, grouping, dangerous-file decisions, clearing data. So Koan keeps Chrome's pages and keys for both and adds
only what Webium lacks: a way to see a download happen without opening a page. The old build's Library panel (its
own history, downloads and Spaces UI over the sidebar) is not rebuilt.

## What the user gets

- **History:** Ctrl+H opens `chrome://history` (search, by date, by group). Ctrl+Shift+Delete opens Chrome's
  clear-browsing-data dialog. Unchanged from Chrome.
- **All downloads:** Ctrl+J opens `chrome://downloads`. Unchanged; it is also where every held-back (dangerous,
  unverified) download is decided.
- **Downloads button**, in the sidebar footer before the bookmarks button. Hidden until there is a download from the
  last 24 hours (Chrome's bubble window, max 30). While anything downloads, a smooth `stroke-dashoffset` progress ring
  fills around it with an accent tint (spins a short arc when size is unknown); a started download triggers a kinetic
  drop on the glyph plus an accent halo pulse; a completed download (including fast <50 ms completions) fills the ring
  green, morphs the glyph into a green checkmark for 2.6 s, and emits a soft completion halo. A download held back for
  a decision puts a warning dot on it with a subtle warning pulse. Nothing ever opens the full list by itself.
- **Spatial download pill** (`koan-download-indicator`): appears automatically on live download activity without
  shifting the tab list or opening the full popover. Docked above the sidebar footer when the sidebar is visible (zero
  page overlap), and floats at the bottom corner on the sidebar's side when compact mode hides the sidebar (hidden in
  tab fullscreen and whenever the full downloads list is open). Shows a circular progress ring / completion check /
  warning / error well, filename, live status, sleek progress bar, and contextual 1-click actions (hover-swap Cancel
  during progress, Show in folder / Open on click when complete, Resume/Retry on failure, Review on warning).
  Auto-dismisses cleanly after completion/failure/warning (paused while hovered or focused); historical 24 h downloads
  never replay animations on startup or shell reload.
- **The list:** click the button (or Enter / Space on it): a card grows from the footer's corner, newest first, focus
  on the first row. Each row: icon by state, name, Chrome's own status text ("3.2 MB of 40 MB, 8 s left",
  "Failed - Network error", "Unverified download blocked"), a thin bar while running. Hover or focus shows the
  row's quick actions (pause / resume, cancel, show in folder, open), and the row's main button shows as a chip
  (Resume, Retry, Keep, Delete). Click a finished row: opens the file. A row that needs a decision shows Review,
  which opens `chrome://downloads`. "All downloads" in the header does the same.
- Keyboard: Up / Down / Home / End move between rows, Tab walks a row's buttons, Enter / Space on a row does its
  click, Esc closes and puts focus back on the button.
- Pause, cancel and resume show their result in the same frame; the core's next list confirms it.
- **Closing with downloads running** asks with Chrome's dialog ("Download is in progress / Exit Koan anyway? /
  Continue downloading / Exit"). Continue keeps the window and opens `chrome://downloads` (Chrome's behaviour).
- **Save As** is Chrome's: on Linux it asks through the xdg-desktop-portal file chooser (seen as the portal's
  `SaveFile` call; the portal's window itself couldn't be screenshotted).
- Idle: no animation while nothing downloads (the spinning ring only runs for a size-unknown download, and pauses
  while compact mode hides the sidebar); the core sends nothing while nothing changes. Reduced motion: no spin, no
  nudge, no slide.

## Tech

- **Model reused, not written:** `DownloadBubbleUpdateService` (per-profile keyed service, core not Views) picks
  which downloads and their order; `DownloadBubbleRowViewInfo` (`chrome/browser/ui/download`, not Views) gives each
  row's status, bar, quick actions and main button. Chrome's `DownloadToolbarUIController` only exists with a
  `BrowserView`, so in Webium nothing else listens; `GetDownloadBubbleUIController()` returns null there.
- `koan::WatchDownloads()` (`koan_downloads.cc`): `AllDownloadItemNotifier` on the profile (and the original profile
  for Incognito), posts one coalesced send per task, and sends `koan-downloads` only when the value changed.
  Payload shape is in `koan_downloads.h`.
- `RunCommand(id, command)` runs only commands the row offers now (as the bubble would): through `DownloadCommands`,
  except open (`OpenDownload()`), retry (`DownloadUrlParameters`, `DownloadSource::RETRY_FROM_BUBBLE`; the bubble
  does the same) and cancel (marks the row actioned-on). Never sets open-when-complete on a running download.
- Close-with-downloads: Webium's `ConfirmBrowserCloseWithPendingDownloads()` was `NOTIMPLEMENTED()` and never ran its
  callback, so a window with a running download could not close. The hook calls
  `koan::ConfirmCloseWithDownloads()` → Views' `DownloadInProgressDialogView::Show()`.
- "Exit" from the window's close button used to close the window but leave the process running, windowless, with
  downloads going on (fixed 2026-12-06). Webium closes the tabs synchronously inside the dialog's answer; that
  answer still holds `UnloadController`'s weak pointers, so `ClearUnloadState()` doesn't post the
  `ProcessPendingTabs()` that finishes the close, and Webium's second close request (from `TabStripEmpty()`) goes
  straight to the native close without calling `OnWindowClosing()` (BrowserView's does). The Browser was never
  destroyed. Koan's wrapper posts `UnloadController::OnWindowClosing()` after an Exit when the tab strip is empty
  and no delete is scheduled. Verified: Exit quits in ~2 s; Continue keeps the window and opens
  `chrome://downloads`.
- Shell: `download_activity.ts` (pure TS state machine, unit-tested via `shell/tools/test_download_activity.mjs`) diffs
  `koan-downloads` snapshots once in `app.ts` to drive both `koan-downloads-button` pulses and `koan-download-indicator`
  phases (`idle`, `downloading`, `completed`, `warning`, `failed`). `koan-download-indicator` mounts inside
  `#rootContainer` outside `#sidebar` so compact mode's sidebar transform never clips it. `koan-downloads-button` keeps
  only shell state (open, commands in flight, transient `done` beat). The card is a `popover="auto"`, placed above the
  button at the sidebar footer's left edge. Animations are compositor-only (`transform`, `opacity`, SVG
  `stroke-dashoffset`); reduced motion disables spins, drops, and halos. Icons `koan:download`, `koan:pause`,
  `koan:play`, `koan:check` live in `icons.html.ts`.
- REBASE row: "Closing a window with downloads asks first".

- **No "Sync history" card on `chrome://history`** (agent decision, owner to review, 2026-12-06): Chrome showed
  "See your history on other devices / Sync history" whenever no account syncs history, without checking that
  signing in is possible; Koan can't sign in to Google (disable-gaia), so it was a dead end. Turned off by
  configuration: `syncer::kUnoPhase2FollowUp` off in `koan_feature_overrides.cc` (it gates that card and Chrome's
  other later sign-in promos; no patch). Alternative for the owner: run without a sync service at all
  (`--disable-sync` semantics), which also hides it and saves the sync engine's startup work, but is a bigger call.

- The clear-browsing-data dialog's "Browsing history" line counts registrable domains
  (`HistoryDatabase::GetUniqueDomainsVisited()`), which skips IP addresses, `localhost` and `chrome://` pages. So
  after browsing only a local test server it reads "None" though `chrome://history` lists the visits; after
  example.com and iana.org it read "From iana.org + 1 site" (checked 2026-12-06). Upstream behaviour, not a bug.

## Known gaps

- Not verified on screen: open and show in folder (both hand off to the desktop: `platform_util`), Retry of a
  non-resumable failure (only Resume was seen), Incognito, the compact-mode pause, macOS.
- If deep scanning is ever turned on (Safe Browsing is off by default), the bubble's scan prompt path expects a
  bubble controller Webium doesn't have; such rows go to Review (`chrome://downloads`), but that path is untested.

## Before the rethink

The old build (Views shell, `develop`) had a Zen-style Library: a child widget sliding over the sidebar with
Downloads (search, filters, previews, retry, copy), Spaces (cards, themes, drag to reorder) and History (120 days,
per-Space-profile filter, clear by range, forget site), its own keys (Alt+Shift+L, Ctrl+Shift+Y), swipe to open,
and Zen's download fly-to-button animation; the partial download bubble was off by default. It was large (two hook
patches, ~10 source files, five e2e scripts) and had open bugs ([#733](https://github.com/koan-browser/koan/issues/733),
[#637](https://github.com/koan-browser/koan/issues/637)). Code and its full note:
[develop](https://github.com/koan-browser/koan/blob/develop/.agents/notes/features/library.md).

## Decisions

- 2026-12-06: Chrome's pages for history, downloads and clearing data; a footer button and small list from Chrome's
  bubble model; Chrome's close-with-downloads dialog through the Webium hook. [decision](../decisions/2026-12-06-library-downloads-history.md) (agent decision, owner to review)
- Before 2026-12-05 (old build): never set open-when-complete; held-back downloads go to Chrome's warning. Kept.
