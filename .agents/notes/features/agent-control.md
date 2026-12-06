# Agent control

> Status: not on the new base; old build only, see develop history; new base: [agents](agents.md) · Platforms: macOS, Linux (kernel 6.5+; Flatpak approves per process) · Updated: 2026-12-06
> Code: `src/browser/agent/`, `src/browser/containers/koan_agent_*`, `src/browser/ui/views/koan_agent_indicator.*`, `src/browser/ui/webui/koan_agent_{containers,setup}_handler.*`, `scripts/agent/`, hook patches below
> Related: [koan-cli](koan-cli.md), [spaces](spaces.md), [space-profiles](../upstream/space-containers.md), [remote-spaces](../upstream/remote-spaces.md), [settings](settings.md), [design](../design/agent-control.md), [upstream audit](../upstream/agent-control.md), [containers audit](../upstream/containers.md), [agent Space lifetime](../upstream/agent-space-lifetime.md), [ego(lite) research](../research/ego-lite-public-research.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> New design: [agents](agents.md) (OpenCode Browse in Koan).
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

A local agent (Claude Code, Codex, a script, Vercel's agent-browser) works in the user's real, signed-in Koan:
background tabs of its own, or a tab of the user's it was given, without stealing focus. Every program is approved by
the user, shown while connected, paused by the user's input, and stoppable at once. Koan's answer to ego(lite) and to
"just open a remote-debugging port". Issue https://github.com/koan-browser/koan/issues/180 (closed 2026-11-20).

The design note (2.5k lines) owns the detail and has been amended in place; its §0 summary and §17.1 table are partly
superseded (see Decisions). Read §7.0, §9 and §12 for current behaviour, not §0.

## Product

- **Agent ready** (Settings > Agent Control) on by default in the default user-data-dir; off in Incognito, Guest and
  any other `--user-data-dir` unless turned on there. Policy `RemoteDebuggingAllowed=false` forces it off. Idle costs
  nothing: no lease, no capturer until an approved agent works.
- Never: an unapproved program does anything; an agent steals focus or the active tab/Space/Essential; a page an
  agent drives pops a dialog, picker, passkey or print sheet over the user's work; an agent reads a password, card
  number, CVC or IBAN; an agent touches Incognito; the agent clicks the final Pay/Place order (guide rule only, not
  enforced in the browser).
- **Agents use the browser as the user does** (Koan's choice, not ego's container-only model). *What agents can use*:
  Your logins, Saved passwords, Addresses and cards, Your extensions, History, all on. Logins off: each task gets a
  throwaway container; **saved containers** keep logins for a named bot, used only if the user ticked that agent and
  it asked by name. **Strict**: a hidden profile per task, deleted at the end.
- Agent tabs live in a Space of their own per task, open in the background, close when the task ends (`koan end` or 30
  min idle), never restored after restart. The empty agent Space disappears; user tabs in it stay.
- **Take-over** of a user tab asks every time; optional *Limit a taken-over tab to its site* (off).
- **User input pauses the agent** on that tab; it auto-resumes 5 s (2-60, setting) after the user stops, with a
  countdown if they stay on the tab. Take over, Keep paused, a focused password/card field or a page question hold
  the pause until Hand back.
- Limits are settings: awake agent tabs 4 (halved in Low Power Mode / Linux power saver), approval prompts 3/min,
  5 failed attempts then 5-min block.
- **Stop** (chip menu or pill) closes every connection and forgets every pairing and container grant.

## Flow

- **Approve**: `koan pair --label X` shows a native dialog naming the verified executable (Mac: code signature; Linux
  native: "unsigned", by executable file; Flatpak: the process's own claimed name, marked **unverified**) with one
  switch per capability (space, observe, read, drive, keep-awake; all asked by default). Approvals last until Koan
  quits (or 30 days unused). Re-prompt when a different program starts `koan` than the one pinned.
- **Indicator**: sidebar chip above the Spaces (dot, agent name, "N waiting"; menu: Go to *title* (*agent*), Stop all
  agents); dot on agent tabs in the sidebar; corner dot when compact mode / full screen hides the sidebar; on the
  controlled tab a pill ("Claude Code is controlling this tab" · Take back / Take over / Hand back / Keep paused /
  Stop) and accent border; Open / Dismiss when the page waits for the user; toasts on connect, disconnect, pause.
- **Settings > Agent Control**: Agent ready, Strict, What agents can use (5 switches + site limit), auto-resume and
  its seconds, Limits, Saved containers (name, per-agent ticks, Delete), *Set up agents on this Mac/computer*.
- **Set up agents**: links `~/.local/bin/koan` and writes the `koan-browser` entry skill into installed agents'
  folders (`~/.claude/skills`, `~/.agents/skills`, `~/.cursor/skills`) on click only; Remove undoes. Flatpak can't
  write home: Settings shows a `koan setup` command to run once.
- **Linux**: socket in the profile's `AgentControl/` (Flatpak: `~/.var/app/dev.koan.Koan/config/koan/AgentControl/`).
  Flatpak: every new `koan` process asks once (so pairing shows two dialogs), approval ends with the process; host
  processes of the same uid only; uploads only from XDG user dirs. Keep-awake: Mac `pmset` assertion; Linux uses the
  same device-service wake lock (UNVERIFIED on a Linux desktop).
- Agent surface: [koan-cli](koan-cli.md). USAGE: "Agent control", "Agent control on Linux", "Remote debugging".

## Tech

- **Upstream reuse** ([audit](../upstream/agent-control.md) §0 table): no `--remote-debugging-port`. Gateway on
  `net::UnixDomainServerSocket` with Koan's own accept loop, raw length-prefixed frames, no HTTP/WebSocket in the
  browser (design §4.1). Per tab an untrusted `DevToolsAgentHostClient` (`IsTrusted`/`MayRead/WriteLocalFiles`/
  `AllowUnsafeOperations` false), the `chrome.debugger` pattern (C§2c). Keep-alive = visible
  `IncrementCapturerCount` + `PageLiveStateDecorator::SetIsPinnedTab` + `SetGlicActuationState`, no patch (design §8).
- **Pipeline** (`src/browser/agent/`): `koan_agent_socket`/`_peer` (peer identity: Mac `LOCAL_PEERTOKEN` + code
  signature + ancestors; Linux `SO_PEERPIDFD`, `/proc/<pid>/exe`, Flatpak unverified-process path, design §4.6) →
  `_gateway` (connection caps, IO thread) → `_session`/`_auth` (Ed25519 pairing + nonce proof, rate limits,
  `kClientExpiry` 30 d) → `_admission` → `_facade` (emulated `Target.*`, `Koan.*` methods) → `_policy` (per-method
  table, unlisted = deny, `ParamFilter`) / `_filters` / `_events` (event allowlist + scrubber) / `_reach` (frame/world
  vetting) / `_redact` / `_secrets` → `_forwarder` (per-tab clients, `TabWatcher` pause, take-over, auto-resume) →
  `_registry` (which tabs a client sees). `_lease` + `_lease_scheduler` + `_wake_policy` (+ `_lease_mac.mm`),
  `_capture`/`_surface_capture` (`Koan.captureScaled` via `CopyFromSurface`), `_screenshot_mask`, `_autofill*`,
  `_upload*`, `_page_surfaces` + `_prompts` (§9.4 holds), `_auto_resume`/`_pause_watch`, `_audit`, `_setup`,
  `_service` (wiring; created by the first `KoanBrowserViewController`), `_approval_dialog`, `_indicator_logic`.
- **Containers/access** (`src/browser/containers/`): `koan_agent_containers.*` (`OpenAgentTab`, `EndAgentTask`, strict
  hidden profile, saved containers), `koan_agent_access*` (`BlocksAgent*()`, fail closed), `koan_container_grants.*`
  (`ChooseTaskPlace`, `ChooseContainer`), `koan_agent_service_policy.*` + `scripts/agent/keyed_services.json`.
- **Prefs**: local state `koan.agent_control.{enabled,max_leased_tabs,low_power_halves,max_prompts_per_minute,
  max_auth_failures,auto_resume,auto_resume_seconds}`; profile `koan.agent_control.{strict,saved_containers,
  limit_take_over_to_site,use.logins,use.passwords,use.autofill,use.extensions,use.history}` (`src/browser/koan_prefs.h`,
  `koan_agent_access_prefs.cc`). Files: `<user-data>/AgentControl/{agent.sock,agent.json,Log/YYYY-MM-DD.jsonl}`;
  log is HMAC-chained JSONL, secrets summarised (`koan_agent_audit.h`). `kAgentInterfaceVersion` = 6.
- **Hook patches** (rows and re-check notes in `docs/REBASE.md`; that table owns the detail):
  - `chrome/browser/devtools/remote_debugging_server.cc`: refuse `--remote-debugging-port/-pipe` on the default profile.
  - `chrome/BUILD.gn`: bundle `koan`, `koan-relay` into `Contents/Resources/bin`.
  - `chrome/browser/ui/browser_web_contents_delegate/browser_web_contents_delegate.{cc,h}` (+ `BUILD.gn`): agent tabs
    open in background, Koan's JS dialog manager, no `ActivateContents`, file chooser hold, protocol handlers (B13),
    no prerender (C4).
  - `content/public/browser/web_contents_delegate.{h,cc}`, `content/browser/web_contents/web_contents_impl.cc`
    (`HoldFileChooser`; C1 noopener partition), `content/browser/webauth/authenticator_common_impl.cc` (passkey hold).
  - `chrome/browser/chrome_content_browser_client.cc` (app links, HTTP auth, WebAuthn B9),
    `chrome/browser/printing/print_view_manager.cc` (+ `BUILD.gn`): §9.4 waits.
  - Autofill: `chrome/browser/ui/autofill/chrome_autofill_client.cc`, `chrome/browser/password_manager/chrome_password_manager_client.cc`,
    `components/password_manager/content/browser/content_password_manager_driver.cc` (+ `BUILD.gn`s): B4/B5, `koan autofill`.
  - Blocks B1-B16: `components/permissions/permission_util.cc`; `chrome/browser/file_system_access/chrome_file_system_access_permission_context.cc`,
    `chrome/browser/bluetooth/chrome_bluetooth_delegate_impl_client.cc`, `chrome/browser/media/webrtc/display_media_access_handler.cc`,
    `chrome/browser/ui/views/permissions/chooser_bubble_ui.cc`; `extensions/browser/renderer_startup_helper.cc`,
    `extensions/browser/api/web_request/web_request_api.cc`, `chrome/browser/extensions/api/debugger/debugger_api.cc`,
    `chrome/browser/extensions/extension_tab_util.cc`; `chrome/browser/download/download_target_determiner.cc`;
    `chrome/browser/history/history_tab_helper.cc`, `chrome/browser/autocomplete/tab_matcher_desktop.cc`,
    `chrome/browser/ui/sync/tab_contents_synced_tab_delegate.cc`; `chrome/browser/ui/search_engines/search_engine_tab_helper.cc`;
    `content/browser/renderer_host/render_frame_host_impl_interface_binders.cc`, `content/browser/webid/webid_utils.cc`;
    B15 site state (`badge_manager.cc`, `client_hints.cc`, `favicon_utils.cc`, `page_load_metrics_initialize.cc`,
    `media_engagement_service.cc`, `site_data_recorder.cc`, `site_engagement_service.cc`, `profile_interaction_manager.cc`,
    `chrome_translate_client.cc`); B16 `content_live_tab.cc`, `desktop_tab_model_url_visit_data_fetcher.cc`,
    `web_navigation_tab_observer.cc`.
  - Strict: `chrome/browser/ui/profiles/profile_picker.cc`. Container plumbing shared with [space-profiles](../upstream/space-containers.md):
    `browser_navigator.cc` (C2, B14, agent mark), `garbage_collect_storage_partitions_command.cc` (C5), `tab_lifecycle_unit.cc` (C3).
- **Roll gates**: `scripts/ci/check_agent_policy.sh` + `scripts/agent/check_policy_coverage.py` (PDL vs policy table,
  `policy_baseline.json`), `scripts/agent/check_agent_services.py` (every KeyedService decided). Run in CI and by
  `update_chromium.sh`.
- **Tests**: `//koan/browser:agent_unit_tests` (`koan_agent_unittests` + fuzzers: events, filters, frame, secrets,
  session, url), `koan_agent_service_unittests`, browsertests `src/test/browser/koan_agent_{autofill,capture,
  pause_watch,secret_lock}_browsertest.cc`, e2e `scripts/e2e/agent_{indicator,lease,autofill,upload,cli,
  control_flatpak}.mjs`, Mac steps `scripts/mac/steps/agent_*.md`, Python `scripts/tests/test_agent_{policy,services,skill}.py`.
  **No CI job builds or runs the C++ agent tests** (#659); Linux Flatpak changes (#654) were syntax-checked only.
- **Not built** (design says, code doesn't): Keychain/os_crypt client store (pairings are `InMemoryClientStore`, lost
  at quit, `koan_agent_service.cc`); per-client revoke UI (`Gateway::OnClientRevoked` has no caller; only Stop all);
  menu-bar item, Dock badge, notifications (design decision 6); an activity-log viewer or "full URLs" toggle; in-browser
  `Koan.snapshot/act/run` (snapshots are built in the CLI instead, see [koan-cli](koan-cli.md)); benchmark harness
  (`scripts/agent-bench/README.md` is spec only); File System Access pickers (#434); `network`/`cookies`/`clipboard`
  capabilities (deliberately absent).

## Decisions

- 2026-11-07: Koan owns the endpoint: unix socket, raw frames, filtered CDP, unlisted = deny; no remote-debugging port. https://github.com/koan-browser/koan/pull/185
- 2026-11-07: Agent ready on by default but inert until a user-approved agent attaches; indicator ships with the gateway. https://github.com/koan-browser/koan/pull/185
- 2026-11-07: keep-alive via public PM setters + visible capturer, no freezer/discard/Glic patch. https://github.com/koan-browser/koan/pull/185
- 2026-11-10: `--remote-debugging-port/-pipe` refused on the default profile (Chrome 136 parity). https://github.com/koan-browser/koan/pull/186
- 2026-11-10: pairings kept in memory until quit; Keychain store deferred. https://github.com/koan-browser/koan/pull/201
- 2026-11-11: agents use the browser as the user does: five switches, all on; containers only with Your logins off (supersedes container-by-default and design decisions 15, 18). https://github.com/koan-browser/koan/pull/272
- 2026-11-11: saved containers need the user's per-agent tick and the agent asking by name; strict mode as an option. https://github.com/koan-browser/koan/pull/219 https://github.com/koan-browser/koan/pull/228
- 2026-11-11: dialogs, pickers, passkeys, print, app links, sign-in wait in the pill, never pop over the user. https://github.com/koan-browser/koan/pull/232 https://github.com/koan-browser/koan/pull/275 https://github.com/koan-browser/koan/pull/278
- 2026-11-19: `koan pair` asks every capability by default (supersedes "observe off"); no per-agent capability switch in Settings. https://github.com/koan-browser/koan/pull/397
- 2026-11-19: Set up agents is opt-in, on click, only installed agents' folders. https://github.com/koan-browser/koan/pull/397
- 2026-11-20: pill only on the controlled tab; chip, corner dot and tab dots elsewhere; menu bar deferred. https://github.com/koan-browser/koan/pull/398
- 2026-11-20: auto-resume after the user stops using a tab (5 s default, setting). https://github.com/koan-browser/koan/pull/408
- 2026-11-20: one capture path (`Koan.captureScaled`) for every tab; no emulation on user tabs. https://github.com/koan-browser/koan/pull/410
- 2026-11-20: agents use autofill through Chrome, never read secrets; final payment click stays the user's (guide rule). https://github.com/koan-browser/koan/pull/412
- 2026-11-23: empty agent Spaces are removed when their tasks end. https://github.com/koan-browser/koan/pull/431
- 2026-11-24: an agent's own scroll never pauses its tab. https://github.com/koan-browser/koan/pull/439
- 2026-11-26: gateway timer runs only while it has connections (idle = free). https://github.com/koan-browser/koan/pull/463
- 2026-11-29: agent control on Linux (native), off in the Flatpak. https://github.com/koan-browser/koan/pull/514
- 2026-11-30: Flatpak approves processes, not programs (kernel hides host exe). https://github.com/koan-browser/koan/pull/654
- 2026-11-30: creating an agent's background Space keeps the active Essential and shown Space. https://github.com/koan-browser/koan/pull/692

## Open questions

- Crash switching between two tabs an agent took over (Linux; Mac untested). https://github.com/koan-browser/koan/issues/693
- CI builds and runs no agent C++ unit tests or fuzzers. https://github.com/koan-browser/koan/issues/659
- Agent tasks on a Space's proxy network; agents on another machine. https://github.com/koan-browser/koan/issues/471
- Agents can't answer `showOpenFilePicker` (File System Access). https://github.com/koan-browser/koan/issues/434
- Design §17.2 O1-O5 (power numbers, ancestor pinning strictness, relay reconnect, Keychain-ACL key) still open; no issues filed.
