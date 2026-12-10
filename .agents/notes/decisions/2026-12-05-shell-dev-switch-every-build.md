# The dev switch that loads the shell from outside the binary ships in every build

> Date: 2026-12-05 · Status: accepted, guards added 2026-12-10 (#844) · Decided by: owner

Every Koan build, release included, has a command-line switch, `--koan-shell-source=<absolute folder>`, that serves
the shell from a folder instead of the copy built into the binary. Off unless Koan is started with it. Only a folder
is implemented; there is no localhost dev server mode.

Why: one binary means the nightly `.dmg` is the core for shell development, with no second full CI build for a dev
variant. Someone who can start Koan with custom flags can already load extensions the same way.

Consequence: the switch is the only way shell code enters from outside the binary, so it stays explicit (a flag,
never a pref or a setting) and never on by default. Related:
[shell decision](2026-12-05-shell-lit-webui-webium.md), `shell/AGENTS.md`.

## Threat model and guards (2026-12-10, #844)

The folder's code runs as the privileged shell page (`chrome://webui-browser`): it can read every tab's URL and title,
open, close and move tabs, use the bookmarks, embed any tab, quit, clear browsing data, and lend tabs to agents. It is
still a sandboxed WebUI renderer: no sandbox escape.

Whoever controls Koan's command line already runs code as the user (`--load-extension`, `--renderer-cmd-prefix`), so
the switch adds no capability for them. What it changes is visibility and reach:

- **Routes that turn it on without a typed command.** A `.desktop` launcher, a shell alias or wrapper, and on the
  Flatpak `~/.var/app/dev.koan.Koan/config/koan-flags.conf`, whose flags cobalt (the Chromium BaseApp launcher,
  `flatpak/koan.sh`) appends on every start. Anything that can write one of those turns the switch on for every later
  start.
- **The folder itself.** It is read live, on every request. Whoever can write into it changes the shell.

The guards, in `src/browser/koan_shell_source.cc` and `koan_shell_source_check.cc`:

1. **Visible and persistent.** Every shell window shows a badge in its bottom-right corner: amber "Shell loaded from
   `<folder>`", or red "Shell folder refused: `<why>`". It is a native child widget over the window
   (`koan_shell_source_badge.cc`), not part of the shell page, so the folder's own code can't hide or remove it.
   Chromium's bad-flags infobar (`kBadFlags`) was not used: the Webium window has no infobar container, so it would
   never show. The window title alone was not enough: the shell draws the whole window and on Linux there is no title
   bar, so the title shows only in a task switcher.
2. **The folder must be the user's.** It, and every file served from it, must be owned by the effective user and not
   writable by others. Group write is allowed only when the group is the user's private group (their primary group,
   with no other member listed), the default with umask 002 on Fedora and Ubuntu, as Debian's OpenSSH allows for
   `~/.ssh`. The folder's parents are not checked: in a user namespace they show as the overflow uid, and the user's
   own checkout is the normal place for the folder.
3. **Not as root.** Refused when the effective uid is 0 outside any user namespace (`/proc/self/uid_map` is the
   identity map; on the Mac, any effective uid 0). The root of a user namespace (`unshare -r`, the SSH tests) is an
   ordinary user outside it, and the folder its real user owns shows as its own there, so that case passes.
4. **Errors are not silent.** A missing, unreadable or non-folder path, a folder without `webui_browser.js` (a
   mistyped path such as `shell/` instead of `shell/out/`), a relative path, or a file in the folder that can't be read
   refuses the folder: an error in the log, the red badge, and the built-in shell for the rest of the run (restart
   after fixing). A file the folder simply doesn't have still comes from the binary, as before (generated Mojo
   bindings, strings).
