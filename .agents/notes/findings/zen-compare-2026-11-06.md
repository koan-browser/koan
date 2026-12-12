# Koan vs Zen side by side (issue #178), 2026-11-06

Captured on the user's MacBook Air (M4, 1470 x 956 pt, notch, Retina 2x) with the user away, build loop on hold.
Images, frame sheets and the raw measurements are in [`.agents/notes/screenshots/zen-mac/compare-2026-11-06/`](https://github.com/Chaitanya045/koan/tree/c6593d31481c0f789c0574d7a4d2376f98a40644/.agent/notes/screenshots/zen-mac/compare-2026-11-06) (a permalink: removed from the tree on 2026-11-20)
(all window-only captures of my own windows, downscaled; the two menu-bar crops are cut off left of x = 750 pt so no status items show).

## Setup, so the numbers can be trusted

| | Zen 1.24b | Koan (develop aa2ef917, `KoanCheck-c176g.app`) |
|---|---|---|
| Launch | `-no-remote -marionette -profile ~/work/koan-mac/tmp/zen-ref/profile2` (fresh, no import, welcome skipped by pref) | `open -na ... --args --user-data-dir=.../zen-ref/koan-profile --use-mock-keychain --no-first-run --start-maximized` (the extra `--start-maximized` had no effect: the window opened 1249 x 923) |
| Page | https://example.com (Zen renders the classic page; Koan gets a multilingual dark variant of the same domain, so page text differs) | |
| **Windowed** state | `WebDriver:MaximizeWindow` (zoomed): 1470 x 923 at (0, 33) | Option-click on the green button (zoom): 1470 x 923 at (0, 33), same size as Zen |
| **Full screen** state | **real click** on the green traffic light (`inFullscreen`, `sizemode=fullscreen`, `macOSNativeFullscreen`), left again by a real click on the green button revealed at the screen top | **real click** on the green traffic light; Koan reveals no traffic lights in full screen (item 3), so it was left with Ctrl+Cmd+F |
| Input | real HID pointer events and real key events to my own windows only (frontmost checked) | same |
| Load average (1 / 5 / 15 min) | before the windowed video 4.13 / 4.99 / 4.25 (after 3.65 / 4.86 / 4.22), before the full-screen video 2.09 / 3.58 / 3.80 | Koan windowed video 1.90 / 2.74 / 3.39 (after 1.85), Koan full-screen video 1.45 / 2.18 / 2.99 (after 1.41) |
| Not touched | Zen pid 932, the cmux window | the user's Koan (pid 1291, `user-profile`): **it was not running any more when I finished** (its profile was last written at 23:22, before I launched anything at 23:23); I only ever signalled my own pids 1703 (Zen) and 2137 (Koan) |

Timing method: `screencapture -v -V 8 -l<window>` (60 fps clock, only frames that change are stored) and, for Zen only, the exact in-process
`requestAnimationFrame` log of the sidebar/card geometry plus the `keydown` time. The video clock lags the in-process clock by about 0.155 s in
Zen (calibrated: DOM first movement 1806 ms vs first changed frame 1.967 s), so for Koan (no in-process clock) the **durations** are exact and the
absolute key-to-first-frame latency is only known to within about +-50 ms.

## 1. Compact mode, Cmd+S speed

Frames: `1-koan-windowed-cmdS-frames.png`, `1-zen-windowed-cmdS-frames.png`, `1-koan-fs-cmdS-frames.png`, `1-zen-fs-cmdS-frames.png`.

| | Koan | Zen | Difference |
|---|---|---|---|
| **ON** (docked -> compact), windowed | **No slide.** The new layout appears in a single frame (video t = 1.317-1.350 s, 3 frames = 50 ms at most): sidebar gone, page card full width, page text re-centred in the same frame | Slide: key -> first movement **21 ms** (DOM keydown 1785, first change 1806), settled at **121 ms** after the key. Card `x`: 230 -> 212.5 -> 126.7 -> 17.8 -> 9.7 -> 8.7 -> 8 (6 frames); sidebar `x`: 0 -> -17.5 -> -103 -> -212 -> -220 -> -221 -> -241 | Zen animates ~100 ms; Koan jumps |
| **OFF** (compact -> docked), windowed | key -> first change 20-70 ms; the sidebar **grows from a collapsed icon strip (~40 pt) to 230 pt over ~300 ms** (boundary 117 -> 156 -> 215 -> 245 -> 259 ... -> 296 between t = 4.05 and 4.35 s, 90 % at 4.18 s, ease-out); settled sidebar at 4.35 s; **the page content does not follow**: it stays at the compact-width layout for the whole slide and **snaps to the docked layout at 4.433 s (~85 ms after the sidebar stopped)** | key -> first movement **18 ms** (4430 -> 4448), settled **126 ms** after the key; card `x` 8 -> 97.5 -> 130 -> 152 -> 211 -> 224 -> 228 -> 229 -> 230 | Koan: ~380-430 ms to final layout and a visible content jump at the end; Zen: ~125 ms, content follows the card on every frame |
| ON, full screen | single frame at t = 1.317 s | key -> first movement **25 ms** (1306 -> 1331), settled **125 ms** (card `x` 0.1 at the end: edge to edge 1470) | same pattern |
| OFF, full screen | sidebar slides 57 -> 240 (video px) over t = 4.000-4.317 s (**~320 ms**, 99 % at 4.283 s); content stays compact-width until **4.417 s**, then snaps | key -> first movement **17 ms** (4085 -> 4102), settled **130 ms** | same pattern |
| What moves | the sidebar overlay only; the page card/content are re-laid out **once, at the end** (OFF) or **instantly** (ON) | sidebar translate **and** page card x/width on every frame (continuous resize), page text re-centres each frame | Zen resizes the page continuously during the slide |
| Frame drops / stutter | OFF animation frames 4.000, 4.050 (50 ms gap), 4.083, then every 16.7 ms to 4.35: **one 50 ms gap at the start** (2-3 dropped frames) then a smooth ease-out; the late 4.433 snap is a separate one-frame event | 6-8 frames per transition, all 16-20 ms apart, no gap | Koan has an initial hitch on OFF |
| Page content reflow/repaint | ON: reflow in one frame. OFF: reflow after the slide, ~100 ms later (the text block jumps by ~75 pt windowed and ~96 pt full screen) | text block re-centres progressively (e.g. 697 -> 688 -> 592 -> 586 over 3 frames windowed ON) | |

Also seen while recording Koan: in the first ~0.8 s of the Koan video the window repaints every frame (macOS recording indicator and the glass layer; not a Koan animation).

## 2. Sidebar URL bar, click on example.com (windowed)

Images: `2-zen-urlbar-before/after.png`, `2-koan-urlbar-before/after.png`.

| | Koan | Zen | Difference |
|---|---|---|---|
| Before: pill | 224 x 36 pt at (8, 46), globe icon + "example.com" | 216 x 38 pt at (7, 44), robot (Marionette) indicator + "example.com", site button on the right | similar |
| After click: where | a **separate dropdown window** under the pill, **235 x 135 pt at about (16, 41)** (the capture window is 268 x 178 incl. shadow at screen (-14, 59)); stays inside the sidebar width, does **not** float over the page | the pill **becomes a breakout panel 440 x 270 pt at (7, 40)**: wider than the sidebar (230), floats over the page; pill and results are one surface | Zen's is 440 pt wide (+205 pt) and 135 pt taller |
| Text shown | `https://example.com` (full URL, scheme, no trailing slash), all selected | `https://example.com/` (full URL with trailing slash), selected 0..20 | Koan drops the trailing slash |
| Rows | **"Ask Google about this page - example.com"** (search icon in a 32 pt square) and a round **"+"** button below it; no history/top sites | **4 top-site rows**, each 419 x 49 pt with a 24 x 24 favicon: Wikipedia, YouTube, Reddit, Add-ons for Firefox | Koan has no suggestion list |
| Icons | globe at left; **AI Mode** icon chip (sparkle + magnifier, ~24 pt circle) at the right of the input | site-identity icon (28 x 28) at left, no AI icon | Koan has an AI Mode chip |
| Esc | closes the dropdown | closes, pill back to "example.com" | |

## 3. Pointer at the very top of the window (y = 0-2), windowed and native full screen

Images: `3-*`. Traffic-light positions (window-relative): Koan red (19.8, 21.8) pt, green (65.8, 21.8); Zen (native) red 18.8, yellow 41.8, green 64.8, y 21.8 (dots 14 pt).

| State | Koan | Zen |
|---|---|---|
| Windowed, compact **off** | traffic lights visible always in the sidebar row; pointer at top changes nothing | same: lights visible, nothing changes |
| Windowed, compact **on**, idle | no sidebar, no lights; page card at y = 8 | no sidebar, **no lights** (button box `visibility: hidden`); page card y = 8 |
| Windowed, compact **on**, pointer at window top (y = 33-35) | **a top strip appears with the traffic lights at (19.8, 21.8) / (65.8, 21.8)** and **the page card moves down from y = 8 to y = 44 (a 36 pt layout shift)** | **nothing appears**, lights stay hidden, no layout change; moving to the top-left corner (x = 60) also nothing |
| Full screen, compact off, pointer at window top (y = 34, just under the notch strip) | nothing | nothing |
| Full screen, compact off or on, pointer at the **screen** top (y = 0-1, menu bar reveals) | the menu bar appears and **no traffic lights or titlebar overlay at all** (the region under it is the page or the sidebar header) | the menu bar appears and a **native title strip with traffic lights** (red at (15.8, 15.8) pt, yellow disabled grey, green at (61.8, 15.8) pt) slides in under it, ~32 pt tall and full width, over the sidebar (sidebar not moved); identical with compact on |
| Consequence | in full screen Koan has no green button to click, so full screen has to be left with Ctrl+Cmd+F or the View menu | the green button is reachable at (62, 49) screen pt |

## 4. Cmd+T overlay and Search Tabs (Shift+Cmd+A)

Images: `4-*`.

| | Koan | Zen | Difference |
|---|---|---|---|
| Overlay box (windowed, empty input) | **750 x 62 pt**, x 360-1110.5, **top 287 pt** (border), bottom 349 | **750 x 62 pt** for the input row; with the results it is **750 x 279.6 pt** at x 360, **top 295.5 pt** | same width and x; Koan's top is 8.5 pt higher, Zen's box is 217.6 pt taller because of the top-site list |
| Full screen | same box, **15 pt lower** than windowed (top 302, text row 327-338) in both compact states | identical to windowed (top 295.5) in both compact states | Koan shifts by the fullscreen toolbar inset |
| Magnifier icon | **11.5 x 11 pt** (x 371-382.5, y 312-323); **11 pt** from the box's left edge; **15.5 pt** from the icon to the text (text x 398) | **13.5 x 13.5 pt** (x 409-422.5, y 319-332.5); **19.5 pt** from the icon to the text (text x 442); **49 pt** from the box edge, because the Marionette robot indicator sits first (15.5 pt icon at x 379-394.5, i.e. 19 pt padding); without it the magnifier would be at about 19 pt | Zen's icon is 2 pt larger and the text sits 4 pt further right; left padding Koan 11 pt vs Zen 19 pt |
| Input text | "Search..." placeholder at x 398-468, ~13 pt cap-to-descender | "Search..." at x 442, input font 16.5 px, input element 647 x 38 at (441.4, 307) | |
| Rows / chips | **one chip: "AI Mode"** (sparkle-magnifier icon 12 pt at x 1025-1037 + label x 1043.5-1093.5, ends 17 pt before the box's right edge); no rows, no top sites | **no chips, no AI Mode.** 4 rows: Wikipedia (wikipedia.org), YouTube (youtube.com), Reddit (reddit.com), Add-ons for Firefox (addons.mozilla.org); each 728.8 x 49 pt at x 370.6 with a 24 x 24 favicon at x 378.6; a divider under the input | Koan has an AI Mode entry and no top sites; Zen the reverse |
| **Shift+Cmd+A** | **no tab search**: it opens the same sidebar dropdown as clicking the URL bar (full URL selected, "Ask Google about this page" row, "+" button, **AI Mode chip with label**); in full screen + compact the dropdown floats centred (794 x 178 window at (338, 313)); with the sidebar docked it is the 268 x 178 popup at (-14, 59) | **"Search Tabs" mode** (`searchMode.source` = 4): the floating panel 750 x 62 with the tab-search indicator; 0 rows because only one tab is open; **no AI Mode** | Koan's shortcut does not do tab search; AI Mode appears in both Koan surfaces |

## What to fix in Koan (summary for #178)

1. **Cmd+S speed:** ON is a hard jump, OFF takes ~300 ms with a 50 ms hitch and then the page snaps ~100 ms later; Zen is 120-130 ms with the page following the card each frame.
2. **Sidebar URL bar:** Zen's click opens a 440 x 270 breakout over the page with 4 top sites; Koan opens a 235 x 135 dropdown inside the sidebar with an "Ask Google" row, a "+" button and an AI chip; the URL text differs by the trailing slash.
3. **Top edge:** Koan's compact mode shows the traffic lights in a strip that pushes the page down 36 pt when the pointer touches the top; Zen shows nothing. In full screen Koan has no traffic lights at all; Zen reveals the native title strip at the screen top.
4. **Cmd+T overlay:** both 750 pt wide; Koan 8.5 pt higher, smaller magnifier (11.5 vs 13.5 pt), 11 pt vs 19 pt left padding, and an **AI Mode** chip that Zen does not have; Zen lists 4 top sites. Shift+Cmd+A does not search tabs in Koan.

Raw data (not committed): `~/work/koan/.cache/zen-ref/raw/cmp/` (videos, full-resolution captures, `zen-cmdS-dom.json`, `zen-fs-cmdS-dom.json`, `zen-urlbar.json`, `zen-cmdT-*.json`).
