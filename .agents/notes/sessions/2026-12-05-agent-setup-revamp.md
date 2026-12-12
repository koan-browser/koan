# Rethink Koan; first, redo how agents work in the repo

> Date: 2026-12-05 · Type: discussion and restructure · Branch: `docs/agents-notes-revamp`

## Asked

A maintainer said "I think this project is fkd, let's rethink entirely", then: first redo how agents work in this
repo, modelled on the zevium-dev/core setup (root `AGENTS.md`, feature-wise `.agents/notes/`). Agent instructions
must be values and principles; rules should follow from them as natural conclusions, not be listed as dos and don'ts.

## Found

- About 210k lines of Koan C++ and 328 hook patches (about 3.3k changed upstream lines) after 7 weeks. The
  2026-11-02 architecture review kept the fork on the basis of 76 patches and 578 lines.
- Chromium: pinned 158.0.8127.18; 158.0.8127.109 fails 5 patches, M159 fails 72, M160 Beta fails 92
  ([#374](https://github.com/koan-browser/koan/issues/374), [#731](https://github.com/koan-browser/koan/issues/731)).
- Two products in one: a Zen-style browser and an agent browser, plus SSH Spaces, proxies, updater, uBlock,
  Widevine, Flatpak.
- Open data-loss, crash and scale bugs ([#676](https://github.com/koan-browser/koan/issues/676),
  [#693](https://github.com/koan-browser/koan/issues/693), [#674](https://github.com/koan-browser/koan/issues/674)).
- Agent setup: no root `AGENTS.md`; rules in `.agent/notes/agent-brief.md`, mostly superseded and tied to one
  Linux machine (`~/work/koan`); 50+ flat notes; `status.md` last updated 2026-11-02.

## Proposed (not decided)

Product options, for the rethink that comes after this restructure:

1. Agent layer on stock Chrome: extension, native messaging host and the `koan` CLI. No fork, no builds.
   Costs: Chrome's debugging infobar, partial background throttling control, no per-agent storage partition.
2. A much smaller fork: freeze the UI, about 30 patches (agent gateway, branding), upstream vertical tabs as is.
3. A native Mac shell on WKWebView: fast to build, no Chrome extensions, weak agent control.
4. Carry on and fix the rebase.

The agent recommended 1. The maintainer deferred the product question.

## Decided

- Full migration to the zevium layout: root `AGENTS.md` (`CLAUDE.md` symlink, `.claude` -> `.agents`),
  `.agent/notes` -> `.agents/notes` split into product, features, architecture, upstream, design, decisions,
  research, findings, sessions, history.
- `AGENTS.md` opens with zevium's personality block, copied as is; later the same day cut to the caveman style
  only (three trial agents ignored the toxic part as unreasoned and hostile in a public repo).
- `AGENTS.md` is values and principles; concrete rules only where they follow from a value.
  [decision](../decisions/2026-12-05-agent-instructions-are-values.md)
- Renaming `.agent` breaks the `~/work/koan/.cache/agent-brief.md` symlink on the Linux agent machine; accepted.

## Preferences observed

- Wants agent instructions that let the model reason from values, not checklists.
- Wants the Zevium memory discipline: feature notes, dated decisions, session logs, code wins over notes.

## Next (asked, not decided)

- 2026-12-05: the maintainer wants to rethink the base next: build Koan on Helium (imputnet/helium, on
  ungoogled-chromium) instead of plain Chromium. Research: [research/helium-base.md](../research/helium-base.md).
- Found while writing feature notes: the owner dropped Zen parity on 2026-11-21
  ([#83](https://github.com/koan-browser/koan/issues/83)), but `docs/ZEN_PARITY.md`, many notes and code comments
  still treat Zen as the spec, and the old agent brief still said Zen's look is the default (shadcn is, since
  [PR #296](https://github.com/koan-browser/koan/pull/296)).
- 2026-12-05: after the base, rethink the browser "chrome" (the shell around web content). The maintainer finds it
  very hard to iterate on today (C++ Views, CI-only builds of hours) and wants the layers split so the shell is fast
  to change: maybe a React/HTML shell, maybe Rust; no recompiling Chromium for UI work. No approach chosen.
  Research: [research/shell-architecture.md](../research/shell-architecture.md).
- 2026-12-05, Helium research done ([research/helium-base.md](../research/helium-base.md)): recommends against.
  GPL-3.0 (checked: `LICENSE` in helium, helium-macos, helium-linux; ungoogled-chromium is BSD-3), 69 of 328 Koan
  patches fail on Helium vs 5 on plain Chromium at the same version, Helium's own vertical tabs/compact/split overlap
  Koan's files, its `AGENTS.md` refuses AI-agent contributions (checked). Also found: Chrome ships a milestone about
  every 2 weeks since M153 (checked on chromiumdash: M157 11-03, M158 11-17, M159 12-08), not 4. Owner not yet
  decided.
- 2026-12-05: owner decided anyway: Helium is the base ("we're remaking Koan, Helium is a better start, I don't care
  about the licence"). [decision](../decisions/2026-12-05-helium-base.md)
- 2026-12-05, shell research done ([research/shell-architecture.md](../research/shell-architecture.md)): recommends
  a Lit WebUI shell over a thin C++ core API, modelled on Chromium's own "Webium" experiment (whole browser window as
  one WebUI page; tabs embedded via `components/surface_embed`, shared APIs in `components/browser_apis`). Checked in
  Chromium 158.0.8127.18: `kWebium` (disabled by default), `chrome/browser/ui/webui_browser/`, both components
  exist. Iteration: prebuilt core from CI plus a shell loaded from a folder or localhost dev server, so shell edits
  reload in seconds; only core API changes need a CI build. Spike proposed: enable Webium on the base, add the dev
  switch, measure startup, memory, idle CPU, input latency, tab drag, 1000 tabs. Not decided.
- 2026-12-05: owner chose the shell: Webium + Lit ([decision](../decisions/2026-12-05-shell-lit-webui-webium.md)).
  Then: "if Helium is a bigger problem, we can just not have Helium; pull some set of patches that make sense". With a
  Webium shell, Helium's UI layer is dead weight, so the base is plain Chromium plus picked patches
  ([decision](../decisions/2026-12-05-chromium-base-picked-patches.md)).
- 2026-12-05: Widevine is required. Safe Browsing off; password and autofill saving off by default. Dev shell switch in
  every build. Instructions tested by three trial agents (sidebar tab list, URL bar, patch picking); their findings
  were folded into `AGENTS.md`, `shell/AGENTS.md` and the base decision. Shipped as a draft PR, "rethink v1".
- 2026-12-05, shell spike phase 1: the owner ran a stock Chromium snapshot (r1763319, Mac arm64) with
  `--enable-features=Webium,SurfaceEmbed` on their Mac and reported it "feels normal" (tabs, frame, scrolling; the
  Webium URL bar is a stub upstream). No measurements taken; judged by hand, enough to go ahead.
  The owner found ⌘L then typing does nothing: Webium's URL bar isn't wired upstream (searchbox UI exists in
  `chrome/browser/resources/webui_browser/webui_browser_searchbox.*`, but `webui_browser_ui.cc` has "TODO(crbug.com/
  445510209): Uncomment after installing WebUIOmniboxHandler", and the native side is `webui_stub_location_bar`).
  Koan builds the URL bar itself; a good first shell feature.
- 2026-12-05: start clean on M159 (owner: yes); build locally (owner: "use local"), then in a Docker container on
  Linux, Mac later. Colima profile `koan` (Rosetta, x86-64 container; Docker Hub unreachable from this network, so the
  image comes from public.ecr.aws). [decision](../decisions/2026-12-05-clean-base-m159-linux-first.md)
- 2026-12-05, building the clean base in the container: Zen/Arc layout, compact mode, frameless window, vertical tabs
  with motion, Chrome tab groups and pinned tiles, floating URL bar with Ctrl+T and tab switching. Spaces were spiked
  as profiles, then dropped by the owner ([decision](../decisions/2026-12-05-no-spaces.md)); the owner asked for a
  "really really good and powerful" omnibox
  ([decision](../decisions/2026-12-05-omnibox-floating-instant.md)).
- 2026-12-05, owner: "colors, make sure they are right". Fixed the URL bar's NTP colours, the hardcoded group palette,
  the translucent card ([finding](../findings/shell-colours-2026-12-05.md)). Then commands in the bar and Tab to
  search.
- 2026-12-05: the owner moved development to a native Linux workstation; the container's Chromium tree and build were
  copied there ([linux-native-dev](../architecture/linux-native-dev.md)), and the work pushed to PR
  [#741](https://github.com/koan-browser/koan/pull/741).
