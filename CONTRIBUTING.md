# Contributing to Koan

Thanks for your interest in Koan. This guide covers how to report issues,
set up a development build, and get a change merged. Everyone taking part
is expected to follow the [Code of Conduct](CODE_OF_CONDUCT.md).

- [Before you start](#before-you-start)
- [Development setup](#development-setup)
- [How Koan changes Chromium](#how-koan-changes-chromium)
- [Code style](#code-style)
- [Testing](#testing)
- [Commits](#commits)
- [Pull requests](#pull-requests)
- [Releases and Chromium updates](#releases-and-chromium-updates)
- [Licensing](#licensing)

## Before you start

### Issues

- Search the [existing issues](https://github.com/koan-browser/koan/issues)
  before opening a new one.
- Use the bug report or feature request template, and be specific: the
  Koan version, your desktop (e.g. GNOME 48 on Wayland), the steps to
  reproduce, and what you expected.
- Check whether the problem goes away when you switch the Koan feature off
  in `chrome://flags`. If it doesn't, it's probably a Chromium bug and
  belongs on the [Chromium tracker](https://issues.chromium.org).
- Give the issue a type label and an area label ([Labels](#labels)). The
  templates add `bug` or `enhancement`; a maintainer adds the rest if you
  can't.
- Report security vulnerabilities privately, as described in
  [SECURITY.md](SECURITY.md), never in a public issue.

### Contributions

- For anything beyond a small fix, start with an issue, and wait for a
  maintainer to confirm the bug or agree on the feature before writing code.
  A Chromium build is expensive, so agreeing on the approach first saves
  everyone time.
- To work on an existing issue, comment on it so others know.
- Koan follows Zen's behaviour. When a change is about how something
  should behave, say how Zen does it. Zen's source is the reference, and
  [docs/ZEN_PARITY.md](docs/ZEN_PARITY.md) records where Koan matches or
  deliberately differs.
- AI-assisted contributions are welcome. You're responsible for every line
  you submit: understand it, build it and test it yourself.

## Development setup

### Requirements

- Koan ships for macOS on Apple Silicon, built on a Mac (see
  [macOS](#macos) below), and as a nightly Flatpak for Linux x86-64, built by
  CI (`.agent/notes/linux-ci.md`). Day-to-day development, the static checks
  and the off-screen e2e tests run on Linux x86-64 (X11 or Wayland): Koan
  is developed on an Arch-based distribution, and any distribution that can
  build Chromium should work. There is no Windows build.
- 16 GB of RAM (more is better), and 100 GB or more of free disk space.
- The tools Chromium's
  [Linux build instructions](https://chromium.googlesource.com/chromium/src/+/main/docs/linux/build_instructions.md)
  list. `scripts/bootstrap.sh` installs depot_tools and runs Chromium's
  dependency hooks for you.

### Getting the source and building

```sh
git clone https://github.com/koan-browser/koan.git && cd koan
./scripts/bootstrap.sh          # depot_tools and the Chromium revision in CHROMIUM_VERSION
./scripts/apply_patches.sh      # link chromium/src/koan -> src/, apply patches/
./scripts/apply_branding.sh     # Koan's name and logos
./scripts/build.sh              # development build: chromium/src/out/Koan/chrome
```

The first build takes 10–15 hours on an 8-core machine. After that,
changes to Koan's code (`src/`) rebuild in minutes. `JOBS=<n>` limits
parallel compile jobs, and each job can take about 1 GB of RAM.
`KOAN_CONFIG=release` builds the optimised `out/Release` configuration
instead.

### macOS

Just want Koan on your Mac? Follow [docs/BUILDING-MAC.md](docs/BUILDING-MAC.md):
clone, run `scripts/build.sh`, done. This section is the maintainer's setup.

Koan's product is the macOS app for Apple Silicon. It builds from source
with the same scripts as on Linux. You need:

- An Apple Silicon Mac with the full **Xcode** (not only the Command Line
  Tools). The scripts use `DEVELOPER_DIR`, not `xcode-select`.
  Install its Metal toolchain too (a separate download since Xcode 26,
  needed for ANGLE's shaders): `xcodebuild -downloadComponent MetalToolchain`.
- About **60 GB** of free disk: roughly 30 GB for the checkout and the rest
  for `out/Koan`. `build/koan-mac.gn` builds without debug symbols to keep
  it small.

Nothing else: the logo PNGs the Mac needs are rendered on Linux and
committed in `branding/mac/rendered/`, and only Xcode's `iconutil` and
`actool` run on the Mac. The scripts run with macOS's own bash 3.2 and BSD
tools.

**Signing.** An unsigned build is signed ad hoc, and its signature changes
with every rebuild, so macOS stops recognising it for the Keychain item that
holds your cookie and password key ("Koan Safe Storage") and asks again.
To keep it stable, run `scripts/mac_signing_identity.sh create` once: it
makes a self-signed code-signing certificate in a keychain file inside your
Koan folder (nothing in your login keychain is touched or deleted; the
keychain search list is recorded and put back as it was), and
`scripts/build.sh` then signs every build with it. The next launch may ask
for your **login keychain password** to let Koan read "Koan Safe Storage":
type it and choose "Always Allow". Skip all this and builds stay ad hoc
signed (saved logins may reset after a rebuild). To undo it, delete
`<your Koan folder>/keychains/koan-signing.keychain-db`; `KOAN_SIGN=0` skips
signing for one build. The keychain's password is public on purpose: it only
guards a key that signs local builds. Start Koan from Finder or `open` when
you check the keychain behaviour, not through `run_mac.sh` (its `env.sh`
redirects `HOME`). Details, the Apple Development option and the static check
`scripts/mac_signing_check.sh selftest`: `.agent/notes/mac.md`.

**Everything stays in one folder**, e.g. `~/work/koan-mac`, so Chromium's
tools (depot_tools, vpython, CIPD, siso) and Apple's don't scatter caches
across your home directory. The folder's `env.sh` points `HOME`, `TMPDIR`
and the tool caches into it. Without it, the scripts use `.cache/mac` in the
clone as the folder (what a friend's clone does), so source it on a Mac that
has one:

```sh
# ~/work/koan-mac/env.sh, with Koan cloned to ~/work/koan-mac/koan.
# Source this before any Koan command on this Mac.
export KOAN_MAC="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" && pwd)"
export HOME="$KOAN_MAC/home"
export TMPDIR="$KOAN_MAC/tmp"
export XDG_CACHE_HOME="$KOAN_MAC/home/.cache"
export XDG_CONFIG_HOME="$KOAN_MAC/home/.config"
export VPYTHON_VIRTUALENV_ROOT="$KOAN_MAC/home/.vpython-root"
export CIPD_CACHE_DIR="$KOAN_MAC/home/.cipd-cache"
export DEPOT_TOOLS_METRICS=0
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
export PATH="$KOAN_MAC/koan/depot_tools:$PATH"
```

```sh
source ~/work/koan-mac/env.sh && cd "$KOAN_MAC/koan"
./scripts/bootstrap.sh          # Chromium for target_os mac, at CHROMIUM_VERSION
./scripts/apply_patches.sh
./scripts/apply_branding.sh     # also builds the app icon (iconutil, actool)
./scripts/build.sh              # build/koan-mac.gn: chromium/src/out/Koan/Koan.app
./scripts/run_mac.sh            # test run, profile in $KOAN_MAC/profile
```

`JOBS` defaults to 2, 4 or 6 compile jobs depending on the memory free when
the build starts; set it to override.

What still lands outside the folder:

- Xcode itself, in `/Applications`.
- The app, when you use it day to day (opened from Finder or the Dock):
  its profile in `~/Library/Application Support/Koan`, its cache in
  `~/Library/Caches/Koan`, its preferences and saved window state under
  `~/Library` (`dev.koan.Koan`), a code-signing clone under `/var/folders`,
  and its "Koan Safe Storage" item in the login keychain.
  `scripts/run_mac.sh` keeps a test run inside the folder instead.
- Possibly some caches of Apple's tools under `/var/folders` (e.g. `xcrun`'s
  lookup cache). The scripts point Apple's tools at the folder's home
  (`CFFIXED_USER_HOME`), but not every tool honours it.

A local build is meant for your own use. Without the signing identity
above, each rebuild changes its ad-hoc signature, so macOS asks again for
access to the keychain item. The off-screen test tools (`scripts/e2e/`,
`shot_ui.sh`, ...) use Linux's headless Ozone platform, so they run on the
Linux development machine; the Mac has its own harness in `scripts/mac/`.

### macOS nightly build

[`.github/workflows/macos.yml`](.github/workflows/macos.yml) builds
`Koan.app` on GitHub's free macOS runners every night from `develop`, and
publishes `Koan-<version>-<sha>-arm64.dmg` as a run artifact and as the
rolling `nightly` pre-release (see
[Installing the macOS build](docs/USAGE.md#installing-the-macos-build)).
It is the only place the Mac code is compiled without the maintainer's
Mac, so it catches Mac-only build errors.

- It uses the same scripts as above (`bootstrap.sh`, `apply_patches.sh`,
  `apply_branding.sh`, `build.sh` with `build/koan-mac.gn`), with
  `scripts/ci/mac_env.sh` as the runner's `env.sh`.
- A first build takes much longer than GitHub's 6-hour job limit, so it
  runs as a chain: a fetch job, then build jobs that each build for about
  5 hours and hand `out/Koan` on to the next as an artifact, then a
  packaging step and the release. A full build takes about 16 hours
  (4 build jobs).
- Runs of `macos.yml` and releases are incremental: they start from the
  newest trusted build's tree and `out/Koan` (a develop nightly or a
  release) and rebuild only what changed. A new `CHROMIUM_VERSION`,
  branding or other fetch input, or Xcode, or no trusted build in the last
  14 days, means a full build: the first one after the change, whichever
  kind it is. Only runs that built develop itself (the nightly, a manual run
  on develop) and releases leave such a base; a labelled pull request builds
  on it but never becomes one, so unmerged code is never linked into what
  users install ([docs/RELEASING.md](docs/RELEASING.md#how-releases-are-built)).
- **It never runs on pushes.** A run can still be a full build of about
  16 hours, so it runs only nightly or when asked for. To build a branch or pull
  request with Mac-specific code (a compile check plus a .dmg to try):
  - add the **`macos-build` label** to the pull request (builds its head
    once; remove and add the label again for another run), or
  - `gh workflow run macos.yml -f ref=<branch>` (or
    `-f ref=refs/pull/<n>/head`), or "Run workflow" on the Actions tab.

  Pull requests from forks are never built automatically. On every pull
  request, `ci.yml` lints the workflows (actionlint) and scripts
  (shellcheck), which is the cheap check for changes to the Mac build, and
  `mac-compile.yml` compiles the C++ files it changes for the Mac (below).
- The nightly is skipped when nothing that goes into the app (`src/`,
  `patches/`, `branding/`, `build/`, `scripts/`, `CHROMIUM_VERSION`, the
  macOS workflows) changed since the commit the `nightly` release was built
  from. Manual runs always build.
- **If a job fails** for a reason outside the code (a network error, a
  runner problem), use "Re-run failed jobs": the run carries on from the
  last job that finished, with the same commit (the build artifacts are
  kept for 2 days). A fix in the code needs a new run.

How it works and what was measured: [.agent/notes/macos-ci.md](.agent/notes/macos-ci.md).

### Repository layout

| Path | Contents |
|---|---|
| `src/` | All of Koan's code, built as GN `//koan` (symlinked as `chromium/src/koan`) |
| `patches/` | Hook patches for Chromium: one `<upstream path>.patch` per changed upstream file |
| `branding/` | Logo sources (SVG) and the macOS app icon (`mac/AppIcon.icon`). `scripts/apply_branding.sh` renders them into Chromium; the logo rules are in docs/BRANDING.md |
| `build/` | GN arguments: `koan.gn` (development), `koan-release.gn` (release), `koan-mac.gn` (macOS) |
| `scripts/` | Bootstrap, build, patch and branding tools, and test helpers |
| `scripts/e2e/` | End-to-end tests that drive a real Koan build off-screen |
| `docs/` | User and maintainer documentation |
| `.agent/notes/` | Design notes, research, decisions and review records |
| `chromium/`, `depot_tools/` | The Chromium checkout and its tools (not tracked) |

## How Koan changes Chromium

Koan keeps its distance from upstream code so that moving to a new Chromium
version stays cheap.

- **Koan's code lives in `src/`.** New views, controllers, prefs and features
  go there, in `namespace koan`.
- **Upstream changes are hook patches.** When Chromium needs to call into
  Koan, add the smallest possible hook: a few lines that call a `//koan`
  function, plus the `BUILD.gn` dependency. Don't move upstream logic into a
  patch.
  1. Edit the file in `chromium/src`.
  2. Run `./scripts/apply_patches.sh export` to refresh `patches/`.
  3. Add a row for the new hook to the hook table in
     [docs/REBASE.md](docs/REBASE.md).
- **Never change global compile flags, include paths or widely included
  headers** unless a maintainer agrees. Any of these forces a full rebuild
  of Chromium.
- **Product name and logos** go through `scripts/apply_branding.sh`, not
  patches. After changing `branding/*.svg`, run
  `scripts/apply_branding.sh --render-mac` on Linux and commit
  `branding/mac/rendered/`.
- **Every user-visible feature is behind a flag:** a `koan::features`
  `base::Feature` with a `chrome://flags` entry. That lets users and bug
  reports turn it off.

## Code style

- Follow [Chromium's C++ style](https://chromium.googlesource.com/chromium/src/+/main/styleguide/c++/c++.md)
  and the conventions of the surrounding code. Prefer existing Chromium and
  Koan patterns over new abstractions.
- Format C++ with clang-format 22.1.8 and the repository's `.clang-format`:
  `git ls-files 'src/*.cc' 'src/*.h' | xargs clang-format --style=file -i`.
- Format GN files (`BUILD.gn`, `*.gni`) with `gn format`, never with clang-format (it reads them as C++ and corrupts
  the comments; `.clang-format-ignore` stops it). `scripts/ci/check_gn_format.sh` checks them; files that predate it are
  listed in `scripts/ci/gn_format_exceptions.txt`.
- New files start with Koan's license header:

  ```cpp
  // Copyright 2026 The Koan Authors
  // Use of this source code is governed by the MIT license that can be
  // found in the LICENSE file.
  ```

  A file that **ports Zen Browser's code, data tables, SVG paths, strings or
  style values** (more than matching a behaviour or a few numbers) is
  covered by Zen's MPL-2.0 instead. Give it this header, list it in
  [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md), and keep the ported
  material in as few files as practical:

  ```cpp
  // This Source Code Form is subject to the terms of the Mozilla Public
  // License, v. 2.0. If a copy of the MPL was not distributed with this
  // file, You can obtain one at https://mozilla.org/MPL/2.0/.
  //
  // Contains material ported from Zen Browser, Copyright the Zen Browser
  // contributors (https://github.com/zen-browser/desktop), MPL-2.0:
  //   ZenSomething.mjs
  // Koan's changes, Copyright 2026 The Koan Authors, are under the same
  // licence.
  ```

- **UI colours and shapes come from tokens.** Use Chromium or Koan colour
  IDs, mapped in a colour mixer, and shared radius and inset constants. Never
  hard-code `SkColor`s or radii, so themes can restyle the whole UI.
- Comment what isn't obvious from the code, such as why a hook exists or
  which Zen behaviour a value comes from. Don't leave dead code or
  commented-out code behind.

## Testing

CI ([`.github/workflows/ci.yml`](.github/workflows/ci.yml)) runs on every
pull request. It checks that:

- every patch applies to the Chromium revision in `CHROMIUM_VERSION`;
- the Python unit tests (the branding rules) pass;
- clang-format, shellcheck and `node --check` find no problems.

When a pull request changes C++ in `src/` or a patch, "Mac compile (changed
files)" ([`mac-compile.yml`](.github/workflows/mac-compile.yml)) compiles
the changed files on a macOS runner with the Mac build's own flags, on top
of the newest nightly's tree and `out/Koan` (11-16 minutes). It catches
code that only the Mac rejects, such as a helper used only under
`BUILDFLAG(IS_LINUX)` that is unused or unreachable on the Mac under
`-Werror` (#598, #705). It doesn't link, and it compiles at most 60 files:
the changed sources, a changed header's own `.cc`/`.mm` and its direct
includers in `src/`, and the upstream files changed patches touch
([`.agent/notes/macos-ci.md`](.agent/notes/macos-ci.md), "Mac compile check").

CI builds Chromium on Linux only for the nightly Flatpak and for a pull
request a maintainer labels `linux-build`. Those builds also build
`koan_unittests` and `koan_browsertests` and run all the unit tests and the
importer's and the folder limits' browser tests (`koan_import_browsertest.cc`,
`koan_folder_limits_browsertest.cc`) headless; a failure
fails the run and is named in the job summary
([`.agent/notes/linux-ci.md`](.agent/notes/linux-ci.md), "C++ tests"). The
other browser tests still run on your build.

Run the same checks locally before pushing:

```sh
scripts/ci/check_patches.sh
python3 -m unittest discover -s scripts/tests
git ls-files 'src/*.cc' 'src/*.h' | xargs clang-format --style=file --dry-run --Werror
shellcheck -S warning scripts/*.sh scripts/ci/*.sh scripts/e2e/*.sh
```

The macOS build runs separately, every night and on demand
([macOS nightly build](#macos-nightly-build)).

Browser behaviour is tested against a real build, off-screen, so nothing
opens on your desktop:

- `scripts/e2e/run.sh <test>` runs one end-to-end test from
  `scripts/e2e/<test>.mjs` (for example `layout`, `shortcuts`, `glance`,
  `workspaces`, `scrollbars`). The tests inspect native views through UI
  DevTools and send real input through the DevTools protocol.
- `scripts/shot_ui.sh <out.png> -- <url>` renders the whole browser window,
  UI included, to a screenshot.
- `scripts/run_profile.sh` runs Koan on a persistent test profile, which is
  useful for testing restarts and session restore.

Add an end-to-end test for new behaviour, and keep the existing ones
passing. For UI changes, compare your screenshots with Zen's.

Icons (`.agent/notes/koan-icons.md`) have two tests of their own:

- `koan_icons_unittests` (`src/browser/ui/vector_icons/koan_icons_unittest.cc`):
  the registry table, the gfx hook (a Chromium icon paints pixel-equal to its
  Koan icon) and the URL bar magnifier's ink. It is not in CI and not part of
  another test binary: build it with `scripts/build.sh koan_icons_unittests`
  and run `out/Koan/koan_icons_unittests`.
- `scripts/e2e/icons.mjs` checks which icon each surface paints, at which
  size. It reads `--koan-icon-trace=<file>`, a developer switch that only
  builds with DCHECKs have (it does nothing in a release build); run it with
  `scripts/e2e/run.sh icons`.

### Which test to write

Koan has three kinds of tests. Pick the cheapest one that can fail for the
reason you care about.

| Test | Use it for | Run it |
| --- | --- | --- |
| Unit test (`koan_unittests`, or the area's own target: `koan_shortcut_unittests`, `koan_views_unittests`, `koan_look_unittests`, `koan_icons_unittests`, `koan_agent_unittests`) | Pure logic: scoring and ordering, parsing and formatting, tables of data, colour maths, invariants of prefs. It must link without the browser. | `scripts/test_unit.sh`, a few seconds after a short build |
| Browser test (`koan_browsertests`) | State that lives in the browser's own objects: Spaces, pinned tabs, what Koan keeps in the session and gets back after a restart. | `scripts/test_browser.sh`, on request: it starts a browser per test |
| End-to-end test (`scripts/e2e`) | What the user sees and does: views, layout, input, menus, animations. | `scripts/e2e/run.sh <test>` |

#### Adding a unit test

1. Put the logic in a small `source_set` that depends on `//base` (and
   `//ui/base` or the like) only, not on `//chrome/browser`. If it sits in a
   big file next to views, move it out, as `koan_fuzzy_score.cc` and
   `koan_space_title.cc` were moved out of the command palette and the
   Spaces; keep the original call site a one-liner.
2. Write `foo_unittest.cc` next to `foo.cc` with plain gtest. If its area
   has a test target of its own (the shortcut table, views, colours, icons,
   agent control), list it there; otherwise in the `sources` of
   `koan_unittests` in `src/test/BUILD.gn`. Add the `source_set` to its
   `deps`.
3. Run `scripts/test_unit.sh --gtest_filter='Foo*'`.

Test the edge cases that an end-to-end run can't reach cheaply: empty input,
the largest and smallest values, malformed prefs, and each platform's branch
(`BUILDFLAG(IS_MAC)`). A test that reads a table (like the shortcut table's)
should check its invariants, so that a new row that breaks them fails at
once.

#### Adding a browser test

Derive from `InProcessBrowserTest`, put the file in `src/test/browser/` and
list it in `browsertests_impl` in `src/test/BUILD.gn`. `koan_browser_test_utils.h`
has helpers for Koan's controllers. To test a restart, write a `PRE_Foo` test
(the first browser, closed at the end) and a `Foo` test (the next one, on the
same profile and with "continue where I left off" set), as
`koan_session_restore_browsertest.cc` does. Use `chrome://` pages, which load
without a server.

End each `PRE_` run with `QuitLikeAUser()` (`koan_browser_test_utils.h`),
not a bare `FlushSession()`. A test quits within milliseconds, sooner than a
user could. A tab that hasn't committed its first navigation yet (a Space's
empty tab that Koan has just made or swapped in) has no navigation in the
session, the restore skips it, and a Space whose only tab it was is gone at
the next start (#819). And the browser test's own launch tab (`about:blank`)
joins the Space the session shows: `QuitLikeAUser()` shows the first Space,
so a Space under test keeps only its own tabs.

Both targets also build for macOS (`is_mac`), and the macOS CI can compile
them. Keep platform code in them behind `BUILDFLAG(IS_MAC)` too.

## Commits

Koan uses [Conventional Commits](https://www.conventionalcommits.org/en/v1.0.0/)
for commit titles and pull request titles, so the history and the pull
request list can be filtered by type and area.

- **Title:** `type(scope): summary`, 65 characters or fewer, so the
  squash-merged title with ` (#123)` stays within 72.
  - `type` is one of `feat`, `fix`, `perf`, `refactor`, `test`, `docs`,
    `build`, `ci`, `chore`, `style` or `revert`.
  - `scope` is the area it touches, in lower case: for example `sidebar`,
    `urlbar`, `spaces`, `glance`, `settings`, `agent`, `cli`, `updates`,
    `mac`, `e2e`, `patches`, `release`, `ci`, `notes` or `repo`.
  - `summary` says what Koan now does, in plain lower-case words (names
    keep their case), with no full stop.
  - A change that breaks something users or scripts rely on adds `!`
    (`feat(agent)!: ...`) and a `BREAKING CHANGE:` line in the body.

  For example:

  ```
  feat(glance): open Glance on Alt+click, like Zen
  fix(urlbar): restore the Cmd+L card after switching windows
  ci(mac): nightlies rebuild only what changed
  docs(parity): Koan vs Zen parity matrix
  chore(release): 0.0.3-alpha.1
  ```
- **Body:** if the title isn't enough, explain why the change was made and
  anything a reviewer or a future rebase needs to know.
- **History:** keep it tidy. Fold fixes into the commit they fix
  (`git commit --fixup` and an interactive rebase), and split large changes
  into commits that each build.

## Pull requests

- Branch from `develop` with a name that starts with the type (`feat/…`,
  `fix/…`, `docs/…`, `build/…`, `ci/…`), and open the pull request against
  `develop`.
- **Title:** a Conventional Commits title, as in [Commits](#commits). It
  becomes the commit on `develop` when the pull request is squash-merged.
- Keep each pull request to one issue, and link it with `Fixes #123`. If an
  issue is only partly done, write `Part of #123` and list what's left.
- **Description:** fill in the template, in this order:
  1. **Problem:** what was wrong or missing, and who it affects.
  2. **Solution:** what the pull request changes to solve it, naming the
     files and the behaviour. For behaviour or UI changes, also how Zen does
     it, and where Koan differs and why.
  3. **How it's confirmed:** the evidence that it works: what you built and
     ran (Mac steps, e2e and unit tests, CI runs, with links), screenshots
     or a short video for UI changes, and anything that failed or that you
     couldn't test.

  Mark the pull request as a draft until it builds and its tests pass.
- **Labels:** give it a type label and an area label (see [Labels](#labels)).
- Update [docs/USAGE.md](docs/USAGE.md) for new features and shortcuts, and
  [docs/ZEN_PARITY.md](docs/ZEN_PARITY.md) when parity changes.
- Rebase on `develop` before review. `develop` is protected: pull requests
  need passing CI and are reviewed by a maintainer before they're
  squash-merged.

### Labels

Every issue and pull request gets the labels that apply, so lists can be
filtered and the release notes are sorted correctly
([.github/release.yml](.github/release.yml); a pull request without a
matching label ends up under "Other changes"). Use the existing labels
(`gh label list`), and ask a maintainer before adding a new one.

| Kind | Labels |
|---|---|
| Type (one) | `bug`, `enhancement`, `performance`, `docs`, `question` |
| Area (one or more) | `ui`, `zen-parity`, `agents`, `accessibility`, `macos`, `linux`, `build`, `ci`, `release`, `repo` |
| Status | `tracker`, `backlog`, `low-priority`, `user-test`, `good first issue`, `help wanted` |
| Release notes | `skip-changelog` leaves a pull request out |

Use `enhancement` and `docs`, not their older duplicates `feature` and
`documentation`.

## Releases and Chromium updates

- `develop` is the default branch and is always kept releasable. Releases
  are tagged from it as `v<VERSION>` (the first was `v0.0.1-alpha.1`) and
  built and published by GitHub Actions; the `nightly` pre-release is rebuilt
  from it every night. Channels, versions, cadence and the steps:
  [docs/RELEASING.md](docs/RELEASING.md); every release's notes are in
  [docs/releases/](docs/releases/), listed in [CHANGELOG.md](CHANGELOG.md).
- Moving to a new Chromium version is a dedicated pull request that updates
  `CHROMIUM_VERSION` (always a release tag), refreshes every patch, and
  re-audits the hooks, as [docs/REBASE.md](docs/REBASE.md) describes.
  Point releases of our milestone are taken within days, a new milestone
  within about two weeks of reaching Stable; the `chromium-update` issue says
  when one is due.

## Licensing

By contributing, you agree that your contributions are licensed under the
[MIT License](LICENSE), except in files that carry the MPL-2.0 header
because they port Zen Browser material: your changes there are under the
MPL-2.0. Changes to upstream Chromium files in `patches/` remain under
Chromium's BSD-style license; see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
