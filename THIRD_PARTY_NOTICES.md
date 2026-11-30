# Third-party notices

Koan's own code is under the MIT license in `LICENSE`, except for the files
listed below: the upstream changes in `patches/`, files ported from Zen
Browser, and a few files derived from Chromium.

Koan is built on **Chromium**, Copyright The Chromium Authors, under a
BSD-style license (https://chromium.googlesource.com/chromium/src/+/main/LICENSE).
The files in `patches/` are modifications of Chromium source files and remain
under Chromium's license. Chromium bundles many third-party components with
their own licenses; a Koan build lists them all at `chrome://credits`.

## Zen Browser (MPL-2.0)

Koan reproduces the user experience of Zen Browser
(https://github.com/zen-browser/desktop), Copyright the Zen Browser
contributors, licensed under the Mozilla Public License 2.0
(https://mozilla.org/MPL/2.0/). Some Koan files port Zen's code, data
tables, strings or style values. Those files are covered by the MPL-2.0 as a
whole, Koan's changes included. Each says so in its header and names the Zen
sources it draws on. The MPL-2.0 applies file by file, so the rest of Koan
remains MIT-licensed. Source for every file is in this repository.

| Koan file | Ported from (Zen) |
| --- | --- |
| `src/browser/koan_shortcut_table.cc` | `ZenKeyboardShortcuts.mjs`, `zen-preferences.ftl` |
| `src/browser/ui/views/koan_sidebar_curve.{h,cc}` and its unit test | `src/zen/compact-mode/sidebar.inc.css` (compact mode's slide easing table, 250 ms / 150 ms timings) |
| `src/browser/koan_fuzzy_score.{h,cc}` | `ZenUBActionsProvider.sys.mjs` (fuzzy scoring) |
| `src/browser/koan_library_logic.{h,cc}` | `ZenLibraryHistorySection.mjs` (URL and site formatting), `ZenLibrarySpacesSection.mjs` (the card drag) |
| `src/browser/ui/views/koan_commands.cc` | `ZenUBGlobalActions.sys.mjs`, `zen-command-palette.ftl` |
| `src/browser/ui/views/koan_command_palette.cc` | `ZenUBActionsProvider.sys.mjs` (fuzzy scoring) |
| `src/browser/ui/webui/koan_settings_rows.cc` | `zen-preferences.ftl` |
| `src/browser/ui/webui/resources/koan_settings_page.js` | `zen-preferences.ftl` (strings), `ZenKeyboardShortcuts.mjs` (macOS key notation) |
| `src/browser/ui/cocoa/koan_main_menu_mac.mm` | `ZenMenubar.mjs` (the Spaces menu), `zen-menubar.ftl` and `zen-workspaces.ftl` (strings) |
| `src/browser/ui/views/koan_pinned_tabs.cc` | `ZenPinnedTabManager.mjs`, `zen-general.ftl` (strings) |
| `src/browser/ui/views/koan_sidebar_metrics.h` | Zen's sidebar, toolbar and URL bar stylesheets (sizes, shadows), `zen-workspaces.css` (Space sizes) |
| `src/browser/ui/color/koan_color_mixer.cc` | Zen's theme stylesheets (colour values), `zen-workspaces.css` (Space colours), `zen-library.css` (Library colours), `zen-omnibox.css` and `zen-popup.css` (the floating URL bar card's colours) |
| `src/browser/ui/color/koan_tokens.{h,cc}` | `zen-theme.css` (Zen's colours), `ZenGradientGenerator.mjs`, `zen-buttons.css` (the primary and accent colours' derivation) |
| `src/browser/ui/color/koan_shadcn_color_mixer.cc` | `zen-omnibox.css`, `zen-popup.css` (the floating URL bar card and suggestion colours), `zen-theme.css` (tab colours) |
| `src/browser/ui/views/koan_omnibox_rows.{h,cc}` | `zen-omnibox.css` (the suggestion rows' height, radius and font) |
| `src/browser/ui/views/koan_url_bar_controller.cc` | `zen-omnibox.css`, `ZenUIManager.mjs` (the floating URL bar card: size, position, input, divider), the `zen.urlbar` preferences |
| `src/browser/ui/views/koan_window_glass.h`, `koan_window_glass.cc`, `koan_window_glass_mac.h`, `koan_window_glass_mac.mm`, `koan_glass_tint.h`, `koan_glass_tint.cc` | `src/widget/cocoa/nsCocoaWindow-mm.patch` (the window material view and its mapping), `prefs/zen/macos.yaml` (window vibrancy and material), `src/zen/spaces/ZenGradientGenerator.mjs` (the default theme's tint), `zen-theme.css`, `zen-toolbar.css` (the transparent window and toolbar) |
| `src/browser/ui/views/koan_space_menu.cc` | `ZenSpaceManager.mjs` (the Space and Create menus), `zen-workspaces.ftl` (strings) |
| `src/browser/ui/views/koan_space_creation.cc` | `ZenSpaceCreation.mjs`, `zen-workspaces.ftl` (strings) |
| `src/browser/ui/views/koan_library.h`, `koan_library_controller.cc` | `ZenLibrary.mjs` (open/close spring, toggle, unmounting) |
| `src/browser/ui/views/koan_library_view.{h,cc}` | `ZenLibrary.mjs`, `ZenLibrarySearchSection.mjs`, `zen-library.css` (layout), `zen-library.ftl` (strings) |
| `src/browser/ui/views/koan_library_ui.h` | `zen-library.css` (sizes, radii) |
| `src/browser/ui/views/koan_library_history.cc` | `ZenLibraryHistorySection.mjs`, `zen-library.ftl` (strings) |
| `src/browser/ui/views/koan_library_downloads.cc` | `ZenLibraryDownloadsSection.mjs`, `zen-library.ftl` (strings) |
| `src/browser/ui/views/koan_library_spaces.cc` | `ZenLibrarySpacesSection.mjs`, `zen-library.css` (cards), `zen-library.ftl` (strings) |
| `src/browser/ui/views/koan_library_icons.cc` | `zen-icons/library/library-{downloads,history,spaces}-sprite.svg` (section icons) |
| `src/browser/ui/views/koan_zen_window_drag.{h,cc}` | `ZenWindowDragChild.sys.mjs`, `zen-default-prefs.js` (where a press may drag the window, the thresholds) |
| `src/browser/ui/views/koan_native_window_move_mac.mm` | `nsZenNativeWindowMove.mm` (the native window move on macOS), `expose_tiled_attribute_to_all_platforms.patch` (`WindowIsTiled`, the tiling state of a window) |
| `src/browser/ui/views/koan_zen_download_animation.{h,cc}` | `ZenDownloadAnimation.mjs` (the download arc, the tile's timing) |
| `src/browser/ui/views/koan_zen_media.{h,cc}` | `ZenMediaController.mjs`, `zen-media-controls.css` (the media cards' stack, timing and time format) |
| `src/browser/ui/views/koan_zen_logic_unittest.cc` | `ZenMediaController.mjs`, `ZenDownloadAnimation.mjs`, `ZenWindowDragChild.sys.mjs` (tests of the time format, the download arc and the window-drag probe) |
| `src/browser/ui/views/koan_zen_compact_strings.h` | `zen-general.ftl` (the sidebar button's label and tooltip) |
| `src/browser/ui/views/koan_zen_toasts.h` | `zen-general.ftl` (the background tab and renamed workspace toasts) |
| `src/browser/ui/views/koan_zen_sidebar_notification.h` | `ZenSidebarNotification.mjs`, `zen-sidebar-notification.css`, `ZenUpdates.mjs`, `zen-general.ftl` (the sidebar notification's sizes and timing, the "Update Complete!" strings) |
| `src/browser/ui/views/koan_swipe_tracker.{h,cc}`, `koan_swipe_tracker_unittest.cc` | `ZenSpacesSwipe.mjs` (success threshold, velocity weight, resistance), Gecko's `SwipeTracker.cpp` units as Zen patches it |
| `src/browser/ui/views/koan_swipe_edge_actions.{h,cc}`, `koan_swipe_edge_actions_unittest.cc` | `ZenSpacesSwipe.mjs` (the edge actions, when they are allowed), `ZenSpaceAddSwipe.mjs` (the add-Space progress, threshold and look), `ZenLibrary.mjs` (`readySwipeOpenLibrary()`, `swipeProgress()`, `stopSwipe()`) |
| `src/browser/ui/views/koan_space_add_swipe.{h,cc}` | `ZenSpaceAddSwipe.mjs`, `zen-single-components.css` (`.zen-swipe-add-space-*`), `zen-animations.css` (`zen-swipe-add-icon-jump`) |
| `src/browser/ui/views/koan_folder_zen_assets.{h,cc}` | `ZenFolder.mjs` (folder icon), `ZenFolders.mjs` (`formatRelativeTime`), `zen-folders.ftl`, `zen-workspaces.ftl`, `zen-vertical-tabs.ftl` (strings) |
| `src/browser/ui/views/koan_space_theme.h`, `koan_space_theme.cc` | `ZenGradientGenerator.mjs` (colour maths, harmonies, preset swatches, opacity wave), `browser.xhtml` (preset swatch data) |
| `src/browser/ui/views/koan_theme_picker.cc` | `zen-gradient-generator.css` (panel sizes), `zen-workspaces.ftl` (strings) |
| `src/browser/ui/views/koan_theme_platform.h`, `koan_theme_platform.cc`, `koan_theme_platform_mac.mm` | `zen-browser-ui.css` (InactiveCaption), `prefs/zen/macos.yaml` (native popovers); Firefox `widget/cocoa/nsLookAndFeel.mm`, `toolkit/themes/shared/global-shared.css` |
| `src/browser/ui/views/koan_haptics.h`, `koan_haptics.cc`, `koan_haptics_mac.mm` | `ZenCommonUtils.h`, `cocoa/ZenHapticFeedback.mm` (haptic feedback) |
| `src/browser/ui/views/resources/grain-bg.png` | `zen-images/grain-bg.png` (unmodified) |

New files that port Zen material must carry the same header and be added to
this table (see CONTRIBUTING.md).

The comparison screenshots `docs/screenshots/*-zen-vs-koan*.png` and
`docs/screenshots/zen-folders-*.png` show Zen Browser's interface, for
comparison only.

## Firefox strip-on-share list (MPL-2.0)

`src/browser/ui/views/koan_strip_on_share.cc` holds the parameter and site
lists of Firefox's `toolkit/components/antitracking/StripOnShareLists/MPL2/
StripOnShare.json`, Copyright the Mozilla contributors, under the Mozilla
Public License 2.0 (https://mozilla.org/MPL/2.0/). That file, Koan's code in
it included, is covered by the MPL-2.0 and says so in its header. Firefox's
separately licensed (LGPL) list is not used.

## shadcn/ui (MIT)

The colour tokens and palettes in `src/browser/ui/color/koan_shadcn_palettes.inc`
(generated by `scripts/gen_shadcn_palettes.py`) are shadcn/ui's, from
https://github.com/shadcn-ui/ui (MIT, Copyright (c) 2023 shadcn).

## Lucide (ISC)

`src/browser/ui/webui/resources/welcome_icons/*.svg` (but `engine-*.svg`,
below), the welcome screen's icons, are from [Lucide](https://lucide.dev) (`lucide-static` 1.67.0, the
version #110 vendors), ISC licensed, Copyright (c) Lucide Icons and
Contributors; some derive from Feather (MIT, Copyright (c) Cole Bemis). The
full notice is in `src/browser/ui/webui/resources/welcome_icons/LICENSE`.

## Simple Icons (CC0 1.0)

`src/browser/ui/webui/resources/welcome_icons/engine-*.svg`, the search
engines' marks on the welcome screen's search step, are from
[Simple Icons](https://simpleicons.org) 13.21.0 and 16.39.0 (Perplexity's and
Sogou's), released under CC0 1.0 Universal (public domain dedication), except
`engine-bing.svg`, `engine-yahoo.svg` and `engine-yandex.svg` (see Bootstrap
Icons and Tabler Icons below). The marks themselves are their owners'
trademarks, shown to name the engine (as a browser's search engine choice
screen does).

## Bootstrap Icons (MIT)

`src/browser/ui/webui/resources/welcome_icons/engine-bing.svg` is `bing.svg`
from [Bootstrap Icons](https://icons.getbootstrap.com) 1.13.2, Copyright (c)
2019-2024 The Bootstrap Authors, under the MIT License; the full notice is in
`src/browser/ui/webui/resources/welcome_icons/LICENSE`.

## Tabler Icons (MIT)

`src/browser/ui/webui/resources/welcome_icons/engine-yahoo.svg` and
`engine-yandex.svg` are `brand-yahoo.svg` and `brand-yandex.svg` from
[Tabler Icons](https://tabler.io/icons) 3.53.0, Copyright (c) 2020-2026 Paweł
Kuna, under the MIT License; the full notice is in
`src/browser/ui/webui/resources/welcome_icons/LICENSE`.

## Geist (SIL Open Font License 1.1)

`src/browser/ui/fonts/geist/` bundles Geist Sans and Geist Mono, Copyright (c)
2023 Vercel, in collaboration with basement.studio, under the SIL Open Font
License 1.1 (`src/browser/ui/fonts/geist/OFL.txt`). The Linux build also ships the
TrueType files as they are, with `OFL.txt`, in `koan_fonts/` next to the
browser (`/app/koan/koan_fonts` in the Flatpak).

## uBlock Origin (GPL-3.0)

Koan ships uBlock Origin 1.77.4 (https://github.com/gorhill/uBlock),
Copyright Raymond Hill and contributors, under the GNU General Public License
version 3 (`src/third_party/ublock/LICENSE.txt`). It is a separate program,
not part of Koan's code: the release's Chromium zip, as it is
(`uBlock0_1.77.4.chromium.zip`, downloaded from that release at build time
and checked against the SHA-256 pinned in `src/third_party/ublock/ublock.gni`),
is shipped with its
licence in `koan_ublock/` next to the browser (`/app/koan/koan_ublock` in the
Flatpak, `Koan.app/Contents/Resources/koan_ublock` on macOS), and Koan
installs it into each profile as an ordinary extension. Nothing of it is
linked or compiled into Koan. Its source is the zip itself and the release's
tag, `1.77.4`, at https://github.com/gorhill/uBlock/tree/1.77.4. The zip also
contains third-party libraries, fonts and filter lists under their own
licences, listed inside it (`lib/*/LICENSE`, `css/fonts/`,
`img/fontawesome/`, `assets/thirdparties/`).



`third_party/icons/lucide/*.svg` are icons from [Lucide](https://lucide.dev)
(`lucide-static` 1.67.0), ISC licensed, Copyright (c) Lucide Icons and
Contributors; some derive from Feather (MIT, Copyright (c) Cole Bemis). The
full notice is in `third_party/icons/LICENSE-lucide`. Koan converts the ones it
uses to `src/browser/ui/vector_icons/koan_*.icon` (`scripts/gen_koan_icons.py`)
to give its UI Zen's icon vocabulary and weight. Zen's own icons are Nucleo
icons and are **not** used or shipped by Koan.

| Koan file | From |
| --- | --- |
| `third_party/icons/lucide/*.svg`, `src/browser/ui/vector_icons/koan_*.icon` | Lucide (ISC) |
| `third_party/icons/firefox/search-glass.svg`, `src/browser/ui/vector_icons/koan_urlbar_search_glass.icon` | Firefox `toolkit/themes/shared/icons/search-glass.svg` (MPL-2.0; header kept; Proton variant, as Zen's URL bar shows it) |
| `third_party/icons/zen/library.svg`, `src/browser/ui/vector_icons/koan_library.icon` | Zen Browser 1.24b `zen-icons/common/library/library.svg` (MPL-2.0; header kept; Zen's own glyph, not Nucleo) |

## Chromium-derived files

`src/browser/ui/vector_icons/*.template` are adapted from Chromium and stay
under Chromium's BSD-style license.

## Not affiliated

Koan is not affiliated with Google, the Chromium project, or the Zen browser
project. Apart from the files listed under "Zen Browser (MPL-2.0)" above, which port
material from Zen, "Zen" is referenced only to describe the user experience
Koan aims for.
