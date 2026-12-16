# Updates

> Status: implemented on the M159 Webium base (pending full Mac/Linux CI build verification) · Platforms: macOS (arm64), Linux (Flatpak x86_64; other Linux builds notify only) · Updated: 2026-12-16
> Code: `src/browser/updates/` (`koan_update_service.*`, `koan_update_installer.*`, `koan_flatpak_installer.*`, `koan_version_updater.cc`, `koan_update_hooks.h`, `koan_update_prefs.h`, `koan_update_logic.*`, `koan_update_install_logic.*`, `koan_flatpak_update_logic.*`, `koan_about_status.*`, `koan_update_platform*`, `koan_update_helper_main.mm`, `koan_flatpak_portal*`, `koan_update_public_key.txt`, `koan_update_nightly_public_key.txt`), `src/browser/koan_shell_events.*`, `shell/src/updates/update_banner.*`, `shell/src/omnibox_commands.ts`, `src/version/`, `patches/chrome/BUILD.gn.patch`, `patches/chrome/app/chrome_main_delegate.cc.patch`, `patches/chrome/browser/chrome_browser_main.cc.patch`, `patches/chrome/browser/prefs/browser_prefs.cc.patch`, `patches/chrome/browser/upgrade_detector/upgrade_detector_impl.cc.patch`, `patches/chrome/browser/ui/webui/help/BUILD.gn.patch`, `patches/chrome/browser/ui/webui/settings/browser_lifetime_handler.cc.patch`, `patches/chrome/browser/ui/webui/version/`, `patches/chrome/browser/extensions/api/settings_private/prefs_util.cc.patch`, `patches/chrome/browser/resources/settings/about_page/`, `.github/workflows/{macos,linux,macos-chain,linux-chain,release,flatpak-pages}.yml`
> Related: [settings](settings.md), [agents](agents.md), [session-restore](session-restore.md), [drm-video](drm-video.md)
> Decision: [6-hour auto-updates and Koan + Chromium version in About on the Webium base](../decisions/2026-12-16-auto-updates-new-base.md)

Koan updates itself from its tagged GitHub releases, as Zen does from its update server: it finds a signed release,
installs it in the background and asks for a restart. No Developer ID and no Flathub, so trust is Koan's own Ed25519
release key plus (Mac) a pinned self-signed certificate and (Flatpak) Koan's GPG-signed Flatpak repository. Full
user-facing behaviour: `docs/USAGE.md` "Updates". Release side (manifest format, keys, what every release must keep
the same): `docs/RELEASING.md` "Signing and updates", "Koan's Flatpak repository", "Versions".

## Product

- Source: signed GitHub release manifest (`releases/latest/download/koan-update.json`) and, when **Include nightly updates** (`koan.updates.include_nightlies`, on by default) is enabled in Settings > About Koan, the platform's rolling signed nightly manifest (`releases/download/nightly/koan-update.json` on macOS arm64, `releases/download/nightly-linux/koan-update.json` on Linux x86_64). When enabled, Koan checks both and offers whichever has the higher SemVer; when turned off in Settings, Koan cancels any active nightly check/install and notifies about tagged releases only.
- Trust: release and nightly manifests use separate Ed25519 keys (`koan_update_public_key.txt` vs `koan_update_nightly_public_key.txt`), separate signed message prefixes (`koan-update-v1` vs `koan-update-nightly-v1`), separate macOS pinned certificates (`codesign_identity.txt` vs `codesign_identity_nightly.txt`), and separate Flatpak repos (`/repo/` vs `/nightly/repo/`). Release manifests must carry no `"channel"` field; nightly manifests must carry `"channel": "nightly"` and a nightly SemVer. URLs must be under `github.com/koan-browser/koan/releases/`. Anything else is ignored silently.
- Never restarts on its own. Restart to update asks first while an agent is using Koan (connected or holding a tab).
- The running app is never replaced while any process from it runs (Mac); an update that can't start is rolled back
  and held (7 days, then for good).
- Where Koan can't install itself it falls back to Zen's "Update Available!" with the release page (and on Linux the
  `flatpak install --user --reinstall` command, copied to the clipboard).
- Privacy: one cookieless `GET` of the manifest, nothing about the user or build; never from Incognito; no telemetry.
- Koan's version is display-only: User-Agent, client hints, component updater keep Chromium's version.
- Differs from Zen: Zen's About dialog has its own "Update to X" button; Koan's About page points at the sidebar's
  Update. Zen's full-window sweep after an update is not done. "Something broke?" opens issues (no safe mode).

## Flow

| Surface | What the user sees |
|---|---|
| Sidebar banner (`<koan-update-banner>`) | Above `#sidebarFooter`, pushed via `koan-update`: "Update available" (What’s new, Update & Restart or Download), "Updating Koan" (progress bar), "Update ready" (accent Update & Restart with inline confirmation when an agent tab is active, What’s new, error line if another Koan runs from the same app), and "Updated to Koan X" once after launching a new Koan or Chromium build. Hidden (`display: none`) when `kind === 'none'`. |
| URL bar commands | `About Koan` (`about-koan`) opens `chrome://settings/help`; `Check for Updates` (`check-for-updates`) runs a check now and opens About Koan. |
| App menu | Chromium's badge and "Relaunch to update" via `UpgradeDetector` / `BuildState`, routed through `RelaunchToUpdate()`. |
| Settings > About Koan (`chrome://settings/help`) & `chrome://version` | Displays both Koan and Chromium versions (`0.0.8 (Alpha) · Chromium 159.0.8154.59`) and the **Include nightly updates** toggle (`koan.updates.include_nightlies`, default on). Opening About checks now (not within 10 min of a successful check). Status: Checking / up to date / Updating (with %) / "Nearly up to date!" + Relaunch, or release link on manual fallback. |

Timing: first check 1 min after the first normal shell window (`OnShellReady()`), then at most every 6 h (`kCheckInterval`).

Platforms:
- **Mac (from 0.0.4):** downloads the `.dmg` into `~/Library/Application Support/Koan/Updates/` (resumable), copies
  `Koan.app` out, verifies, then Restart to update or a plain quit swaps it in; session restored. Falls back to the
  release page when run from the image / translocated, folder not writable, non-APFS volume, two failed downloads,
  or a failed check. "Quit the other Koan first" when another profile's Koan runs from the same app.
- **Linux Flatpak (from 0.0.4):** release Flatpak uses origin `https://koan-browser.github.io/koan/repo/`; signed nightly Flatpak uses `https://koan-browser.github.io/koan/nightly/repo/`. Flatpak's portal updates in the background when the candidate update matches the installed Flatpak's channel (first time: the desktop's "Update Koan?" dialog); cross-channel updates (e.g. a nightly offered to a release Flatpak, or a release offered to a nightly Flatpak) fall back immediately to Download + copied `flatpak install --user --reinstall` command. Gives up after 75 min if the matching origin never serves the commit. `flatpak update` / GNOME Software / Discover update from the same repo; Koan then just offers restart.
- **Non-Flatpak Linux / unsigned builds:** notify only.
- Agent / CLI: no update command (requested in #739).

## Tech

Upstream: Koan builds lack `enable_update_notifications` and Google Update; Koan supplies its own updater and
reuses Chromium's `UpgradeDetector` (badge, menu item) and the About page's `VersionUpdater` UI. No `upstream/`
audit; the rows in `docs/REBASE.md` (Updates, Koan's version) are the owner.

Hook patches:
- `chrome/browser/upgrade_detector/upgrade_detector_impl.cc.patch`: `Init` observes `BuildState` without
  `ENABLE_UPDATE_NOTIFICATIONS`, so `BuildState::SetUpdate()` from Koan's installers badges the app menu.
- `chrome/browser/ui/webui/help/BUILD.gn.patch`: drops `version_updater_mac.mm` / `version_updater_basic.cc`;
  Koan defines `VersionUpdater::Create()` in `koan_version_updater.cc` (link-time factory, fails loudly on a roll).
- `chrome/browser/ui/webui/settings/browser_lifetime_handler.cc.patch` (+ shared `settings/BUILD.gn.patch` dep):
  `HandleRelaunch` calls `koan::updates::RelaunchToUpdate()` first.
- Version display (`src/version`, shared patches): `chrome/BUILD.gn.patch` (Info.plist `KoanVersion`,
  `CFBundleVersion` via `version.gni`), `chrome/browser/ui/webui/version/version_ui.cc.patch` + its `BUILD.gn.patch`
  (About, `chrome://version`), `chrome/app/chrome_main_delegate.cc.patch` (`--version`).

Koan code:

| Piece | Where |
|---|---|
| Manifest parse, SemVer, Ed25519 verify (BoringSSL), URL checks, timings | `src/browser/updates/koan_update_logic.*` (pure) |
| Manifest URL + key; test hook switches (`--koan-update-manifest-url`, `-public-key`, `-download-url`, `-code-requirement`, `-repo-wait`) behind GN `koan_update_test_hooks` (asserted off in official builds) | `koan_update_source.*`, `updates/BUILD.gn` |
| Built-in keys | `koan_update_public_key.txt` + `koan_update_nightly_public_key.txt` → `public_key_header.py` |
| Install state machine: download/staging/rollback, `install.json` marker, hold, fallbacks, `kReleaseCertificateSha1` | `koan_update_install_logic.*` (pure) |
| Mac mechanics: `hdiutil`, `ditto`, `codesign -R`, quarantine, helper launch | `koan_update_platform*.{cc,mm}` |
| Mac swap helper `koan-update-helper` (in `Contents/Resources/bin`): waits for all app processes, re-verifies, `renamex_np(RENAME_SWAP)`, runs new `--version`, relaunch, rollback, LaunchServices refresh, logs `Updates/helper.log` | `koan_update_helper_main.mm` |
| Flatpak decisions (signed commit vs origin, `kRepoWait` 75 min, relauncher) | `koan_flatpak_update_logic.*` (pure) |
| Portal D-Bus (`CreateUpdateMonitor`, `UpdateMonitor.Update`, `Spawn`) | `koan_flatpak_portal{.h,_linux.cc}` |
| About page status mapping | `koan_about_status.*` |
| Browser-wide service: 6-hour check timer, shell snapshot & actions, Update Complete, RestartToUpdate (inline agent prompt via `koan::AnyAgentTabs()`, other-instance check) | `src/browser/updates/koan_update_service.*`, bridged in `src/browser/koan_shell_events.*` |
| `Installer` interface; Mac `UpdateInstaller`; Linux `FlatpakInstaller`; `CreateInstaller()` | `src/browser/updates/koan_update_installer.*`, `koan_flatpak_installer.*` |
| Lit WebUI shell banner & omnibox commands | `shell/src/updates/update_banner.{ts,html.ts,css}`, `shell/src/app.*`, `shell/src/omnibox_commands.ts` |
| Entry points | `ChromeBrowserMainParts::PreMainMessageLoopRunImpl()` (`koan::updates::Start()`), `RegisterLocalState()` (`RegisterLocalStatePrefs()`), `ShellEventsHandler::WatchUpdates()` (`OnShellReady()`), `BrowserLifetimeHandler::HandleRelaunch()` (`RelaunchToUpdate()`), `VersionUpdater::Create()` (`koan_version_updater.cc`) |
| Version | `src/version/koan_version.{h,cc,py}`, `src/version/BUILD.gn`, `version.gni`, `VERSION` |

Prefs (local state, `src/browser/updates/koan_update_prefs.h`): `koan.updates.check_enabled`, `.include_nightlies` (default `true`, allowlisted in `settingsPrivate` for About Koan), `.last_check`, `.latest_manifest` / `.latest_nightly_manifest` (re-verified on use), `.notified_version` / `.notified_nightly_version`, `.show_update_notification`, `.last_build`, `.auto_install`, `.held_version` / `.held_until` / `.held_count`.

Tests: `//koan/browser/updates:koan_updates_unittests` (`koan_update_logic`, `_source`, `_install_logic`, `koan_flatpak_update_logic`, `koan_about_status`), `//koan/version:koan_version_unittests`, `scripts/tests/test_update_manifest.py`, `test_nightly_channel.py`, `test_release_info.py`, `test_shell_build_gn.py`, `test_patch_report.py`.

## Decisions

- 2026-11-11: first updater: daily check of `develop`'s commits plus Zen's "Update Complete!" (https://github.com/koan-browser/koan/pull/253, https://github.com/koan-browser/koan/issues/84). Superseded 2026-11-27.
- 2026-11-20: Koan's own SemVer `VERSION`, shown next to Chromium's; web-visible version stays Chromium's (https://github.com/koan-browser/koan/pull/422).
- 2026-11-26: releases signed with one fixed self-signed certificate; signed `koan-update.json` per release (https://github.com/koan-browser/koan/pull/457).
- 2026-11-27: Zen-style auto updates from tagged GitHub releases only; nightlies excluded; no Apple Developer ID (https://github.com/koan-browser/koan/issues/548).
- 2026-11-27: check the latest release's signed manifest (release asset, not the API: no rate limit) instead of commits (https://github.com/koan-browser/koan/issues/549, https://github.com/koan-browser/koan/pull/557).
- 2026-11-29: `--version` prints Koan's version and commit (https://github.com/koan-browser/koan/pull/622).
- 2026-11-30: Mac downloads, verifies and swaps the whole signed bundle via a helper after exit, with rollback; never auto-restarts; asks while an agent is using Koan (https://github.com/koan-browser/koan/issues/550, https://github.com/koan-browser/koan/pull/568).
- 2026-11-30: Linux goes from notify-only to Flatpak self-update via the portal and a GPG-signed repo on GitHub Pages, gated on a second manifest signature over the commit (https://github.com/koan-browser/koan/issues/638, https://github.com/koan-browser/koan/pull/639).
- 2026-12-01: Settings > About Koan is a front end for Koan's updater; Chromium's `VersionUpdater` replaced (https://github.com/koan-browser/koan/issues/684, https://github.com/koan-browser/koan/pull/689).
- 2026-12-16: Rebuilt cleanly on the M159 Webium base with 6-hour checks for both signed releases and signed nightlies (`koan.updates.include_nightlies`, on by default, toggleable off in Settings > About Koan for releases only), Lit shell `<koan-update-banner>`, inline agent-active confirmation, and Koan + Chromium version display in About ([decision](../decisions/2026-12-16-auto-updates-new-base.md)).

## Open questions

- Tracker for Zen-style updates; remaining step is the recorded end-to-end self-update (https://github.com/koan-browser/koan/issues/548).
- Mac updater follow-ups: false `lsregister` -10814 on swap-back, Spotlight lists `Koan.app.noindex`, helper force-quit for unsigned apps (https://github.com/koan-browser/koan/issues/640).
- Flatpak: Chromium's own relaunch (Settings > Relaunch with no update ready) quits and never restarts, `cobalt: not found` (https://github.com/koan-browser/koan/issues/694).
- Auto-updates for nightlies (https://github.com/koan-browser/koan/issues/732).
- `koan update` CLI command (https://github.com/koan-browser/koan/issues/739).
