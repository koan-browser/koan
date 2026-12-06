# Architecture overview

> Updated: 2026-12-06 · Related: [decisions](../decisions/README.md), [native Linux dev machine](linux-native-dev.md), [architecture review 2026-11-02](../findings/architecture-review-2026-11-02.md), [docs/REBASE.md](../../../docs/REBASE.md)

Koan is a Chromium fork. Koan code is a separate GN tree, upstream is touched only through hook patches, and all
state lives in Chromium's own systems. The aim is that a new Chromium is a mechanical rebase.

## Layers

| Layer          | Where                                                       | What                                                                                  |
| -------------- | ----------------------------------------------------------- | ------------------------------------------------------------------------------------- |
| Chromium       | `chromium/src` (not tracked), version in `CHROMIUM_VERSION` | Pinned release tag of a Stable milestone, never a main commit                         |
| Hook patches   | `patches/<upstream path>.patch`, one per upstream file      | A few lines calling into `//koan`, plus BUILD.gn deps. Each has a row in `docs/REBASE.md` |
| Koan           | `src/` as GN `//koan` (symlinked into `chromium/src/koan`)  | All Koan code, `namespace koan`                                                       |
| Branding       | `branding/`, `scripts/apply_branding.sh`, `scripts/branding.py` | Name, logos, icons rendered into Chromium without patches                          |
| Packaging      | `scripts/mac/`, `scripts/ci/mac_*`, `flatpak/`, `scripts/ci/linux_*` | Signed `.dmg`, Flatpak repo                                                     |

`src/` by area: `browser/ui/views` (almost all UI: per-window `KoanBrowserViewController` owns the per-window
controllers), `browser/ui/webui` (Koan's WebUI pages), `browser/ui/color` (colour mixer), `browser/agent` (agent
gateway), `browser/containers`, `browser/remote`, `browser/importer`, `browser/updates`, `browser/window_sync`,
`browser/ublock`, `cli` (the `koan` tool and relay), `common` (shared with the renderer, mojom),
`renderer`, `test` (`koan_unittests`, `koan_browsertests`), `version`.

## Principles in the structure

- **Native Views for the hot path, WebUI for occasional pages.** Sidebar, tabs, URL bar, Glance, compact mode,
  Spaces are Views; settings, welcome and similar are WebUI served from embedded resources (no grit changes).
- **Upstream features first.** Vertical tabs (`VerticalTabStripRegionView`), split view (`MultiContentsView`), tab
  groups (Spaces), pinned tabs (Essentials), session restore, ThemeService, profiles and storage partitions
  (containers) are reused and re-skinned; Glance, Spaces UI, compact mode and agent control are Koan's.
- **Extension points before patches:** observers, delegates, `KoanBrowserViewController` hooks, prefs, policies,
  feature overrides (`src/browser/koan_feature_overrides.cc`), colour mixers, command handlers. Shared hooks several
  features use: `docs/REBASE.md`, "Shared hooks for Koan features".
- **Every user-visible feature is a `koan::features` flag** with a `chrome://flags` entry, so it can be turned off.
- **State in Chromium's systems:** prefs, the tab strip and tab groups, session restore with Koan's
  `koan_session_data`, ThemeService. No parallel store.
- **Hook patches, not a `chromium_src` shadow tree** (yet): shadowing changes global include paths, which forces
  full rebuilds. Revisit if patches keep growing.

## Following Chromium

Point releases are a pin bump; a new milestone is a rebase within about 2 weeks of reaching Stable.
`chromium-releases.yml` watches chromiumdash, runs the patch check against new versions and keeps
[#374](https://github.com/koan-browser/koan/issues/374)-style issues and the next-Beta early warning
([#731](https://github.com/koan-browser/koan/issues/731)) up to date. Routine and runbooks:
[chromium-releases.md](chromium-releases.md), `docs/REBASE.md`.

Cost today (2026-12-05): 328 patches; 158.0.8127.109 fails 5, M159 fails 72, M160 Beta fails 92.

## Builds and CI

A full build is many hours, so builds run only in GitHub Actions; there is no Chromium checkout on the maintainers'
Macs.

| Workflow                      | When                                         | Does                                                      |
| ----------------------------- | -------------------------------------------- | --------------------------------------------------------- |
| `ci.yml`                      | Every PR                                     | Patches apply, Python tests, clang-format, shellcheck, policy checks |
| `mac-compile.yml`             | PRs changing C++ or patches                  | Compiles changed files on a macOS runner (no link)        |
| `macos.yml` / `macos-chain.yml` / `macos-build.yml` | Nightly, dispatch, `macos-build` label | Chained build jobs, signed `.dmg`, `nightly` pre-release |
| `linux.yml` / `linux-chain.yml` / `linux-build.yml` | Nightly, dispatch, `linux-build` label | Build and Flatpak; on `develop` also the old build's unit and browser tests. On `rethink/v1` they build the new base ([linux-ci](linux-ci.md), "New base alpha") |
| `chromium-releases.yml`       | Scheduled                                    | Watches Chromium releases, patch checks                   |
| `release.yml`                 | Release                                      | Versioned GitHub release                                  |

Details: [macos-ci.md](macos-ci.md), [linux-ci.md](linux-ci.md), [mac.md](mac.md) (the Mac build and official
builds), [mac-local-release.md](mac-local-release.md), [build.md](build.md) (Linux build machine; historical),
release process in `docs/RELEASING.md`.

## Testing

| Kind                | Where                                    | Runs                                    |
| ------------------- | ---------------------------------------- | --------------------------------------- |
| Unit                | `src/**/*_unittest.cc` → `koan_unittests` | linux-build and nightlies               |
| Browser             | `src/test/browser` → `koan_browsertests`  | Some in linux-build, the rest by hand   |
| End-to-end          | `scripts/e2e/*.mjs` (UI DevTools + CDP)   | Against a real build, off-screen        |
| Mac user flows      | `scripts/mac/video/`, catalogue [user-flows.md](user-flows.md) | On a Mac build             |
| Static              | `scripts/ci/*`, `scripts/tests/`          | Every PR                                |

Which test to write: CONTRIBUTING.md, "Which test to write". Behaviour Koan relies on in upstream is guarded by
tests listed in [upstream/behaviour-guards.md](../upstream/behaviour-guards.md).
