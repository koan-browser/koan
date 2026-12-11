# uBlock Origin

- Upstream: https://github.com/gorhill/uBlock
- Version: 1.77.4 (tag `1.77.4`, commit `107ff911f2c091fb38ef9b3d3c7e84e2d0eb18fa`)
- File: `uBlock0_1.77.4.chromium.zip`, the release's Chromium build, unmodified,
  **not in the repository**: `fetch_ublock.py` downloads it from
  https://github.com/gorhill/uBlock/releases/download/1.77.4/uBlock0_1.77.4.chromium.zip
- SHA-256: `fe5c6ed9c6edfaf0dce1cff875b2629f647be40b8ac571c1a5f8fece8d22e5c4`
- License: GPL-3.0 (`LICENSE.txt`, the copy inside the zip). The zip also
  holds third-party libraries and filter lists under their own licences
  (`lib/*/LICENSE`, `assets/thirdparties/`, `css/fonts/`, `img/fontawesome/`).

`scripts/build.sh` runs `fetch_ublock.py` before `gn gen` (CI's fetch step
does it that way, and the source archive carries the zip to the build jobs):
it downloads the zip here unless a copy with the pinned SHA-256 is already
there, and fails on a mismatch. The build checks it again
(`:verify_zip`), so a wrong or missing zip fails the build.

Koan ships the zip and its licence as separate files next to the browser
(`koan_ublock/`) and installs uBlock Origin from them into each profile as an
ordinary extension, with an ID of Koan's own (`//koan/browser/ublock`,
#643). Koan doesn't change, link or compile any of it.

## Updating

1. Take the new release's `uBlock0_<version>.chromium.zip` from
   https://github.com/gorhill/uBlock/releases and its SHA-256 (the release
   page lists each asset's digest; check it against a download).
2. In `ublock.gni`, change `ublock_version`, `ublock_zip` and
   `ublock_zip_sha256`. Change the version, commit and SHA-256 above, and the
   version and file name in `THIRD_PARTY_NOTICES.md`.
3. `python3 -I src/third_party/ublock/fetch_ublock.py` downloads and checks
   it (and removes the old zip); then refresh `LICENSE.txt` from the zip's
   `uBlock0.chromium/LICENSE.txt` if it changed.
4. `python3 -I -m unittest discover -s scripts/tests -p 'test_ublock*.py'`.
   With the zip there it also checks that the release still adds its
   `webRequest.onResponseStarted` listener only once it can filter, which
   Koan's start-up hold waits for (`scripts/build.sh` runs that check too).
   If it fails, re-check `src/browser/ublock/koan_ublock_startup_hold.cc`
   and the "uBlock Origin filters restored tabs" row of `docs/REBASE.md`.
5. Commit the pin, README, notices and licence. Never the zip (it is in
   `.gitignore`).

A Koan release with the new zip updates uBlock Origin in every profile that
has it, keeping its settings and whether it is on (`koan_ublock.h`).
The filter lists update themselves in between, as uBlock Origin does
anywhere.
