**Koan alpha for Linux**, built from `develop` at TODO(release): commit, on Chromium TODO(release): version. TODO(release): two or three sentences on what this alpha brings.

> [!WARNING]
> **This is an alpha of the rebuilt Koan.** It's for early testers. Expect rough edges, and back up anything you can't lose.
> - Several features of Koan 0.0.4 and older are not back yet ([docs/USAGE.md](https://github.com/koan-browser/koan/blob/develop/docs/USAGE.md)).
> - Settings and profile formats may change between alphas.
> - No updates: install each alpha by hand.
> - Security fixes from Chromium are applied on a best-effort basis, not on Chrome's schedule.

## Install

Linux on x86_64, as a Flatpak. Install it for your user and start it:

```sh
flatpak install --user --reinstall ./TODO(release): file name
flatpak run dev.koan.Koan
```

The first install fetches the Freedesktop runtime from Flathub. It replaces an installed Koan (the same app id) and opens the same profile, `~/.var/app/dev.koan.Koan/config/koan`. Check the file against its `.sha256`.

No macOS build yet.

## Known issues

TODO(release): what's broken, each with its issue.

Please report problems on [GitHub Issues](https://github.com/koan-browser/koan/issues/new/choose).
