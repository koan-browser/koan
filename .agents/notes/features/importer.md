# Importer

> Status: new base: Chrome's import dialog, Firefox and bookmarks file only; Chromium-based browsers not yet ·
> Platforms: Linux verified (macOS adds Safari, upstream) · Updated: 2026-12-06
> Code: `shell/src/omnibox_commands.ts` (`import-data`), `src/browser/koan_shell_events.cc` (`kCommands`); otherwise
> upstream (`chrome/browser/importer/`, `chrome/utility/importer/`, `chrome://settings/importData`)
> Related: [decision: import and first run](../decisions/2026-12-06-import-and-first-run.md) (agent decision, owner to
> review), [finding](../findings/import-first-run-2026-12-06.md), [welcome](welcome.md), [settings](settings.md),
> [url-bar](url-bar.md), [upstream audit (Chromium 158, old build)](../upstream/importer.md)

Brings a user's bookmarks, history and passwords from the browser they are leaving. Switching cost is the main
barrier to trying Koan, and Arc shuts down 2026-12-22.

## Now (new base)

- **Way in**: Settings > You and Google > Import bookmarks and settings, or the URL bar command **Import browser
  data** (type "import", "firefox", "chrome", "switch"; or `>` commands mode). Both open Chrome's dialog at
  `chrome://settings/importData` in a tab.
- **Sources (Linux)**: Mozilla Firefox (native, Snap, Flatpak and the XDG `~/.config/mozilla` path, upstream) and a
  Bookmarks HTML file. macOS adds Safari (upstream). **No Chromium-based browser** (Chrome, Brave, Helium, Vivaldi,
  Edge, Arc): M159 has no importer for them on any platform.
- **What comes from Firefox**: bookmarks (toolbar into the bookmarks bar folder, the menu into "Imported From
  Firefox"), history, form entries. **Not passwords** from current Firefox: it stores them in `logins.db`, and
  M159 reads only `logins.json`.
- **From a Chromium browser today**: export bookmarks as HTML (its `chrome://bookmarks` > Export) and import the file;
  export passwords as CSV (its password manager) and import them at `chrome://password-manager/settings` > Import
  passwords, which works with password saving off. History, open tabs and extensions don't come.
- **Known wart**: the dialog's last step offers "Show bookmarks bar", which does nothing visible (no bookmarks bar
  in the shell).

## Next

The Chromium-profile importer (Chrome, Brave, Helium, Vivaldi, Edge; Arc on Mac): one source per profile found,
bookmarks and history through `ProfileWriter` in the browser process, one hook in `ImporterList`; passwords (os_crypt
v11 through the source's keyring secret) after. The old build's reader proved the formats:
`git show develop:src/browser/importer/koan_chromium_profile_reader.cc`. Owner to decide scope and order
([decision](../decisions/2026-12-06-import-and-first-run.md)).

## Before the rethink

The old build (on `develop`, Chromium 158) imported everything from Zen, Arc, Chrome, Helium and the other Chromium-
and Firefox-based browsers: bookmarks, history, passwords, settings and site permissions, cookies and site storage
(staged and swapped in at a restart), extensions reinstalled from the store (uBlock Origin settings restored into the
built-in one), open tabs, Arc's and Zen's Spaces, pins, folders and link rules; plus one-click import from the welcome
screen and a "Replace with <browser>'s data" mode. About 30 files in `src/browser/importer/`, 8 hook patches. Its note,
with every decision and issue: `git show develop:.agents/notes/features/importer.md`. Not ported: the size of that
surface was the cost the rethink removes; the Chromium-profile reader is the one part worth bringing back.
