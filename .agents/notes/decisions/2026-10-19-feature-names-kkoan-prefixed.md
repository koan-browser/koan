# Koan feature names are globally unique and kKoan-prefixed

> Date: 2026-10-19 · Status: accepted · Decided by: agent (reviewed)

Every Koan `base::Feature` symbol starts with `kKoan` and is unique across the whole binary. Today all users sit in `//chrome/browser` source_sets (one link unit), so no export macro is needed; a feature referenced from a real `component()` must be declared `COMPONENT_EXPORT(...) BASE_DECLARE_FEATURE(...)`.

Why: `BASE_DECLARE_FEATURE` is `extern "C"` (`base/feature.h:48` upstream), so the C++ namespace does not mangle the symbol and a clash would be a link error or a silent collision.

Consequence / code: `src/browser/koan_features.h`. See also the one-process constraint in [Glance on Alt+click via blink](2026-10-19-glance-alt-click-via-blink.md).
