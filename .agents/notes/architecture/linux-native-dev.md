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

The tree was built at `/koan` in the container and now sits at another absolute path. GN and siso use paths relative
to `out/Koan`, so incremental builds should still work; if the first build recompiles everything or siso complains
about its state, delete `out/Koan/.siso_*` and run `gn gen out/Koan` again before rebuilding from scratch (a full build
there is hours, not the container's day).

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
sysroot that `gclient sync` already fetched, and anything missing shows up as a link or runtime error. Restart Koan to
see shell changes (an in-place reload crashes the browser). Add `--remote-debugging-port=9222` to inspect the shell
over DevTools.
