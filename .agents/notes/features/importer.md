# Importer

> Status: new base: Chrome's import dialog; Chromium-based browsers (bookmarks, history) added by Koan, Firefox and
> bookmarks file upstream · Platforms: Linux verified (macOS: same code and browser table, not run; Safari upstream)
> · Updated: 2026-12-06
> Code: `src/browser/importer/` (`koan_chromium_reader.*`, `koan_chromium_import.*`), hooks in
> `patches/chrome/browser/importer/` (`importer_list.cc`, `external_process_importer_host.cc`, `BUILD.gn`);
> `shell/src/omnibox_commands.ts` (`import-data`), `src/browser/koan_shell_events.cc` (`kCommands`); otherwise
> upstream (`chrome/browser/importer/`, `chrome/utility/importer/`, `chrome://settings/importData`)
> Tests: `koan_chromium_import_unittests` (`autoninja -C out/Koan koan/browser/importer:koan_chromium_import_unittests`;
> `DetectsMacBrowsers` runs on the Mac only),
> `scripts/tests/test_flatpak_import_paths.py`
> Related: [decision: Chromium import](../decisions/2026-12-06-chromium-import.md), [decision: import and first
> run](../decisions/2026-12-06-import-and-first-run.md) (both agent decisions, owner to review),
> [finding](../findings/import-first-run-2026-12-06.md), [welcome](welcome.md), [settings](settings.md),
> [url-bar](url-bar.md), [bookmarks](bookmarks.md), [upstream audit (Chromium 158, old build)](../upstream/importer.md)

Brings a user's bookmarks and history from the browser they are leaving. Switching cost is the main barrier to trying
Koan, and Arc shuts down 2026-12-22.

## Now (new base)

- **Way in**: Settings > You and Google > Import bookmarks and settings, or the URL bar command **Import browser
  data** (type "import", "firefox", "chrome", "switch"; or `>` commands mode). Both open Chrome's dialog at
  `chrome://settings/importData` in a tab.
- **Sources (Linux)**, in this order: the Chromium-based browsers Koan finds (Google Chrome, Chromium, Brave, Helium,
  Vivaldi, Microsoft Edge; native under `~/.config`, Flathub Flatpaks under `~/.var/app`, the Flatpak named
  "<browser> (Flatpak)" when the native one is there too), one per profile with a `Bookmarks` or `History` file
  ("Brave - Work" when a browser has several, the last used first); then Mozilla Firefox (upstream) and a Bookmarks
  HTML file. macOS: the same browsers under `~/Library/Application Support`, plus Safari (upstream).
- **From a Chromium-based browser**: Browsing history and Bookmarks (the only checkboxes shown). Bookmarks keep their
  folders: its bookmarks bar fills Koan's if Koan's is empty (else lands in "Imported from <browser>"), "Other
  bookmarks" goes straight into "Imported from <browser>", mobile ones into "Mobile bookmarks" there; all of it shows
  in the sidebar's bookmarks panel (Koan's one list). History: each page with its title, visit and typed counts and
  last visit time (one visit per page), in `chrome://history` at the original time and in URL bar suggestions.
- **Import again**: only bookmarks Koan doesn't have (by URL) come; none new, nothing written. History repeats add a
  second visit at the same time per page: `chrome://history` folds it and visit counts don't change.
- **The source may be running**: `History` is read from a copy (with its journal or WAL) in a temporary folder in
  the Koan profile's own folder (`.koan-import-XXXXXX`; not `/tmp`, often a tmpfs: years of history are hundreds of
  MB), deleted after the read. A copy left by an import Koan was killed or crashed during is deleted at the start of
  the next import (`ReadChromiumProfile`: folders with exactly that prefix, never a link or anything else); only `Local State`, `Bookmarks` and `History` are opened, never written. Koan's Flatpak may read exactly
  those browsers' folders, read-only (`flatpak/dev.koan.Koan.yml`).
- **Limits** (#843): only regular files are read, never a symbolic link (`lstat`; a profile folder that is itself a
  link is fine); `Local State` up to 16 MiB, `Bookmarks` 64 MiB, `History` and its journal or WAL 2 GiB each, JSON
  nesting 32. A file over its cap is left out: the source shows without that item, or not at all when it was the
  only item (a symbolic `Local State` leaves only `Default`). Each refusal (a link, not a regular file, over the
  cap) is logged once per run as a warning, with the file's base name only, never its path. The files are still parsed in
  the browser process (SQLite and JSON of another browser, see the decision for why not the utility process); a
  sandboxed reader is open work, not done.
- **What comes from Firefox** (upstream): bookmarks (toolbar into the bookmarks bar folder, the menu into "Imported
  From Firefox"), history, form entries. **Not passwords** from current Firefox: it stores them in `logins.db`, and
  M159 reads only `logins.json`.
- **Passwords from any browser**: not imported (Chromium ones need the source's keyring secret). Export a CSV from
  its password manager and import it at `chrome://password-manager/settings` > Import passwords.
- **Known warts**: the dialog's last step offers "Show bookmarks bar", which does nothing visible (no bookmarks bar
  in the shell). A second import that does bring new bookmarks puts them in "Imported from <browser> (1)".

## How it works

`ImporterList`'s detection worker calls `koan::importer::AddChromiumSources()`, which lists the profiles found
(`DetectChromiumSources()`, `Local State`'s `info_cache`, `last_used` and `profiles_order`) as `SourceProfile`s with
`TYPE_UNKNOWN` and the profile folder as `source_path`, offering `FAVORITES | HISTORY`. When the dialog imports one,
`ExternalProcessImporterHost::LaunchImportIfReady()` calls `MaybeStartChromiumImport()` instead of starting the
utility process: it reads the profile on the thread pool (`ReadChromiumProfile()`), then on the UI thread drops
bookmarks Koan already has and writes through upstream's `InProcessImporterBridge` / `ProfileWriter`, reporting item
start/end and the end to the host, so the dialog's progress and success screen work unchanged. A cancelled host
(weak pointer gone) gets nothing written. Why not the utility process path, and why `TYPE_UNKNOWN`:
[decision](../decisions/2026-12-06-chromium-import.md). Hook assumptions: `docs/REBASE.md` ("Import from
Chromium-based browsers").

## Next

- Owner to decide: a one-time quiet first-run hint now that Chrome is listed; passwords through the source's keyring
  secret (the old reader's `DecryptPassword`/`LinuxPasswordKeys`); Arc on macOS (its pinned tabs are in
  `StorableSidebar.json`).
- Later, if asked for: open tabs, extensions, favicons, search engines, Zen (Firefox-based, outside upstream's
  Firefox folders), an "all profiles" source.

## Before the rethink

The old build (on `develop`, Chromium 158) imported everything from Zen, Arc, Chrome, Helium and the other Chromium-
and Firefox-based browsers: bookmarks, history, passwords, settings and site permissions, cookies and site storage
(staged and swapped in at a restart), extensions reinstalled from the store (uBlock Origin settings restored into the
built-in one), open tabs, Arc's and Zen's Spaces, pins, folders and link rules; plus one-click import from the welcome
screen and a "Replace with <browser>'s data" mode. About 30 files in `src/browser/importer/`, 8 hook patches. Its note,
with every decision and issue: `git show develop:.agents/notes/features/importer.md`. Not ported: the size of that
surface was the cost the rethink removes; the Chromium-profile reader is the one part brought back (bookmarks and history only).
