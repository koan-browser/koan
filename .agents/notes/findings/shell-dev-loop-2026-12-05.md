---
name: shell-dev-loop-2026-12-05
description: First run of the Webium shell dev loop on M159 Linux in a container; what worked and what blocked it
---

# Shell dev loop, first run (2026-12-05)

Koan for Linux, Chromium 159.0.8154.59, built in an x86-64 container under Rosetta on an M4 Pro
(`scripts/linux-dev/`). Webium on by default, shell served with `--koan-shell-source`.

| What | Result |
| --- | --- |
| First full build | About 4.5 h for ~89k steps at 12 jobs (3-11 steps/s; Blink slowest). One transient compiler crash under Rosetta (`exit=-1`); re-running the same command passed in 1.6 s |
| Koan C++ change | Seconds (one file plus relink). A one-line patch to `content/browser/webui/web_ui_data_source_impl.h` rebuilt 9 steps in 25 s |
| Shell change | `pnpm build` about 1 s, then restart Koan (15-20 s in the container) |
| Shell reload in place | Crashed the browser in the container; on the native machine a reload works ([shell-reload-crash](shell-reload-crash-2026-12-05.md)) |

Found on the way:

- Chromium serves trusted WebUI files inside the renderer from the resource bundle at startup
  (`kWebUIInProcessResourceLoading`, content-internal, and `kWebUIInProcessResourceLoadingV2`), which bypasses a
  data source's request filter. Fixed with two one-line content patches: a source with a filter isn't served
  in-process (`HasRequestFilter()`). Chromium's own `--load-webui-from-disk` sidesteps the same thing by turning
  in-process loading off.
- Webium's URL bar does nothing on M159 (stub location bar upstream).
- The container needs `CAP_SYS_NICE`, or a DCHECK build crashes in `Process::SetPriority`.
- `pkill -f` patterns match the shell running them; use exact names (`pkill -x`).
- Docker Hub was unreachable from this network; the base image comes from public.ecr.aws.

Next: make the shell survive a reload or crash (also a principle in `shell/AGENTS.md`), then the URL bar.

## Zen/Arc layout, same day

The dev container now runs a real XFCE desktop streamed with Selkies (LinuxServer webtop image, port 3000); the build
volumes carried over, so the switch cost no rebuild ("no work to do").

- Layout: sidebar (nav, window buttons, URL pill, vertical tab rows, toolbar) and the page as a rounded card; compact
  mode slides the sidebar off and peeks it from the left edge. All shell CSS/TS, motion tokens in `motion.css`.
- Frameless window on Linux: upstream Webium drops the system frame only on ChromeOS. Two patches: Linux too, and a
  frame view that draws nothing and resizes from the edges (`src/browser/koan_frameless_frame_view.cc`).
- URL bar: Webium already wires the New Tab Page's `RealboxHandler`, so clicking and typing worked. Ctrl+L didn't: the
  stub location bar's `FocusLocation()` was `NOTIMPLEMENTED()`, and then keys still went to the tab, because
  SurfaceEmbed leaves page focus on the embedded page when the `<embed>` loses focus (upstream TODO
  crbug.com/508638062). Fixed with a public `SurfaceEmbedConnector::ClearFocus()` called on blur.
- The suggestions are drawn in a separate menu-type window; XFCE's compositor must be on, or its transparent margin
  is grey.
- The dev switch now serves new `.js` modules too (not just files the binary has), except `strings.m.js`, which the
  data source generates.
