# Manifest V2 extensions and the built-in uBlock Origin (#643)

Date: 2026-11-30. Chromium 158.0.8127.18 (pristine `git show HEAD:`). Part of #642 (switch from any
Chromium browser in one click). **Re-check on every Chromium bump:** upstream keeps removing MV2
pieces; the hook below may need rework, or stop being enough, on any milestone.

## Upstream (158)

- **No feature flag is left.** `ShouldDisableLegacyExtensions()` in
  `extensions/browser/manifest_v2_handler.cc` returns true unless a test's `ScopedTestMV2Enabler`
  says otherwise. The `ExtensionManifestV2Availability` policy no longer changes it.
- **One decision point.** `ManifestV2Handler` asks `manifest_v2_util::IsExtensionAffected()` for
  every check: `ShouldBlockExtensionInstallation()` (the Web Store's install status,
  `extension_install_status.cc`), `ShouldBlockExtensionEnable()` (`StandardManagementPolicyProvider`
  `UserMayInstall()`/`MustRemainDisabled()`, `ExtensionService::CheckManagementPolicy()`, the
  management API), the disabling at startup (`DisableAffectedExtensions()`, reason
  `DISABLE_UNSUPPORTED_MANIFEST_VERSION`), the re-enabling (`CheckDisabledExtensions()`,
  `MaybeReEnableExtension()`), metrics, and chrome://extensions (`ExtensionInfoGenerator`'s
  `is_affected_by_mv2_deprecation`, which drives the item's "off" text, the detail view's message
  and the MV2 panel).
- **The unpacked warning** ("Manifest version 2 is deprecated…") is added in
  `extensions/common/extension.cc` `IsManifestSupported()`, outside the handler.
- **The Web Store**: `webstorePrivate.getMV2DeprecationStatus` is hard-coded to `hard_disable`.
  Left alone: since 2026 the store serves no MV2 item at all (its update endpoint answers
  `noupdate`/204 for the full uBlock Origin `cjpalhdlnbpafiamejdnhcphjbkeiagm`, Violentmonkey's old
  MV2 build, SwitchyOmega, Cookie AutoDelete…; only MV3 items download), so the store can't install
  one whatever the browser answers.
- Component extensions (`IsComponentLocation()`) were never affected.

## What others do

- **ungoogled-chromium** (`extensions-manifestv2.patch`, BSD-3; Helium ships it): makes
  `ShouldDisableLegacyExtensions()` return false, removes the flag from `ExtensionInfoGenerator` and
  the unpacked warning from `extension.cc`. Three hunks.
- **Helium** (GPL-3.0, read for behaviour only): ships the full uBlock Origin as a **component
  extension** with its own ID (`blockjmkbacgjkknlgpkjjiijinjdanf`), its files packed into the
  resources, plus about fifteen hunks that make that component act like a user's extension
  (chrome://extensions and the toolbar show it, it can be turned off and stays off, its permissions
  are a normal extension's, incognito, its locale strings, a zero-byte resource fix).
- **Brave** (MPL-2.0, read only): keeps a few MV2 extensions (uBlock Origin among them) by
  downloading their CRX from its own update server and installing it as an ordinary extension with
  `CrxInstaller::CreateSilent()` (`browser/extensions/manifest_v2/`).

## Koan's design (maintainer, 2026-11-30)

**MV2: one early return in `IsExtensionAffected()`** (`manifest_v2_util.cc`), behind
`koan::features::kKoanManifestV2Extensions` (on), plus the warning's condition in `extension.cc`.
Because every check goes through that function, one hunk covers install, enable, startup,
re-enabling and chrome://extensions, where ungoogled-chromium needs two. Extensions that upstream's
deprecation had turned off (a profile copied or imported from Chrome) come back on at the next
start. The feature is a kill switch: off, upstream's deprecation applies again
(`KoanManifestV2OffBrowserTest` checks that, so it fails if upstream stops deciding here).

**uBlock Origin: built in for everyone, installed as an ordinary extension** (option B; the
maintainer chose it over a component extension, as long as the conditions below hold):

- Koan ships gorhill/uBlock's Chromium release zip, unmodified and pinned by SHA-256
  (`src/third_party/ublock/`, `ublock.gni`; not in the repository: `fetch_ublock.py` downloads it
  before gn gen and fails on a mismatch, and the build's `:verify_zip` checks it again), with its
  GPL-3.0 licence, as separate files in
  `koan_ublock/` next to the browser (Linux, `/app/koan/koan_ublock` in the Flatpak) or in
  `Koan.app/Contents/Resources/koan_ublock` (macOS, `bundle_data`). Nothing of it is linked or
  compiled into Koan.
- `ExtensionService::Init()` calls `koan::ublock::OnInstalledExtensionsLoaded()` once per
  profile, after the installed extensions are loaded and before the first window. It unzips on
  the extension file thread into the profile's `Extensions/Temp` and calls
  `CrxInstaller::InstallUnpackedCrx()` (or `UpdateExtensionFromUnpackedCrx()`) with **Koan's public
  key**: the extension gets Koan's ID (`koan::kUBlockOriginId`, `koan_ublock_ids.h`), location
  `kInternal`, all its permissions (`allow_silent_install`), and must be exactly the pinned version.
  The key's private half was never kept: nobody, Koan included, can publish anything under that ID.
- It is then a user's extension in every respect: toolbar, extensions menu, pin, dashboard, "off",
  remove, per-Space "Extensions…" (#473). No prompt: not an external extension, so no sideload
  bubble and no orphan clean-up; not from the store, so content verification
  (`ChromeContentVerifierDelegate::GetVerifyInfo()`) and the install verifier (enforced only in
  Chrome-branded builds) leave it alone; MV2 is allowed above.
- **Safety Hub's off-store warning skips only what Koan vouches for** (`koan_ublock_safety.h`,
  a 6-line hook in `SafetyCheckShouldShowOffstoreExtension()`). The CWS info service finds no store
  entry for Koan's ID, and chrome://extensions then said "Review one extension that may be unsafe …
  Koan can't verify where this extension comes from" for uBlock Origin (first PR run). Skipped:
  Koan's uBlock Origin (installed, never unpacked: an unpacked manifest can copy its public key) and
  MV2 extensions installed from the store (`from_webstore()`), which the store no longer has. Every
  other extension keeps upstream's warning (sideloaded MV3 ones, unpacked ones with developer mode
  off, MV2 ones that didn't come from the store); the malware, policy and unwanted-software warnings
  come first and stay. A first version turned `features::kSafetyHubExtensionsOffStoreTrigger` off
  for everything; review on #651 asked for this narrower hook.
- **The user's choice sticks** (`koan_ublock_logic.h`, profile pref
  `koan.ublock_origin.installed`): installed once per profile; once Koan installed it or found it
  (an import too), it is never installed again, so a removal sticks; updates keep "off"
  (`UpdateExtensionFromUnpackedCrx()` keeps the disable reasons, settings and storage); never a
  downgrade. A failed install isn't marked and is tried again at the next start.
- **Updates**: a Koan release with a newer pin (version and SHA-256 in `ublock.gni`) updates every
  profile's copy at its next start (`src/third_party/ublock/README.md`, "Updating"). Its manifest has no update URL, so
  Chromium's extension updater asks the Web Store, which has nothing under Koan's ID. Filter lists
  update by themselves, as uBlock Origin does anywhere.
- `--disable-default-apps` (set in every browser test) skips it, as upstream's default apps, and
  so does `koan::features::kKoanBuiltInUBlockOrigin` off (a kill switch: no new installs or
  updates, profiles keep their copy).
- Every profile with extensions: new profiles, Space profiles (they share their window profile's
  extensions; #473 decides where each runs), profiles the import (#645) creates. Not in Incognito
  by default (as any user extension; the user can allow it).

### Not done here

- A "uBlock Origin" row in Settings → Privacy (optional in #643).
- uBlock Origin on in Incognito by default (Helium does it). It would need the incognito pref set
  before the first load; left for a follow-up.
- The install takes about a second after a new profile opens, and uBlock Origin then loads its lists
  for a few seconds. A page opened in that window isn't filtered yet (Helium's component has the
  same start-up delay for its lists). The first page of a new profile is Koan's Welcome or new tab.

## M159 options (2026-12-06, clean base, `chromium/src` at 159.0.8154.59)

Checked for the new base, which bundles uBO again ([ublock](../features/ublock.md), "New base"):

- **Preinstalled extensions** (`preinstalled_extensions::Provider`, `kInternal`, install once per profile, the
  closest fit): its loader is a `NullLoader` now (`preinstalled_extensions.cc`); it only reads
  `prefs::kPreinstalledExtensions` and installs nothing on a non-ChromeOS build. Also `FROM_WEBSTORE`, which would
  turn content verification on for an ID the store doesn't have.
- **External pref JSON** (`ExternalPrefLoader` on `DIR_EXTERNAL_EXTENSIONS` / `DIR_USER_EXTERNAL_EXTENSIONS`,
  `kExternalPref`): needs `external_crx` (a signed CRX3, so a private key for the ID; Koan's was never kept) or an
  update URL (a server). Its extensions are external: removed when the file disappears (orphan check in
  `OnAllExternalProvidersReady`), a sideload prompt where `kPromptForExternalExtensions` is on (Mac, Windows), and on
  Mac the system path must be root-owned. A user's removal does stick (`external_uninstall`).
- **Component extension**: Helium's route, ~15 hunks to make it act like a user's extension. No.
- **Koan's code + `CrxInstaller`** (chosen): no new patch site. `ProfileManagerObserver` + `ExtensionSystem::ready()`
  replace the old `ExtensionService::Init()` hook; `ProfileManager::GetLoadedProfiles()` covers profiles loaded before
  the hook runs (the initial profile is created earlier in `PreMainMessageLoopRunImpl()`).
- **Safety Hub off-store warning** (`SafetyCheckShouldShowOffstoreExtension()`): an extension without a Web Store
  update URL always triggers it (`ExtensionManagement::UpdatesFromWebstore()` false), whatever the CWS info says.
  Upstream skips it when the extension's `ack_safety_check_warning_reason` is at least the warning's level, so Koan
  writes `OFFSTORE` for its own uBO instead of the old build's patch. Feature `kSafetyHubExtensionsOffStoreTrigger`
  is still on by default.
- **Extension updater**: a `kInternal` extension with no update URL is checked against the Web Store through
  `UpdateService` (`update.googleapis.com/service/update2/json`) at start (`CheckSoon()`) and every ~5 h; no
  per-extension opt-out short of policy or a patch (`ExtensionUpdater::AddToDownloader` only skips non-updateable
  locations).
