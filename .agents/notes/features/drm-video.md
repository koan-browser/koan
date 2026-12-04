# DRM video (Widevine)

> Status: partial (Widevine plays; Netflix on macOS blocked on VMP signature) · Platforms: macOS, Linux (Flatpak) · Updated: 2026-12-05
> Code: `src/browser/koan_flatpak_widevine.h`, `src/browser/koan_flatpak_widevine_linux.cc`, `src/build/widevine_signature_placeholder.py`, `build/koan-mac.gn`, `build/koan-mac-official.gn`, `build/koan-release.gn`, `flatpak/cobalt.ini`, `scripts/mac/widevine_vmp_sign.sh`, `patches/third_party/widevine/cdm/widevine.gni.patch`, `patches/chrome/common/media/cdm_host_file_path.cc.patch`, `patches/chrome/browser/chrome_content_browser_client.cc.patch`
> Related: [updates](updates.md), [settings](settings.md), [Linux CI](../architecture/linux-ci.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Koan plays DRM-protected video and music (Spotify Web, Bitmovin's demo, most Widevine sites), as Zen does with
Firefox's Widevine plug-in. Chromium can't ship Google's CDM in an unbranded app, so it is downloaded by the
component updater. Netflix on macOS also needs a Widevine VMP signature on Koan's framework, which Koan can carry
but doesn't have: the blocker is a Widevine agreement, not code.

## Product

- Works out of the box after a one-time ~10 MB download shortly after first launch; until then (or offline on first
  launch) DRM sites say the browser isn't supported. Updates itself afterwards.
- **Linux: restart once after the download.** The CDM loads only at browser start; later CDM updates also apply at
  next start.
- Every profile folder keeps its own CDM copy; works for any `--user-data-dir` the Flatpak can write to.
- "Protected content" setting turns it on/off; on by default, works in Incognito.
- Netflix (and others requiring VMP): macOS shows M7121 or similar until Koan is VMP-signed. Linux: services needing
  a higher security level may play at lower resolution or not at all, as in other Chromium browsers (VMP doesn't
  apply on Linux).

## Flow

- Nothing to do on macOS; on Linux, quit and restart after the first download.
- Force the download: `chrome://components`, "Widevine Content Decryption Module", **Check for update**.
- Setting: Settings > Privacy and security > Site settings > Additional content settings > Protected content.
- Check steps (Mac, Linux Flatpak): `docs/USAGE.md`, "DRM video" > "Checking it". Failure signature in the Flatpak:
  player says `DRM_MEDIA_KEY_INITIALIZATION_FAILED`, stderr says `CDM at <profile>/WidevineCdm/<version>/... could
  not be loaded` (found, sandbox can't load it).
- Maintainer VMP setup (castLabs EVS account, `EVS_ACCOUNT_NAME` / `EVS_PASSWD` repo secrets): `docs/USAGE.md`,
  "VMP signing".
- No agent or CLI surface.

## Tech

- **GN args, no patch:** `enable_widevine = true` in `build/koan-mac.gn`, `build/koan-mac-official.gn`
  (+ `ignore_missing_widevine_signing_cert`) and `build/koan-release.gn` (Linux). `enable_widevine_cdm_component`
  follows; `bundle_widevine_cdm` stays false. macOS also `enable_cdm_host_verification = true` so the CDM reads
  `Koan Framework.sig`. Checked by `scripts/tests/test_widevine.py`.
- **CDM location:** component updater (id `oimompecagnajdejgnnjijobebaeigek`) installs into
  `<user data dir>/WidevineCdm/<version>/` + hint file `latest-component-updated-widevine-cdm`; Linux zygote
  registers it from the hint file at start (`chrome/common/media/cdm_registration.cc`), hence the restart.
- **Flatpak sandbox:** cobalt (`flatpak/cobalt.ini`, `ExposeWidevine=true`) sets zypak's
  `ZYPAK_EXPOSE_WIDEVINE_PATH` to the default profile's `WidevineCdm`, ignoring `--user-data-dir`.
  `koan::ExposeWidevineCdmToZygote()` re-points it at `chrome::DIR_COMPONENT_UPDATED_WIDEVINE_CDM` of the running
  profile, called before each zygote launch; no-op outside zypak. GN target `//koan/browser:flatpak_widevine`.
- **VMP (macOS):** build writes an empty `Koan Framework.sig` via `src/build/widevine_signature_placeholder.py`
  (Google's `signature_generator.py` is internal-only). `scripts/mac/widevine_vmp_sign.sh [--if-configured] [--verify]`
  replaces it with a castLabs EVS signature after build, **before** Apple code signing (file sits in sealed
  Resources; VMP hash doesn't cover the code signature, so later ad-hoc re-signing keeps it valid). Run by
  `scripts/build.sh` and `scripts/ci/mac_package.sh` when an EVS login exists; refusal ("Binary signature denied")
  warns and continues unless `KOAN_VMP_REQUIRED=1`. Workflows pass EVS secrets to non-PR macOS runs only
  (`macos-build.yml`, `macos.yml`, `release.yml`); whether the secrets are set is unverified.
- Empty/failed signature is non-fatal by design: `CdmHostFiles::InitVerification` only logs; non-VMP content plays.

Hook patches (rows in `docs/REBASE.md`):

| Patch | Hooks |
|---|---|
| `third_party/widevine/cdm/widevine.gni` | `widevine_sign_file`'s `script` -> `//koan/build/widevine_signature_placeholder.py` |
| `chrome/common/media/cdm_host_file_path.cc` | host files (framework + `.sig`) for `IS_MAC` too, not only Chrome-branded |
| `chrome/browser/chrome_content_browser_client.cc` | `AppendExtraCommandLineSwitches()`, `kZygoteProcess` branch (Linux): `koan::ExposeWidevineCdmToZygote()` (shared patch) |
| `chrome/browser/BUILD.gn` | `core` deps `//koan/browser:flatpak_widevine` (shared patch) |

Tests:

- `scripts/tests/test_widevine.py` (GN args, placeholder signer, Flatpak hook).
- `scripts/e2e/widevine.mjs` (component installs, `requestMediaKeySystemAccess('com.widevine.alpha')` resolves);
  network-bound, not in the regular suite: `scripts/mac/suite.sh --all-e2e --only widevine --skip-cxx --skip-visual <Koan.app>`.
- No `koan_unittests` / `koan_browsertests` coverage.

## Decisions

- 2026-11-12: Widevine on macOS via `enable_widevine` + component updater (can't bundle unbranded CDM); host verification on with a placeholder signer and a separate castLabs EVS VMP step ([#315](https://github.com/koan-browser/koan/issues/315), [#321](https://github.com/koan-browser/koan/pull/321)).
- 2026-11-20: `scripts/build.sh` VMP-signs local builds before the code signature ([#405](https://github.com/koan-browser/koan/pull/405)).
- 2026-11-27: Netflix blocker is a Widevine agreement (Google programme or castLabs 3PL), not engineering; EVS free tier expected to refuse a Chromium fork ([#483](https://github.com/koan-browser/koan/issues/483)).
- 2026-11-27: Widevine on in the Linux release build; CDM still downloaded, plays after one restart ([#494](https://github.com/koan-browser/koan/issues/494), [#516](https://github.com/koan-browser/koan/pull/516)).
- 2026-11-29: Flatpak CDM for any profile folder by re-pointing `ZYPAK_EXPOSE_WIDEVINE_PATH` before zygote launch ([#617](https://github.com/koan-browser/koan/issues/617), [#625](https://github.com/koan-browser/koan/pull/625)).

## Open questions

- Netflix doesn't play: get a Widevine VMP signature for release builds: [#483](https://github.com/koan-browser/koan/issues/483).
- Unverified: whether the EVS free tier actually refuses Koan's framework (to-do in [#483](https://github.com/koan-browser/koan/issues/483)); `docs/ZEN_PARITY.md` still says "Not yet tried on a Mac".
