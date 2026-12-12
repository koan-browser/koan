# With several profiles, a start reopens their windows; the profile picker is not shown first

> Date: 2026-12-10 · Status: agent decision, owner to review · Decided by: agent, on issue
> [#864](https://github.com/koan-browser/koan/issues/864)

- **A start with two or more profiles reopens the windows of every profile that was open at quit, each with its
  tabs**, as a start with one profile does. Chromium instead shows its profile picker ("Who's using Koan?") and no
  window: its "Show on startup" (`profile.show_picker_on_startup` in Local State) is on by default, and
  `ProfilePicker::GetStartupMode()` shows the picker whenever there is more than one profile and that pref is on.
  Koan makes the pref's default off (`koan::SetLocalStatePrefDefaults`); with it off, `StartupBrowserCreator` opens
  each profile in `profile.last_active_profiles` and each restores its session
  ([always restore](2026-12-05-always-restore-tabs.md)). If no window was open at quit, the last used profile opens.
- **The picker stays reachable and the choice stays the user's.** It opens from the Profile menu's "Manage Koan
  profiles" (and the app menu's), and ticking its "Show on startup" brings it back at every start. The
  `ProfilePickerOnStartupAvailability` policy still wins (forced or disabled). Only the default changes: a
  user who ticked or unticked the box keeps that choice; a user who never touched it no longer sees the picker.
- **The picker, when it shows, is moved wholly onto a screen the user can see**
  (`koan::MoveOntoVisibleScreen`, from `ProfilePickerView::Init`). On the Mac it was placed at x = -1302 on the only
  (1470 pt) screen, so a start showed no window at all. On macOS, `ShownScreens()` filters `NSScreen.screens` by
  `CGGetActiveDisplayList`: this excludes sleeping or inactive displays that `ScreenMac` keeps (a hypothesis for #864
  that only a Mac run with an external display unplugged can confirm; it does not cover a phantom or virtual display
  that macOS still reports as active).
- **Its logo is Koan's**: `scripts/branding.py` now copies `branding/logo.svg` over Chromium's
  `product_logo.svg` and `product_logo_animation.svg` (`IDR_PRODUCT_LOGO_SVG`), which the picker and Chromium's
  other sign-in, intro and search engine choice pages show. The wording already said Koan.

Why: Koan is the browser left open all day, and a restart must bring back what was open
([session-restore](../features/session-restore.md)). With SSH remote profiles
([#826](https://github.com/koan-browser/koan/pull/826)) a second profile becomes normal, so the picker would become
the start screen for most users: one more click before any window, and, on the Mac case above, no window at all.
Zen and Arc open the last windows too; Chrome's picker exists for shared computers (people, not contexts), which
is not what a Koan profile is for. Reversible by one line (the default) if the owner prefers Chromium's behaviour.

Consequence / code: `src/browser/koan_session_defaults.{h,cc}` (`SetLocalStatePrefDefaults`), patch
`chrome/browser/prefs/browser_prefs.cc` (end of `RegisterLocalState`) + `chrome/browser/prefs/BUILD.gn`;
`src/browser/koan_window_placement*.{h,cc,mm}`, patch `chrome/browser/ui/views/profiles/profile_picker_view.cc` +
its `BUILD.gn`; `scripts/branding.py`; test `scripts/e2e/startup_profiles.mjs`, `koan_window_placement_unittests`.
Feature note: [session-restore](../features/session-restore.md).
