# Releasing Koan

How Koan builds and releases reach users on Chromium 159 (`develop`):

- **Tagged Latest releases (`.github/workflows/release.yml`):** pushing a `v<VERSION>` tag on `develop` (with matching `VERSION` and completed `docs/releases/<VERSION>.md`) runs incremental macOS + Linux builds, commits the Linux Flatpak to Koan's GPG-signed OSTree repository, signs the macOS `.app` and `koan-update.json` (behind the `release` environment approval), publishes all six release assets as **Latest**, and deploys the updated Flatpak repository to GitHub Pages (`.github/workflows/flatpak-pages.yml`).
- **Nightlies (`linux.yml`, `macos.yml`):** scheduled/manual rolling pre-releases (`nightly-linux`, `nightly`) on `develop`.

Historical reference: [the pre-rethink `RELEASING.md` (`2f66b654e9`)](https://github.com/koan-browser/koan/blob/2f66b654e9/docs/RELEASING.md).

## Channels

| Channel | What it is | Where |
|---|---|---|
| **Latest release (`v*`)** | Signed macOS `.dmg` + GPG-signed Linux `.flatpak`, `koan-update.json`, and `koan-flatpak-repo.tar` via `.github/workflows/release.yml`. | [Releases](https://github.com/koan-browser/koan/releases/latest) & [Flatpak repo](https://koan-browser.github.io/koan/) |
| **Nightly** | Rolling pre-releases of `develop` (`linux.yml`, `macos.yml`). | [`nightly-linux`](https://github.com/koan-browser/koan/releases/tag/nightly-linux) & [`nightly`](https://github.com/koan-browser/koan/releases/tag/nightly) |

## Cutting a tagged release (`release.yml`)

1. Bump `VERSION`, add finished `docs/releases/<VERSION>.md` (with `@DMG@`, `@SHA256@`, `@FLATPAK@`, `@FLATPAK_SHA256@`, and no `TODO(release)`), and prepend `CHANGELOG.md`.
2. Merge to `develop` (using a merge commit so incremental CI base ancestry stays intact), then push annotated tag `v<VERSION>`.
3. Let `build` (macOS) and `build-linux` (Linux) finish incremental builds, then approve the `release` environment in GitHub Actions so `flatpak-repo`, `publish`, and `pages` publish the release and deploy GitHub Pages.

## Versions

`VERSION` holds SemVer `MAJOR.MINOR.PATCH[-stage.N]` and must increase monotonically across `v*` tags (`scripts/ci/release_info.py check` enforces tag matching, completed notes, and growing `CFBundleVersion`). `scripts/ci/mac_package.sh` stamps `KoanVersion`, `CFBundleShortVersionString`, and `CFBundleVersion` into `Koan.app/Contents/Info.plist` when `KOAN_RELEASE=1`.

## What "Alpha" promises

- Settings and profile formats may change between alphas, without a migration.
- Chromium's security fixes are taken on a best-effort basis, not on Chrome's schedule ([REBASE.md](REBASE.md)).
- Existing `0.0.4-alpha.1` installs on macOS and Linux Flatpak receive `0.0.5-alpha.1` via `koan-update.json` and the Flatpak repository; Linux Flatpak updates continue via `flatpak update` / GNOME Software, while future macOS alphas install from the `.dmg` until the new-base in-app updater lands.
