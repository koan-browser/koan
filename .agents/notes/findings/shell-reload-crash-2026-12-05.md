---
name: shell-reload-crash-2026-12-05
description: What happens when the Webium shell reloads or its renderer dies, on the clean M159 base, and what Koan does about it
---

# Shell reload and crash (2026-12-05)

Native Linux, Wayland, clean M159 base, shell from `--koan-shell-source`. Driven over CDP on the `browser_ui` target.

| Case | Before | Now |
| --- | --- | --- |
| Reload the shell (`Page.reload`, twice in a row) | Works: tabs, active page and tab switching come back. The container's "a reload crashes the browser" did not reproduce | Same |
| `location.reload()` in the shell's own document (Ctrl+R in its DevTools), 2026-12-06 | Segfault in `WebUIBrowserUI`'s constructor: the load reaches `WebUIBrowserWebContentsDelegate::OpenURLFromTab`, which hands it to `Browser::OpenURL`, which loads chrome://webui-browser in the active *tab*, whose WebContents has no window | Shell reloads in place, tabs come back |
| chrome://webui-browser typed in a tab (or `Page.navigate` there), 2026-12-06 | Same segfault | Blank tab, browser alive |
| Shell renderer killed (`kill -9`, as the OOM killer would) | Window stays blank: nothing reloads the shell. Then the browser crashes as tabs detach (below) | Shell reloads within a second, all tabs and the active page come back; three kills in a row each recovered |

- Recovery: `src/browser/koan_shell_recovery.cc`, a `WebContentsObserver` on the shell, attached from
  `WebUIBrowserUI`'s constructor (existing patch, 2 lines). On an abnormal `PrimaryMainFrameRenderProcessGone` it
  reloads the shell in a posted task. The first 3 crashes in a row reload at once; each later one waits twice as long
  (2 s, 4 s, ... up to 60 s), so a shell that crashes on load doesn't spin but is never given up on; 30 s up since
  the last reload ends the run (#836; until then it stopped for good after 3 crashes in 30 s, leaving a blank
  window). It also ends a tab drag the shell started: on Aura by releasing the window's capture, on the Mac by
  taking and dropping a `remote_cocoa::CocoaMouseCapture`, which upstream's `MacInputAdapter` hears as a lost
  capture (`koan_shell_recovery_mac.mm`). It relies on the shell being a view of the core's state
  (`shell/AGENTS.md`). A shell-side cause it guards against: `getGuestIdForTabId` for a tab that has gone is a bad
  Mojo message that kills the shell's renderer, so `content_region.ts` makes a webview only for tabs its tree still
  has. A pending delayed reload is skipped when the shell is no longer crashed (`WebContents::IsCrashed()`). The tab
  strip tells the page card of every tab in a group or split moved in from another window (one
  `onCollectionCreated` with the tabs inside, no `onTabsCreated`) and of every tab in one moved out (one closed
  node); without that, those tabs were unknown and showed nothing. Such a split is reported before its tabs, so
  `addTab` draws the active tab's split when its other tab arrives. e2e: `scripts/e2e/shell_crash_recovery.mjs`.
- Self-reload and the tab case (2026-12-06): `koan::OpenShellURLInShell()` loads a current-tab chrome://webui-browser
  URL from the shell into the shell; `WebUIBrowserUIConfig::CreateWebUIController` gives any WebContents that isn't a
  window's shell `koan::CreateInertShellController()` (no chrome.send, no Mojo), so the page is blank instead of a
  null `WebUIBrowserWindow` crashing the browser. Both in `koan_shell_recovery.cc`; REBASE row "The shell reloading
  itself". Evidence: `.tmp/fixes2/bug3-before.log` (stack), `bug3-after-reload.png`.
- Upstream bug 1: when the shell (the Surface Embed embedder) dies, its tabs detach, and
  `PerformanceManagerTabHelper::OnFrameVisibilityChanged` sets viewport intersection on a main frame that no longer
  has an embedder in the graph; `FrameNodeImpl` answers with `mojo::ReportBadMessage` outside any Mojo message, a
  `DCHECK` and in release a null dereference. Fixed upstream after M159 branched (`c12550916750`, crbug 584370933);
  backported unchanged as `patches/components/performance_manager/performance_manager_tab_helper.cc.patch` (row in
  `docs/REBASE.md`). Drop it at the milestone that has it.
- Upstream bug 2: a tab drag starts on mousedown in the shell (`startDrag`) and holds the window's mouse capture. If
  the shell dies mid-drag, the session's drop target is gone and the next native mouse move hits
  `CHECK(target_id) "Source window must have a registered drop target"` in `TabDragSession::ShouldTearOff`. Seen once
  (a CDP press leaves the drag open, since CDP's release never reaches Aura). Koan now releases the window's capture
  when the shell dies, which upstream's Aura input adapter turns into a cancelled session. Not confirmed: CDP can't
  produce the native mouse move that triggers it, and a move queued before the session is destroyed (a posted task)
  could still reach the `CHECK`. If it shows up again, report it upstream; the real fix is the session ending when its
  drop target goes. macOS uses another input adapter; check there when the Mac build exists.
- `Page.crash` over CDP is no way to test this in a dev build: the renderer hits a `NOTREACHED`, then a seccomp
  violation in its crash handler, and hangs instead of exiting.
- Session saving: every crash above also paused session saving for good, since Webium never shows Chromium's crash
  bubble, the only thing that resumes it. Fixed by restoring after a crash without asking
  ([decision](../decisions/2026-12-05-always-restore-tabs.md)).
