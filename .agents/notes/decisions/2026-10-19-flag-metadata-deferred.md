# Flag metadata for koan-* flags is deferred

> Date: 2026-10-19 · Status: deferred · Decided by: agent (reviewed)

Koan's `koan-*` flags are not added to `chrome/browser/flag-metadata.json` or to `enums.xml` (`LoginCustomFlags`). Add the entries before running `AboutFlagsTest.EveryFlagHasMetadata` or `AboutFlagsHistogramTest`, which fail without them.

Why: two more upstream patches with no user benefit until those tests are run.

Consequence / code: flags come from `src/browser/koan_flag_entries.h` through `patches/chrome/browser/about_flags.cc.patch`; still no flag-metadata patch as of 2026-12-05.
