# The new base's integration branch is a second trusted base line, and nothing is published from it

> Date: 2026-12-10 · Status: accepted · Decided by: owner ("do incremental builds from the previous build", on the Mac
> and Linux); the rule that picks a base and its details are an agent decision, owner to review

**Problem.** `develop` holds the old build (Chromium 158); the new base (Chromium 159) is PR #741. CI builds were
incremental only on a base kept by a trusted run, and trusted meant a `develop` nightly or a release. So every build of
the new base found develop's 158 base, `incremental.sh` saw `CHROMIUM_VERSION` move, and the build was a full one:
about 9 h on Linux and 17 h on the Mac, six times so far. "Mac compile (changed files)" passed without compiling
anything on the new base's pull requests, for the same reason.

**Decided.**

- **`ci/rethink-v1` is the new base's integration branch** in `koan-browser/koan` (from 2026-12-10): bug-fix pull
  requests target it, the SSH feature pull requests are stacked on it, and it is pushed to `tnfssc/koan` `rethink/v1`
  (#741's head) after each merge. Only the repository's admins can push to it, as to develop.
- **A second trusted line.** A `workflow_dispatch` run of `linux.yml` or `macos.yml` on `ci/rethink-v1` itself (no
  other `ref` input) is trusted like a develop nightly: `keep_base`, so its source and finished build stay 14 days,
  and its cleanup prunes older bases of its own line only (`prune_bases.sh` with `BRANCH=ci/rethink-v1`). The list of
  lines is `KOAN_TRUSTED_LINES` in `scripts/ci/trusted_base.sh`, plus the `TRUSTED` conditions of the two plan jobs.
- **Nothing is published from it.** The plan jobs now have two outputs: `trusted` (keeps a base) and `publish` (only
  for develop). A `ci/rethink-v1` run publishes no `nightly` or `nightly-linux` release: its `.dmg` and Flatpak stay
  artifacts of the run. The new base's workflows have no other publishing (no `release.yml`, Pages or Flatpak
  repository; [CI on the new base](2026-12-06-ci-release-new-base.md)), and develop's own workflow files, which do
  have them, never run on this branch. Old-build users therefore never get the new base before #741 is merged.
- **The base is picked by Chromium version, not by branch.** `find_base.sh` lists the trusted runs of every line,
  newest first, and takes the first whose `CHROMIUM_VERSION` (the file's whole content at the run's commit, read with
  the contents API) is the commit being built's. So pull-request label runs into `ci/rethink-v1`, the SSH pull
  requests on `feat/ssh-remote-profiles-*`, manual runs of such branches and "Mac compile (changed files)" all build on
  the newest `ci/rethink-v1` base, and a build of the old build would still find develop's. No list of which branch is
  stacked on which, and a base of another Chromium is never even downloaded. The "CHROMIUM_VERSION moved: a full
  build" fallback in `incremental.sh` stays.
- **A trusted run keeps to its own commit line.** A trusted run passes `LINE` (its branch) and `SHA` (its commit). A
  base from another line is then taken only when that base's commit is in `SHA`'s history (the compare API answers
  `ahead` or `identical`). Before #741 is merged, develop's history doesn't contain `ci/rethink-v1`'s commits, so a
  develop nightly never builds on a `ci/rethink-v1` base; the Chromium check already keeps them apart today, and this
  keeps them apart whatever the versions. Untrusted runs leave no base, so they don't ask.

**Why.** A small change rebuilds in under an hour instead of a full build, on both platforms, for the dozen pull
requests being written against the new base, and the Mac gets a real compile check on every one of them. A second
line rather than "trust any branch": only a branch admins push to is trusted, as before. Version matching rather than
a file naming each pull request's base branch: the right base follows from the commit being built, and stacked
branches need nothing. Not publishing: the old build's updater and Flatpak repository follow develop's releases, and
the new base can't read an old profile's logins.

**Removing it after #741 is merged.** Merge #741 with a merge commit (not a squash): `ci/rethink-v1`'s commits are
then in develop's history, so the first develop nightly after the merge builds incrementally on the newest
`ci/rethink-v1` base (a squash makes that one nightly a full build: safe, only slow). Once a develop nightly has kept
a base, one small change removes the line: drop `ci/rethink-v1` from `KOAN_TRUSTED_LINES` in
`scripts/ci/trusted_base.sh` and from the `TRUSTED` conditions in `linux.yml` and `macos.yml`, and the comments that
name it. The Chromium match and the history check are general and stay. Its last bases expire after 14 days.

**What it does not do.** Runs on `ci/rethink-v1` happen only when someone dispatches them (no push trigger: about
fifteen merges a day would each start a build). Between dispatches, a build of the new base builds on the last one and
rebuilds what changed since, which is still small.

Consequence / code: `scripts/ci/trusted_base.sh`, `scripts/ci/find_base.sh`, `scripts/ci/prune_bases.sh`,
`.github/workflows/linux.yml`, `macos.yml`, `linux-chain.yml`, `macos-chain.yml`, `mac-compile.yml`, tests in
`scripts/tests/test_find_base.py` and `test_prune_bases.py`; [linux-ci](../architecture/linux-ci.md) and
[macos-ci](../architecture/macos-ci.md), "New base".
