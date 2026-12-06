# The new base's first Linux alpha is a separate pre-release, not a tagged release; Widevine in every Linux build

> Date: 2026-12-06 · Status: agent decision, owner to review · Decided by: agent, on the owner's work order
> ([owner answers](2026-12-06-owner-answers-leftovers-order.md): "Widevine and an installable Linux alpha (Flatpak) of
> the new base")

- **Widevine on in the dev build too** (`build/koan.gn`, `enable_widevine = true`), not only in
  `build/koan-release.gn`: the owner and agents check DRM on `out/Koan`, and the change cost 87 recompiles plus links
  (two minutes), not a rebuild. Component-updated CDM, as before; nothing bundled.
- **Ship the alpha as a pre-release of its own** (suggested tag `alpha-linux`, `--prerelease --latest=false`), from a
  `linux.yml` run dispatched on `rethink/v1`, not through `release.yml`.
  Why: `release.yml` makes a **Latest** release with `koan-update.json` and commits the bundle into Koan's Flatpak
  repository on GitHub Pages; every installed old-build Koan (0.0.4 on, from the repository or a `.flatpakref`)
  would then update itself onto the new base, which doesn't have most of the old build's features yet. A
  pre-release is skipped by `releases/latest` (the old updater's manifest URL) and touches no repository. It also
  needs a Mac leg that the new base doesn't have yet. Moving existing users onto the new base is the owner's call.
- **Same app id `dev.koan.Koan`.** Installing the alpha bundle replaces an installed old-build Koan and opens its
  profile (`~/.var/app/dev.koan.Koan/config/koan`) with the new base. Not tried on a real old profile. A separate id
  (`dev.koan.Koan.Alpha`) would avoid that but splits the app id, desktop file and profile path; the release notes
  warn instead.
- **Flatpak sandbox holes cut to what the new base uses:** the other browsers' folders for Koan's old importer and the
  Flatpak icon folders are gone; Firefox's three folders that Chromium's own Linux import reads stay, read-only.
- **No `--user-data-dir` Widevine fix in the Flatpak yet.** cobalt exposes the default profile's `WidevineCdm` to the
  sandbox; the old build re-pointed it at the running profile with a patch on `chrome_content_browser_client.cc`
  ([#617](https://github.com/koan-browser/koan/issues/617)). The default profile is what alpha users run; the patch
  comes back only if someone needs DRM in another profile folder.

Consequence / code: `build/koan.gn`, `flatpak/`, `scripts/ci/linux_package.sh`, `scripts/ci/linux_build_slice.sh`,
`.github/workflows/linux-chain.yml`, `.github/workflows/linux-build.yml`,
[drm-video](../features/drm-video.md), [linux-ci](../architecture/linux-ci.md) ("New base alpha").
