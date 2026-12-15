---
name: verify-koan
description: Verify the Koan browser desktop shell, built-in settings, and user workflows by launching a headless isolated instance via Chrome DevTools Protocol, driving real UI controls and shortcuts, capturing screenshots and accessibility snapshots, and cleaning up without touching the user's running browser or profile.
---

# Verify Koan

Koan is a desktop Chromium browser with a Lit and TypeScript WebUI window shell at `chrome://webui-browser/` rendered around embedded tab pages. This skill launches an isolated headless Koan instance, checks its health, drives controls through real mouse and keyboard input over the Chrome DevTools Protocol, captures visual and accessibility proof, and cleans up the disposable instance without touching any existing user browser or profile.

Always read [features/README.md](features/README.md) first, then follow the matching feature recipe before running ad hoc commands.

## Launch

When testing changes inside `shell/src/`, rebuild the Linux shell output folder first so `--shell-source` serves current code.

```sh
(cd shell && pnpm build)
./.cursor/skills/verify-koan/scripts/control-koan.mjs launch \
  --shell-source "$PWD/shell/out" \
  --width 1280 --height 800 --screen-width 1920 --screen-height 1080 \
  --url "data:text/html,%3Ctitle%3EKoan%20Verify%3C/title%3E%3Ch1%3EKoan%3C/h1%3E"
```

When testing a full built binary with C++ changes in `src/browser/` or upstream patches in `patches/`, pass `--bin <path|flatpak>` (`--bin flatpak` forces the installed Flatpak `dev.koan.Koan` even when a matching local binary exists) or omit `--shell-source` when the built `chromium/src/out/Koan/chrome` matches `CHROMIUM_VERSION`.

```sh
./.cursor/skills/verify-koan/scripts/control-koan.mjs launch \
  --url "data:text/html,%3Ctitle%3EKoan%20Verify%3C/title%3E%3Ch1%3EKoan%3C/h1%3E"
```

Readiness rules enforced by `launch`:

- Chooses `chromium/src/out/Koan/chrome` or `chromium/src/out/Release/chrome` only when its `--version` milestone matches the first line of `CHROMIUM_VERSION`, and otherwise falls back to the installed Flatpak `dev.koan.Koan`.
- Allocates a free localhost DevTools port and a fresh profile directory under `.test-profiles/verify-<runId>`. Use `--screen-width` and `--screen-height` when testing maximized resize transitions (`--ozone-override-screen-size`).
- Mounts only `.test-profiles/verify-<runId>` read-write and `$PWD/shell/out` read-only inside Flatpak.
- Waits until `GET /json/version` answers, the `browser_ui` shell target exists, `webui-browser-app` has mounted `#sidebar` with non-zero width, and `stderr.log` shows no `--koan-shell-source` refusal.
- Prints JSON state containing `runId`, `pid`, `cdpPort`, `profileDir`, `logFile`, `evidenceDir`, and `browserVersion`.
- Never connects to a Koan instance started outside this verification run. Use `--cdp-port <port>` (for example over an SSH port forward to a remote isolated macOS test instance) to drive a dedicated external test port without reading `.test-profiles/verify-current.json`.

Important boundary for `--shell-source`: running an older released Flatpak with `--koan-shell-source="$PWD/shell/out"` proves shell HTML, CSS, and TypeScript changes live in Chromium. It does not load unbuilt C++ changes in `src/browser/` or Chromium patches in `patches/`. State that boundary explicitly in your verification report whenever a tested path spans both core and shell.

## Doctor

Run this read-only health check before driving features or whenever a step behaves unexpectedly.

```sh
./.cursor/skills/verify-koan/scripts/control-koan.mjs doctor
```

It exits `0` only when the spawned process is alive, `/json/version` answers, `webui-browser-app` has mounted `#sidebar`, and `stderr.log` contains no `--koan-shell-source` refusal when `--shell-source` is active.

## Drive

All interactive commands dispatch real input events through Chrome DevTools Protocol onto the isolated instance named in `.test-profiles/verify-current.json`.

Stable accessible handles are preferred over pixel coordinates. Use `--target shell` by default for browser chrome, `--target page` for web content, or `--target settings` for `chrome://settings`. Browser-level accelerators (`Ctrl+L`, `Ctrl+S`, `Ctrl+Shift+D`, `Ctrl+T`, `Ctrl+Shift+B`) must pass `--target page` so unhandled `rawKeyDown` events reach Chromium's browser accelerator handler, whereas shell-focused keys (`ArrowRight`, `Home`, `End`, and `Escape` inside `#addressBox`/`#bookmarksPanel`) use default `--target shell`.

```sh
./.cursor/skills/verify-koan/scripts/control-koan.mjs aria --out <evidenceDir>/tree.aria.txt
./.cursor/skills/verify-koan/scripts/control-koan.mjs click --label "Bookmarks" --role button
./.cursor/skills/verify-koan/scripts/control-koan.mjs click --label "Second Tab" --button middle
./.cursor/skills/verify-koan/scripts/control-koan.mjs dblclick --label "Resize sidebar"
./.cursor/skills/verify-koan/scripts/control-koan.mjs drag --label "Resize sidebar" --dx 100 --dy 0
./.cursor/skills/verify-koan/scripts/control-koan.mjs move --x 2 --y 300
./.cursor/skills/verify-koan/scripts/control-koan.mjs focus --label "Resize sidebar"
./.cursor/skills/verify-koan/scripts/control-koan.mjs key --key ArrowRight
./.cursor/skills/verify-koan/scripts/control-koan.mjs key --target page --key l --modifiers ctrl   # modifiers: alt,ctrl,control,meta,cmd,shift
./.cursor/skills/verify-koan/scripts/control-koan.mjs type --text "settings"
./.cursor/skills/verify-koan/scripts/control-koan.mjs open --url "chrome://settings/appearance"
./.cursor/skills/verify-koan/scripts/control-koan.mjs screenshot --out <evidenceDir>/shot.png
./.cursor/skills/verify-koan/scripts/control-koan.mjs wait --ms 450
./.cursor/skills/verify-koan/scripts/control-koan.mjs window-state
./.cursor/skills/verify-koan/scripts/control-koan.mjs window-state --set maximized --wait 600   # --set: normal|maximized|minimized|fullscreen
./.cursor/skills/verify-koan/scripts/control-koan.mjs --cdp-port 9445 doctor
./.cursor/skills/verify-koan/scripts/control-koan.mjs eval "document.querySelector('webui-browser-app').getBoundingClientRect().toJSON()"
```

Read-only `eval` checks inspect DOM attributes, computed bounds, or preferences without mutating application state. Never use internal state setters in place of clicking controls, dragging handles, or pressing keys.

## Evidence

Save every screenshot and accessibility snapshot under the `evidenceDir` path printed by `launch`, which defaults to `.tmp/verify-koan/<runId>/`. Both `.tmp/` and `.test-profiles/` are gitignored.

Proof standards for every verified feature:

- Drive the user entry point documented in the feature map, not internal listeners or test-only hooks.
- Capture both accessibility tree output with `aria --out` and visual PNGs with `screenshot --out`.
- Inspect every captured PNG directly with `read_file` before declaring a visual change clean.
- Confirm side effects where persistence applies, such as checking an updated accessible value, re-opening a panel, or reading back settings state.
- Report unmet preconditions honestly instead of weakening a journey.

## Cleanup

Always tear down the launched instance after verification finishes or after any failed run.

```sh
./.cursor/skills/verify-koan/scripts/control-koan.mjs cleanup
```

`cleanup` closes only the launched instance through `Browser.close`, terminates only its own process group if needed, deletes `.test-profiles/verify-<runId>` and `.test-profiles/verify-current.json`, and preserves `evidenceDir` intact. Never run `pkill` or `flatpak kill`, because either command could close the user's running browser.

After `cleanup`, verify two facts: `cleanup` printed `"pidAlive": false` and `"runDirRemoved": true`, and every proof file still exists inside `evidenceDir`.

## Helpers

Two helpers ship with this skill:

- [control-koan.mjs](scripts/control-koan.mjs) runs `launch`, `doctor`, `open`, `aria`, `click` (supports `--label`, `--id`, `--selector`, `--role`, `--button left|middle|right`, skips `pointer-events: none` elements, and refuses off-screen targets unless `--allow-offscreen` is set), `dblclick`, `drag`, `move`, `focus` (also supports `--label`, `--id`, `--selector`, `--role`), `key`, `type`, `screenshot`, `window-state`, `wait`, `eval`, and `cleanup` using Node built-in modules with zero npm dependencies. Leading global flags (`--cdp-port`, `--state`, `--evidence-dir`, `--target`, `--target-url`) work either before or after the subcommand.
- [mac-ax-probe.swift](scripts/mac-ax-probe.swift) compiles on macOS (`swiftc -O mac-ax-probe.swift -o axprobe`) to inspect AppKit window bounds, `AXFullScreen` state, `CGWindowID`, and traffic-light coordinates (`inspect <pid>`), or press the real green traffic-light button (`press-green <pid>`) to enter native macOS fullscreen Space.

## Feature map

Read [features/README.md](features/README.md) for baseline preconditions, driving conventions, and proof rules. Current mapped user journeys:

- [features/sidebar-and-resize.md](features/sidebar-and-resize.md)
- [features/compact-mode.md](features/compact-mode.md)
- [features/url-bar-and-commands.md](features/url-bar-and-commands.md)
- [features/tabs-and-pins.md](features/tabs-and-pins.md)
- [features/split-view.md](features/split-view.md)
- [features/bookmarks.md](features/bookmarks.md)
