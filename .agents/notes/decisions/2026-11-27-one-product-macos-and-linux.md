# Koan is one product on macOS and Linux

> Date: 2026-11-27 · Status: accepted · Decided by: owner

Koan targets macOS on Apple Silicon and Linux x86-64 (a Flatpak; GNOME and KDE, Wayland and X11). Linux matches the Mac in features, layout, shortcuts (Ctrl for Cmd), settings and agent control. Features go in platform-neutral code wherever that works; platform code is written for both, guarded with `BUILDFLAG(IS_MAC)` / `BUILDFLAG(IS_LINUX)` so it compiles on both, and a change for one platform must not change the other. Where Zen differs by platform, follow its branch for that platform. User-visible text fits the platform ("this computer", not "this Mac", on Linux). Platform bugs get their own issue with the `macos` or `linux` label.

Why: once Linux shipped as a Flatpak it had real users, and the brief still told agents Linux was only a test machine, so they would refuse Linux fixes.

Consequence / code: `AGENTS.md` ("One product on two platforms"). Supersedes [macOS is the main platform; Linux is the test bench](2026-10-21-macos-primary-linux-test-bench.md). Related: https://github.com/koan-browser/koan/issues/490, https://github.com/koan-browser/koan/pull/491.
