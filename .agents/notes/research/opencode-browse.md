# OpenCode browse, for Koan's agent control

> Date: 2026-12-05 · Status: research, not a decision

Question: maintainer said "for agents, there is this thing called browse from open code ... makes sense to start
from". What is it, how does it work, how should Koan's agent-control rethink build on it? Sources: shallow clone of
[anomalyco/browse](https://github.com/anomalyco/browse) at `b064d98` (v0.3.1, 2026-12-05), README, `rust/PLAN.md`,
`rust/crates/*`, `src/background/*`, `changelog/`; GitHub/npm/Chrome Web Store metadata read 2026-12-05. Old Koan
design: [design §0](../design/agent-control.md), [feature note](../features/agent-control.md). UNVERIFIED = not
checked against source or not run.

## 1. Which thing

**OpenCode Browse** = [anomalyco/browse](https://github.com/anomalyco/browse), product page
[opencode.ai/product/browse](https://opencode.ai/product/browse), npm `@opencode/browse`, Chrome Web Store
"OpenCode Browse" (`mfnicocicmmlkpjnaffgihfjhdgjkdjg`). Anomaly (anomalyco) is the company behind OpenCode
([anomalyco/opencode](https://github.com/anomalyco/opencode), 231k stars). Confidence high: it is the only thing
OpenCode ships under the name "Browse", the binary is literally `browse`, and it is built for agents.

| Candidate | What | Match? |
| --- | --- | --- |
| [anomalyco/browse](https://github.com/anomalyco/browse) | MCP server + Chromium extension driving the user's real browser | **yes** |
| [anomalyco/browser-control](https://github.com/anomalyco/browser-control) | Its predecessor (Node + Playwright relay + extension), archived; README (2026-11-23): "moved to Browse" | predecessor |
| `@opencode/plugin-browser` (anomalyco/opencode `packages/plugin-browser`) | Tools for the browser pane *embedded in OpenCode Desktop* (preview dev sites, traces, heap, Lighthouse) | no: different browser, not the user's |
| different-ai/opencode-browser (620★), michaljach/opencode-browser (123★), others | Community OpenCode plugins | no |

## 2. What it does

Gives any MCP agent (OpenCode, Claude Code, Codex, Cursor, Zed, ~30 more) the user's **real, signed-in browser**:
their tabs, logins, extensions. Agent opens **background tabs, in a collapsed tab group** ("Agents"), reads, clicks,
types, screenshots, records video, captures network. For login / 2FA / passkey / payment it **hands the tab back**
(a card in the page with Continue). User can **lend** one of their tabs (toolbar button, badge ON/RUN/WAIT) and take
it back with a click. Chrome, Edge, Brave, Arc, Helium, Vivaldi, Opera, Chromium via the extension; Firefox / Zen
over WebDriver BiDi directly (beta, 0.3.0).

## 3. Architecture

```
agent --stdio MCP--> browse mcp (thin proxy) --HTTP + token--> browse serve (relay, Rust, 127.0.0.1:19988)
                                                                  |  WebSocket, ECDH-paired key
                                                                  v
                                       extension (MV3, chrome.debugger) in the user's everyday browser
```

| Part | Detail |
| --- | --- |
| `browse` binary | One Rust binary, few MB: CLI, MCP stdio proxy, relay, installer, self-updater. `cli/` (TypeScript) kept as reference; Rust rewrite shipped 0.1.0 (2026-11-15) |
| Relay (`browse serve`) | Started on demand; owns tab registry (persisted `tabs.json`, survives relay restart), handoffs, captures, recordings, guardrails, idle close; HTTP API `/tools`, `/instructions`, `/tools/call` |
| Driver | **Raw CDP through `chrome.debugger`** (no Playwright since 0.1.0). Uses Playwright's injected script (Apache-2.0, from patchright-core) in an isolated world for selectors and `ariaSnapshot` |
| `execute` | JavaScript in embedded **QuickJS** inside the relay with a Playwright-style `page`/`locator` shim; CPU/mem/time limits, no fs/net |
| Extension | Executes relay commands: `debugger.attach/sendCommand`, `tabs.create`, groups, badge, handoff card, idle cleanup. Permissions: `debugger tabs tabGroups storage alarms webNavigation scripting notifications` + `<all_urls>` |
| Stealth | No `Runtime.enable`/`Console.enable`, isolated worlds, no globals; "human-like" curved mouse, paced typing (on by default). Browser still shows the "started debugging" bar |
| Remote | Relay can listen on 0.0.0.0 for a browser on another machine (Tailscale); link not encrypted by browse |
| Updates | Relay checks vendor release service at launch and hourly; installs automatically by default |

## 4. Tool surface

OpenCode (code mode) gets plain tools; every other client gets `execute` + `status` + `tabs` (relay picks by MCP
`clientInfo.name`). Everything is also a CLI: `browse navigate <url>`, `browse snapshot --tab <id>`,
`browse click e12 --tab <id>`.

| Tool | Does |
| --- | --- |
| `navigate` | no `tab` = new background tab, returns id |
| `snapshot` | compact ARIA outline with refs (`e12`), iframes included, scoped to main area, says what it left out |
| `click fill type press select hover drag scroll` | on ref / selector / point; fail naming the covering element unless `force` |
| `wait_for dialog upload eval` | wait for text/URL/element; answer dialogs; files (paths in file roots, or base64); page JS |
| `screenshot screenshot_diff pdf` | viewport/full/element/rect; diff vs baseline; PDF (Labs) |
| `network console recording` | traffic capture (credentials redacted), console, tab video (MJPEG → mkv) |
| `emulate webmcp` | viewport, color scheme, UA, geo; tools a page exposes via WebMCP |
| `tabs` | list/new/close; stable named ids (`work-mail`); `group` closes a set; options fixed at open: `group allowedOrigins readOnly keepVisible keepOpen browser newWindow windowOf` |
| `handoff demonstrate` | user does the human step, Continue; user shows a flow while browse records steps |
| `settings status` | user's settings (only when asked); relay/browsers/pairing + `nextStep` |
| `execute` | JS with `page`, `snapshot()`, `ref()`, `handoff()`, per-tab `state`, `browse.<tool>()` |

Agent guide is 11 lines (`rust/crates/browse-relay/src/instructions.md`): snapshot, act on refs, verify, hand off
logins/2FA/payment, close your tabs. "Tabs are the handle; there are no sessions."

## 5. Auth, security, approval

| Topic | browse |
| --- | --- |
| Whose logins | the user's, all of them, always; no container option |
| Who may call | **anyone holding `~/.local/share/browse/relay-token`** (0600). No per-program identity or approval; "no caller identity is needed" (`rust/PLAN.md`). Calls tagged with client pid only for cleanup |
| Browser ↔ relay | one-time pairing code (10 min, 5 failures void all) → ECDH per-browser key; mutual proof each connect; relay accepts only published extension IDs (+ `OPENCODE_BROWSER_EXTENSION_ORIGINS`) |
| Which tabs | agent-opened or user-lent; **enforced in the relay only**: the extension attaches `chrome.debugger` to whatever `tabId` the paired relay names (`src/background/agent-relay/commands.ts`) |
| CDP filter | **deny-list** (`guardrails.rs`): clear cookies/cache/site data, `Browser.close`, permission changes refused; cookie/storage calls scoped to the tab's hosts; `file:`/`chrome:`/extension pages refused; `Page.bringToFront` refused unless env opts in. Everything unlisted passes. Domains `chrome.debugger` forbids extensions (Browser target, SystemInfo) are blocked by Chrome itself |
| Per-tab limits | `allowedOrigins` (top-level only; subresources unfiltered), `readOnly` (no input/navigation; `eval` still runs) |
| Secrets | network capture redacts credential-shaped fields; screenshot labels skip password values; `eval` reads anything (README says so) |
| User input | no automatic pause on user typing found in source; take-back = toolbar click or debugging-bar Cancel |
| Stance | "guardrails, not a data boundary"; stealth and captcha-solving-before-handoff are product features (0.3.0) |

## 6. Licence and maturity

| | |
| --- | --- |
| Licence | MIT (`LICENSE`, "Copyright (c) 2025 opencode"); bundles Playwright injected script (Apache-2.0) |
| Repo | created 2026-10-27; 1,294★, 101 forks, 43 open issues; last push 2026-12-05; default branch `dev` |
| Releases | v0.3.1 2026-12-05, v0.3.0 2026-12-04, v0.1.x 2026-11-16..17; npm 270 versions since 2026-10-30 |
| Users | Chrome Web Store: 200,000 users, 4.7/5 (46 ratings), store build 0.1.5 (2026-11-19), lags repo |
| People | thdxr (Dax, OpenCode) 520 commits, R44VC0RP 227, rekram1-node 92 |
| Process | **no pull requests accepted**; issues only, "our agents usually turn it around fast". Very high churn |

## 7. Versus Koan's old design

| Area | browse | Koan old design | Better |
| --- | --- | --- | --- |
| Browser changes | none: extension + external relay | C++ gateway in browser process + dozens of hook patches (B1-B16 blocks, dialogs, autofill, print...) | browse, by far: cost to build, rebase and test |
| Agent surface | MCP (any client) + same tools as CLI; `execute` JS for non-code-mode clients | `koan` CLI + skill; `koan-relay` for agent-browser; no MCP | browse: MCP reach, one binary, installer writes 30+ agent configs |
| Snapshot / act | mature ARIA snapshot with refs, actionability, covered-element errors, screenshot diff, recording, network | AX outline + refs in CLI, `act` batches, typed Koan errors | about even; browse has more tools (network, video, emulate, webmcp, pdf) |
| Caller auth | bearer token file; any same-uid process | per-program native approval, code signature, Ed25519, capabilities, revocable | **Koan** |
| CDP policy | deny-list in relay; extension trusts relay | allowlist in browser ("unlisted = deny"), untrusted client, event scrub | **Koan** |
| Tab scope | relay-enforced | browser-enforced registry | **Koan** |
| Logins | always the user's | user's by default (decision 2026-11-11) + throwaway / saved containers / strict | Koan (choice) |
| Background tabs | collapsed tab group; focus emulation only while a call runs | own Space per task; keep-alive lease (visible capturer, PM setters) so background tabs render | Koan (browser can do what an extension can't) |
| Handoff | card + Continue; lend via toolbar; `demonstrate` records the user | pill, take-over, user input pauses agent, auto-resume | Koan on pause semantics; browse simpler and has `demonstrate` |
| Visible signal | Chrome's debugging infobar + badge + group | chip, pill, accent border, tab dots | Koan (no scary infobar) |
| Stealth | yes (hide automation, human-like input, solve captchas) | not a goal | product call; Koan shouldn't inherit silently |
| Platforms | any Chromium, Firefox (BiDi), mac/Linux/Windows, remote browser | Koan only, mac/Linux | browse |
| Supply chain | vendor auto-update hourly, no PRs | ships in Koan's signed bundle | Koan |

## 8. How Koan could build on it

Paths, cheapest first (UNVERIFIED when written; 2026-12-06: path 1 tried and works in the new base with the extension
loaded unpacked, see [agents](../features/agents.md)):

1. **Works today, zero code.** If Koan can install Chrome Web Store extensions, a user installs OpenCode Browse and
   it drives Koan like any Chromium (browser name detection may call Koan "Chrome"). Confirms the model before
   building anything.
2. **Bundle the extension, stay protocol-compatible.** Ship browse's MIT extension preinstalled (same manifest key →
   same ID the stock relay trusts), so `npx @opencode/browse install` just works. Add only what a browser can do and
   an extension can't: no debugging infobar for that one extension, Koan's keep-alive lease on agent tabs, agent tabs
   into a Koan Space instead of a tab group, user-input pause. Small, isolated patches; browse's relay, tools,
   installer and agent configs come free.
3. **Koan-owned relay speaking browse's tool surface.** Keep browse's MCP tool names/semantics (and the extension or
   a component-extension equivalent), but run the relay from Koan's bundle with Koan's caller approval and an
   allowlist. More control, more upkeep, loses upstream's fast iteration.

What to take regardless: tabs-as-handle with named stable ids and per-tab options (`allowedOrigins`, `readOnly`,
`keepOpen`); handoff with Continue + `demonstrate`; MCP proxy + same tools as CLI; `execute` for clients without code
mode; the installer that writes every agent's config; covered-element errors; relay restart keeps tabs; 11-line guide.

What not to take: bearer-token-only auth (any same-uid process drives every lent tab with the user's logins);
deny-list CDP filtering with scope enforced outside the browser; silent hourly vendor auto-update inside Koan's
trust boundary; stealth / captcha solving as a default.

Open for the maintainer: is "start from" path 1/2 (adopt browse, patch around it) or path 3 (copy its shape)? Path 2
gives up per-program approval unless the relay changes, and upstream takes no PRs, so that change would be a fork.
