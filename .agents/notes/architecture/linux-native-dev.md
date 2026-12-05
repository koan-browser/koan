---
name: linux-native-dev
description: Where the clean M159 base is built and run day to day (a native Linux x86-64 workstation since 2026-12-05), and how to build and run there without the Mac container
---

# Native Linux dev machine

> Updated: 2026-12-05

Since 2026-12-05 the clean M159 base (branch `rethink/base`, PR
[#741](https://github.com/koan-browser/koan/pull/741)) is built and run on a native Linux x86-64 workstation (16
cores, 30 GB RAM, Arch-based), not in the Mac's Rosetta container (`scripts/linux-dev/`). Rosetta made every compile
slow, gdb useless and the desktop crash now and then; a native machine has none of that. The owner moved it; agents
work there directly.

## What was moved

The container's volumes were copied over the network into the repo checkout, in the layout the scripts expect:

- `chromium/` (the `koan-chromium` volume, 39 GB): the `.gclient` checkout at `CHROMIUM_VERSION` with Koan's patches
  and branding applied, and the component build in `chromium/src/out/Koan` (Webium, `--fast`).
- `depot_tools/` (the `koan-depot-tools` volume).

Not moved: the container's XFCE profile (`koan-desktop`) and the empty `koan-cache`.

The tree was built at `/koan` in the container and now sits at another absolute path. GN's commands are relative to
`out/Koan`, but siso's saved state (`.siso_fs_state`) keys every file by absolute path, so after the move siso had no
record of any output and rebuilt everything. To move a built tree, keep its absolute path (a symlink or bind mount at
the old path) and build from there.

## Build and run there

`scripts/linux-dev/koan-dev.sh` is for the Mac container only. Natively, from the repo root, with `depot_tools` on
`PATH`:

```sh
scripts/apply_patches.sh apply && scripts/apply_branding.sh && scripts/build.sh --fast chrome
(cd shell && pnpm install && pnpm dev)   # builds shell/src into shell/out, rebuilds on change
chromium/src/out/Koan/chrome --user-data-dir="$HOME/.koan-dev-profile" --no-first-run \
  --koan-shell-source="$PWD/shell/out"
```

Chromium's build dependencies are Ubuntu-oriented (`install-build-deps.py`); on an Arch-based system most come from the
sysroot that `gclient sync` already fetched, and anything missing shows up as a link or runtime error. Reload the shell
(CDP `Page.reload` on the `browser_ui` target, or Ctrl+R in its DevTools) to see shell changes. Add `--remote-debugging-port=9222` to inspect the shell
over DevTools.

## First build on the native machine (2026-12-05)

- The copied tree did not build incrementally: siso planned the whole build again (~87k steps). The copy kept
  mtimes; the cause is siso's state keyed by absolute path (above). The first run overwrote the old state, so one
  full native build it is.
- `err: spawn helper: EOF` from siso meant its helper process was killed, not a compiler fault: an agent harness
  (T3 Code) runs the agent in a systemd scope and stops the whole cgroup when it restarts the agent, taking every
  child with it (`setsid`/`nohup` do not escape a cgroup). Re-run the build; finished steps are kept.
- pnpm 11 no longer reads the `pnpm` field of `package.json`, so esbuild's postinstall was blocked
  (`ERR_PNPM_IGNORED_BUILDS`). The allow-list now lives in `shell/pnpm-workspace.yaml` (`allowBuilds`).
- First full native build: about 2 h of build time at 16 jobs (interrupted twice, finished 18:54). Koan then ran
  under Wayland (the container was X11) with the Koan shell from `--koan-shell-source`: sidebar, URL pill, vertical
  tabs and the page card all drawn, no crash at startup.
