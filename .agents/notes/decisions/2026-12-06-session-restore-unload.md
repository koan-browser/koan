# Session restore, unloading and closing unused tabs on the new base: upstream's policies, no Koan features on top

> Date: 2026-12-06 · Status: agent decision, owner to review · Decided by: agent, on roadmap stage 4 ("Session restore,
> tab auto-close, unload")

- **Restore: Chromium's, unchanged.** Every window, group, pin, history and compact state comes back through
  `SessionService`/`SessionRestore` with no Koan session data of its own (the old build's per-feature extra data and
  restore hook tables are not ported). Why: it already restores everything Koan has (measured,
  [finding](../findings/session-restore-2026-12-06.md)); the old build's own layer is where its session losses came
  from (#676, #681, #670).
- **Background loading after a restore: upstream's policy, not "on demand".** `BackgroundTabLoadingPolicy` loads at
  most 20 background tabs, most recent first, only while memory allows. The old build patched it to load none. Why:
  it costs no patch, the 20 tabs most likely to be visited next are ready, and the cost is bounded (1201 tabs: 1.8 GB).
  If the owner wants Zen's restore-on-demand, it is the same one-line patch the old build had.
- **The shell gives a webview only to tabs that hold a page and the active tab.** Not a product choice but the fix
  that makes the two above true in Webium (it loaded every restored tab, and showed discarded tabs as a sad face).
- **Memory Saver stays off by default** (Chromium's default; Settings > Performance turns it on). The old build turned
  it on. Why: lazy restore already bounds memory after a restart; a discard loses page state the user notices (form
  text, a web app's place) and reloads on return; turning it on needs a local-state pref hook Koan doesn't have yet.
  Revisit with real 1000-tab days: if memory grows unbounded through visited tabs, turn it on (balanced).
- **No "Unload tab" command.** Memory Saver, `chrome://discards` and closing a pinned tab (which unloads it) cover the
  need; a menu item is a permanent piece of surface for a power-user knob. Easy to add later (`DiscardTab(EXTERNAL)`,
  as pinned close does).
- **Closing unused tabs after N hours: dropped for now.** The old build's version (off by default) needed its own
  closed-tab list, a per-window timer, a first-run notice and a long list of exceptions
  ([design](../upstream/tab-auto-close.md)). Its memory reason is covered by lazy restore and Memory Saver; its
  clutter reason (Arc's archive) is a product feature that needs the Library and a design in the new shell first.
  [#482](https://github.com/koan-browser/koan/issues/482) stays the place for it.
- **Unloaded rows look like loaded ones**, except pinned rows (greyed: "back home"). Why: after a restore nearly every
  tab is unloaded, and greying them all says nothing the user can act on.

Open for the owner: Memory Saver on by default or not; restore on demand (0 background loads) or upstream's 20.

Consequence / code: `src/browser/koan_shell_events.{h,cc}` ("koan-tab-pages"), `shell/src/content_region.ts`,
`src/browser/koan_pinned_tabs.cc` (`AddUnloadedTab`), [session-restore](../features/session-restore.md),
[pinned-tabs](../features/pinned-tabs.md).
