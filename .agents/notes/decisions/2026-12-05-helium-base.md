# Koan builds on Helium, not plain Chromium

> Date: 2026-12-05 · Status: superseded by [plain Chromium plus picked patches](2026-12-05-chromium-base-picked-patches.md) · Decided by: owner

The remade Koan starts from Helium (imputnet/helium with helium-macos and helium-linux, itself on ungoogled-chromium)
instead of plain Chromium. Helium's own features (vertical tabs, compact mode, split view, pins, onboarding, Manifest
V2, uBlock Origin) are the starting point; Koan rethinks each feature on top of them rather than porting its own.

Why: Koan is being remade from scratch, and Helium is a better start: a de-googled, privacy-first Chromium that
already ships much of what Koan built, and follows Chrome Stable within 1-2 days (all 40 Stable releases in the 6
months to 2026-12-05). The licence (GPL-3.0) is accepted.

Consequence:
- Binaries Koan ships are GPL-3.0; Koan's own source may keep its licence where it stands alone.
- Koan inherits Helium's release lag and its server dependencies (Widevine, filter lists, dictionaries via
  helium-services); things that need Google's Web Store or component updater must work Helium's way.
- Helium's maintainers refuse AI-agent contributions (`AGENTS.md` in imputnet/helium), so fixes Koan needs in Helium
  are carried in Koan, or proposed upstream by a person.
- The current build's patches against plain Chromium aren't carried over; 69 of 328 would fail on Helium anyway.

Research: [helium-base](../research/helium-base.md). Session: [2026-12-05](../sessions/2026-12-05-agent-setup-revamp.md).
