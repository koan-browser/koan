# uBlock's zip goes into the Mac framework only, through one line in chrome/BUILD.gn

> Date: 2026-12-06 · Status: accepted · Decided by: owner ("smaller app")

- **What:** `//koan/third_party/ublock:ublock_bundle_data` is in `chrome_framework`'s `bundle_deps`
  (`patches/chrome/BUILD.gn.patch`, one line), no longer a dep of `//koan/browser/ublock`. Only
  `Koan Framework.framework/Resources/koan_ublock/` gets the zip and its licence, where `koan_ublock.cc` reads it.
- **Why:** a `bundle_data` reached through a linked target is collected by every bundle that links it. Hanging off
  `//koan/browser/ublock` (the [first new-base choice](2026-12-06-ublock-new-base.md), to avoid a patch), it went
  into `Koan.app/Contents/Resources` and the four helper apps as well: ~6 MB × 6, ~30 MB extra. The owner chose the
  smaller app over one patch fewer.
- **Checked:** Mac `gn gen` on Linux (fake hermetic Xcode, [method](../findings/mac-static-review-2026-12-06.md)):
  `toolchain.ninja` copies `koan_ublock/` only into the framework's `Resources`; `gn check //chrome:chrome_framework`
  clean. Unbuilt on Mac.

Consequence / code: `patches/chrome/BUILD.gn.patch`, `src/browser/ublock/BUILD.gn`, `src/third_party/ublock/BUILD.gn`,
`docs/REBASE.md` ("uBlock's zip in the Mac framework only"), [ublock](../features/ublock.md).
