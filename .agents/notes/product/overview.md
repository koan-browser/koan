# Koan: product overview

> Updated: 2026-12-05 · Owner decisions behind it: [decisions/](../decisions/README.md)

## What Koan is

A calm, keyboard-first desktop browser on Chromium. It started from Zen's layout and behaviour (sidebar with vertical
tabs, Spaces, Essentials, compact mode, Glance, split view, the floating URL bar), rebuilt as native Views in the
current build (the new shell is a Lit WebUI), so the web platform, DevTools and extensions are Chrome's. Since
2026-11-21 Koan no longer tracks Zen parity ([#83](https://github.com/koan-browser/koan/issues/83)); it goes its own
way. Default look: shadcn, with Zen's as an option (since [PR #296](https://github.com/koan-browser/koan/pull/296),
2026-11-11). On top sits agent control: local AI agents (Claude Code, Codex, scripts, `agent-browser`) work in tabs of
their own in the user's real browser, without stealing focus and without seeing passwords, and the user can watch,
take over and hand back.

Tagline (README): "The only browser you need."

## Who it is for

- People who want Zen's way of browsing on Chromium (extensions, Chrome-only sites, Chrome's performance).
- People who run coding and research agents and want them to use a real, signed-in browser safely.
- The maintainers, as their own daily driver.

## Where it stands (2026-12-05)

- Alpha. GitHub pre-releases 0.0.1 to 0.0.4-alpha.1 (2026-11-20 to 2026-12-04), see [CHANGELOG.md](../../../CHANGELOG.md).
- macOS on Apple Silicon (ad-hoc-signed `.dmg`, in-app updates) and Linux x86-64 (Flatpak). No Windows.
- Pinned to Chromium 158.0.8127.18. Newer point releases and M159 are out
  ([#374](https://github.com/koan-browser/koan/issues/374)); M160 Beta fails 92 of 328 patches
  ([#731](https://github.com/koan-browser/koan/issues/731)).
- Size: about 210k lines of Koan C++ in `src/`, 328 hook patches in `patches/`.

## Positioning

| vs           | Koan's case                                                                                     |
| ------------ | ----------------------------------------------------------------------------------------------- |
| Zen          | Same way of browsing, Chromium engine, native UI, agent control                                 |
| Arc / Dia    | Open source, Zen's model rather than Arc's, agents as guests in your browser rather than an AI sidebar |
| Chrome       | Zen's layout and calm by default; agents without remote debugging on the user's profile         |
| Agent browsers (ego, Playwright profiles) | The user's real browser and sessions, with approval, isolation and take-over |

## Non-goals

- Windows.
- Copying Zen's or Brave's code (MPL-2.0); Koan re-implements.

## Open product question

- 2026-12-05: the owner is rethinking Koan from the ground up: agent setup, then the base (plain Chromium plus picked ungoogled/Helium patches), then the
  shell, then every feature from scratch with nothing ported by default. Order and to-do list:
  [roadmap](roadmap.md). Discussion: [session](../sessions/2026-12-05-agent-setup-revamp.md).
