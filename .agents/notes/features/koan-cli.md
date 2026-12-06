# The `koan` CLI and relay

> Status: not on the new base; old build only, see develop history · Platforms: macOS, Linux (native and Flatpak) · Updated: 2026-12-06
> Code: `src/cli/`, `skills/koan-browser/SKILL.md`, `src/browser/agent/koan_agent_setup.*` (entry skill text), `patches/chrome/BUILD.gn.patch`, `scripts/ci/{mac,linux}_package.sh`
> Related: [agent-control](agent-control.md), [updates](updates.md), [design §11-§12, §20](../design/agent-control.md), [upstream audit Part D (agent-browser)](../upstream/agent-control.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> New design: [agents](agents.md) (OpenCode Browse in Koan).
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

`koan` is how agents use Koan: shell commands, no SDK, no remote-debugging setup (ego(lite)'s integration model). It
pairs with the browser, opens and drives agent tabs, snapshots pages as compact text with refs, screenshots, fills
forms through Chrome's autofill, uploads files, takes over a user's tab, and prints the guide agents follow.
`koan-relay` lets Vercel's agent-browser (which needs a WebSocket CDP URL) use the same gate. The browser side, rules
and approvals are [agent-control](agent-control.md); this note is the tool.

## Product

- `koan` is the only way in: the guide forbids AppleScript JavaScript, remote-debugging ports, xdotool or another
  browser. An agent on another machine runs `koan` on the user's computer over ssh by full path (one reused ssh
  connection, or `koan shell`).
- Fewer, cheaper agent turns, natively (user: "Ego's speed is a gimmick"): every `act` settles before "ok", batches,
  `--snapshot`/`--diff` in the same reply, interactive/scoped snapshots, small screenshots priced in image tokens.
  No "faster than ego" claim until measured (design §16, §20).
- Never "ok" for nothing: an action that changed nothing fails with a Koan error and what to do (`Koan.staleRef`,
  `Koan.notVisible`, `Koan.pageChanged`, ...), never a raw DevTools error.
- The guide comes from the installed Koan (`koan skill`), so it never goes stale; the installed entry skill only says
  "run `koan skill`". Last line `[koan:skill] end of guide v<N>` proves it was read whole.
- Guide rules: one task (one Space) per job, ended before answering the user; never click the final Pay/Place order;
  read and act from the text snapshot, images only to check state.

## Flow

| Command | What it does |
|---|---|
| `pair [--label] [--capabilities space,observe,read,drive,keep-awake]` | asks the user in Koan (all capabilities by default) |
| `status [--json]` | Koan running, pairing ("paired: no (Koan forgot this pairing; run koan pair)"), tasks, tabs, waiting events |
| `tabs`, `open [url] [--task T] [--saved NAME]` | list visible tabs; open a background tab in the agent's Space (`--saved`: a granted saved container or refused) |
| `snapshot <tab> [--interactive] [--diff] [--scope S] [--full]` | AX outline with `@refs`, states, `popup` first; long pages cut to viewport with `[more below: N nodes]` |
| `screenshot <tab> [--size micro\|mini\|normal\|full] [--clip @ref\|x,y,w,h] [-o]` | PNG; prints px and ~image tokens. Long edge 320 / 640 / CSS px up to 1568 / device px up to 2576; clip margin 8 CSS px |
| `act <tab> <step>... [--until C] [--snapshot] [--diff] [--screenshot S] [--timeout]` | steps `click fill select choose press scroll navigate autofill upload`, max 50, refs or `loc:role=...[name=...]`; stops when the user takes the tab |
| `autofill <tab> @field --list \| --pick N\|label` | Chrome's suggestion labels only; fills as the user's click would |
| `upload <tab> <path>...` | answers a file chooser the page opened (paths on the Koan machine; credential dirs refused) |
| `take-over [tab]`, `release`/`hand-back <tab>` | ask for the user's front tab; give it back |
| `watch [tab]`, `wait <tab> --resumed [--timeout]` | events as JSON lines (keeps tab rendering); wait for a paused tab, then fresh snapshot |
| `end [--task T]` | end a task or all; tabs close, throwaway containers clear |
| `shell [--stop-on-error]` | stdin commands over one connection; `--- exit N` per answer; JSON lines in/out |
| `agent-browser <args>`, `relay env\|stop [--session]` | run agent-browser through `koan-relay`; relay file / stop |
| `skill`, `help <cmd>`, `version`; Linux only: `setup [--remove]` | guide; options; link `~/.local/bin/koan` + entry skill |

- Location: Mac `Koan.app/Contents/Resources/bin/koan` (`~/.local/bin/koan` after Set up agents); build
  `out/Koan/koan`; Flatpak `~/.local/share/flatpak/app/dev.koan.Koan/current/active/files/koan/koan` (or
  `/var/lib/flatpak/...`), run on the host.
- `act navigate`: HTTP 4xx/5xx is `ok (HTTP 504 ...)`, exit 0; no answer in 15 s is `Koan.timeout`.
- Exit codes: 0 ok, 1 failed, 2 usage, 3 not connected. Tab id or a unique prefix of 4+ chars.
- Entry skill: `npx skills add koan-browser/koan` or Settings' Set up agents; same text in both (CI-checked).

## Tech

- **Build**: C++ with Chromium's toolchain (design decision 12), GN `//koan/cli`: `executable("koan")` (no `//net`,
  starts in ms), `executable("koan-relay")` (has `//net` for `net::HttpServer`), `source_set`s `cli_lib`, `client`
  (Ed25519 keys via BoringSSL, `koan_cli_keepalive`), `relay_gate`. Mac: `bundle_data("koan_bundle_data")` (also
  bundles [updates](updates.md)' `koan-update-helper`) via the `chrome/BUILD.gn` hook; `mac_package.sh` signs
  `Resources/bin/*` before the app. Linux: `linux_package.sh` stages `koan`, `koan-relay` to `/app/koan/`.
- **Hook patch**: `chrome/BUILD.gn` (`mac_app_bundle("chrome_app")` `bundle_deps += //koan/cli:koan_bundle_data`). No other.
- **Holder** (`koan_cli_main.cc`, `koan_cli_router.*`): the browser ends a client's tasks when its last connection
  closes, so the first task command forks `koan __hold`, which keeps one connection; commands talk to it over
  `~/.koan/run/<id>.sock`. 30 min idle (`kHolderIdle`) or `end` stops it. `koan_cli_admission.*`: the holder serves
  only the `koan` run by the pinned agent (#289).
- **Pairing state**: `~/.koan/clients/<id>/` (0700; `client.json`: id, label, pinned identity, `userDataDir`,
  `paired_at`); relay keys `~/.koan/relay/clients`. Discovery: `<user-data>/AgentControl/agent.json` (socket, pid,
  version, `agentVersion`); mismatch prints `[koan:notice]`. Stale pairing record removed after `status` says forgotten.
- **Snapshot/act** are CLI-side over CDP, not in the browser as design §10/§20 planned: `koan_cli_snapshot.*` from
  `Accessibility.getFullAXTree` (refs checked against the frame's `loaderId` → `Koan.staleRef`), `koan_cli_actions.*`
  (`MapError()`), `koan_cli_batch.*` (`kMaxSteps` 50), `koan_cli_settle.*` (nav grace 300 ms, network/DOM quiet 250 ms,
  cap 3 s, nav timeout 15 s), `koan_cli_screenshot.*` (sizes; capture is the browser's `Koan.captureScaled`),
  `koan_cli_autofill.*`, `koan_cli_upload.*`, `koan_cli_skill.cc` (guide; version = `kAgentInterfaceVersion`, 6).
  Upstream shapes relied on are listed in `docs/REBASE.md` ("Agent control: the method policy", `koan` paragraph).
- **Relay** (`koan_relay_main.cc`, `koan_relay_gate.*`): paired client of its own named `koan-relay`; listens on
  `127.0.0.1:<random>` for one path with a 128-bit secret, fails closed without randomness; URL in a 0600 env file
  passed to agent-browser as `AGENT_BROWSER_CDP`; ends on browser close, `relay stop`, nothing in first 30 s, or
  15 min idle. Same facade and policy as `koan` (agent's own tabs only).
- **Tests**: `koan_cli_unittests` (`KoanCliSnapshotTest`, `KoanCliActionsTest`, `KoanCliBatchTest`, `KoanCliRouterTest`, args, protocol, shell,
  screenshot, autofill, upload, `KoanRelaySessionTest`), e2e `scripts/e2e/agent_cli.mjs`, `agent_shot_bench.mjs`,
  `agent_capture_bench.mjs`, Python `scripts/tests/test_agent_skill.py` (repo skill == `kEntrySkill`). C++ tests are
  not built in CI (#659).
- **Not built vs design §11.2/§12**: `revoke`, `log` and `task` commands; a CLI self-update (#739).

## Decisions

- 2026-11-07: CLI in C++ via GN, two binaries `koan` and `koan-relay`; CLI does lifecycle and relay, agent-browser page actions. https://github.com/koan-browser/koan/pull/185
- 2026-11-11: one connection per task through a holder process. https://github.com/koan-browser/koan/pull/243
- 2026-11-11: agent-browser through a session-scoped loopback relay with its own approval, not a weakened endpoint. https://github.com/koan-browser/koan/pull/256 https://github.com/koan-browser/koan/pull/257
- 2026-11-11: the holder serves only the agent the browser approved. https://github.com/koan-browser/koan/pull/289
- 2026-11-12: `koan` gets its own snapshot/act (AX outline, refs, stale-ref check, Koan errors), superseding "page actions are agent-browser's". https://github.com/koan-browser/koan/pull/350
- 2026-11-19: entry skill says only "run `koan skill`"; stale pairings detected via `userDataDir`. https://github.com/koan-browser/koan/pull/397
- 2026-11-20: `act` settles before answering; navigate on HTTP errors is ok/exit 0; `koan shell`. https://github.com/koan-browser/koan/pull/401
- 2026-11-20: native batches (max 50) checking pause/userNeeded per step; interactive, scoped, diff snapshots; locators. https://github.com/koan-browser/koan/pull/406
- 2026-11-20: screenshot sizes, default normal at 1x; PNG only. https://github.com/koan-browser/koan/pull/409
- 2026-11-23: a forgotten pairing is reported once, then the record removed. https://github.com/koan-browser/koan/pull/426
- 2026-11-23: `koan upload` and act's `upload` step. https://github.com/koan-browser/koan/pull/435
- 2026-11-24: guide: one task (one Space) per job, ended when the work is done. https://github.com/koan-browser/koan/pull/452
- 2026-11-30: `koan setup` on Linux, because the Flatpak can't write home. https://github.com/koan-browser/koan/pull/654

## Open questions

- `koan update`: update the browser or the CLI from the terminal. https://github.com/koan-browser/koan/issues/739
- C++ unit tests (incl. `koan_cli_unittests`) not built in CI. https://github.com/koan-browser/koan/issues/659
- Agents on another machine without ssh-to-Koan, and agent tasks on a Space's network. https://github.com/koan-browser/koan/issues/471
- `koan upload` can't answer `showOpenFilePicker`. https://github.com/koan-browser/koan/issues/434
- `skills/koan-browser/SKILL.md` description says "on their Mac"; Linux is supported (no issue).
