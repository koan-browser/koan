# Restore the last session by default

> Date: 2026-10-19 · Status: accepted · Decided by: maintainer

New profiles start with "Continue where you left off" (`SessionStartupPref::LAST`).

Why: Spaces, pinned tabs and folders must survive a restart, as in Zen.

Consequence / code: `koan::kRestoreLastSessionByDefault` in `src/common/koan_branding.h`, `patches/chrome/browser/prefs/session_startup_pref.cc.patch`. Related: [session-restore](../features/session-restore.md), [spaces](../features/spaces.md).
