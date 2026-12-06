<img src="branding/logo.svg" width="100px" align="left" alt="Koan logo">

### `Koan`

[![CI](https://github.com/koan-browser/koan/actions/workflows/ci.yml/badge.svg?branch=develop)](https://github.com/koan-browser/koan/actions/workflows/ci.yml)

Koan is a keyboard-first desktop browser on Chromium: tabs in a sidebar, a URL bar that also runs commands, and room
for local AI agents to work in background tabs of their own, in your real browser, without taking over yours.

> [!NOTE]
> **Alpha, being rebuilt.** This is the new base: Chromium 159 with a small set of patches and a new UI (a Lit WebUI
> shell). Linux x86-64 comes first, as a Flatpak; the macOS build of the new base hasn't run yet. Several features of
> the older builds (0.0.4 and before, Chromium 158) are not back.

- **Use it:** [docs/USAGE.md](docs/USAGE.md): installing the Linux alpha, what works today, shortcuts.
- **Agents:** through [OpenCode Browse](https://github.com/anomalyco/browse); see
  [Agent control](docs/USAGE.md#agent-control).
- **Report a bug or ask for a feature:** [GitHub Issues](https://github.com/koan-browser/koan/issues/new/choose).
  Security issues: [SECURITY.md](SECURITY.md).

### Building from the repository

Linux x86-64, with what Chromium's
[Linux build instructions](https://chromium.googlesource.com/chromium/src/+/main/docs/linux/build_instructions.md) ask
for (16 GB of RAM or more, about 100 GB of disk). The first build takes many hours; later ones rebuild only what
changed.

```sh
./scripts/bootstrap.sh          # depot_tools and Chromium at CHROMIUM_VERSION
./scripts/apply_patches.sh      # link chromium/src/koan -> src/, apply patches/
./scripts/apply_branding.sh     # Koan's name and logos
./scripts/build.sh              # development build: chromium/src/out/Koan/chrome
chromium/src/out/Koan/chrome --user-data-dir="$PWD/.tmp/profile"
```

The UI is in `shell/` and is compiled into the binary. To change it without rebuilding Chromium, build it on its own
and point Koan at it:

```sh
(cd shell && pnpm install && pnpm build)    # or pnpm dev to rebuild on save
chromium/src/out/Koan/chrome --user-data-dir="$PWD/.tmp/profile" --koan-shell-source="$PWD/shell/out"
```

How Koan changes Chromium, the checks to run and how to send a change: [CONTRIBUTING.md](CONTRIBUTING.md). For agents
working on the code: [AGENTS.md](AGENTS.md). Releases: [docs/RELEASING.md](docs/RELEASING.md).

#### License

Koan's own code is under the [MIT License](LICENSE). Chromium's code and the patches to it keep Chromium's license,
and the bundled uBlock Origin is a separate program under the GPL-3.0; see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Koan is an independent project and isn't affiliated with Google or
the Chromium project.
