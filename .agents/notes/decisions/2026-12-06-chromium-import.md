# Import from Chromium-based browsers: bookmarks and history as sources in Chrome's import dialog

> Date: 2026-12-06 · Status: agent decision, owner to review · Decided by: agent, on roadmap stage 4 ("Import from
> other browsers"), following [import and first run](2026-12-06-import-and-first-run.md)

Checked first: M159 has no importer for any Chromium-based browser on any platform (`ImporterList`: Firefox, Safari,
IE/Edge-legacy, a bookmarks file; `ImporterType` has no Chromium value), and Chrome's dialog on Linux lists only
Firefox and an HTML file. The old build's reader (`git show develop:src/browser/importer/koan_chromium_profile_reader.cc`)
proved the formats; its other ~30 files (Spaces, cookies, extensions, settings, tabs, replace mode) were not looked at
again.

Decided:

- **Sources in Chrome's own dialog, not a Koan flow.** Each Chromium-based browser profile found under the home
  folder is a source in `chrome://settings/importData`, listed before Firefox and the bookmarks file: "Google Chrome",
  "Brave - Work" (profile names only when a browser has more than one profile with data, as Chrome lists Firefox).
  Why: the dialog already does the choosing, item checkboxes, progress, success and failure; Koan adds only what
  upstream can't. A URL bar flow would have rebuilt that.
- **Two hook patches plus a BUILD dep, calls into `//koan/browser/importer`.** `ImporterList`'s detection worker calls
  `AddChromiumSources()`; `ExternalProcessImporterHost::LaunchImportIfReady()` calls `MaybeStartChromiumImport()`,
  which reads the profile on the thread pool and writes through upstream's `InProcessImporterBridge` and
  `ProfileWriter` in the browser process, telling the host the progress the utility process would. Why not the
  utility process importer (the "proper" framework path): it needs a new `ImporterType` value, its IPC traits,
  `importer_creator.cc` and the utility BUILD: four more patches for the same result. Koan's sources are marked with
  `TYPE_UNKNOWN` plus a path (no upstream source has both), so no upstream enum is extended.
- **Items: bookmarks and history only.** Bookmarks keep their folders: the source's bookmarks bar fills Koan's when
  Koan's is empty (else goes into "Imported from <browser>"), "Other bookmarks" goes straight into "Imported from
  <browser>", mobile ones into a "Mobile bookmarks" folder in it; empty folders come too. All of it shows in Koan's
  one bookmarks list (the sidebar panel). History brings URL, title, visit and typed counts and the last visit time
  (ProfileWriter makes one visit per page; the source's full visit list doesn't come).
- **A second import adds only bookmarks Koan doesn't have** (by URL); if none is new, nothing is written. History
  isn't filtered: a repeat adds a second visit at the same time to each page, which `chrome://history` folds (one row
  per page per day) and which doesn't change the page's visit count, so URL bar ranking is unaffected. Filtering it
  needs an async history lookup per page; not worth it yet.
- **Read from a copy.** History (and its journal or WAL) is copied to a temp folder first and opened there, so a
  running browser's lock doesn't matter and its files are never written. Bookmarks is read as JSON (written atomically
  by Chromium). Only `Local State`, `Bookmarks` and `History` are opened.
- **Browsers (Linux):** Google Chrome, Chromium, Brave, Helium (`~/.config/net.imput.helium`), Vivaldi, Microsoft Edge;
  native folders under `~/.config` and the Flathub Flatpaks' under `~/.var/app` (the Flatpak listed as "<browser>
  (Flatpak)" when the native one is found too). macOS: the same browsers under `~/Library/Application Support`
  (compiles there, not run). Vivaldi and Edge use the same files, so they cost one table row each. Koan's Flatpak gets
  read-only access to exactly those folders (`flatpak/dev.koan.Koan.yml`, guarded by
  `scripts/tests/test_flatpak_import_paths.py`).
- **Passwords: not offered.** They need the source browser's keyring secret (os_crypt v11); the dialog shows no
  passwords checkbox for these sources, so nothing implies them. CSV export/import stays the way for now.
- **Not now, noted for later:** Arc (macOS only; its pinned tabs live in `StorableSidebar.json`, which the old build
  parsed), Zen (Firefox-based, its folder isn't one upstream's Firefox detection looks in), open tabs, extensions,
  favicons, search engines, an "all profiles" source. `~/.config/helium` (an older or unofficial Helium folder seen on
  one machine) isn't listed.
- **First run stays quiet** (the earlier decision said revisit when Chrome is listed): still no hint or auto-opened
  dialog. Now that the dialog lists Chrome, a one-time quiet hint is the next candidate; owner to decide.

Why the whole shape: AGENTS.md "upstream is the foundation" and "every feature is a permanent cost": this is the one
piece of the old importer most switchers need, done as two calls into Koan code over Chrome's dialog.

Consequence / code: `src/browser/importer/` (`koan_chromium_reader.*` pure reader, `koan_chromium_import.*` hooks,
`koan_chromium_reader_unittest.cc`), `patches/chrome/browser/importer/` (`importer_list.cc`,
`external_process_importer_host.cc`, `BUILD.gn`), `docs/REBASE.md` row, `flatpak/dev.koan.Koan.yml`. Note:
[importer](../features/importer.md). Owner to decide: whether first run should hint at import now; whether
passwords (keyring secret) are worth their cost next; whether Arc on macOS earns its sidebar parser.
