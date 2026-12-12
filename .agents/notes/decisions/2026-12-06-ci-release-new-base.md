# CI checks only what the new base has; no release workflow until old-build users are moved

> Date: 2026-12-06 · Status: agent decision, owner to review · Decided by: agent, on the owner's work order (make the
> repo consistent with the new base before `rethink/v1` merges into `develop`)

- **`release.yml` is removed, not reduced.** It made a **Latest** release with `koan-update.json` and committed the
  Flatpak into Koan's repository on GitHub Pages, so a tag would move every old-build install onto the new base
  ([linux alpha](2026-12-06-linux-alpha-new-base.md)); it also needed a Mac leg the new base doesn't have, and its
  scripts imported the deleted `koan_version`. Its helpers go with it: `release_info.py`, `update_manifest.py`,
  `flatpak_repo.sh` and the repository's public key, `flatpak-pages.yml` (only `release.yml` called it), and
  `mac-signing-check.yml` with `scripts/ci/mac_signing_check.sh` (both proved the old release signing and update
  manifest; the script imported `koan_version`). The Pages site already deployed stays as it is, so old-build installs
  keep their last update. A reduced `release.yml` (Linux pre-release on a `v*` tag) was considered and not taken: it
  would be a third way to publish the same bundle beside `nightly-linux` and `alpha-linux`, before the owner has
  decided how users move over.
- **The Linux alpha is a nightly copied by hand** to the `alpha-linux` pre-release (`--prerelease --latest=false`),
  docs/RELEASING.md. After the merge `develop`'s nightly builds the new base, so the alpha no longer needs a
  `linux.yml` run dispatched on `rethink/v1`.
- **Kept for a later Mac release:** `mac_codesign.sh`, `codesign_identity.txt` and the throwaway signing check in
  `macos-chain.yml` (cheap, still pass, and the Mac release will need them).
- **`find_base.sh` / `prune_bases.sh` take no release runs by default** (`RELEASE_WORKFLOW` empty). Listing a deleted
  workflow's runs could fail the lookup, and `find_base.sh` fails the job on any failed lookup (#589). Old release runs
  were on Chromium 158 anyway, so `incremental.sh` would refuse them.
- **ci.yml:** removed the agent method-policy check (`check_agent_policy.sh`, `scripts/agent/`) and the agent-container
  services check (`check_agent_services.py`): their inputs (`src/browser/agent`, `src/browser/containers`) are gone.
  Removed the update test hooks (`check_update_test_hooks.sh`, `KOAN_CI_UPDATE_TEST_HOOKS`, `koan_update_test_hooks`
  in `build.sh`): no updater. Added a `shell` job: `pnpm build` for Linux and Mac (the dev build; strict type checks
  and WebUI lint still need Chromium). The nightlies' skip check counts `shell/src/` as app input.
- **Left in place, owner's call:** the old build's `scripts/e2e/`, `scripts/mac/` harness, `test_unit.sh`,
  `test_browser.sh` and `restore_test_sources.py` (no caller, but only lint and their own unit test run them); many
  old-build rows in docs/REBASE.md's patch table (only the rows naming removed CI tools went, with the agent-policy
  section).
- **Owner to decide:** the new base's `VERSION` (still `0.0.4-alpha.1`, the last old-build release's, used only in
  bundle names); whether and when old-build users move to the new base (then tagged releases, updates and the Flatpak
  repository come back, from `develop`'s history before the merge, 2f66b654).

Consequence / code: `.github/workflows/ci.yml`, `linux.yml`, `macos.yml`, `linux-build.yml`, `linux-chain.yml`,
`macos-build.yml`, `macos-chain.yml`, `mac-compile.yml`, `scripts/ci/{find_base,prune_bases,trusted_base}.sh`,
docs/RELEASING.md, CONTRIBUTING.md, README.md, [linux-ci](../architecture/linux-ci.md),
[macos-ci](../architecture/macos-ci.md).
