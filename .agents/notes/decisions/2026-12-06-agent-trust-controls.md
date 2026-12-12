# Koan enforces agent scope, stop and restore in the browser; passwords wait for a renderer fix

> Date: 2026-12-06 · Status: proposed (agent decision, owner to review) · Decided by: agent, on the owner's work order
> (second agents slice: "trust controls, smallest upstream-shaped Koan code"; owner away, "make sane decisions")

- **Scope**: an extension's `chrome.debugger` may attach only to tabs it opened (`chrome.tabs.create`,
  `chrome.windows.create`), tabs a page in those tabs opened, and tabs the user lent it. Every other target is refused,
  workers and extension pages included. It applies to **every** extension, not only OpenCode Browse: the root
  AGENTS.md says agents are kept out of the user's tabs unless handed one, and any extension with `debugger` is an
  agent by what it can do. A legitimate debugger extension now needs a lend per tab.
- **Stop** detaches an extension the way Chrome's debugging bar Cancel does (`canceled_by_user`), not with
  `ForceDetachAllSessions` (`target_closed`), because browse reattaches on `target_closed` and releases the tab on
  `canceled_by_user`. A stopped tab refuses the extension until the user lends it again, so nothing reattaches without
  the user. Other DevTools clients on the tab are force-detached; the user's DevTools window is left alone.
- **Lend** goes through Koan's UI (URL bar command, tab menu), which records the lend and then runs the extension's
  toolbar action on that tab, browse's own lend gesture. browse's toolbar button alone is refused on a user's tab:
  nothing upstream tells Koan the user clicked it.
- **Restore**: tabs an extension opened *and drove* are left out of session restore (marked per navigation entry,
  filtered in `ProcessSessionWindows`). Not "opened by an extension": session managers (OneTab and the like) open the
  user's tabs through `chrome.tabs.create`. Filtering at restore rather than closing at shutdown covers crashes too.
- **UI**: URL bar commands (keyboard-first, and drivable for verification) and tab menu items. The dot itself is not a
  button: it sits on the favicon, where a stray click would stop an agent.
- **Passwords**: no code this slice. Browser-side options don't close the real path (`eval` reading a value the user
  typed during a handoff); the fix is in Blink (feature note, Open questions).
- **Cost**: four hook patches (`debugger_api.cc`, `open_tab_helper.cc`, `windows_api.cc`, `session_restore.cc`, each a
  call into `//koan/browser/koan_agent_scope.h`) and three `BUILD.gn` deps. The first slice had none; there is no
  upstream extension point for "which tabs may this extension debug", "which extension opened this tab" or "leave this
  tab out of restore".

Why: the trust model (denied by default, approved by the user, visible, revocable, out of the user's tabs) was
enforced only in browse's relay, which a different client or a changed relay would not honour. Each piece here is the
smallest browser-side enforcement that holds whatever the extension does.

Consequence / code: `src/browser/koan_agent_scope.{h,cc}`, `src/browser/koan_menus.cc`, `src/browser/koan_shell_events.cc`,
`shell/src/omnibox_commands.ts`, patches listed in docs/REBASE.md ("Agent scope"). Feature note:
[agents](../features/agents.md).
