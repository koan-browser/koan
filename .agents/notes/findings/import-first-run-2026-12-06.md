---
name: import-first-run-2026-12-06
description: What Chrome's importer and first run do in Koan's Webium shell on Linux (M159), checked on screen with a throwaway Firefox 150 profile
---

# Import and first run on the new base (2026-12-06)

Measured on `out/Koan` (M159, Webium shell), Linux Wayland. Koan run with a new `--user-data-dir`, first run on,
`--password-store=basic`, and `HOME` pointed at a scratch dir so the importer saw only a throwaway Firefox profile
(made with Firefox 150 headless, `browser.places.importBookmarksHTML` for bookmarks, three history rows added with
`sqlite3`). No real profile was read.

- **First run**: one window, one empty tab ("New Tab", blank), sidebar and URL bar. No welcome or what's-new tab, no
  sign-in intro, no default-browser or search-engine prompt. No `Bookmarks` file in the new profile: nothing is
  imported by itself on Linux.
- **Second launch**: no default-browser prompt on screen. Chrome's prompt is an infobar
  (`DefaultBrowserPromptManager`, after the first run, up to 5 times, 21 days apart); `chrome/browser/ui/webui_browser/`
  has no infobar container, so it can't show.
- **Import dialog** (`chrome://settings/importData`): renders over the settings page in a tab. Sources: "Mozilla
  Firefox", "Bookmarks HTML File". Firefox items: Browsing history, Favorites/Bookmarks, Saved passwords, Autofill form
  data (no search engines on Linux). Import finished in about a second: "Your bookmarks and settings are ready" with a
  "Show bookmarks bar" toggle that does nothing visible in Koan.
- **What came**: Firefox's toolbar bookmarks and folder into Bookmarks bar, its menu bookmarks into "Imported From
  Firefox"; all shown in the sidebar's bookmarks panel. History in `chrome://history` (visit times show as the import
  time for these rows).
- **Firefox passwords**: Firefox 150 profiles hold `logins.db` (SQLite, `loginsL`/`loginsM`) and no `logins.json`,
  in a fresh profile and in a long-used one on the same machine; `chrome/utility/importer/firefox_importer.cc` reads
  only `logins.json`, so no passwords can come from current Firefox.
- **Chromium-based browsers**: not listed. `chrome/browser/importer/importer_list.cc` at M159 detects IE/Edge
  (Windows), Safari (Mac), Firefox, plus the bookmarks file; `user_data_importer::ImporterType` has no Chromium type.
  `components/user_data_importer` also holds Safari's and the "stable portability" (DMA export) importers, which
  `chrome/` doesn't use on desktop.
- **Password CSV import**: `chrome://password-manager/settings` shows "Import passwords" (Select file) with "Offer to
  save passwords" off (Koan's default). The file picker itself wasn't driven (native dialog).
- **Default browser**: `chrome://settings/defaultBrowser` shows "Make default" in the shell. Not clicked (it would
  change the machine's real default).
- **URL bar command**: typing "import" mixes in "Import browser data" under the suggestions; ArrowDown to it and Enter
  opens the dialog in the current blank tab.
