# One capture path for every tab: copy the drawn frame, scaled on the GPU

> Date: 2026-11-20 · Status: accepted · Decided by: owner

Every screenshot, on the agent's own tabs and the user's alike, goes through `Koan.captureScaled`: it copies the frame the compositor already drew, scaled on the GPU to the target size (`RenderWidgetHostView::CopyFromSurface` with an output size, as tab thumbnails do), and encodes the small bitmap on a worker thread. A hidden agent tab gets the lease's capturer and a fresh frame; if no surface comes within 1 s, an agent's own tab falls back to CDP with emulation (the answer says so), and a user's tab gets `Koan.noSurface`, never emulation. Secret-field masks are painted over the bitmap before encoding.

Why: CDP's clip and scale go through device emulation, which re-lays out and redraws the page at a new scale. The page can see that (devicePixelRatio, resize, media queries, srcset reloads) and a user's tab would flicker, so #409 had to give user tabs full device-pixel captures; and encoding a 2880×1800 PNG is slow.

Consequence / code: `src/browser/agent/koan_agent_capture.cc`, `src/browser/agent/koan_agent_screenshot_mask.cc`, `scripts/e2e/agent_capture_bench.mjs`. Related: https://github.com/koan-browser/koan/pull/410, [agent-control](../features/agent-control.md).
