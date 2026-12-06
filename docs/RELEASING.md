# Releasing Koan

How a build of Koan reaches people today, on the new base (Chromium 159, the Lit shell). It is a Linux alpha, published
by hand as a GitHub pre-release. There is no Mac release, no tagged release, no update feed and no Flatpak
repository for the new base yet.

The old build's release process (`release.yml`: signed Mac app, Flatpak repository, `koan-update.json`, Latest
releases `v0.0.1-alpha.1` to `v0.0.4-alpha.1`) is gone with that build; it is described in
[this file on `develop` before the new base](https://github.com/koan-browser/koan/blob/2f66b654e9/docs/RELEASING.md).

## Channels

| Channel | What it is | Where |
|---|---|---|
| **Nightly** | The Flatpak (and, once it builds, the Mac `.dmg`) of `develop`, every night that something going into the app changed. Replaced each time. | Rolling pre-releases [`nightly-linux`](https://github.com/koan-browser/koan/releases/tag/nightly-linux) (`linux.yml`) and [`nightly`](https://github.com/koan-browser/koan/releases/tag/nightly) (`macos.yml`) |
| **Alpha (Linux)** | A nightly the maintainer has installed and tried, copied to a pre-release of its own. | [`alpha-linux`](https://github.com/koan-browser/koan/releases/tag/alpha-linux), a pre-release, never **Latest** |
| Mac | Not yet: the Mac build of the new base hasn't run (`.agents/notes/architecture/macos-ci.md`, "New base"). | |

Every new-base release is a GitHub **pre-release** with `--latest=false`. Why: the old build's installs (0.0.4 on)
look for updates in `releases/latest` (`koan-update.json`) and in Koan's Flatpak repository on GitHub Pages. A Latest
release or a repository commit would move every one of them onto the new base, which doesn't have most of the old
build's features yet. Moving them is the owner's call
([decision](../.agents/notes/decisions/2026-12-06-linux-alpha-new-base.md)).

## Versions

`VERSION` only names the files: nightlies are `Koan-<VERSION>-<commit>-x86_64.flatpak`, and the alpha keeps the
nightly's file name. The app itself shows Chromium's version (the old build's `//koan/version`, `KoanVersion` and
`koan --version` are gone). `CHANGELOG.md` and `docs/releases/` list the old build's tagged releases only.

## Cutting the Linux alpha

All manual, from a clone with `gh` signed in to an account that can write releases.

1. **Build.** `develop`'s nightly (`linux.yml`, 01:53 UTC) builds the Flatpak and updates `nightly-linux`. For a build
   now: `gh workflow run linux.yml --ref develop`. A first build on a new Chromium is a full one (~9-10 h, 2
   slices); later ones are incremental.
2. **Try it.** Download the bundle and install it away from your own Koan, then check it starts, draws the shell and
   loads a page (`.agents/notes/architecture/linux-ci.md`, "Testing a bundle locally"):

   ```sh
   gh release download nightly-linux -R koan-browser/koan -D dist
   (cd dist && sha256sum -c ./*.sha256)
   ```

3. **Publish.** Copy it to `alpha-linux`, replacing the previous alpha. `<sha>` is the commit in the bundle's name
   (and in the nightly's notes):

   ```sh
   gh release delete alpha-linux -R koan-browser/koan --cleanup-tag --yes   # if there is one
   gh release create alpha-linux dist/Koan-*.flatpak dist/Koan-*.flatpak.sha256 -R koan-browser/koan \
     --target <full sha> --prerelease --latest=false \
     --title "Koan alpha for Linux ($(date -u +%Y-%m-%d), <sha>)" --notes-file notes.md
   ```

   `notes.md` from [docs/releases/TEMPLATE.md](releases/TEMPLATE.md): what's in it, how to install, known issues.
   Never `--latest`, never without `--prerelease` (see Channels).
4. **Tell people.** docs/USAGE.md, "Installing the Linux build", links the `alpha-linux` release; fix it if the
   install steps changed.

What isn't there: no signed tag, no Flatpak repository commit, no update manifest, no in-app updates. A user gets the
next alpha by installing the new bundle (`flatpak install --user --reinstall`).

## What "Alpha" promises

- Settings and profile formats may change between alphas, without a migration.
- Chromium's security fixes are taken on a best-effort basis, not on Chrome's schedule
  ([REBASE.md](REBASE.md)).
- No updates: install each alpha by hand.
- Installing the alpha replaces an installed old-build Koan (same app id, `dev.koan.Koan`) and opens its profile.

## Not yet

- **Mac release:** needs a Mac build that has run and been tried; signing (`scripts/ci/mac_codesign.sh`) is still
  there for it.
- **Tagged releases, updates and the Flatpak repository** for the new base: after the owner decides to move old-build
  users over. The old workflow and scripts are on `develop`'s history (above) to start from.
- **Official (ThinLTO + PGO) builds:** removed from the new base
  ([decision](../.agents/notes/decisions/2026-12-06-no-local-official-build.md)).
- **Developer ID signing and notarisation** for the Mac: needs an Apple Developer account.
