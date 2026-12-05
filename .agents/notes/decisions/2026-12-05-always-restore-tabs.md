# Koan always reopens the user's tabs: on restart and after a crash, without asking

> Date: 2026-12-05 · Status: accepted · Decided by: owner

A normal restart reopens the last session ("Continue where you left off" is the default On startup choice; Settings can
still change it). After a crash Koan restores the last session at once, with no "Restore pages?" bubble.

Why: losing someone's tabs ends the product. On the Webium base it was worse than Chromium's default: after any crash
Chromium pauses session saving until the user answers the crash bubble, and Webium never shows that bubble
(`TODO(webium)` in `session_crashed_bubble_view.cc`: it needs a `BrowserView`). Saving never resumed, so the next exit
was again "crashed" and every later session was lost too. Arc and Zen restore silently, and so did the old Koan build.
The owner picked this over a shell-drawn restore prompt and over Chromium's default.

Consequence / code: `src/browser/koan_session_defaults.{h,cc}`; hooks in `chrome/browser/prefs/session_startup_pref.cc`
(`GetDefaultStartupType`) and `chrome/browser/ui/startup/infobar_utils.cc` (where the bubble would show: take a
`CrashedLock`, call `SessionRestore::RestoreSessionAfterCrash`, release the lock, as the bubble's Restore button does,
so saving resumes once the restore completes); BUILD.gn deps in both directories. Risk accepted: upstream skips
restore after a crash to avoid a crash loop; Koan has no guard yet, so a page that crashes the browser process on
restore would crash it on every start. Tested on Linux: crash, crash again, clean quit, each time every tab came back
([finding](../findings/shell-reload-crash-2026-12-05.md)).
