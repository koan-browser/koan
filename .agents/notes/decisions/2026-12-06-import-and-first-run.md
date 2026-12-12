# Import and first run on the new base: Chrome's importer and a calm first window; a Chromium-profile importer is the next piece

> Date: 2026-12-06 · Status: agent decision, owner to review · Decided by: agent, on roadmap stage 4 ("Import from
> other browsers", "Welcome and onboarding")

Checked first, in the Webium shell (M159, Linux), with a fresh `--user-data-dir` and first run on (no
`--no-first-run`), and a scratch `$HOME` holding a throwaway Firefox 150 profile (fake bookmarks, toolbar folder,
history; [finding](../findings/import-first-run-2026-12-06.md)):

- First run shows one window with one empty tab. No welcome or what's-new page, no sign-in intro, no search-engine
  choice outside choice regions, nothing imported by itself. Second launch: no default-browser prompt on screen
  (Chrome's is an infobar, and the Webium window has no infobar container).
- `chrome://settings/importData` (Settings > You and Google > Import bookmarks and settings) opens Chrome's dialog
  over the settings page and works: Firefox's bookmarks (toolbar and folders), history and the menu folder came in,
  and show in the sidebar's bookmarks panel and `chrome://history`.
- The dialog lists only **Mozilla Firefox** and **Bookmarks HTML File** on Linux. M159 has no importer for any
  Chromium-based browser on any platform (`ImporterList`: IE/Edge on Windows, Safari on Mac, Firefox, bookmarks
  file). Chrome, Brave, Helium, Vivaldi, Edge: not listed.
- Firefox passwords don't come: Firefox 150 keeps logins in `logins.db` (SQLite), and M159's Firefox importer reads
  only `logins.json`.
- Passwords from any browser: `chrome://password-manager/settings` > Import passwords (CSV) is there with password
  saving off.

Decided:

- **No Koan welcome flow.** The first window stays as Chromium gives it: calm, nothing to dismiss. Why: the old
  build's `chrome://koan-welcome` (shortcuts, one-click import, default browser, colours, search engine, replace mode)
  was a large surface over three hook patches for a screen seen once; its useful part was the import, which needs a
  Chromium-profile importer first (below). Brave Search is already the default, the choice screen is upstream's
  where the law asks for it, and Zen's keys are the defaults, so the old steps have nothing left to set.
- **Import is Chrome's dialog, reached from Settings or the URL bar.** New command **Import browser data** (typed
  "import", "firefox", "chrome", "switch", or listed in commands mode) runs `IDC_IMPORT_SETTINGS`. Why: one line of
  core and one row of shell; Chrome's dialog already handles sources, items, progress and errors.
- **No first-run hint and no auto-opened import dialog, for now.** Why: on Linux the dialog wouldn't list Chrome,
  the browser most switchers come from; opening it unasked on first run would greet them with a list missing their
  browser. Revisit when the Chromium-profile importer lands: then a one-time quiet hint (or the dialog itself on first
  run) earns its place.
- **No default-browser prompt.** Chrome's startup infobar can't show in the Webium window, and Koan doesn't nag.
  Settings > Default browser (`chrome://settings/defaultBrowser`, "Make default") works and stays the way in. Left as
  is: upstream still checks the default at each later start (an `xdg-settings` call) and builds an infobar nobody
  sees; harmless, not worth a patch.
- **Chromium-family import (Chrome, Brave, Helium, Vivaldi, Edge; Arc on Mac) is the next piece of work, not built
  here.** It is where most users come from, and Chrome's importer will never do it. Smallest useful version: one
  Koan source per Chromium profile found, added through the old build's one hook in `ImporterList`, importing
  bookmarks (JSON `Bookmarks`) and history (`History` SQLite) through `ProfileWriter` in the browser process, the
  path the old build proved (`koan_chromium_profile_reader.*` on `develop`). Passwords need the source browser's
  keyring secret (os_crypt v11) and come after; until then, CSV export/import covers them. Open tabs, extensions,
  cookies, Spaces: not planned. Firefox passwords from `logins.db`: an upstream gap, not Koan's to fill now.
- **Accepted wart:** the dialog's last step offers "Show bookmarks bar", which does nothing visible (the shell has no
  bookmarks bar). Hiding it is a patch to `import_data_dialog.html.ts` for a toggle seen once; not worth it yet.

Why the whole shape: AGENTS.md "every feature is a permanent cost" and "upstream is the foundation". The old importer
and welcome were the biggest Koan-only surfaces outside the shell (~30 files, 8 patches, a staged-profile restart);
the new base keeps upstream's and adds only what upstream can't do, when it is built.

Consequence / code: `shell/src/omnibox_commands.ts` (`import-data`), `src/browser/koan_shell_events.cc`
(`kCommands`). Notes: [importer](../features/importer.md), [welcome](../features/welcome.md),
[roadmap](../product/roadmap.md). Owner to decide: build the Chromium-profile importer next (and with which items),
and whether first run should open import once it lists Chrome.
