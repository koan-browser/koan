# The Mac CI builds the new base on rethink/v1; Widevine without host verification

> Date: 2026-12-06 · Status: agent decision, owner to review · Decided by: agent, on the owner's work order
> ([owner answers](2026-12-06-owner-answers-leftovers-order.md) item 4: "Mac build of the clean base, started by the
> agent once the rest is done, even if the owner is away")

- **Same chain, new base.** `macos.yml` / `macos-chain.yml` / `macos-build.yml` keep their shape; on `rethink/v1`
  they build clean M159 + Koan's patches + the compiled shell with `build/koan-mac.gn`, as the Linux chain does
  ([linux alpha](2026-12-06-linux-alpha-new-base.md)). Started with `gh workflow run macos.yml --ref rethink/v1`:
  not `develop`, so the run is untrusted (no base kept, nothing published; the `.dmg` stays a 7-day artifact).
- **No CDM host verification on the Mac.** `enable_cdm_host_verification = true` makes the build sign the framework
  with `third_party/widevine/scripts/signature_generator.py`, which is Google-internal; the old build pointed it at a
  placeholder through a `widevine.gni` patch, which the new base doesn't carry. Turned off in `build/koan-mac.gn`
  (and the official args, since removed: [no local official build](2026-12-06-no-local-official-build.md)) rather than bringing the patch and placeholder back. Why: verification only matters
  for VMP-only content (Netflix), which didn't play on the old build either (no VMP licence,
  [#483](https://github.com/koan-browser/koan/issues/483)); the CDM itself still downloads and plays everything else.
  When #483 gets a signer, host verification and its signing step come back together.
- **No test-only update hooks** (`KOAN_CI_UPDATE_TEST_HOOKS: '0'`) and no `KoanVersion` / `Resources/bin` steps in
  `mac_package.sh`: the new base has no updater, no `//koan/version` and no `koan` CLI in the bundle.
  `scripts/tests/test_update_install.py` (the old updater's contract) is deleted with them.
- **Mac behaviour gaps left for after the build** (found by reading, not fixed: each needs a patch on Mac-only
  upstream code that can't be compiled here, and a wrong guess costs a day-long build): see
  [macos-ci](../architecture/macos-ci.md), "New base (2026-12-06)".

Consequence / code: `build/koan-mac.gn`, `.github/workflows/macos-chain.yml`,
`scripts/ci/mac_package.sh`, `scripts/tests/test_widevine.py`,
[drm-video](../features/drm-video.md), [macos-ci](../architecture/macos-ci.md).
