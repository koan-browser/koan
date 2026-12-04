# Compact mode drops the floating sidebar's corner views

> Date: 2026-11-19 · Status: accepted · Decided by: maintainer

In compact mode the sidebar has no upstream corner views; a docked sidebar keeps them.

Why: upstream's corner views don't follow the slid strip and showed as a dark notch at the top edge on toggle and peek.

Consequence / code: `src/browser/ui/views/koan_compact_mode_controller.cc`. Related: https://github.com/koan-browser/koan/pull/399, [compact-mode](../features/compact-mode.md).
