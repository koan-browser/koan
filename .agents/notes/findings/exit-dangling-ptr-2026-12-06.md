---
name: exit-dangling-ptr-2026-12-06
description: Every quit of the dev build ended in a fatal dangling raw_ptr check in ~GlobalFeatures; cause was the pinned tabs controller's observation of GlobalBrowserCollection, fixed
---

# Fatal dangling `raw_ptr` at every quit (2026-12-06)

`out/Koan` (`dcheck_always_on`, Linux). Every exit (CDP `Browser.close`, the shell's Close button on the last window)
ended in `A freed allocation is still referenced by a dangling pointer at exit`, memory released in
`GlobalFeatures::~GlobalFeatures`, then `Check failed: !errors` in `CheckDanglingRawPtrBufferEmpty` (abort, signal 6).
Release builds don't check, but the pointer was real.

**Cause:** `PinnedTabsController` (`src/browser/koan_pinned_tabs.cc`) is a `base::NoDestructor` singleton holding a
`ScopedObservation<GlobalBrowserCollection>`. `GlobalBrowserCollection` is owned by `GlobalFeatures` and freed in
`~BrowserProcessImpl`; the never-destroyed observation kept its `raw_ptr` to it. `BrowserCollectionObserver` has no
"collection destroying" call, so the controller now also observes `ProfileManager` and drops both observations in
`OnProfileManagerDestroying()` (teardown destroys the profile manager after every window is gone, before
`GlobalFeatures`).

**Lesson:** a process-lifetime singleton (`NoDestructor`) must not keep an observation or `raw_ptr` on anything
`BrowserProcessImpl` destroys; drop it at a teardown hook (`OnProfileManagerDestroying`, app terminating).
`ublock`'s `ProfileWatcher` already did.

**Evidence:** before the fix, 1/1 quits aborted. After: 5 quits clean (3 via `Browser.close`, 2 via the shell's
Close button after a second window was closed the same way); tabs restored on the next start.

The earlier suspicion that `tabs_api::DropTarget` dangles when a window closes
([session restore finding](session-restore-2026-12-06.md)) did not reproduce: closing a non-last window printed no
dangling report, before or after the fix. The quit-while-dragging crash in `~TabDragSession` is separate and still
open.
