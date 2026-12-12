---
name: mac-static-review-2026-12-06
description: Static review of rethink/v1 for its first macOS build (gn gen for target_os="mac" on Linux, Mac code paths read at the M159 pin); what was fixed and what to check on the first Mac build
---

# Mac static review before the first Mac build (2026-12-06)

`rethink/v1` had never been built for macOS. Reviewed statically on Linux: every Koan file under `src/` and `patches/`,
upstream Webium's Mac code at the pin (`chrome/browser/ui/webui_browser/webui_browser_window_mac.mm`), the Cocoa key
path (`chrome/browser/ui/cocoa/chrome_command_dispatcher_delegate.mm`, `accelerators_cocoa.mm`,
`global_keyboard_shortcuts_mac.mm`, `main_menu_builder.mm`), the shell's TS/CSS, the Mac workflows and scripts.

## Method: gn for the Mac on a Linux host

`gn gen` for `target_os = "mac"` works on Linux with `use_system_xcode = false` and a fake hermetic Xcode: a
`build/mac_files/xcode_binaries/Contents/version.plist` (`CFBundleShortVersionString`, `ProductBuildVersion`) and an
empty `.../Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX27.0.sdk/usr/include/`. That is enough for
`gn gen`, `gn check`, `gn desc` and `gn path`, not for compiling. Delete both afterwards.

Results: `gn check` is clean for every patched upstream directory on the Mac. `//koan/*` has the same two errors as on
Linux (`component_filter` includes `build/branding_buildflags.h`, `searchbox_handler` includes
`chrome/browser/ui/omnibox/omnibox_next_features.h` without direct deps); CI runs plain `gn gen`, so they don't block.
Every arg in `build/koan-mac.gn` is declared at M159. Every script, file and artifact the Mac workflows name exists.

## Fixed in the same change

- **Koan's keys lost to the Mac menu bar.** On the Mac a reserved key with a menu item (Cmd+T) runs through
  `WebUIBrowserNativeWidgetMac::ExecuteCommand()` from `prePerformKeyEquivalent` before the page or the shell sees it,
  so Cmd+T opened a tab instead of the URL bar. A key a page had first and left went back to the menu bar through the
  Mac `HandleKeyboardEvent()`, so with a page focused Cmd+S ran Save Page As, Cmd+Shift+B the bookmarks bar, Cmd+Shift+D
  Bookmark All Tabs, Cmd+Shift+C Inspect, Cmd+Opt+U View Source. New patch `webui_browser_window_mac.mm`: Koan's table
  first in `HandleKeyboardEvent()`, the shell's commands first in `ExecuteCommand()` (REBASE "Koan's keys on macOS").
- **Shell label:** View page source showed ⌥⌘U on the Mac, which was Koan's Unsplit there; removed, then restored
  when unsplit moved off ⌥⌘U (item 3).
- **Importer:** a Mac test for the browser table (`DetectsMacBrowsers`); checked on Linux by forcing the Mac branch.

## Check on the first Mac build

1. **Keys** (`src/browser/koan_accelerators.cc`, the new patch): Cmd+T from page and URL bar, File > New Tab, Cmd+S,
   Cmd+Shift+B/D/C, Cmd+Shift+\\ and Cmd+Shift+- (split), Ctrl+Shift+- (unsplit), Cmd+Opt+C
   (Inspect), Cmd+Opt+H/L/U back to macOS and Chrome, Cmd+Opt+Shift+S, each with a page focused and with the shell
   focused; a page that `preventDefault()`s Cmd+S keeps it; Esc on a loading page stops it once, not twice.
2. **Menu bar shows Chrome's keys** for commands Koan moved: Save Page As ⌘S, Bookmark All Tabs ⇧⌘D, Always Show
   Bookmarks Bar ⇧⌘B, View Source ⌥⌘U, Collapse Tabs ⇧⌘L (`accelerators_cocoa.mm`, `main_menu_builder.mm`). Keys
   work (Koan's run first) but the labels lie. Fixing it needs a patch on the Cocoa key table or the menu builder;
   decide after the first build. Same for the View menu's tab strip switch and "Always Show Bookmarks Bar" (the
   vertical switch is undone by `KeepTabsVertical()`, `koan_shell_events.cc:804`).
   Fixed by #841 (2026-12-10, unbuilt on the Mac): `AcceleratorsCocoa` takes Koan's keys through
   `koan::ApplyKoanMenuKeys()`, and the View items for a bookmarks bar, a full screen toolbar, Chrome's omnibox
   options and the tab strip switch are gone (REBASE "macOS menu bar").
3. **Owner decision: Zen's keys against macOS's.** Cmd+Opt+H (split stacked, `koan_accelerators.cc:57`) takes macOS's
   "Hide Others"; Cmd+Opt+L (Inspect, `koan_accelerators.cc:45`) takes Chrome's hidden Downloads key; Cmd+Opt+U
   (unsplit) takes View Source. **Fixed 2026-12-06** (owner: "see what aside does"): `⇧⌘\` / ⇧⌘- / ⌃⇧- for split and
   unsplit, Chrome's ⌥⌘C for Inspect ([decision](../decisions/2026-12-06-mac-keys-after-aside.md)).
4. **Traffic lights** (`webui_browser_window_mac.mm`: transparent 40 px title bar, full-size content view): the
   sidebar header pads left by `getTabStripInset()` (76/82 px; `shell/src/app.html.ts:15`). In compact mode
   (`shell/src/app.css:592`) the sidebar slides away and the lights sit over the page card, and the 16 px left hot
   zone (`app.css:575`) runs under them. Check, then give the page card a top-left inset on the Mac if needed. Also
   check window dragging by the sidebar (`app-region: drag`) and that the lights line up with the header row.
5. **uBlock reaches every bundle.** `//koan/third_party/ublock:ublock_bundle_data` (`src/browser/ublock/BUILD.gn:55`)
   is collected by the framework (where `koan_ublock.cc` looks), but `chrome_framework+link_nested` also pulls it into
   `Koan.app/Contents/Resources` and the four "Aperitif" helper apps: 6 MB × 6 copies (`toolchain.ninja` in a Mac gen).
   Works; costs ~30 MB. **Fixed 2026-12-06** (owner: smaller app): the dep moved to `chrome_framework`'s `bundle_deps`
   (`patches/chrome/BUILD.gn.patch`, [decision](../decisions/2026-12-06-ublock-mac-framework-only.md)); a Mac gn gen
   copies it into the framework only. Check on the first Mac build.
6. **Shell crash during a tab drag** (`src/browser/koan_shell_recovery.cc:69`): mouse capture is released only under
   Aura. Check on the Mac that a shell crash mid-drag doesn't leave the window stuck.
7. **Agent tabs in a hidden window** (`src/browser/koan_shell_events.cc:502`, capturer count): the comment is about
   Aura's occlusion; check an agent tab keeps rendering when the Mac window is minimized or covered.
8. **Owner decision: Arc on the Mac.** Arc shuts down 2026-12-22 and its history is a plain Chromium profile at
   `~/Library/Application Support/Arc/User Data`; one table row (`koan_chromium_reader.cc:48`) would import it. The
   import decision deferred Arc with its sidebar parser; history alone could come first.
9. **Bundles and signing**: `Koan.app`, `dev.koan.Koan`, profile in `~/Library/Application Support/Koan`
   (`chrome_paths_mac.mm` patch), Widevine without host verification (`build/koan-mac.gn`); the first CI run is the
   first real test of all of them.
