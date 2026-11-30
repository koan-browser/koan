# Performance and power

What Koan does to stay lighter than Zen without looking any different, why,
and what Zen does instead. Each choice is a Chromium mechanism Koan turns on
or a default it changes, or a fix in Koan's own views. They are all backed by
a measurement below or by the upstream code that implements them.

Koan ships for macOS on Apple Silicon (#51). Everything here is
platform-neutral Chromium or Views code, so it applies on the Mac as it does
on Linux, where the agents build and test. The numbers below come from the
Linux dev build (`out/Koan`: component build, DCHECKs on), so only
comparisons within it mean anything; the Mac measurements still to be done
are listed at the end.

## Defaults

| What | Koan | Chromium | Zen (1.23.3b) |
|---|---|---|---|
| Memory Saver | On (balanced: a tab hidden for 4 h is discarded until opened) | Off | No time-based unloading. Firefox unloads tabs only under memory pressure (`browser.tabs.unloadOnLowMemory`: off in the Linux build checked here; Firefox turns it on for macOS and Windows, not verified on Zen's Mac build). Zen's settings list `zen.tab-unloader.timeout-minutes` (10), but nothing reads it any more. |
| Energy saver | Chromium's default: on a MacBook, below 20 % battery | Same | None (Firefox has no energy saver) |
| Freeze background tabs | On: all but the 5 most recently used, never pinned tabs or tabs that played audio | Only CPU-heavy tabs, with energy saver on | None; Firefox throttles background timers |
| Restored background tabs | Load when first opened | 4 to 20 load at startup | Load when first opened (`browser.sessionstore.restore_on_demand`, pinned tabs too) |
| Background timer throttling | Chromium's (1 wake-up/s, then 1/min after 5 min hidden) | Same | Firefox's budget-based throttling |
| Hardware video decoding | Chromium's (VideoToolbox on macOS) | Same | On (VideoToolbox on macOS) |

### Memory Saver

Chromium's Memory Saver discards a tab that has been hidden for 4 hours
(balanced setting; 2 h with "maximum", 6 h with "moderate") and reloads it
when you open it again. Tabs in other Spaces are hidden tabs, so a Space you
haven't visited in a while gives its memory back. Pinned tabs (Koan's
Essentials), tabs that play audio, capture, have notification permission,
show a form you've typed into or update their title in the background, and
sites on the "always keep active" list are never discarded. Change it in
Settings > Performance.

Implementation: `koan::prefs::RegisterLocalStatePrefDefaults()` changes the
default of `performance_tuning.high_efficiency_mode.state` (a hook in
`chrome/browser/prefs/browser_prefs.cc`). A value set in Settings wins.

### Energy saver: Chromium's default

Energy saver caps frame rates, throttles background work harder and freezes
CPU-heavy background tabs (outright, without infinite-tabs freezing's 5 s
each minute; never pinned tabs or tabs that played audio in the last hour,
see below). On a Mac with a battery, Chromium turns it on below 20 %
battery, and Settings > Performance > Energy saver lets you change that to
"when unplugged" or turn it off. Koan keeps that default: "when unplugged"
would cap animations at 30 fps whenever the MacBook is on battery, which
changes how Koan looks and feels, and Zen has no energy saver at all.

Chromium shows that energy saver is on with a leaf button in the toolbar.
Koan's default layout (single toolbar) keeps that toolbar out of the
window, so there is no sign of it there (it shows in the multiple-toolbars
layout). A sidebar indicator is a follow-up.

(On the Linux test machine energy saver never turns on: Chromium has no
battery level provider there, and Settings hides the section.)

### Freezing background tabs

Chromium's `InfiniteTabsFreezing` freezes background tabs beyond the 5 most
recently used. A frozen tab runs nothing, not even its workers; it runs for
5 s each minute to catch up (notifications, connections). There is no grace
period: a tab you left a moment ago is unfrozen only because it is among the
5 most recently used (upstream ignores "recently visible" for this kind of
freezing).

Never frozen:
- pinned tabs (Koan's Essentials), e.g. a chat app without notification
  permission;
- tabs that played audio in the last hour, so a paused player still
  answers media keys (upstream only protects audio for 5 minutes). Exactly:
  the protection starts when the tab first makes a sound, lasts while it
  plays and for 1 hour after the sound stops, and ends early when the tab
  loads a new document (another page, or a reload); same-document
  navigation, such as a music site moving to the next track, keeps it.
  Showing the tab doesn't change it;
- tabs that capture, use WebRTC, USB/Bluetooth/HID/serial devices, hold Web
  Locks or IndexedDB locks, have notification permission or are loading;
- sites on Settings > Performance > "Always keep these sites active" (the
  same list exempts them from Memory Saver; upstream
  `kFreezingFollowsDiscardOptOut`).

The first two are Koan's: upstream has no such exemptions. They are a hook in
`freezing_policy.cc`: two `CannotFreezeReason`s that block infinite-tabs
freezing and energy saver's freezing alike (only the freezing that pages
vote for themselves ignores them).

Upstream also discards a frozen tab whose memory grows by more than 100 MB,
whatever the Memory Saver setting. Koan turns that off
(`kDiscardFrozenBrowsingInstancesWithGrowingPMF`), so Memory Saver remains
the one switch for discarding tabs, and with it the once-a-minute memory
measurement that only fed it (`kMemoryMeasurementInFreezingPolicy`). The
once-a-minute CPU measurement stays: energy saver's freezing needs it.

Freezing is an upstream experiment, off by default in Chromium; Koan turns
it on (`koan_feature_overrides.cc`). Users turn it off in Koan's settings
(Settings, Tab Management > Performance > "Freeze background
tabs"), which sets Chromium's own `performance_tuning.tab_freezing.enabled`
(local state; the `BackgroundTabFreezingEnabled` enterprise policy can
manage it, and the row is then greyed out, "Set by your organization").
The switch only covers infinite-tabs freezing; energy saver's freezing
follows energy saver. `chrome://flags/#koan-freeze-background-tabs` removes the
feature altogether. Zen has nothing like it: Firefox only throttles
background timers.

### Restoring tabs on demand

After a restart (Koan restores the last session, like Zen) or when you
reopen a closed window, only the tab you see loads; the others load when you
first open them. Chromium loads at least 4 and up to 20 background tabs at
startup (`BackgroundTabLoadingPolicy`). Zen, like Firefox, restores on
demand. Feature `KoanRestoreTabsOnDemand` (`chrome://flags/#koan-restore-tabs-on-demand`),
hook in `background_tab_loading_policy.cc`.

This also covers Spaces: tabs in a Space you don't open after a restart
don't load (tested in `scripts/e2e/power.mjs`).

## Koan's own views

Koan's UI is native Views, so the questions are: does it paint, lay out or
wake up when nothing changes, and do its animations run on the compositor.

- **No polling timers.** The compact-mode toolbar, the window-button strip
  (single toolbar) and a sidebar opened with ⌘⌥S used to check the
  pointer every 100 ms for as long as they were out, including while the
  pointer rested on them. They now watch pointer events while they are out
  and hide 400 ms after the pointer leaves, with a one-shot timer. (Only
  while a menu from the revealed toolbar is open does Koan look again every
  400 ms, because closing a menu sends the window no event.) Measured for a
  ⌘⌥S peek that hides by itself: 1 Koan task in 6 s (the one-shot
  hide timer); the 100 ms timer meant about 34 for the same peek (3 s grace
  plus the 400 ms delay; computed from the old code, not measured). The idle rows below
  don't measure this: the old timers also stopped once everything was
  hidden. The case the change matters most for, a pointer resting on the
  revealed toolbar, can't be produced off-screen (the headless platform
  never moves the real cursor).
- **The hidden toolbar doesn't paint.** In single toolbar (the default)
  and compact mode the toolbar is slid out of the window, but it was still
  repainted on every URL, title and load change (the location bar 40 times
  in 10 s on a page that changes its title 4 times a second). Its layer is
  now hidden while it is out of the window, so the compositor skips it; the
  views stay visible, so ⌘L still focuses the omnibox.
- **Compositor animations only.** Every Koan animation is a layer opacity
  or transform animation run by the compositor: the compact toolbar slide,
  the floating URL bar fade, the window buttons' fade, Glance's scale and
  fade. None of them repaints or lays out views per frame. The compact
  sidebar's slide is upstream's vertical tab strip expand-on-hover
  animation, which animates the strip's width: it lays out and repaints the
  strip (Koan's URL pill and Space switcher included) every frame, about
  320 paints for one peek in and out. Making it a transform would mean
  replacing upstream's animation; left as is.

## Many tabs in one Space (#674)

Koan's sidebar must not do more work per tab event as the tabs grow. With
1000 to 5000 tabs in one Space, Create Space, Clear, tab switches, session
restore and quit used to freeze the browser for seconds to minutes, because
Koan's code looked at every tab, often by index (`GetTabAtIndex(i)` walks a
Space's tabs, so such a loop is quadratic), on every tab change:

- **The Space's layout** (`SpaceGroupRows`, run for each tab view on each
  layout) looked up the Clear and New Tab rows among the group's children
  for every child, and parsed the New Tab page's URL for every child
  (`IsEmptyTab()`). The rows are now found once per layout, and the URL is
  parsed once.
- **The Clear row** was recomputed on every tab change, title changes
  included, with three index lookups per tab. It is now one pass over the
  tabs, once per task, and only when a tab's empty, pinned or audible state
  changed (a busy page's title changes cost nothing).
- **A tab becoming or leaving the empty tab** invalidated the layout of
  every view in the sidebar, and each invalidation laid out the whole tab
  strip again: Create Space took 269 s at 1000 tabs on Linux. Only that
  tab's view is invalidated now.
- **Bulk changes** (Clear, Delete Space, Unload Space, closing many tabs or
  a window, quitting, restoring a session) closed or added tabs one at a
  time, and upstream's tab strip lays itself out again after each one. They
  now run as a batch (`koan_tab_strip_batch.h`): the strip lays out once at
  the end. A batch of 16 tabs or more doesn't animate the closing tabs;
  smaller ones still do.
- **The Spaces' bookkeeping** after each change
  (`KoanWorkspaceController::Update()`: the loose-tab scan, the stored
  pinned tabs, the empty tab per Space, the Spaces' order) and the SSH
  tunnels' tab count walk the tabs once instead of by index.

`scripts/e2e/many_tabs.mjs` (`KOAN_MANY_TABS`, 1000 by default) opens the
tabs and fails when any of these is slow again. The numbers, before and
after, are in the pull request for #674.

## Measurements (dev build)

`scripts/perf/profile_ui.mjs` (run with `scripts/e2e/run.sh
scripts/perf/profile_ui.mjs`) traces the browser off-screen while it idles,
loads pages, toggles compact mode and runs busy background tabs, and prints
view paints and layouts by class, browser main-thread tasks by origin and
CPU time by process type. `scripts/e2e/power.mjs` checks the defaults and
behaviour above.

All numbers: dev build, off-screen (headless Ozone, software compositing),
8-core machine shared with other builds, so only the comparisons matter.

View paints (`View::OnPaint`) and layouts in the browser process, before
and after hiding the slid-away toolbar's layer:

| Scenario | Paints before → after | Layouts | Notes |
|---|---|---|---|
| Idle 10 s, static page, default layout | 0 → 0 | 0 | No Koan task ran. |
| Idle 10 s, compact mode | 0 → 0 | 0 | No Koan task ran. |
| Active tab changes its title 4×/s, 10 s | 200 → 164 | ~1900 | The hidden location bar painted 40 times; now 0. The rest are the tab (title) in the sidebar. |
| 5 page loads | 154 → 117 | ~2900 | The hidden toolbar, reload and avatar buttons repainted on each load; now 0. |
| Peek the compact sidebar (⌘⌥S) until it hides | 321 | ~1900 | Upstream's width animation (see above). |

Browser CPU for these varied between runs by 2× on the shared machine, so
it isn't reported; the paint counts repeated within a few paints across
runs.

Busy background tabs: 8 tabs, each with a dedicated worker doing 20 ms of
work every 100 ms (worker timers aren't throttled in the background), CPU
over 20 s starting 5 s after they opened:

| | Renderer CPU |
|---|---|
| Freezing off (`--disable-features=InfiniteTabsFreezing`, Chromium's default) | 32.1 s |
| Koan (freezing on) | 18.4 s |

In `scripts/e2e/power.mjs` (same tabs, 15 s), with freezing on 4 or 5 of
the 8 tabs paused for 7–18 s in three runs (from when they froze until the
test opened them); the others count among the 5 most recently used tabs,
which stay unfrozen. The test asserts at least 3, since at most 5 of the 8
can be among the most recently used. With freezing off no tab paused for
more than 0.8 s. A pinned busy tab, opened before the 8 and so the least
recently used, never paused for more than 200 ms (158–176 ms in four runs).

Energy saver (forced on, Koan's freeze switch off so only energy saver
freezes; `scripts/e2e/power.mjs`): a busy background tab froze within two
and a half minutes (paused 11 s when the test opened it), while a busy
pinned tab never paused for more than 0.25 s.

Reopening a closed window with 4 tabs (`scripts/e2e/power.mjs`): with
upstream's behaviour (`--disable-features=KoanRestoreTabsOnDemand`) all
four load again; with Koan's, only the active one does, and a background
tab loads when it is opened. The test also restarts Koan with a window of
3 tabs plus one in another Space: only the active tab loads.

## To measure on the Mac

The dev-build numbers above are Linux, software-composited and off-screen.
On the MacBook Air (M4), with the release build, Koan against Zen (and
Chrome for reference), the maintainer still has to measure:

- **Energy**: `sudo powermetrics --samplers cpu_power,gpu_power,tasks`
  and Activity Monitor's Energy Impact, idle with 10 tabs (some in other
  Spaces), during video playback, and while scrolling; on battery.
- **Speedometer 3**, **JetStream 2** and **MotionMark**.
- Startup and memory with N tabs restored (restore on demand shows here).
- Freezing: CPU of 8 busy background tabs with
  `--disable-features=InfiniteTabsFreezing` and without.
- Compact mode on macOS: the toolbar and a peeked sidebar hide again when the
  pointer leaves the window. On the Mac, Koan sees that through the window's
  mouse-exited event (`views::EventMonitor` uses an NSEvent local monitor);
  the Linux tests can't check it.
- The same, with an open Glance card: on macOS the card is a child window
  of its own, and the monitor only sees events for the browser window.
  Moving from a revealed toolbar or a peeked sidebar straight onto the card
  must still hide them (it relies on the browser window's mouse-exited
  event).
- Energy saver's freezing on battery: a busy pinned tab (Essential) and a
  paused player keep running below 20 %.
