# Mac steps: the Library's window keeps one frame on the right (#733)

Follows #729 / #730 and #734's first try (`Synchronize()`, which fixed grows but not shrinks). A build with the PR, a
throwaway profile with four Spaces, a few history pages and one download, and `anim.html` (a CSS animation, a rAF square
and a looping video) for the busy-page runs. `.mm` changed: `koan_library_mouse_mac.mm` (the PR's Mac compile covers it).

What changed: with the tabs on the right, the Library's child NSWindow is now 95% of the browser window wide from the
moment it opens, and a section switch only changes its layer's clip. The window lets the mouse through wherever the panel
doesn't show (`ignoresMouseEvents`, set from the pointer's position on each mouse move).

Measure as in #730 (https://github.com/koan-browser/koan/pull/730#issuecomment-7379988802): a 60 fps recording of the Koan
window only (ScreenCaptureKit), a `CGWindowList` poll (~2 ms) of the Library's child-NSWindow frame, and per frame the side
column's position (template match of the Downloads button), the panel's edge on the bottom row, and whether the panel is
there at all.

| # | Do | Expect |
|---|---|---|
| 1 | Tabs on the right, plain page. Open the Library; switch History → Spaces → Downloads → Spaces → History, twice per run, three runs (24 switches: 12 grows, 12 shrinks) | The Library's NSWindow frame changes **0 times** over all switches (it is about 95% of the window wide, right edge at the window's). **0 bad frames**: in every frame the side column is at its rest place, the panel is present, and its edge moves monotonically within a switch. Check the frames around the end of each shrink (the ~300 ms ease's last frames) and the start of each grow, where the bad frames were. |
| 2 | Step 1 with `anim.html` playing in the page (8 switches at least) | 0 bad frames: no frame without the panel on a grow, no panel at the far left on a shrink. |
| 3 | Tabs on the left (16 switches) | 0 bad frames, as before; the window's frame changes once per switch (width only, x at the window's left), as on #730. |
| 4 | Open and close the Library a few times on both sides, by the button, the key, and the two-finger swipe | Unchanged: the spring, the sidebar's fade/scale, nothing painted outside the panel's edge. On the right the window's frame is set once while hidden, before it shows. |
| 5 | Tabs on the right, Library at rest on Downloads (418 pt) and on Spaces with 2 Spaces (narrower than 95%). Real input: click a link and select text in the page 4 pt left of the panel's edge, scroll the page there with the touchpad and a wheel, hover a link there (cursor and hover style); then click a section tab, scroll the History list and hover a row 4 pt inside the panel | The page gets the click, selection, scroll, hover and cursor beside the panel, the panel inside it, with no lag when crossing the edge. A drag that starts in the page and ends over the panel (selecting text) stays the page's, and the reverse stays the panel's. |
| 6 | Tabs on the right, Library open: move the pointer from the page onto the panel quickly and click at once, ten times | Each click lands in the panel. |
| 7 | Tabs on the right, Library open, Koan in the background (another app in front): click the page beside the panel, then the panel | The first click brings Koan to the front (it may not reach the page); after that, clicks beside the panel reach the page. A click on the panel never reaches the page under it. |
| 8 | Reduced motion on (System Settings > Accessibility > Display), tabs on the right: switch to and from Spaces | The width snaps, 0 window frame changes, no bad frame. |
| 9 | While switching, watch the rest of the window (a video playing in the page, the sidebar's hover) | No visible hitch: a switch now changes no window, so nothing waits. |
