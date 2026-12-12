# macOS is the main platform; Linux is only the agents' build and test bench

> Date: 2026-10-21 · Status: superseded by [One product on macOS and Linux](2026-11-27-one-product-macos-and-linux.md) · Decided by: maintainer

Koan targets macOS on Apple Silicon first. The Linux machine stays where agents build and test; nothing is solved in a Linux-specific way for users. The first `Koan.app` build runs on the maintainer's M4 MacBook Air, only with the owner's go-ahead each time.

Why: the owner uses Koan on a Mac, and the Linux machine was where the Chromium checkout and agents lived.

Consequence / code: narrowed to macOS only on 2026-11-02 ([macOS only, no official releases](2026-11-02-macos-only-no-official-releases.md)); Linux became a product platform on 2026-11-27. Related: https://github.com/koan-browser/koan/issues/51.
