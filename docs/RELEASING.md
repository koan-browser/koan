# Releasing Koan

How Koan versions are named, how often they come out, and how to make one.
The workflow is [`.github/workflows/release.yml`](../.github/workflows/release.yml);
the version rules live in one script,
[`src/version/koan_version.py`](../src/version/koan_version.py), which the
build, the packaging and the release workflow all use.

## Channels

| Channel | What it is | Where |
|---|---|---|
| **Nightly** | A dev build of `develop`, every night that something changed, with a version of its own. Signed with the nightly keys (once the owner has set them up), with a manifest that installed nightlies update from ([Nightlies](#nightlies)). Replaced each time. | The rolling [`nightly`](https://github.com/koan-browser/koan/releases/tag/nightly) pre-release (`macos.yml`), and [`nightly-linux`](https://github.com/koan-browser/koan/releases/tag/nightly-linux) for the Linux Flatpak (`linux.yml`) |
| **Alpha** | Tagged releases for early testers: `vX.Y.Z-alpha.N`. The Mac app and the Linux Flatpak. | [Releases](https://github.com/koan-browser/koan/releases), marked **Latest** |
| Beta, Stable | Later. Alphas update in the app first ([Signing and updates](#signing-and-updates)). | |

Every tagged release, alphas included, is a full GitHub release marked
**Latest**, never a GitHub pre-release. The stage is carried by the title
("Koan 0.0.2 (Alpha)") and by the warning at the top of the notes. Only the
rolling Nightly is a pre-release. While every release was a pre-release,
GitHub showed none in the repository's sidebar and `/releases/latest` was a
404.

## Versions

- **Koan uses SemVer:** `VERSION` at the root of the repository holds
  `MAJOR.MINOR.PATCH`, optionally with a pre-release label `-alpha.N`,
  `-beta.N` or `-rc.N` (`0.0.2-alpha.1`). MINOR, PATCH and N stay below 100.
- **Chromium's version goes in the title:**
  `Koan 0.0.2 (Alpha) · Chromium 158.0.8127.18`. The label is `Alpha`,
  `Beta` or `RC` (`Alpha 2` from `.2` on, so two alphas of one version never
  share a title), and none for a final release.
- **In the app:**
  - About Koan and `chrome://version` show `0.0.2 (Alpha) · Chromium
    158.0.8127.18` after the product name.
  - `koan --version` (`Koan.app/Contents/MacOS/Koan --version`, `flatpak run
    dev.koan.Koan --version`) prints the whole version and the Koan commit
    the build came from, then Chromium's:
    `Koan 0.0.2-alpha.1 (0c3bf7b) · Chromium 158.0.8127.18`. The commit is
    the checkout's `HEAD`, else `KOAN_SHA`, else `unknown`.
    `--product-version` (Linux) still prints Chromium's version alone.
  - `Info.plist`: `CFBundleShortVersionString` is `0.0.2` (Apple allows only
    three integers there), `KoanVersion` is the whole `0.0.2-alpha.1`.
  - `CFBundleVersion` is `<Chromium BUILD>.<Chromium PATCH>.<Koan counter>`,
    e.g. `8127.18.2101`. The counter is
    `((MAJOR × 100 + MINOR) × 100 + PATCH) × 1000 + stage × 100 + N`, with
    stage 1 for alpha, 2 beta, 3 rc, and 900 for a final release, so it grows
    with SemVer. The whole value only goes up, which the in-app updater
    relies on, as long as no release moves to an older Chromium than the one
    before it: the release workflow checks that against the previous release
    tag. It is also above 0.0.1's `8127.18` (Chromium's own), so
    LaunchServices prefers the newer copy of `Koan.app` when an old one is
    still around.
  - The User-Agent, client hints, the component updater and anything else a
    site or server sees keep Chromium's version.
- **Nightlies** carry a version of their own, made from `develop`'s
  `VERSION` (the next release's) and the commit's time, e.g.
  `0.0.4-alpha.1.nightly.20261205012300` for `VERSION` `0.0.4-alpha.2`: it
  sorts after the release before `VERSION` and before `VERSION` itself
  ([Nightlies](#nightlies)). Their disk image names keep `VERSION` and add
  the commit:
  `Koan-0.0.2-alpha.1-1a2b3c4-arm64.dmg` (Linux:
  `Koan-0.0.2-alpha.1-1a2b3c4-x86_64.flatpak`). Releases are
  `Koan-0.0.2-alpha.1-arm64.dmg` and `Koan-0.0.2-alpha.1-x86_64.flatpak`.

## Cadence

- **Koan alphas:** when they're ready, roughly every two weeks.
- **Chromium:** a new major about every 8 weeks, following Chrome's
  Extended Stable line, plus its security point releases within days
  ([REBASE.md](REBASE.md)). A Chromium point release on its own is a Koan
  patch release (`0.0.3` → `0.0.4`).

## Making a release

1. **Bump `VERSION`** on `develop` in a pull request, e.g. `0.0.2-alpha.1`.
   After the release, bump it to the next version, so nightlies never claim
   to be a release that's out.
2. **Write `docs/releases/<version>.md`.** Start from
   [`docs/releases/TEMPLATE.md`](releases/TEMPLATE.md) (Download/Installing,
   What's new, Known issues, Build), or copy the sections of the last one. `@DMG@` and `@SHA256@` are filled in
   by the workflow, and so are `@FLATPAK@` and `@FLATPAK_SHA256@` (the Linux
   Flatpak; notes without them get a short Linux section added). Remove every `TODO(release)`: the workflow refuses to
   publish while one is left. House rules: say what Koan does and how; **no
   comparisons with other browsers and no benchmark tables against
   anything**, Koan's older builds included. Add the version's line to
   [CHANGELOG.md](../CHANGELOG.md).
3. **Merge** that pull request. Label the other pull requests of the release
   (below), since GitHub's generated list of them goes under the notes.
4. **Tag `develop` and push the tag:**
   ```sh
   git fetch origin && git tag v0.0.2-alpha.1 origin/develop
   git push origin v0.0.2-alpha.1
   ```
   or tag it on GitHub and run the workflow by hand:
   `gh workflow run release.yml -f tag=v0.0.2-alpha.1` (`-f draft=true`
   keeps the release as a draft to look at first).
5. **The workflow** checks the tag, `VERSION` and the notes in a few minutes
   (a mismatch fails there, not a day later), then builds the Mac app (the
   nightly's chain, `macos-chain.yml`; an hour or two, or about 16 hours
   when it is the first build after a full-build input changed: see
   [How releases are built](#how-releases-are-built)) and, in parallel, the
   Linux Flatpak (`linux-chain.yml`, see [The Linux build](#the-linux-build)),
   then adds the Flatpak to Koan's Flatpak repository (`flatpak-repo`, see
   [Koan's Flatpak repository](#koans-flatpak-repository)) and publishes the
   release: the title, the notes followed by GitHub's generated notes since
   the previous release tag, the `.dmg`, the
   `Koan-<version>-x86_64.flatpak`, their `.sha256` files,
   `koan-update.json` (see [Signing and updates](#signing-and-updates)) and
   `koan-flatpak-repo.tar`. Publishing needs both builds and the repository:
   if one fails, nothing is published. Both signing jobs wait for the
   owner's approval in the `release` environment (the run's page shows
   **Review deployments**, first for `flatpak-repo`, minutes later for
   `publish`); the environment only accepts `v*` tags and `develop`.
   **Approving only `flatpak-repo` publishes nothing:** it signs the
   Flatpak and its repository into the run's artifacts. Nothing is public
   until `publish` is approved too, and a `publish` that is rejected leaves
   only that unused artifact (kept 3 days).
6. **The repository goes live** by itself after `publish`: the `pages` job
   starts `flatpak-pages.yml` as a run of its own, waits for it and fails
   with it; that run deploys the release's `koan-flatpak-repo.tar` to
   this repository's GitHub Pages. Within about 10 minutes
   `https://koan-browser.github.io/koan/release.txt` says the new tag, and
   installed Flatpaks start updating at their next poll (30 minutes). A
   draft (`-f draft=true`) isn't deployed: after publishing it, run
   `gh workflow run flatpak-pages.yml --ref develop`. Neither is a release that isn't
   the latest (a fix on a `release/*` branch): the repository serves only
   what `releases/latest` does.
7. **Check the release:** download the `.dmg`, compare its SHA-256, install
   it, and look at About Koan (`0.0.2 (Alpha) · Chromium …`). Do the same
   with the Flatpak (`flatpak install --user ./Koan-*.flatpak`, then
   `flatpak run dev.koan.Koan`; `flatpak info --user dev.koan.Koan` shows the
   repository as its origin, and `flatpak update --user` finds nothing
   newer). Then bump `VERSION` for the next one (step 1).

To redo a release, delete it (and any leftover draft of it) on GitHub first;
the workflow refuses a tag that already has one. Never move a published tag.

### How releases are built

A full build happens once per full-build input change: a new
`CHROMIUM_VERSION`, a change to the fetch scripts (`KOAN_FULL_BUILD_INPUTS`
in `scripts/ci/mac_fetch.sh` and `linux_fetch.sh`), or a new Xcode or runner
image (`scripts/ci/incremental.sh`). The first trusted build after it is
full, whichever kind it is, a nightly or a release. Every later trusted
build is incremental: it starts from the newest trusted build's tree and
`out/` directory (`scripts/ci/find_base.sh`) and rebuilds only what changed
since, then becomes the base for the next one.

- **Trusted builds** are the develop nightlies (`macos.yml`, `linux.yml` on
  `develop`, scheduled or run by hand without another `ref`) and releases
  (`release.yml` for a `v*` tag, pushed or run by hand). Only they keep
  their tree and finished build (`keep_base`, 14 days), and only they are
  picked as a base. A release counts only when the tag points at the commit
  the run started from, or when it was run from `develop`.
- **Pull-request builds** (and manual runs of other refs) build on a base
  but never become one: unmerged code is never linked into what users
  install.
- A release's tree and `out/` are a nightly's: the same gn args
  (`build/koan-mac.gn`), the update test hooks off in both (checked by
  `scripts/ci/check_update_test_hooks.sh`), the version from `VERSION`,
  but for `koan_nightly`, which only a nightly sets: it changes the version
  the build reports ([Nightlies](#nightlies)), and being a GN arg it makes
  a release built on a nightly's `out/` (or the other way round) write its
  version again.
  What makes it a release, the `.dmg`'s name (`KOAN_RELEASE`) and the
  signing in the publish job, happens after the build is packed as a base.
  So a nightly built on a release (or the other way round) carries nothing
  over that a nightly of the same commit wouldn't have.
- The run's summary says which run it built on ("Incremental: building on
  run N") or "Full build".

### Labels for the generated notes

[`.github/release.yml`](../.github/release.yml) sorts the pull requests by
their first matching label: Features (`enhancement`, `feature`), Fixes
(`bug`, `user-test`), Agents (`agents`), Performance (`performance`), UI
(`ui`, `zen-parity`, `accessibility`), Build and CI (`build`, `ci`,
`release`, `macos`, `chromium-update`), Docs (`docs`, `documentation`), then
everything else. `skip-changelog`, `duplicate`, `invalid`, `wontfix`, `repo`
and `tracker` are left out.

## The Linux build

The Flatpak is built by the nightly's chain, `linux-chain.yml`, called by
`release.yml` as `build-linux` with `release: true` (the bundle is named
`Koan-<version>-x86_64.flatpak`, without the commit) and `keep_base: true`.
It has no secrets and isn't part of the `release` environment. The rule is
the Mac's: every build after the first is incremental, and releases are
bases too. So it builds on the newest trusted Linux build (a `develop`
nightly or an earlier release, `find_base.sh linux.yml koan-linux`) that is
at most 14 days old and has the same Chromium and fetch inputs, rebuilding
only what changed (25 to 45 minutes for a few commits, in the nightly's
runs), and the next nightly or release builds on it. Without such a base
it's a full build in up to 8 chained jobs (about 8 to 11 hours, less than
the Mac's). [.agent/notes/linux-ci.md](../.agent/notes/linux-ci.md) has the
details.

The build's Flatpak isn't what users get: `flatpak-repo` commits it into
Koan's Flatpak repository, GPG-signed, and makes the release's `.flatpak`
from that commit (next section). `koan-update.json` has a signed
`linux-x86_64` entry for that file and its commit, made in the same step and
with the same key as the Mac's (see [Signing and updates](#signing-and-updates)).
A Linux Koan in the Flatpak that finds a newer release updates itself
through Flatpak's portal once the repository serves that commit
(docs/USAGE.md, "Updates"). One that can't (installed from a 0.0.3 or
nightly file, run outside a Flatpak) says "Update Available!"; its Download
button opens the release page and copies
`flatpak install --user --reinstall ~/Downloads/Koan-<version>-x86_64.flatpak`
(the Downloads folder the user set) to run once the file is there.

### Koan's Flatpak repository

An OSTree repository on this repository's GitHub Pages,
`https://koan-browser.github.io/koan/repo/`, with
`koan.flatpakrepo`, `dev.koan.Koan.flatpakref`, the public key and a short
`index.html` next to it (#638).

- **What a release adds** (`scripts/ci/flatpak_repo.sh`, the `flatpak-repo`
  job): the latest release's `koan-flatpak-repo.tar` is the starting point
  (none before 0.0.4: the repository starts with that release). The build's
  bundle is imported, and `flatpak build-commit-from` commits it on top of
  the previous release (its parent, `--timestamp=NOW`, since Flatpak refuses
  an update older than what is installed), signed with the repository key.
  `flatpak build-update-repo --generate-static-deltas --prune
  --prune-depth=1` adds a delta from the previous release, keeps that one
  release before the new one, and signs the summary. `flatpak build-bundle
  --repo-url=<repository> --gpg-keys=<key>` makes the release's `.flatpak`
  from the new commit, so installing the file makes the repository Koan's
  origin. The new commit goes into `koan-update.json`
  (`update_manifest.py make --flatpak-commit`), signed with the update key,
  and the whole site goes into the release as `koan-flatpak-repo.tar`.
- **Size:** GitHub Pages allows 1 GB per site and about 100 GB of downloads
  a month. One release is about 140 MB of objects, plus its static deltas
  (from nothing, and from the previous release), so two releases are well
  under the limit; `flatpak_repo.sh` fails above 950 MB (keep fewer with
  `KOAN_FLATPAK_KEEP`). Each update downloads roughly the changed files,
  compressed (often most of the 140 MB, since `chrome` changes every
  release): about 700 updates a month.
- **Serving it:** [`flatpak-pages.yml`](../.github/workflows/flatpak-pages.yml),
  which `release.yml`'s `pages` job starts after `publish`, deploys the
  latest release's `koan-flatpak-repo.tar` as it is with
  `actions/upload-pages-artifact` and `actions/deploy-pages` (the
  `github-pages` environment). It deploys only what `releases/latest`
  serves at the root, and the signed nightly's repository under
  `nightly/` ([Nightlies](#nightlies)), needs no secret or token beyond its
  own, and signs nothing: everything it serves was signed in the `release`
  (or `nightly`) environment. No schedule: the site changes with a release
  or a signed Linux nightly. If both repositories together would pass
  950 MB, it leaves the nightly's out. The release keeps the
  tar as an asset, since the next release builds on it.
- **Its own run, not a reusable workflow** (#814): `release.yml` and
  `linux.yml` start it with `workflow_dispatch`
  ([`dispatch_flatpak_pages.sh`](../scripts/ci/dispatch_flatpak_pages.sh),
  `actions: write`; `release.yml` on the ref its run comes from, the tag
  for a pushed one; `linux.yml` on `develop`), then watch that run, so
  their `pages` job is red when the deploy is. Called from Linux
  nightly's run (`workflow_call`), `actions/deploy-pages` failed every
  time with "Deployment failed, try again later" (the Pages deployment
  `deployment_failed`, nothing more in the log), while the same workflow
  run on its own deployed the same site. The deploy is a separate
  "Flatpak repository" run in the Actions tab; its link is in the
  caller's summary.
- **Trust:** Flatpak installs only commits signed with the repository key,
  checks the summary's signature, and refuses a commit older than the
  installed one. Koan asks for an update only while the repository serves
  the commit the release's manifest signs (`koan_flatpak_update_logic.h`),
  so a stolen GPG key alone can't push an update through Koan (`flatpak
  update` would still take one: guard the key like the others).
- **The key:** `scripts/ci/flatpak_repo_key.asc` is the public key, in the
  bundles, the `.flatpakrepo` and the `.flatpakref`. The private key is the
  `KOAN_FLATPAK_GPG_KEY` secret; `flatpak_repo.sh` fails unless it is the
  committed key's. **Losing it** means a new key, and every installed Flatpak
  keeps the old one: users would have to reinstall from a file (or
  `flatpak remote-modify --gpg-import`). Keep an offline backup.
- **Setting it up** (once, the owner): see the PR that added it (#638) for
  the exact commands: make the key, add the secret, commit the public key,
  turn on this repository's Pages with "Source: GitHub Actions" (`gh api -X
  POST repos/koan-browser/koan/pages -f build_type=workflow`), and let the
  `github-pages` environment deploy from `v*` tags (its deployment branch
  and tag rules) if they are restricted to the default branch.
- **Testing it** without a release: `flatpak_repo.sh` with a throwaway key
  (`GNUPGHOME`, `KOAN_FLATPAK_GPG_KEY_ID`, `KOAN_FLATPAK_PUBLIC_KEY`) and
  `KOAN_FLATPAK_REPO_URL=http://127.0.0.1:<port>/repo/`, served with
  `python3 -m http.server`, and a test build's
  `--koan-update-manifest-url`, `--koan-update-public-key` and
  `--koan-update-repo-wait` (docs/USAGE.md, "Updates").
- **Limits:** the restart runs the new version with the runtime the old one
  runs on (the portal's `Spawn` keeps the runtime branch). A release that
  moves to a new runtime (`runtime-version` in `flatpak/dev.koan.Koan.yml`)
  should say in its notes to quit and start Koan once more (the
  template's `TODO(release)` under "Updating" has the words). The portal
  doesn't update a version that asks for new permissions (`finish-args`);
  such a release needs `flatpak update` by hand, also in its notes (the
  same placeholder).

## Signing and updates

**The app's signature.** Releases (a tag, through `release.yml`) are signed
with one fixed, self-signed certificate, "Koan Release Signing" (SHA-1
`41C53B537255BA68D030856528BDACCD559E0B50`, valid until 2056). macOS ties the
"Koan Safe Storage" keychain item, which holds the key to cookies and
passwords, to the signing identity. A fixed identity means an update doesn't
bring the keychain prompt back. It is not a Developer ID certificate and the
app isn't notarised, so Gatekeeper still warns on the first install.
Nightlies are signed with a certificate of their own, never this one
([Nightlies](#nightlies)).

**The update manifest.** Each release carries `koan-update.json`, made by
[`scripts/ci/update_manifest.py`](../scripts/ci/update_manifest.py). The app
reads it from the fixed address
`https://github.com/koan-browser/koan/releases/latest/download/koan-update.json`
and believes it only if the signature verifies with the public key built
into the app
([`src/browser/updates/koan_update_public_key.txt`](../src/browser/updates/koan_update_public_key.txt),
a raw Ed25519 key in base64): it then says "Update Available!" (#549). On
the Mac it downloads the disk image it names and installs it on the next
restart (#550, docs/USAGE.md "Updates"); the Linux Flatpak updates itself
from Koan's Flatpak repository when that serves the commit the Linux entry
signs (#638), and otherwise opens the release page and copies the `flatpak
install --user --reinstall` command for the `.flatpak` it names.
Only a test build (CI makes one for a pull request, never for a release or a
nightly: `koan_update_test_hooks`, `src/browser/updates/BUILD.gn`) can be
pointed at another manifest and key; a release or nightly build that has the
hooks fails before it is packaged (`scripts/ci/check_update_test_hooks.sh`).

```json
{
  "chromium": "158.0.8127.18",
  "notes_url": "https://github.com/koan-browser/koan/releases/tag/v0.0.3-alpha.1",
  "platforms": {
    "mac-arm64": {
      "sha256": "<64 hex digits>",
      "signature": "<base64, 64 bytes>",
      "size": 123456789,
      "url": "https://github.com/koan-browser/koan/releases/download/v0.0.3-alpha.1/Koan-0.0.3-alpha.1-arm64.dmg"
    },
    "linux-x86_64": {
      "sha256": "<64 hex digits>",
      "signature": "<base64, 64 bytes>",
      "size": 234567890,
      "url": "https://github.com/koan-browser/koan/releases/download/v0.0.3-alpha.1/Koan-0.0.3-alpha.1-x86_64.flatpak",
      "flatpak_commit": "<64 hex digits, from 0.0.4 on>",
      "flatpak_signature": "<base64, 64 bytes>"
    }
  },
  "schema": 1,
  "version": "0.0.3-alpha.1"
}
```

The signature covers the UTF-8 bytes of
`"koan-update-v1\n" + platform + "\n" + version + "\n" + sha256 + "\n" + size + "\n"`
(`update_manifest.py message` prints them). The version is part of it, so an
older, genuinely signed disk image can't be served as a newer version. The
Linux entry's `flatpak_signature` covers
`"koan-update-flatpak-v1\n" + platform + "\n" + version + "\n" + commit + "\n"`
the same way (`update_manifest.py message --flatpak-commit`); builds before
0.0.4 ignore both fields.
The platform is part of it too, so one platform's file can't be served as
another's. `update_manifest.py verify` checks a manifest against a file and
a public key; `release.yml` verifies both entries with the committed public
key, then `update_manifest.py check-release` checks that the manifest has
exactly those two platforms, the release's version, and URLs of the form
`https://github.com/<repo>/releases/download/<tag>/<file>` with a plain
`.dmg` and `.flatpak` name, as the app accepts them.

- `latest/download` finds the newest release that is not a pre-release and
  not a draft. Alphas must therefore stay full releases (see
  [Channels](#channels)), or updates stop finding them.
- Publishing a release replaces what `latest` points at, so a bad release is
  fixed by publishing a newer one (or by deleting it, which makes `latest`
  point at the one before).

**What updates rely on.** A Mac that has Koan installs the next release
itself, so every release must keep these the same, or installed copies stop
updating (they then offer the release page, and people install by hand):

- **The signing certificate.** A staged copy is accepted only with
  `codesign --verify --deep --strict -R '=certificate leaf = H"<SHA-1>"'` for
  `scripts/ci/codesign_identity.txt` (`kReleaseCertificateSha1` in
  `src/browser/updates/koan_update_install_logic.h`). A new certificate needs
  one release that still carries the old one and pins both.
- **The bundle ID** (`dev.koan.Koan`): the copy's `CFBundleIdentifier` must
  be the running app's.
- **`KoanVersion` in the app's Info.plist**: it must be the manifest's signed
  version, and newer than the running one (`mac_package.sh` checks it
  against `VERSION`).
- **The asset:** one disk image per release, named
  `Koan-<version>-arm64.dmg` (a plain name ending in `.dmg`), with the app at
  the image's root, listed as `mac-arm64` in `koan-update.json` under
  `releases/download/<tag>/`.
- **The helper** `Contents/Resources/bin/koan-update-helper`, signed with the
  same certificate (`mac_package.sh`), and the install marker's format
  (`install.json`, schema 1): the running (old) version's helper installs the
  new one. It checks the copy's signature against the same pinned
  certificate again right before the swap.
- **The crash handler's place and name:** the helper waits for every
  process running from the app except another helper and
  `Contents/Frameworks/<name>.framework[/Versions/<v>]/Helpers/chrome_crashpad_handler`
  (`BlocksSwap()`), and it hands its inherited exception ports to the
  system's crash reporter first, so that handler exits with Koan.
- **`Koan --version` exits 0.** After the swap the helper runs
  `Contents/MacOS/<CFBundleExecutable> --version` and puts the old app back
  if it fails. Before the swap it reads the installed app's own designated
  requirement (`codesign -d -r-`), and a swap back checks the old copy
  against that rather than the release certificate; an old app with none
  (unsigned) isn't put back.
- **The manifest's address and key** (above).

`scripts/tests/test_update_install.py` checks that the code, the bundle and
the packaging agree on these.

**The secrets** live in the `release` environment of the repository:

| Secret | What |
|---|---|
| `KOAN_CODESIGN_P12` | The "Koan Release Signing" certificate and its private key, as a base64 `.p12` |
| `KOAN_CODESIGN_P12_PASSWORD` | The password of that `.p12` |
| `KOAN_UPDATE_SIGNING_KEY` | The Ed25519 private key (PEM) that signs `koan-update.json` |
| `KOAN_FLATPAK_GPG_KEY` | The GPG private key (ASCII-armored, no passphrase) that signs Koan's Flatpak repository; its public key is `scripts/ci/flatpak_repo_key.asc` |

The maintainer keeps an offline backup of all four. The app only trusts the
public key it shipped with, so **losing `KOAN_UPDATE_SIGNING_KEY` means every
user has to reinstall by hand**: never rotate it casually. Never commit a
private key or a `.p12`, or paste one into a log, an issue or a pull request.

## Nightlies

A develop nightly (`macos.yml`, `linux.yml`) is something an installed
nightly can update itself to, on the nightly channel that the app's
**Releases / Nightly** switch picks (#764; the app side). This section is
the CI side (#763).

**What a signed nightly is.**

- **Its version** is its own (`src/version/koan_version.py`, `nightly()`;
  the `koan_nightly` GN arg, which only a develop nightly's build sets): the
  release before `VERSION` plus the commit's UTC committer time, so it sorts
  after that release and before `VERSION`, and every later commit's nightly
  sorts after it, in plain SemVer order (what the app's `CompareVersions`
  and Flatpak's commit timestamps already do):

  | `VERSION` on develop | The nightly of a commit made 2026-12-05 01:23 UTC |
  |---|---|
  | `0.0.4-alpha.2` | `0.0.4-alpha.1.nightly.20261205012300` |
  | `0.0.4-alpha.1` | `0.0.4-alpha.0.nightly.20261205012300` |
  | `0.0.4-beta.1` | `0.0.4-beta.0.nightly.20261205012300` |
  | `0.0.4` | `0.0.4-rc.99.nightly.20261205012300` (N stays below 100) |

  So `0.0.4-alpha.1` < `0.0.4-alpha.1.nightly.20261205012300` <
  `0.0.4-alpha.1.nightly.20261206013000` < `0.0.4-alpha.2` <
  `0.0.4-alpha.2.nightly.…`. A nightly built after a release but before
  `VERSION` was bumped sorts below that release: bump `VERSION` right after
  tagging ([Making a release](#making-a-release), step 1). The app's
  `KoanVersion`, `koan --version` and About show it (About says
  "0.0.4 (Nightly)"); `CFBundleShortVersionString`, `CFBundleVersion` and
  the file names stay `VERSION`'s.
- **The Mac app** is signed with a certificate of its own, "Koan Nightly
  Signing" (self-signed like the release one; its SHA-1 is
  `scripts/ci/codesign_identity_nightly.txt`), so the keychain keeps
  trusting Koan from one nightly to the next. The installer is to pin it
  the way it pins the release certificate (`codesign -R '=certificate leaf
  = H"<SHA-1>"'`), and only for nightly-channel updates (#764).
- **The update manifest:** `koan-update.json` next to the file, in the
  rolling pre-release: `releases/download/nightly/koan-update.json`
  (`mac-arm64`) and `releases/download/nightly-linux/koan-update.json`
  (`linux-x86_64`). It has `"channel": "nightly"`, the nightly version, and
  each entry signs `"koan-update-nightly-v1\n" + platform + "\n" + version
  + "\n" + sha256 + "\n" + size + "\n"` (the Flatpak's commit
  `"koan-update-flatpak-nightly-v1\n" + platform + "\n" + version + "\n" +
  commit + "\n"`) with the nightly update key (its public key is
  `src/browser/updates/koan_update_nightly_public_key.txt`). The first line
  names the channel, so nothing the nightly key signs verifies as a release,
  even if the keys were ever mixed up; release manifests are unchanged
  (`scripts/ci/update_manifest.py`'s docstring is the spec).
- **The download URL** is `releases/download/<tag>/<file>`, with the
  commit in the file's name (`Koan-<VERSION>-<sha>-arm64.dmg`). The tags
  are deleted and made again every night, together with their release, so
  the manifest and the file it names always come and go together: the
  release job uploads the manifest last, after the file, and then downloads
  both from those public addresses and verifies them
  (`scripts/ci/check_published_nightly.sh`). In between (while the file
  uploads, a minute or so) the manifest is a 404, which the app treats as "nothing new, check later"; an
  app that read the old manifest just before finds its file gone and tries
  again at the next check. The app's URL checks (`IsReleaseDownloadUrl`,
  `FlatpakInstallCommand`) take these URLs as they are.
- **Linux:** the nightly goes into a Flatpak repository of its own,
  `https://koan-browser.github.io/koan/nightly/repo/` (with
  `koan-nightly.flatpakrepo`, `dev.koan.Koan.flatpakref` and its key next to
  it), GPG-signed with the nightly repository key
  (`scripts/ci/flatpak_repo_nightly_key.asc`); only the newest nightly is
  kept. It serves the same ref as the release repository
  (`app/dev.koan.Koan/x86_64/master`), so one Koan is installed, from one of
  the two remotes, and the portal keeps updating it from that remote. The
  nightly's `.flatpak` is made from that commit, with the nightly repository
  as its origin.

- **Until the app's switch lands (#764)**, a nightly's version only
  matters to the release channel, which every build follows today: a
  nightly is offered the release it comes before (`VERSION`) once that is
  out, and the Mac installs it, as the release's own certificate passes the
  installer's check. That release has everything the nightly had (bump
  `VERSION` right after tagging).

**Moving between channels on Linux.** From inside the sandbox the portal
only updates the installed ref from its own origin, so a move is one
command, which the app is to show (#764). Flatpak keeps each remote's key to
itself, and refuses a commit older than the installed one:

```sh
# Releases → Nightly (keeps the profile)
flatpak remote-add --user --if-not-exists koan-nightly https://koan-browser.github.io/koan/nightly/koan-nightly.flatpakrepo
flatpak install --user --reinstall koan-nightly dev.koan.Koan
# Nightly → Releases: refused ("Update is older than current version") until
# a release newer than the installed nightly is out, so never a downgrade
flatpak remote-add --user --if-not-exists koan https://koan-browser.github.io/koan/koan.flatpakrepo
flatpak install --user --reinstall koan dev.koan.Koan
```

Not with the `.flatpak` files: `flatpak install --reinstall` of a bundle
keeps the installed app's origin remote, points it at the bundle's
repository and adds the bundle's key to the one it had, so that remote ends
up trusting both keys. The files are for a first install, and
`flatpak install --reinstall` of a release's file over a nightly is only
the fallback the release channel had before (#764 replaces it with the
commands above). A `.flatpakref` can't move an installed Koan either
(`--reinstall` stops at "already installed").

**How it is published.** In each nightly workflow, after the build:

1. `sign` (the `nightly` environment; a macOS runner for the Mac, Ubuntu
   for Linux; read-only token): looks for the nightly secrets. Without them
   it warns in the run's summary and the nightly is published exactly as
   before (ad hoc, no manifest, no repository). With them it signs (Mac:
   takes Koan.app out of the build's ad hoc `.dmg`, checks its
   `KoanVersion`, signs it with the nightly certificate through
   `mac_codesign.sh` and `mac_package.sh`, and checks the signer; Linux:
   `flatpak_repo.sh` with `KOAN_FLATPAK_CHANNEL=nightly`, on top of the
   published nightly's `koan-flatpak-nightly-repo.tar`), makes the manifest,
   verifies it against the committed public key and checks it
   (`update_manifest.py check-nightly`). If signing fails, nothing is
   published.
2. `release` (no secrets): replaces the rolling pre-release with the file,
   its `.sha256` (Linux: and `koan-flatpak-nightly-repo.tar`), then the
   manifest, and checks the published nightly.
3. Linux only, `pages` (a signed nightly only): starts `flatpak-pages.yml`
   on `develop` as a run of its own and waits for it (#814); that run
   deploys the latest release's site and the nightly's under `nightly/`.
   When it was red, redeploy with `gh workflow run flatpak-pages.yml --ref
   develop`: `https://koan-browser.github.io/koan/nightly/release.txt` says
   `nightly-linux`, and `flatpak remote-ls --user koan-nightly` (or the
   repository's `summary`) shows the new commit.

**The `nightly` environment** holds the nightly keys: develop only, no
required reviewers, so a nightly never waits for a click. Only the `sign`
jobs name it, and only for a run that builds develop itself (scheduled, or
run by hand on develop without another `ref`); pull requests, forks and
other refs never reach it (the jobs' conditions, and the environment's
branch rule). None of its keys can make something a release-channel Koan
accepts: another update key and message, another certificate, another
repository key.

| Secret | What |
|---|---|
| `KOAN_NIGHTLY_UPDATE_SIGNING_KEY` | The nightly Ed25519 private key (PEM) that signs the nightlies' `koan-update.json` |
| `KOAN_NIGHTLY_CODESIGN_P12` | The "Koan Nightly Signing" certificate and its private key, as a base64 `.p12` made with 3DES/SHA-1 (`security import` can't read OpenSSL 3's default) |
| `KOAN_NIGHTLY_CODESIGN_P12_PASSWORD` | The password of that `.p12` |
| `KOAN_NIGHTLY_FLATPAK_GPG_KEY` | The nightly repository's GPG private key (ASCII-armored, no passphrase) |

Losing a nightly key costs less than a release key (nightly users reinstall
from a file), but it still means everyone on the nightly channel does: keep
an offline backup too.

**Setting it up** (once, the owner; agents never make or handle these keys):

1. Make the keys on your own machine, offline:
   ```sh
   openssl genpkey -algorithm ed25519 -out nightly-update.pem
   openssl pkey -in nightly-update.pem -pubout -outform DER | tail -c 32 | base64 \
     > src/browser/updates/koan_update_nightly_public_key.txt
   cat > nightly-cert.cnf <<'EOF'
   [req]
   distinguished_name = dn
   x509_extensions = ext
   prompt = no
   [dn]
   CN = Koan Nightly Signing
   [ext]
   basicConstraints = critical,CA:false
   keyUsage = critical,digitalSignature
   extendedKeyUsage = critical,codeSigning
   subjectKeyIdentifier = hash
   EOF
   openssl req -x509 -newkey rsa:3072 -nodes -days 10950 -config nightly-cert.cnf \
     -keyout nightly-cert.key -out nightly-cert.pem
   openssl pkcs12 -export -inkey nightly-cert.key -in nightly-cert.pem \
     -keypbe PBE-SHA1-3DES -certpbe PBE-SHA1-3DES -macalg sha1 -out nightly-cert.p12
   openssl x509 -in nightly-cert.pem -noout -fingerprint -sha1 | cut -d= -f2 | tr -d : \
     > scripts/ci/codesign_identity_nightly.txt
   # RSA 4096 and no passphrase, like the release repository's key.
   gpg --batch --pinentry-mode loopback --passphrase '' \
     --quick-gen-key "Koan Nightly Flatpak repository" rsa4096 sign never
   gpg --armor --export "Koan Nightly Flatpak repository" > scripts/ci/flatpak_repo_nightly_key.asc
   ```
2. **Commit the three public files first** (in a pull request):
   `src/browser/updates/koan_update_nightly_public_key.txt`,
   `scripts/ci/codesign_identity_nightly.txt`,
   `scripts/ci/flatpak_repo_nightly_key.asc`. Without the secrets they
   change nothing; a `sign` job that has the secrets but not these files
   fails, and then no nightly is published.
3. **Make the `nightly` environment** (Settings → Environments): no
   required reviewers, deployment branches "Selected branches and tags"
   with only `develop`. **Set that branch rule before adding any secret.**
   A job that names an environment which doesn't exist creates it, with no
   protection, so a nightly run after this lands may already have made an
   unprotected `nightly`: check its rules either way. Then its four secrets:
   ```sh
   gh secret set KOAN_NIGHTLY_UPDATE_SIGNING_KEY --env nightly < nightly-update.pem
   base64 < nightly-cert.p12 | gh secret set KOAN_NIGHTLY_CODESIGN_P12 --env nightly
   gh secret set KOAN_NIGHTLY_CODESIGN_P12_PASSWORD --env nightly   # prompts
   gpg --armor --export-secret-keys "Koan Nightly Flatpak repository" |
     gh secret set KOAN_NIGHTLY_FLATPAK_GPG_KEY --env nightly
   ```
4. **Let the `github-pages` environment deploy from `develop`** too (its
   deployment branch and tag rules: `v*` tags, as for releases, and now the
   `develop` branch), or the deploy that Linux nightly's `pages` job
   starts fails.
5. Back up the private keys offline, delete the local copies, and run both
   nightlies by hand on develop (`gh workflow run macos.yml`, `gh workflow
   run linux.yml`): their summaries say "Signed nightly <version>", and the
   `release` jobs' "Check the published nightly" passes.

**Testing it** without the secrets: `scripts/tests/test_update_manifest.py`
and `scripts/tests/test_nightly_channel.py` (throwaway Ed25519 and GPG
keys: the messages, versions and their order, manifests, `flatpak_repo.sh`
in nightly mode, `check_published_nightly.sh`), and `mac-signing-check.yml`,
whose throwaway job signs a dummy nightly with a made-up certificate.

## What "Alpha" promises

- Settings and profile formats may change between alphas, without a
  migration.
- Chromium's security fixes are taken on a best-effort basis, not on
  Chrome's schedule.
- Updates: Koan updates itself on the Mac and in the Linux Flatpak (from
  0.0.3 and 0.0.4 on), and only ever to releases signed with Koan's update
  key (see [Signing and updates](#signing-and-updates)). Older versions
  install the next one by hand once.
- The known issues are listed in every release's notes.

## Branches

- Releases are tagged on `develop`, which is kept releasable.
- Cut `release/<chromium-major>` (e.g. `release/158`) from the last release
  tag only when an older release needs a fix after `develop` has moved on
  (usually to a new Chromium major). Tag the fix there; it gets a patch
  version above that release and below `develop`'s.

## Official builds

The official configuration (`scripts/mac/build_official.sh`,
`build/koan-mac-official.gn`: `is_official_build`, ThinLTO, PGO) is about 38%
faster on Speedometer than the dev configuration, and 0.0.1 shipped with it.
It **doesn't fit GitHub's hosted macOS runners**, so release.yml builds with
the nightly's configuration (`build/koan-mac.gn`). Why, measured against the
`xcode-27` runner (3 M1 vCPUs, 7 GB RAM, 6 h per job, ~101 GB of disk after
`mac_runner_setup.sh`; [.agent/notes/macos-ci.md](../.agent/notes/macos-ci.md)):

| | Fits? | Why |
|---|---|---|
| Compile time | yes | A full dev build takes 3 chained jobs (~16 h); most releases build incrementally. The official build is ~86k steps (the M4 Air with 16 GB did 55k of them in 3 h 56 min at `-j 8`), each heavier (no PCH, -O2, bitcode): about 18-24 h, 4-6 slices of the 16 |
| PGO profiles | yes | A DEPS hook with `checkout_pgo_profiles` fetches Chromium's mac-arm profile (~310 MB) and V8's builtins profiles from public Google Cloud Storage; `mac_fetch.sh` would only set the variable |
| Disk | probably | Source 18 GB + bitcode objects 25-35 GB + ThinLTO cache + archives + swap: 70-80 GB of the ~101 GB |
| **The framework's ThinLTO link** | **no** | One build step that does all optimisation and code generation of the framework. `build_official.sh` refuses less than 12 GB of RAM (estimated peak 6-9 GB with 4 threads); the runner has 7 GB in all, so it would swap throughout. On 3 vCPUs it would take an estimated 3-7 h before swapping, longer than a ~5 h slice. A step can't be split across jobs; only lld's ThinLTO cache could carry finished modules over, if `out/KoanOfficial/thinlto-cache` went into the archive, and every resumed link would redo the serial thin-link phase. Untested |
| Hand-over between jobs | slowly | The out dir of bitcode is 25-35 GB against ≤ 1 GB for the dev build: at the ~12 MB/s measured for artifact downloads, 30-50 min of each 6 h job |

ungoogled-chromium-macos's official build ran ~3 days on these runners
without finishing, then moved to bigger third-party runners (~9 h).

**What would make it work**, in order of preference:

1. A **larger GitHub runner**: macOS XLarge (M2 Pro, 5 vCPUs, 14 GB RAM) passes
   the 12 GB check. It is billed per minute even for public repositories
   (about $0.10-0.16 a minute: roughly $60-130 a release for 10-14 h), and the
   repository's owner has to enable larger runners.
2. A **self-hosted Apple Silicon runner** with 16 GB or more (the M4 Air
   builds it in about 4 h), used only by release.yml (tag pushes and manual
   runs, never pull requests: this is a public repository).
3. Bigger third-party Mac runners (Depot, Cirrus, and the like).

The changes then: an input `config: official` on `macos-chain.yml` and
`macos-build.yml` (and the runner label as an input); `mac_fetch.sh` sets
`checkout_pgo_profiles` in `.gclient`; `mac_build_slice.sh` builds
`out/KoanOfficial` with the args `build_official.sh` writes
(`build/koan-mac-official.gn`, `chrome_pgo_phase`, `koan_thin_lto_jobs`,
the Metal toolchain); `mac_archive.sh pack-out` packs `out/KoanOfficial`
with its ThinLTO cache; `mac_package.sh` takes the app from there; a longer
margin before the deadline for the bigger archive.

## Future work

- **Developer ID signing and notarisation:** no more "Apple could not
  verify" dialog on the first install. Needs an Apple Developer account; the
  signing identity and notarisation credentials go into the release
  workflow's secrets. Changing the signing identity brings the keychain
  prompt back once, so it would come with an update.
- **Beta and Stable update feeds,** next to the Alpha one. Nightlies have
  their own channel ([Nightlies](#nightlies)).
