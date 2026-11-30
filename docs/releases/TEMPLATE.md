**Koan X.Y.Z (Alpha).** TODO(release): two or three sentences on what this release brings.

> [!WARNING]
> **This is an alpha.** It's for early testers. Expect rough edges, and back up anything you can't lose.
> - Settings and profile formats may change between alpha versions.
> - Security fixes from Chromium are applied on a best-effort basis, not on Chrome's schedule.
> - The known issues are listed below.

## Download

### macOS

**@DMG@**: macOS on Apple Silicon (M1 and later). Intel Macs aren't supported.

The SHA-256 checksum is in the `.sha256` file next to it:

```
@SHA256@  @DMG@
```

### Linux

**@FLATPAK@**: Linux on x86_64, as a Flatpak.

The SHA-256 checksum is in the `.sha256` file next to it:

```
@FLATPAK_SHA256@  @FLATPAK@
```

### Updating

Koan updates itself: on the Mac it downloads the new version and installs it when you restart, and the Linux Flatpak updates from [Koan's Flatpak repository](https://koan-browser.github.io/koan/) and offers **Restart to update**.

TODO(release): if this release moves the Flatpak's runtime (`runtime-version` in `flatpak/dev.koan.Koan.yml`), say: "On Linux, after **Restart to update**, quit Koan and start it once more, so that it runs on the new runtime." If it adds Flatpak permissions (`finish-args`), say: "On Linux, Koan can't update itself to this version, since it asks for new permissions: run `flatpak update --user dev.koan.Koan` and confirm them." Otherwise remove this paragraph.

### Installing on macOS

1. Quit Koan if it's running. Open the DMG and drag **Koan** to **Applications**, replacing the old copy.
2. Koan isn't signed with an Apple Developer ID yet, so macOS blocks it the first time it opens: *"Apple could not verify 'Koan' is free of malware"*. Allow it once, either way:
   - **Terminal:** `xattr -dr com.apple.quarantine /Applications/Koan.app`
   - **Or:** click **Done**, open **System Settings → Privacy & Security**, and click **Open Anyway** next to the message about Koan.

### Installing on Linux

Install the Flatpak for your user and start it ([Installing the Linux build](https://github.com/koan-browser/koan/blob/develop/docs/USAGE.md#installing-the-linux-build)):

```sh
flatpak install --user ./@FLATPAK@
flatpak run dev.koan.Koan
```

Or straight from Koan's Flatpak repository: `flatpak install --user https://koan-browser.github.io/koan/dev.koan.Koan.flatpakref`. The first install fetches the Freedesktop runtime from Flathub. Over a Koan installed from a 0.0.3 or older file, add `--reinstall` to the install command once; later releases come by themselves. Your profile stays, in `~/.var/app/dev.koan.Koan/config/koan`.

## What's new in X.Y.Z

TODO(release): the changes people notice, grouped by area, each with its pull request.

## Known issues

TODO(release): what's still broken, with its issue.

## Build

- Built from the tag `vX.Y.Z` on `develop`, on Chromium TODO(release), by GitHub Actions.
- **Mac:** arm64, signed with Koan's own release certificate, the same for every release. It isn't a Developer ID and the app isn't notarised.
- **Linux:** an x86_64 Flatpak, its commit signed with the GPG key of Koan's Flatpak repository. Check the file against its `.sha256`.
- Both are listed in `koan-update.json`, signed with Koan's update key, which is how Koan learns about the next release.

Please report problems on [GitHub Issues](https://github.com/koan-browser/koan/issues/new/choose).
