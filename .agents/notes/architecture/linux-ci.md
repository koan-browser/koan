# Linux CI and the Flatpak

The Linux build: Koan for x86_64 as a Flatpak bundle, built on GitHub's
free runners, nightly (`.github/workflows/linux.yml`). The old build also
built it for every tagged release (`release.yml`, "Releases" below; removed
on the new base). User-facing docs are in docs/USAGE.md ("Installing the
Linux build").

**Status:** Linux x86_64 ships as a Flatpak, nightly (`nightly-linux`) and as the hand-copied `alpha-linux`
pre-release on the new base (docs/RELEASING.md); no tagged releases on the new base
([decision](../decisions/2026-12-06-ci-release-new-base.md)). CI was decided by the owner on 2026-11-26. It was built on a fork (#442) and taken
over as #466. There is still no Windows build. Nothing here changes the Linux
development build.

## New base alpha (2026-12-06)

On `rethink/v1` the chain builds the new base (clean M159, Koan's patches, the Lit shell compiled into
`resources.pak` through `//koan/shell`) with `build/koan-release.gn`; nothing about the fetch, slices, archives or
packaging changed shape. What changed for the new base:

- `linux_build_slice.sh` builds `chrome` only: the new base has no `koan_unittests` / `koan_browsertests`, so the
  test step in `linux-build.yml`, `linux_run_tests.sh` and the "Restore the tests' sources" step in
  `linux-chain.yml` are gone. The update test hooks (`KOAN_CI_UPDATE_TEST_HOOKS`, `check_update_test_hooks.sh`) are gone (no updater).
- `linux_package.sh` requires Chromium's own files (`chrome`, crashpad, ICU, paks, locales) and `koan_ublock`
  (uBlock Origin's zip and licence, [ublock](../features/ublock.md)): no `koan_fonts`, `koan`, `koan-relay`. The manifest no longer links fonts, and its read-only
  folders are the three Firefox ones Chromium's import reads (`test_flatpak_import_paths.py`), the Chromium
  browsers' folders for Koan's import, and, for SSH remote profiles (#445 slice 3), `~/.ssh/config` and
  `~/.ssh/known_hosts` with `--socket=ssh-auth` (the same test pins them and refuses the rest of `~/.ssh`;
  [remote-profiles](../features/remote-profiles.md), "Flatpak").
- `develop` pins Chromium 158, `rethink/v1` 159, so the first run on `rethink/v1` is a full build (incremental.sh
  sees `CHROMIUM_VERSION` changed); ~86k steps against the old ~73k, so expect 2 slices, ~9-10 h.
- **Incremental builds of the new base (2026-12-10,
  [decision](../decisions/2026-12-10-new-base-trusted-line.md)).** `ci/rethink-v1` in `koan-browser/koan` is the new
  base's integration branch (pull requests target it; it is pushed to `tnfssc/koan` `rethink/v1`, #741's head) and a
  second **trusted line**: `gh workflow run linux.yml --ref ci/rethink-v1` is trusted like a develop nightly
  (`keep_base`: source and out-final kept 14 days, its cleanup prunes only `ci/rethink-v1`'s older bases) but
  **publishes nothing** (the plan job's `publish` output is develop-only; the Flatpak stays an artifact of the run).
  Every build takes the newest trusted run, on any line, whose `CHROMIUM_VERSION` is the built commit's
  (`find_base.sh`), so label runs of pull requests into `ci/rethink-v1`, of the SSH pull requests stacked on it and
  manual runs of their branches build on the newest `ci/rethink-v1` base, and pass over develop's 158 ones ("Chromium
  158.0.8127.18, not 159.0.8154.59" in the log). A trusted run takes another line's base only from its own history
  (`LINE`, `SHA`; compare API), so a develop nightly never builds on a `ci/rethink-v1` base before #741 is merged. In
  a build's log: "Find a build to build on" names the base ("run N (linux.yml, workflow_dispatch, ci/rethink-v1) is
  the base") and the fetch's summary says "Incremental: built on run N" (`based_on=N`). After #741 is merged (with a
  merge commit) and a develop nightly has kept a base, drop `ci/rethink-v1` from `KOAN_TRUSTED_LINES`
  (`scripts/ci/trusted_base.sh`) and from the `TRUSTED` conditions of `linux.yml` and `macos.yml`.
- **Cutting the alpha** (once merged: copy a `develop` nightly, docs/RELEASING.md,
  [decision](../decisions/2026-12-06-ci-release-new-base.md); before the merge, as first decided
  ([decision](../decisions/2026-12-06-linux-alpha-new-base.md), agent decision, owner to
  review)): `gh workflow run linux.yml --ref ci/rethink-v1` (trusted since 2026-12-10, above: kept as a base, still not
  published); when it
  finishes, download the `Koan-<version>-<sha>-x86_64.flatpak` artifact and publish it as the `alpha-linux`
  pre-release with `--prerelease --latest=false`. Not `release.yml`: that marks a Latest release, writes
  `koan-update.json` and commits into the Flatpak repository, which would move every old-build install onto the new
  base, and it needs the Mac leg.
- **Checked locally (2026-12-06, 01d1c10 + the `ConfigDir` fix):** `KOAN_CONFIG=release scripts/build.sh chrome` from
  scratch at 16 jobs (~2.5 h, 86k steps; `out/Release/chrome` 551 MB unstripped) ran with the compiled shell and no
  `--koan-shell-source`. `linux_package.sh` made a 141 MB bundle; installed into a separate installation and `HOME`
  (below), `flatpak run dev.koan.Koan` started under zypak (no `--no-sandbox` on any process), drew the shell on
  Wayland, downloaded Widevine 4.10.3112.0 from `chrome://components`, and after one restart played Shaka's Widevine
  DASH demo. The first try had `ConfigDir=koan`: the CDM downloaded but the sandbox refused it ("CDM at
  .../config/chromium/WidevineCdm/... could not be loaded ... Operation not permitted").
- **Testing a bundle locally:** `org.flatpak.Builder` runs the host's `flatpak` through `flatpak-spawn --host`,
  which ignores `FLATPAK_USER_DIR`: `linux_package.sh` installs the runtime, SDK and BaseApp 25.08 into the
  user's real installation even when `FLATPAK_USER_DIR` points elsewhere. Installing and running the bundle with
  `FLATPAK_USER_DIR` and `HOME` both set keeps a test away from an installed Koan and its profile.

## Shape

The macOS chain's design (macos-ci.md); the workflows are copies, the
incremental-build scripts (`scripts/ci/find_base.sh`, `incremental.sh`) are
shared:

```
fetch ──► build-01 ──► … ──► build-08 ──► check ──► release
flatpak-check ┘                (.flatpak)          (nightly-linux)
```

- `linux.yml`: triggers and the plan job as in `macos.yml` (nightly
  `53 */6 * * *`, every 6 h; `workflow_dispatch`, the `linux-build` label on a pull
  request from the same repository), then `linux-chain.yml`, then the
  `nightly-linux` pre-release on develop. A tag of its own, because the
  macOS release job deletes and recreates `nightly` with only the .dmg.
- `linux-chain.yml`: fetch (`scripts/ci/linux_fetch.sh`: bootstrap with
  `target_os = ["linux"]`, `mac_check_deps.py`, prune, patches, branding,
  `.git` removed, `gn gen`, `.cache/ci-toolchain`), up to 8 slices of
  `linux-build.yml`, check, cleanup. `flatpak-check` runs `linux_package.sh` on a fake build in
  parallel with the fetch, so a broken manifest or Flathub outage fails in
  minutes, not after the build.
- `linux-build.yml`: unpack source and the previous `out/Release`,
  `linux_build_slice.sh` (SIGINT to siso 65 min before the 6 h limit), then
  pack and upload out, or (last slice) a headless smoke test and the
  Flatpak. Like the Mac's, a slice that has far more to do than the
  previous one left fails after 10 min (`build_progress.py`), and its logs
  get `siso_explain`. The Mac chain's stall on runner image dates (#534,
  macos-ci.md "Resuming") doesn't apply here: the compile steps' inputs are
  all in the source archive (Chromium's clang and sysroot), not on the
  runner.

Build config: `build/koan-release.gn` (`KOAN_CONFIG=release`, set by
`scripts/ci/linux_env.sh`): no component build, no DCHECKs, no symbols,
Chromium's Debian sysroot. Same reasons as the Mac's for no
`is_official_build`: a ThinLTO link wouldn't fit one slice.

## Incremental builds

A full build is ~73k steps (~8 h of build jobs on these runners). A run
builds on the newest successful trusted run (a `develop` nightly or a
release, `scripts/ci/trusted_base.sh`; until #741 is merged also a
`ci/rethink-v1` build, "New base alpha" above) of the same `CHROMIUM_VERSION`
that kept its tree and finished `out/Release`, so a nightly rebuilds only
what its commits changed.

**Who is a base.** Only a *trusted* run (`keep_base` in `linux-chain.yml` and
`linux-build.yml`, set by `linux.yml`'s plan job): one that built `develop`
itself, on a schedule or by hand with no other `ref`, the same condition
that lets the release job publish `nightly-linux`, or a `release.yml` run
of a `v*` tag (its `build-linux` job; see "Releases"). Only such a run uploads
`koan-linux-out-final.tar.zst` and keeps its source for 14 days, and its
cleanup deletes the source and out-final of older `develop` runs (see
"When bases are deleted" in macos-ci.md: not while another run may still
be building on one). A labelled pull
request's run, or a manual run of another ref, may still *build on* the
base (`scripts/ci/find_base.sh linux.yml koan-linux`, which only picks
successful `schedule` and `workflow_dispatch` runs of `develop`, and
successful release.yml runs of a `v*` tag, that still have both
`koan-linux-*` archives; "How the base is found" in macos-ci.md), but keeps
its source 3 days, uploads no finished build, and its cleanup deletes only its own source and out slices. So
objects built from unmerged code never end up in the published Flatpak, and
a pull request that moves `CHROMIUM_VERSION` can't delete `develop`'s base.
Forks' pull requests are never built.

**When GitHub's API fails** during the lookup (#589), `find_base.sh` retries
each call (`scripts/ci/gh_api.sh`, 4 tries) and then **fails the "Find a
build to build on" step**, naming the call and GitHub's error: re-run the
job. It used to read the failure as "no base" and build all of Chromium
(5 h+ here, holding the runners every other PR waits for); a failed step
costs minutes. The cleanup's `prune_bases.sh` instead deletes nothing more
and succeeds with a warning, so the run stays a base. Details and the
reasons under "How the base is found" in macos-ci.md.

siso goes by mtime, so reusing out/ alone is useless: a fresh checkout
re-dates every file. `scripts/ci/incremental.sh` instead turns the base
run's source archive into this commit's tree: the checkout's tracked files are
deleted and the base archive unpacked (so the tree is exactly the base's),
git restores what differs from this commit (only those files get a new
mtime; `.gitignore`d trees are kept), and each patch that changed is
reversed (base's version) and applied (this commit's) with `git apply`, as a
full build does (`GIT_CEILING_DIRECTORIES`, since the tree has no `.git`).
It exits 3, and `linux_fetch.sh` wipes the workspace and does the full fetch,
when `CHROMIUM_VERSION`, the branding or any other fetch input
(`KOAN_FULL_BUILD_INPUTS` in `linux_fetch.sh`: bootstrap, the dependency
check, the pruning, the apply scripts and `linux_fetch.sh` itself, which
holds the `.gclient`) differs from the base's, when the runner image
(`KOAN_TOOLCHAIN`, `ID VERSION_ID` from `/etc/os-release`: Chromium's clang
and sysroot are pinned by `CHROMIUM_VERSION`) differs from
`.cache/ci-toolchain` in the base's tree, or when the archive has expired.
If the base's out/Release is gone by the time slice 1 looks for it
(a newer run's cleanup keeps a base 12 h after it is superseded; "When
bases are deleted" in macos-ci.md), the build is still correct, just full,
and slice 1 says so loudly: a `Lost base` warning and "base run N lost its
out/Release (...); building from scratch" in its summary.

Checked locally on a fake tree (2026-11-22, with the earlier Linux-only
scripts, since replaced by the shared ones): new, changed and removed
patches; a changed and a deleted repo file; untouched files keep their
mtimes; branding change exits 3.

## C++ tests (#558)

> Old build only. The new base has no Koan C++ test targets; `rethink/v1` dropped the test build, the run step,
> `linux_run_tests.sh` and the restore step (see "New base alpha").

The fetch job puts back what the tests' upstream support builds from and
`prune_chromium_source.py` deletes (`scripts/ci/restore_test_sources.py`):
`third_party/test_fonts/test_fonts` (the GCS object in Chromium's DEPS,
SHA-256 checked) and `chrome/test/data/{webui,pdf,extensions/extension_api_unittest}`
(googlesource's archive of each at the pinned commit; `test_support_ui`
compiles the WebUI test sources). Only missing or changed files are written,
so a base's tree that has them is left alone. A separate script so the
pruning, a full-build input, stays as the bases were made. If a roll makes
the test build read another pruned folder, the build fails naming it: add it
to `RESTORE`.

`linux_build_slice.sh` builds `koan_unittests` and `koan_browsertests` in
the same `autoninja` run as `chrome` (`scripts/build.sh chrome <more
targets>`), so they share out/Release, the base's objects, the deadline and
the resume check, and a nightly base carries their objects for the PR builds
after it. The job that finishes the build runs `scripts/ci/linux_run_tests.sh`
("Run the C++ tests") after uploading the Flatpak and before a trusted run
packs its base:

- all of `koan_unittests`;
- `koan_browsertests`: every `Koan*` suite but the tests in the script's
  `EXCLUDED` list, each with its follow-up issue (#708: #717 needs a real
  window frame, #718 Space profiles, #719 the rest), or only
  `KOAN_CI_BROWSER_TESTS` when set. A new test runs in CI as soon as it is
  written. The pages they load come from `chrome/test/data` and
  `content/test/data/media/session`, which the pruning deletes:
  `restore_test_sources.py` puts back the folders and single files the tests
  serve (`RESTORE`, `RESTORE_FILES`). Without them the test server answers
  404 and the tests get Chrome's error page (net error -379, cookies
  denied). That was 21 of the 47 failures of the first run of all suites.
  They run with headless Ozone, with `scripts/test_browser.sh`'s flags plus `--no-sandbox`
  (Ubuntu 24.04's AppArmor denies the sandbox's user namespaces).

`scripts/ci/test_results.py` turns each launcher's
`--test-launcher-summary-output` JSON into a job-summary section: counts,
failed tests by name with the end of their output, flaky and disabled ones.
A failed, crashed or timed-out test, a non-zero exit or no test at all fails
the job, so the run fails, nightly-linux isn't updated and the run is never a
base. Logs and JSON: `tests/` in the `koan-linux-logs-N` artifact. A test
that doesn't compile fails the build step like any other compile error.

Cost, measured on PR #657's runs (2026-11-30, on develop's nightly base,
which had no test objects yet):
- Restoring the sources: 14 s in the fetch job; the source archive grows
  37 MB (5.48 to 5.52 GB).
- The first build on a base without the test objects compiles their
  upstream support (~3,900 more steps): the build step took 34 min instead
  of ~6 min. Every PR pays this until the first nightly after the merge
  carries the objects in its base.
- After that, per build: the links, `koan_browsertests` 8 s and
  `koan_unittests` 2.5 s (next to `chrome`'s 29 s), plus whatever test
  files changed. The binaries are 563 MB and 95 MB in out/Release (the
  base archive grows by those and the test objects).
- Running: `koan_unittests` (288 tests, 4 jobs) ~5 s, the 7 Linux import
  browser tests ~2 s (the Arc ones are Mac-only). Adding more browser tests
  to the filter costs only their run time.

## Releases

> Old build only: `release.yml`, the Flatpak repository and `koan-update.json` are removed on the new base
> ([decision](../decisions/2026-12-06-ci-release-new-base.md)).

`release.yml`'s `build-linux` job calls `linux-chain.yml` with
`ref: <the tag's commit>` and `release: true` (bundle
`Koan-<version>-x86_64.flatpak`, no commit) and `keep_base: true`, with no
secrets and no environment. It runs in parallel with the Mac `build` job. `publish`
(the `release` environment, on macOS) `needs` both, so a failed leg means no
release. It downloads the chain's `flatpak` artifact, checks the name, that
it's not empty and that the chain built the same commit and Chromium as the
Mac one, writes its `.sha256` with `shasum -a 256` (as `mac_package.sh` does
for the .dmg) and uploads both. Not code-signed, but `koan-update.json`
gets a `linux-x86_64` entry for it (URL, size, SHA-256, Ed25519 signature),
made by `update_manifest.py make` in the same step and with the same key as
the `mac-arm64` one, then both are verified against the committed public key
and `update_manifest.py check-release` checks the platforms, version and
URLs. The app's `ParseManifest` takes only
`https://github.com/koan-browser/koan/releases/download/<tag>/<file>` and
`FlatpakInstallCommand` only a plain `*.flatpak` name, which
`Koan-<version>-x86_64.flatpak` is. A Linux Koan then shows "Update
Available!" and copies `flatpak install --user --reinstall <Downloads>/<file>`.
`release_info.py notes` fills `@FLATPAK@` and `@FLATPAK_SHA256@` in the
notes, or adds a Linux section when the notes don't have them.

- **Artifact names don't collide** between the two chains of a run:
  `koan-mac-source.tar.zst`, `koan-mac-out-<n>.tar.zst`,
  `koan-mac-out-final.tar.zst`, `koan-mac-logs-<n>` and `Koan-….dmg`, against
  `koan-linux-…` (same shapes) and `Koan-….flatpak`.
- **Base:** every build after the first is incremental, and releases are
  bases too, as on the Mac. `linux-chain.yml` always looks for a base
  (`find_base.sh linux.yml koan-linux`; it has no `incremental` input), and
  `find_base.sh` / `trusted_base.sh` take a `release.yml` run of a `v*` tag
  that points at the run's commit as well as a develop nightly. So a tag's
  Linux build builds on the newest of those that still has its
  `koan-linux-source` and `koan-linux-out-final` (kept 14 days), when
  `CHROMIUM_VERSION`, the branding and the fetch inputs match and the runner
  image is the same; otherwise it's a full build. With `keep_base: true` it
  keeps its own source and `out-final` 14 days, so the next nightly or
  release builds on it; the cleanup prunes with `BRANCH: develop`, not the
  tag. Nothing release-only is in the base: `KOAN_RELEASE` only names the
  `.flatpak`, `linux_package.sh` only copies out of `out/Release`, and the
  update test hooks are off for both `release` and `keep_base`.
- Nothing here ran against a real tag yet.

**Koan's Flatpak repository (#638).** Between `build-linux` and `publish`, a
`flatpak-repo` job (ubuntu-24.04, the `release` environment, so a second
approval) runs `scripts/ci/flatpak_repo.sh`: Ubuntu's `flatpak` and `ostree`
from the archive (`linux_apt_sources.sh`), the latest release's
`koan-flatpak-repo.tar` (none before 0.0.4), `flatpak build-import-bundle` of
the chain's bundle into a scratch repo, `flatpak build-commit-from
--timestamp=NOW` on top of the previous release (the parent), GPG-signed
with `KOAN_FLATPAK_GPG_KEY` (it must be `scripts/ci/flatpak_repo_key.asc`'s
key), `build-update-repo --generate-static-deltas --prune --prune-depth=1`
with a signed summary, and `build-bundle --repo-url --gpg-keys` from the new
commit. `publish` downloads that bundle (not the chain's) and the site tar,
signs the commit into the manifest (`--flatpak-commit`) and uploads both.
Then `pages` (`flatpak-pages.yml`, a reusable workflow also run by hand)
deploys the latest release's tar to this repository's GitHub Pages
(`https://koan-browser.github.io/koan/repo/`, the `github-pages`
environment); it signs nothing and needs no secret. Locally (2026-11-30,
the `nightly-linux` bundle of 0.0.2-alpha.1, a throwaway key): one release
is a 213 MB site, `build-bundle` takes about 3 minutes (single-threaded
compression).

## Runner

`ubuntu-24.04`, 4 cores, 16 GB, `JOBS=4`. `linux_runner_setup.sh` deletes
the image's SDKs (Android, .NET, GHC, Swift, JVMs, CodeQL, ...) and docker
images, and frees the root disk from 86 to 126 GB (of 145; run
45054461809, 2026-11-22). That image has no second disk; when a runner has
one at `/mnt`, the setup adds 4 GB of swap there and puts the archives on
it (`KOAN_SCRATCH`, else `RUNNER_TEMP`). Ubuntu's ImageMagick 6 has no `magick`, which `apply_branding.sh`
calls; the setup puts a `magick` that runs `convert` on PATH.

**Package sources.** The image ships third-party apt sources (Microsoft's
and others) the setup installs nothing from; an `apt-get update` over all
of them failed run 45980089943 on a 403 from packages.microsoft.com
(#532). `scripts/ci/linux_apt_sources.sh /etc/apt <dir>` copies only the
source files whose every URI is on `ubuntu.com` into a directory (the
image's `ubuntu.sources` names `mirror+file:/etc/apt/apt-mirrors.txt`, so
mirror lists are followed: every mirror must be on `ubuntu.com`; run
45983942868 failed on that before the script knew it), and the
setup's `apt-get update` and `install` read only that
(`Dir::Etc::SourceList=/dev/null`, `Dir::Etc::SourceParts=<dir>`), with
`Acquire::Retries=3` and up to 4 tries of the update, 15 s apart. Finding
no Ubuntu source, or Ubuntu's archive failing all 4 tries, still fails the
job. `scripts/tests/test_linux_apt_sources.py` covers the filtering on a
fake `/etc/apt`, and `flatpak-check.yml` adds a dead source
(`dead.invalid`) before running the setup, so every pull request that
touches it shows on a real runner that a dead third-party source is
ignored. The other downloads are retried too: Flathub's remote and
`org.flatpak.Builder` in the setup (4 tries), the Flatpak's runtime, SDK
and base app (`--install-deps-only`) and the manifest's sources
(`--download-only`) in `linux_package.sh` (4 tries each, before the build,
so a real build failure isn't retried), and the actionlint download in
`ci.yml` (`curl --retry`, as `check_gn_format.sh` and the other check
scripts already did).

The tool caches (vpython, CIPD) go to `.cache/linux` (`linux_env.sh`) so
they travel in the source archive, as `.cache/mac` does. HOME stays the
runner's: the macOS one-folder rule isn't needed on Linux.

## The Flatpak

`flatpak/dev.koan.Koan.yml` wraps the ready binary, as Flathub's
`com.google.Chrome` does, rather than building Chromium inside
flatpak-builder (Flathub's `org.chromium.Chromium` does that, with its own
sandbox patches, on Flathub's big builders):

- Runtime `org.freedesktop.Platform` 25.08 and base
  `org.chromium.Chromium.BaseApp` 25.08, the versions com.google.Chrome
  158 ships on. 26.08 exists on Flathub; move when Chrome's does.
- The BaseApp provides `cobalt`, the launcher `/app/bin/koan` execs. It
  reads `/app/etc/cobalt.ini`, sets `CHROME_DESKTOP=dev.koan.Koan.desktop`
  and `CHROME_WRAPPER`, adds flags from
  `~/.var/app/dev.koan.Koan/config/koan-flags.conf`, and runs the browser
  through **zypak**, which turns Chromium's sandbox into Flatpak's
  (`flatpak-spawn --sandbox`). zypak is built in the manifest (same tag as
  com.google.Chrome); `chrome-sandbox` is a stub that fails if called.
- **Chromium's relaunch (#694)** (chrome://restart, Settings' Relaunch,
  `chrome::AttemptRelaunch`): the browser re-execs `/app/koan/chrome`
  (`upgrade_util::GetRelaunchCommandLine`, `base::LaunchProcess`); zypak's
  `execvp` override sees its own exe and, as cobalt sets
  `ZYPAK_SPAWN_LATEST_ON_REEXEC=1` and `CHROME_WRAPPER=/app/bin/koan`, runs
  `zypak-helper exec-latest /app/bin/koan ...`: the portal's Spawn with
  `--latest-version`, a new sandbox. Flatpak 1.18's portal runs `flatpak run
  --clear-env` with the instance's `run-environ` (the host environment the
  first `flatpak run` had) through `--env-fd`, applied after Flatpak's own
  values: PATH, SHELL and XDG_DATA_DIRS are the host's, and LD_LIBRARY_PATH,
  TMPDIR, PYTHONPATH and the rest Flatpak normally drops come in; the
  XDG_*_HOME and FLATPAK_ID are still the sandbox's. So `exec cobalt` failed
  ("not found") and Koan quit. `flatpak/koan.sh` takes a PATH without
  `/app/bin` as that case and puts back Flatpak's defaults
  (`default_exports` in `common/flatpak-run.c`), guarded by
  `scripts/tests/test_flatpak_launcher.py`. Checked 2026-12-10 with the base
  bundle re-exported as `dev.koan.KoanTest` on the private desktop.
  Flathub's com.google.Chrome and org.chromium.Chromium end in the same
  `exec cobalt "$@"`, with no such step. Koan's own "Restart to update"
  (old build #639) passed PATH and XDG_* in its Spawn call for the same
  reason.
- finish-args are com.google.Chrome's without its dconf module (GNOME proxy
  settings), plus the import folders and the SSH agent socket and two
  read-only ssh files (above).
- The profile is `~/.var/app/dev.koan.Koan/config/koan` in the old build and
  the new base (`chrome_paths_linux.cc` patch). cobalt.ini's ConfigDir must
  say the same, or Widevine can't load ("New base alpha").
- **Widevine (#494):** `build/koan-release.gn` sets `enable_widevine`
  (upstream: Chrome-branded only), so `enable_widevine_cdm_component`
  follows; `bundle_widevine_cdm` stays false (Google's binary) and host
  verification is macOS/Windows only. The component updater downloads the
  CDM into `<profile>/WidevineCdm/<version>/` and writes the hint file
  `latest-component-updated-widevine-cdm` there; on Linux the CDM is
  preloaded at startup, before the zygote is sandboxed, so it plays only
  after a restart. cobalt.ini's `ExposeWidevine` makes cobalt set
  `ZYPAK_EXPOSE_WIDEVINE_PATH` to `$XDG_CONFIG_HOME/<ConfigDir>/WidevineCdm`
  (`~/.var/app/dev.koan.Koan/config/koan/WidevineCdm`), which zypak exposes
  to `flatpak-spawn --sandbox`; ConfigDir must stay the profile folder's
  name (`scripts/tests/test_widevine.py`). `linux_package.sh` stages an
  `out/Release/WidevineCdm` only if a build ever bundles one; it doesn't.
  The args change rebuilds (estimate) the files that include
  `third_party/widevine/cdm/buildflags.h` (~480 translation units, most
  through `chrome/common/chrome_paths.h`) and the new component, CDM
  registration and renderer key-system sources, plus the link: a few
  percent of the ~73k steps, not a full build. Not yet tried in the
  Flatpak (USAGE, "Checking it (Linux Flatpak)").
- App id `dev.koan.Koan`, the Mac bundle id. Flathub would need a domain
  the project controls; a bundle installed from a file doesn't.

`linux_package.sh` stages the files Chromium's Linux installer ships (the
list from #13's `scripts/package.sh`, plus `resources/`), renders icons from
`branding/logo.svg`, and runs Flathub's `org.flatpak.Builder` (Ubuntu
24.04's flatpak-builder failed `appstreamcli compose` on the same files with
`E: file-read-error`, run 45054968812) (`--install-deps-from=flathub`,
`--disable-rofiles-fuse`) and `flatpak build-bundle` with Flathub as the
runtime repo, so `flatpak install ./Koan-….flatpak` fetches the runtime.

## Checked

- 2026-11-22, locally: `linux_package.sh` with `KOAN_CI_OUT` set to an
  upstream Chromium snapshot (Linux_x64 r1751584, `chrome-linux.zip`)
  built a 141 MB bundle; `flatpak install --user` and
  `flatpak run dev.koan.Koan --headless --dump-dom data:...` rendered the
  page. `G_MESSAGES_DEBUG=cobalt` showed `zypak-wrapper.sh
  /app/koan/chrome` with no `--no-sandbox`.
- 2026-11-22/23, CI run 45061138149 (tnfssc/koan, full build, 1c82a0a):
  fetch 16 min (126 GB free at start, 105 GB after gn gen); build 1
  4 h 55 min, 38077/72946 steps; build 2 3 h 13 min, finished (2 build
  jobs, ~8 h 25 min end to end). Headless check on the runner passed.
  Artifacts: source 5.1 GB, out-final 1.3 GB, Flatpak 133 MB.
- Same day, locally: that run's bundle installed with
  `flatpak install --user` and rendered a page headless inside the
  sandbox; `--version` prints `Koan 158.0.8127.18`.
- 2026-11-23, CI run 45109561372 (7128095, a notes-only commit on top of
  that run): fetch took the incremental path (download 5 min, unpack
  1.5 min; rsync touched only the note, 0 patches changed); build 1
  downloaded out-final and finished `[2/3]` steps in under a minute;
  ~25 min end to end. Cleanup then deleted run 45061138149's source and
  out-final, keeping its Flatpak.
- 2026-11-23, CI run 45257523045 (d44b6ee, koan-browser/koan develop
  merged in, on top of run 45109561372): 5 patches reversed and
  re-applied, `src/` changes copied in; build 1 ran 633 steps; ~43 min
  end to end, headless check passed.
- Not yet: the Flatpak on a desktop
  (Wayland and X11, GPU, Agent control's socket under the sandbox's
  config dir).

## Agent control's tools (#489)

> Old build only: the new base has no `koan` CLI or relay, and the Flatpak no longer stages them.

- **Build:** `scripts/build.sh chrome` on Linux builds `chrome koan/cli:koan
  koan/cli:koan-relay` (`TARGETS` in build.sh; on the Mac `chrome` already
  has them through `koan_bundle_data`). `linux_build_slice.sh` is unchanged.
- **Cost:** what the tools need besides their own files is already built
  for `chrome` (`//base`, BoringSSL, `//net`, the agent's pure source sets).
  New work is the CLI's ~20 source files and two links (`koan-relay` links
  `//net`), a minute or two on these 4 cores in a full build and nothing in
  an incremental one that doesn't touch them. Not measured yet: the first
  run after the merge says (look for the `koan` steps in `build.log`).
- **Package:** `linux_package.sh` requires `koan` and `koan-relay` (the
  dummy build makes fake ones) and strips them with the browser. They are
  staged into `koan/`, so they land in `/app/koan/koan` and
  `/app/koan/koan-relay`, beside `chrome`. `/app/bin/koan` is still the
  launcher.
- **No new finish-args.** Host agents run the binary from the installation's
  files (`<installation>/app/dev.koan.Koan/current/active/files/koan/koan`).
  The socket is in the profile, which the host sees at the same path.
- Design and security reasoning: agent-control.md §4.6.

## Open

- Agent control on a desktop: pairing, the approval prompt and a screenshot
  from a host terminal against the `linux-build` Flatpak of #489 (steps in
  that PR).
- No CI job builds or runs the unit tests (`koan_agent_unittests`,
  `koan_cli_unittests`) on Linux; #489's Linux tests run only where someone
  builds them.
