# Third-party notices

Koan's own code is under the MIT license in `LICENSE`, except for the
material listed below. The Linux package ships this file and `LICENSE` next
to the browser (`/app/koan/` in the Flatpak); the macOS disk image has them
next to `Koan.app`.

## Chromium (BSD-3-Clause)

Koan is built on **Chromium**, Copyright The Chromium Authors, under a
BSD-style license (https://chromium.googlesource.com/chromium/src/+/main/LICENSE).
The files in `patches/` are modifications of Chromium source files and remain
under Chromium's license. Chromium bundles many third-party components with
their own licenses; a Koan build lists them all at `chrome://credits`.

## ungoogled-chromium (BSD-3-Clause)

Five of the files in `patches/` carry changes taken unchanged from
ungoogled-chromium (https://github.com/ungoogled-software/ungoogled-chromium)
at commit `66abce4538136ae66fed6fee6beafbc9df9952e0`:

| Koan patch | ungoogled-chromium patch |
| --- | --- |
| `patches/google_apis/gaia/gaia_auth_fetcher.cc.patch` | `patches/core/ungoogled-chromium/disable-gaia.patch` |
| `patches/chrome/browser/extensions/api/developer_private/extension_info_generator.cc.patch`, `patches/chrome/browser/ui/webui/extensions/extensions_ui.cc.patch`, `patches/extensions/browser/manifest_v2_handler.cc.patch`, `patches/extensions/common/extension.cc.patch` | `patches/core/ungoogled-chromium/extensions-manifestv2.patch` |

Its license:

```
BSD 3-Clause License

Copyright (c) 2015-2026, The ungoogled-chromium Authors
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## uBlock Origin (GPL-3.0)

Koan ships uBlock Origin 1.77.4 (https://github.com/gorhill/uBlock),
Copyright Raymond Hill and contributors, under the GNU General Public License
version 3 (`src/third_party/ublock/LICENSE.txt`). It is a separate program,
not part of Koan's code: the release's Chromium zip, as it is
(`uBlock0_1.77.4.chromium.zip`, downloaded from that release at build time
and checked against the SHA-256 pinned in `src/third_party/ublock/ublock.gni`),
is shipped with its licence in `koan_ublock/` next to the browser
(`/app/koan/koan_ublock` in the Flatpak, the framework's
`Resources/koan_ublock` on macOS), and Koan installs it into each profile as
an ordinary extension. Nothing of it is linked or compiled into Koan. Its
source is the zip itself and the release's tag, `1.77.4`, at
https://github.com/gorhill/uBlock/tree/1.77.4. The zip also contains
third-party libraries, fonts and filter lists under their own licences,
listed inside it (`lib/*/LICENSE`, `css/fonts/`, `img/fontawesome/`,
`assets/thirdparties/`).

## Zen Browser (MPL-2.0)

Koan's user experience follows Zen Browser
(https://github.com/zen-browser/desktop), Copyright the Zen Browser
contributors, whose source is under the Mozilla Public License 2.0
(https://mozilla.org/MPL/2.0/). Some Koan files port Zen's code, data
tables, strings or style values. Those files are covered by the MPL-2.0 as a
whole, Koan's changes included. Each says so in its header and names the Zen
sources it draws on. The MPL-2.0 applies file by file, so the rest of Koan
remains MIT-licensed. Source for every file is in this repository.

| Koan file | From Zen |
| --- | --- |
| `src/browser/koan_accelerators.{h,cc}` | `zen-keysets.inc.xhtml`, `browser-sets-inc-xhtml.patch` (the keyboard shortcuts) |
| `src/browser/koan_command_ranking_logic.h` | `ZenUBResultsLearner` (how the URL bar learns which commands get used) |
| `shell/src/omnibox_commands.ts` | `ZenUBActionsProvider.sys.mjs` (the commands' fuzzy scoring and thresholds) |
| `shell/src/tab_strip/tab_strip.{ts,css}` | `zen-vertical-tabs.css` (the Essentials grid) |
| `src/browser/koan_pinned_tabs.h` | `zen.tabs.essentials.max`, Zen's pinned-tab reset (behaviour) |

## In the repository, not shipped

`third_party/icons/` holds the old build's icon sources: Lucide icons
(https://lucide.dev, ISC, Copyright (c) Lucide Icons and Contributors; some
derive from Feather, MIT, Copyright (c) Cole Bemis; full notice in
`third_party/icons/LICENSE-lucide`), Firefox's `search-glass.svg` and Zen's
`library.svg` (both MPL-2.0, headers kept). No build of the new base uses
them.

## Not affiliated

Koan is not affiliated with Google, the Chromium project, the
ungoogled-chromium project, or the Zen browser project. "Zen" is referenced
to describe the user experience Koan aims for.
