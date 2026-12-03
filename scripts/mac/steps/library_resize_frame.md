# Mac steps: the Library's one window move per section switch (#733)

Follows #729 / #730. A build with the PR (`macos-build`), a throwaway profile with four Spaces, a few history pages and one
download. `.mm` changed: `koan_window_frame_sync_mac.mm` (only checked by eye on Linux; the PR's Mac compile covers it).

Measure as in #730 (https://github.com/koan-browser/koan/pull/730#issuecomment-7379988802): a 60 fps recording of the Koan
window only (ScreenCaptureKit), a `CGWindowList` poll (~2 ms) of the Library's child-NSWindow frame, and per frame the side
column's position (template match of the Downloads button) and the panel's edge on the bottom row.

| # | Do | Expect |
|---|---|---|
| 1 | Tabs on the right. Open the Library; switch History → Spaces → Downloads → Spaces → History, twice per run, three runs (24 switches) | The Library's NSWindow frame changes once per switch, as on #730's head (a grow at the start, a shrink at the end of the 300 ms ease). **0 bad frames**: in the frame where the window moves, the side column is at its rest place (never the old 418 pt panel at the new window's left edge), the panel is present in every frame, and its edge moves monotonically. |
| 2 | The same with the tabs on the left (16 switches) | 0 bad frames, as before. |
| 3 | Open and close the Library a few times on both sides | Unchanged: the spring, the sidebar's fade/scale, nothing painted outside the panel's edge. |
| 4 | Reduced motion on (System Settings > Accessibility > Display), tabs on the right: switch to and from Spaces | The width snaps, with no stale frame at the move. |
| 5 | Tabs on the right, Library at rest on Downloads and on Spaces: click the page 4 pt outside the panel's edge, then 4 pt inside | The page gets the first click, the panel the second. |
| 6 | While switching, watch the rest of the window (a video playing in the page, the sidebar's hover) | No visible hitch beyond a frame: the switch's one commit waits for the Library's frame (at most 500 ms, normally a frame or two). |
