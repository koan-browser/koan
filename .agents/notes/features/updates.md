# Updates

> Status: not on the new base; old build only (no updater yet), see develop history · Platforms: macOS (arm64), Linux (Flatpak x86_64; other Linux builds notify only) · Updated: 2026-12-06
> Code: `src/browser/updates/`, `src/browser/ui/views/koan_updates.*`, `koan_update_installer.*`, `koan_flatpak_installer.*`, `koan_version_updater.cc`, `koan_update_hooks.h`, `src/version/`, `patches/chrome/browser/upgrade_detector/upgrade_detector_impl.cc.patch`, `patches/chrome/browser/ui/webui/help/BUILD.gn.patch`, `patches/chrome/browser/ui/webui/settings/browser_lifetime_handler.cc.patch`
> Related: [settings](settings.md), [agent-control](agent-control.md), [koan-cli](koan-cli.md), [session-restore](session-restore.md), [drm-video](drm-video.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Koan updates itself from its tagged GitHub releases, as Zen does from its update server: it finds a signed release,
installs it in the background and asks for a restart. No Developer ID and no Flathub, so trust is Koan's own Ed25519
release key plus (Mac) a pinned self-signed certificate and (Flatpak) Koan's GPG-signed Flatpak repository. Full
user-facing behaviour: `docs/USAGE.md` "Updates". Release side (manifest format, keys, what every release must keep
the same): `docs/RELEASING.md` "Signing and updates", "Koan's Flatpak repository", "Versions".

## Product

- Source: only the latest full (non-pre-release, non-draft) GitHub release of `koan-browser/koan`. Nightlies and
  pre-releases are never offered. A source build still checks releases, not the clone.
- Trust: a release counts only if its manifest entry for this platform verifies against the key built into the app,
  and its file and notes URLs are under `github.com/koan-browser/koan/releases/`. Anything else is ignored silently.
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
| Sidebar notice | "Update Available!" (What's new, Download; Update in "let me choose" mode), once per version. "Restart to update" once staged/installed, reminded after 6 days. "Update Complete!" for 15 s after the first start of a new Koan or Chromium version (held while hovered). |
| Mac menu bar | Koan > Restart to Update Koan, shown only while an update is staged (works with no window open). |
| App menu | Chromium's badge and "Relaunch to update" on Chromium's own schedule (from 2 days); routed to Koan's Restart to update. |
| Settings > About Koan (`chrome://settings/help`) | Opening it checks now (not within 10 min of a successful check). Status: Checking / up to date / Updating (with %) / "Nearly up to date!" + Relaunch, or a sentence with the release link. Never a Chromium error code. |
| Settings > Look and Feel > Updates | Check for updates (on); When a new version is out: install automatically (default) / let me choose (Mac and Flatpak only); Show a notification after Koan was updated (on). |

Timing: first check 1 min after the first normal window, then at most every 12 h.

Platforms:
- **Mac (from 0.0.4):** downloads the `.dmg` into `~/Library/Application Support/Koan/Updates/` (resumable), copies
  `Koan.app` out, verifies, then Restart to update or a plain quit swaps it in; session restored. Falls back to the
  release page when run from the image / translocated, folder not writable, non-APFS volume, two failed downloads,
  or a failed check. "Quit the other Koan first" when another profile's Koan runs from the same app.
- **Linux Flatpak (from 0.0.4):** the `.flatpak`/`.flatpakref` has origin `https://koan-browser.github.io/koan/repo/`;
  Flatpak's portal updates in the background once the repo serves the commit the manifest signs (first time: the
  desktop's "Update Koan?" dialog). Gives up after 75 min (no origin, wrong commit, more permissions) and shows
  Download. `flatpak update` / GNOME Software / Discover update from the same repo; Koan then just offers restart.
- **0.0.3 and nightly files, non-Flatpak Linux:** notify only.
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
| Built-in key | `koan_update_public_key.txt` → `public_key_header.py` |
| Install state machine: download/staging/rollback, `install.json` marker, hold, fallbacks, `kReleaseCertificateSha1` | `koan_update_install_logic.*` (pure) |
| Mac mechanics: `hdiutil`, `ditto`, `codesign -R`, quarantine, helper launch | `koan_update_platform*.{cc,mm}` |
| Mac swap helper `koan-update-helper` (in `Contents/Resources/bin`): waits for all app processes, re-verifies, `renamex_np(RENAME_SWAP)`, runs new `--version`, relaunch, rollback, LaunchServices refresh, logs `Updates/helper.log` | `koan_update_helper_main.mm` |
| Flatpak decisions (signed commit vs origin, `kRepoWait` 75 min, relauncher) | `koan_flatpak_update_logic.*` (pure) |
| Portal D-Bus (`CreateUpdateMonitor`, `UpdateMonitor.Update`, `Spawn`) | `koan_flatpak_portal{.h,_linux.cc}` |
| About page status mapping | `koan_about_status.*` |
| Browser-wide driver: check timer, notices, Update Complete, RestartToUpdate (agent prompt, other-instance check) | `ui/views/koan_updates.*`, notice strings in `koan_zen_sidebar_notification.h` |
| `Installer` interface; Mac `UpdateInstaller`; `CreateInstaller()` (Mac platform, else Flatpak portal, else null) | `ui/views/koan_update_installer.*`, `koan_flatpak_installer.*` |
| Entry points | `koan_browser_view_controller.cc` (`OnBrowserWindowShown`), `koan_command_policy.cc` (`IDC_UPGRADE_DIALOG`), `ui/cocoa/koan_main_menu_mac.mm`, `ui/webui/koan_settings_rows.cc` (`InstallsUpdates()`) |
| Version | `src/version/koan_version.{h,cc,py}`, `version.gni`, `VERSION` |

Prefs (local state, `src/browser/koan_prefs.h`): `koan.updates.check_enabled`, `.last_check`, `.latest_manifest`
(re-verified on use), `.notified_version`, `.show_update_notification`, `.last_build`, `.auto_install`,
`.held_version` / `.held_until` / `.held_count`. Obsolete `.latest_commit*` / `.notified_commit` cleared at startup;
remove after 2027-03.

Tests: `koan_unittests` (`koan_update_logic`, `_source`, `_install_logic`, `koan_flatpak_update_logic`,
`koan_about_status`, `koan_version` unittests); `scripts/tests/test_update_install.py` (code, bundle, packaging agree),
`test_update_test_hooks.py`, `test_update_manifest.py`, `test_release_info.py`. No browser tests; end-to-end checks
were manual on the PRs (#568 Mac test plan, #639, #689).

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

## Open questions

- Tracker for Zen-style updates; remaining step is the recorded end-to-end self-update (https://github.com/koan-browser/koan/issues/548).
- Mac updater follow-ups: false `lsregister` -10814 on swap-back, Spotlight lists `Koan.app.noindex`, helper force-quit for unsigned apps (https://github.com/koan-browser/koan/issues/640).
- Flatpak: Chromium's own relaunch (Settings > Relaunch with no update ready) quits and never restarts, `cobalt: not found` (https://github.com/koan-browser/koan/issues/694).
- Auto-updates for nightlies (https://github.com/koan-browser/koan/issues/732).
- `koan update` CLI command (https://github.com/koan-browser/koan/issues/739).
