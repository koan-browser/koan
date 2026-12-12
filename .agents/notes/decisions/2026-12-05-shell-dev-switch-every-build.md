# The dev switch that loads the shell from outside the binary ships in every build

> Date: 2026-12-05 · Status: accepted, guards added 2026-12-10 (#844), revised after review (#855) · Decided by: owner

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

1. **Visible and persistent.** Every shell window shows a badge in its bottom-right corner for the shell loaded in
   that window: amber "Shell loaded from `<folder>`" while it runs from the folder, red "Shell folder refused, built-in
   shell shown: `<why>`. Fix it, then reload the shell." when refused before any file from the folder was served, red
   "Shell folder refused mid-load: `<why>`. Fix it, then reload the shell." when refused after at least one file of
   that load had already been served from the folder (a mixed shell until reloaded), and nothing when the switch is off.
   It is a native child widget over the window (`koan_shell_source_badge.cc`), not part of the shell page, so the
   folder's own code can't hide or remove it. It takes no pointer events (`accept_events = false`): clicks reach the
   page under it, and real-pointer tests in that corner are not swallowed. So it has no tooltip; its text carries the
   message (a refusal wraps to at most three lines). It is at most 460 px wide, at least 48 px, and stays right of the
   sidebar (248 px) in a narrow window until that minimum. It is made in `WebUIBrowserWindow`'s constructor on purpose:
   every shell window is one; a shell page hosted in another kind of window would get no badge. Chromium's bad-flags
   infobar (`kBadFlags`) was not used: the Webium window has no infobar container, so it would never show. The window
   title alone was not enough: the shell draws the whole window and on Linux there is no title bar, so the title shows
   only in a task switcher.
2. **The folder must be the user's.** It, and every file served from it, must be owned by the effective user or by
   root, and writable by neither its group nor other users. Root-owned covers an installed, read-only build. Group
   write is refused even for a user private group (umask 002 on Fedora): "private" means no other account has that
   group as its primary group, which can't be decided reliably (NSS enumeration is off for LDAP and sssd, and
   `gr_mem` lists only supplementary members). `pnpm build` and `pnpm dev` (`shell/tools/dev.mjs`) therefore write
   0755 folders and 0644 files whatever the umask, and every refusal says how to fix it (`chmod g-w`, `chmod go-w`,
   the owner's uid). The folder's parents are not checked: in a user namespace they show as the overflow uid, and the
   user's own checkout is the normal place for the folder.
3. **Not as root.** Refused when the effective uid is 0 outside any user namespace (`/proc/self/uid_map` is the
   identity map; on the Mac, any effective uid 0). The root of a user namespace (`unshare -r`, the SSH tests) is an
   ordinary user outside it, and the folder its real user owns shows as its own there, so that case passes. Decided
   once per process.
4. **Errors are not silent, and not sticky.** A missing, unreadable or non-folder path, a folder without
   `webui_browser.js` (a mistyped path such as `shell/` instead of `shell/out/`), a relative path, or a file in the
   folder that can't be read refuses that load of the shell: an error in the log, the red badge, and the binary's shell
   for the rest of that load, so a refused folder can't fill in part of the page. Every load (a reload, a new window)
   and every request checks the folder again, so a folder a build briefly removed is picked up by the next reload,
   with no restart. `dev.mjs` no longer removes `out/` before a build: it renames each file into place and deletes
   what no source produces any more, so the output is the same. A file the folder simply doesn't have still comes from
   the binary, as before (generated Mojo bindings, strings).

The dev container (`scripts/linux-dev/koan-dev.sh run`) mounts the repository from the Mac; there `shell/out` belongs
to the Mac's uid (not root: git as root in the container needs `safe.directory`, see its Dockerfile; not the desktop
user, uid 1000). Neither rule covers it, so `run` keeps a copy in `/config/shell-out`, owned by the desktop user, up to
date once a second (`scripts/linux-dev/koan-mirror.sh`), and serves that; the rule is not widened. If a copy is not
wanted, the narrowest rule that covers the mount is an explicit second switch naming the one trusted uid (for example
`--koan-shell-source-owner=501`), still with no group or other write; not done.

### Open

- A load is one `WebUIBrowserUI`, and the data source is per profile: the newest load's filter serves every window of
  that profile. Live trackers are registered per `BrowserContext` (and pruned as windows close), so a refusal on the
  profile's shared data source updates every live window's badge even if the window that installed the data source has
  since closed.
- Modules served before a refusal in the same load came from the folder; the red badge says "refused mid-load" rather
  than "built-in shell shown" and asks for a reload (reloading automatically could loop if the folder keeps flipping).
- The badge is checked by eye only: no browser test asserts the `KoanShellSourceBadge` child widget, its size after a
  resize, or the red state (review finding 9). `koan_shell_source_unittests` is built by no CI job; the other Koan unit
  targets are the same (finding 10).
- The badge is not mirrored into the window title (finding 13), and a CDP screenshot does not contain it.
- Mac placement is by reading only: bounds are relative to the window frame's origin and Webium's `NSWindow` has a
  full-size content view, so the badge is placed from the frame's size. A Mac tester checks that it sits 24 pt from
  the right edge and 10 pt above the bottom edge, inside the window, in a normal window and in full screen.
- The sidebar clearance assumes a left sidebar of 248 px (`--koan-sidebar-width`); a resized or right-hand sidebar is
  not followed.
- The desktop icon `koan-dev.sh` makes uses the copy but does not start the mirror; after a container restart, `run`
  starts it.
- With a POSIX ACL, `st_mode`'s group bits are the ACL mask; a named-user ACL entry is not looked at.
