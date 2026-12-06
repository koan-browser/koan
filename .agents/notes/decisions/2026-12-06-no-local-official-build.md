# The local official Mac build (ThinLTO + PGO) is not on the new base

> Date: 2026-12-06 · Status: agent decision, owner to review · Decided by: agent, on the owner's hygiene work order

`build/koan-mac-official.gn` and `scripts/mac/build_official.sh` are removed from `rethink/v1`. The lock helper
`scripts/mac/tools/flock_run.py` stays (the Mac video flows hold it); its tests moved to
`scripts/tests/test_flock_run.py`.

Why: no workflow uses either file; the script was their only consumer, and it was already broken on the new base. Its
gen check needs `//koan/build:thin_lto_jobs` to cap the framework link's ThinLTO threads, and the new base has no
`src/build/BUILD.gn`, so it exits after `gn gen` ("no longer caps it"). Local Mac builds are on hold anyway
([builds only in CI](2026-11-26-builds-only-in-ci.md)). The args file also failed `scripts/ci/check_gn_format.sh`.

When Koan wants an official (ThinLTO + PGO) build of the new base, it comes back as a CI config
(docs/RELEASING.md, "Official builds"), with the thin-LTO cap as a `//koan` config. The old files are on `develop`
(commit 73313132, #404) for reference. Related: [official build](2026-11-20-official-build-thinlto-pgo.md),
[Mac CI on the new base](2026-12-06-mac-new-base-ci.md), [mac](../architecture/mac.md), "Official build".
