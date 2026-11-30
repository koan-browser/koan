// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_IMPORTED_EXTENSIONS_H_
#define KOAN_BROWSER_IMPORTER_KOAN_IMPORTED_EXTENSIONS_H_

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/time/time.h"
#include "base/values.h"

// Another Chromium-based browser's extensions, for Koan's "Extensions and
// their settings" import (#645): which ones it has (Preferences' and Secure
// Preferences' extensions.settings), which of them Koan can install from the
// Chrome Web Store with the same id, their state (on or off, Incognito, file
// URLs, site access, the toolbar pin), and uBlock Origin's settings as a uBO
// backup for Koan's built-in uBO (#643). The parsing is pure; the Read*() and
// Copy*() functions are blocking file IO, on the thread pool, and only read
// the source. Unit-tested in //koan/test:koan_unittests. The install is
// koan_extension_import.h.
namespace koan::importer {

// uBlock Origin in other browsers: the Chrome Web Store's (older Chrome,
// Brave and Edge profiles; the store no longer serves it) and Helium's
// built-in one. Neither is installed: both map to Koan's own
// (kUBlockOriginId, koan_ublock_id.h), with their settings.
inline constexpr char kStoreUBlockOriginId[] =
    "cjpalhdlnbpafiamejdnhcphjbkeiagm";
inline constexpr char kHeliumUBlockOriginId[] =
    "blockjmkbacgjkknlgpkjjiijinjdanf";

// One extension to bring, and how the user had it.
struct ImportedExtension {
  ImportedExtension();
  ImportedExtension(ImportedExtension&&);
  ImportedExtension& operator=(ImportedExtension&&);
  ~ImportedExtension();

  std::string id;
  // Its name (the manifest's, in its default locale), for the summary.
  std::string name;
  // On; off only when the user (or something but Chromium's Manifest V2
  // phase-out) turned it off.
  bool enabled = true;
  bool incognito = false;
  bool file_access = false;
  // Site access "on click" or "on specific sites", with the sites granted
  // (URL patterns); else the access its manifest asks for.
  bool withhold_hosts = false;
  std::vector<std::string> granted_hosts;
  bool pinned = false;
  // The source profile's folder, which holds its storage.
  base::FilePath profile_dir;
  // uBlock Origin only: its settings as a uBO backup (UBlockBackup()).
  base::DictValue ublock_backup;
  // When it was first kept for later (PendingExtensionToDict()); null for
  // one being imported now.
  base::Time pending_since;
};

// What one source profile has. Each source profile is read and written on
// its own (#656 routes an "All profiles" import's to their Koan profiles):
// never merged.
struct ImportedExtensions {
  ImportedExtensions();
  ImportedExtensions(ImportedExtensions&&);
  ImportedExtensions& operator=(ImportedExtensions&&);
  ~ImportedExtensions();

  // From the Chrome Web Store: the pinned ones in the toolbar's order, then
  // the others by name.
  std::vector<ImportedExtension> store;
  // The names of the ones Koan can't install: not from the Chrome Web Store
  // (unpacked, another store such as Edge's, self-hosted) or a Chrome app.
  std::vector<std::string> not_brought;
  // Kept for later past kPendingExtensionExpiry (ResumeExtensionImport()).
  std::vector<std::string> expired;
  // uBlock Origin (either id), for Koan's built-in one.
  std::optional<ImportedExtension> ublock;
};

// The extensions of a source profile's prefs: Preferences'
// extensions.settings with Secure Preferences' (where Chrome keeps them on
// some platforms) merged over them, each extension's keys together, and the
// toolbar's pinned extensions (extensions.pinned_extensions) in order.
struct SourceExtensionPrefs {
  SourceExtensionPrefs();
  SourceExtensionPrefs(SourceExtensionPrefs&&);
  SourceExtensionPrefs& operator=(SourceExtensionPrefs&&);
  ~SourceExtensionPrefs();

  base::DictValue settings;
  std::vector<std::string> pinned;
};
SourceExtensionPrefs ParseExtensionPrefs(std::string_view preferences,
                                         std::string_view secure_preferences);

// What an extension's manifest says, for ClassifyExtensions().
struct ExtensionManifestInfo {
  std::string name;
  bool theme = false;
  bool app = false;
  std::string update_url;
};
// The manifest `manifest`'s, its name "__MSG_x__" looked up in its default
// locale's messages (`messages`, that locale's messages.json; keys in any
// case, as Chromium's).
ExtensionManifestInfo ManifestInfoOf(const base::DictValue& manifest,
                                     std::string_view messages);

// The folder of the extension of prefs entry `entry` (its "path": an
// absolute folder, or one under the profile's Extensions folder), or empty.
base::FilePath ExtensionDirOf(const base::DictValue& entry,
                              const base::FilePath& profile_dir);

// Whether the extension of prefs entry `entry` was on: no disable reason
// but Chromium's own (its Manifest V2 phase-out, a reload, a failed
// verification), with the old "state" key for profiles from before
// disable_reasons.
bool WasEnabled(const base::DictValue& entry);

// Sorts the extensions of `prefs` (of the profile in `profile_dir`; their
// manifests in `manifests`, by id) into what Koan brings: skipped are
// Chromium's and the browser's own (component), policy-installed and
// default-installed ones, those from the command line and themes (Koan
// ignores extension themes in its windows, koan_theme_controller.h).
ImportedExtensions ClassifyExtensions(
    const SourceExtensionPrefs& prefs,
    const std::map<std::string, ExtensionManifestInfo>& manifests,
    const base::FilePath& profile_dir);

// uBlock Origin's user settings (µBlock.userSettingsDefault), which it keeps
// as top-level keys of its chrome.storage.local, beside its filter cache.
base::span<const std::string_view> UBlockUserSettingNames();

// The storage keys UBlockBackup() reads, for ReadExtensionStorage().
std::set<std::string> UBlockStorageKeys();

// uBlock Origin's backup (its dashboard's "Back up to file" JSON:
// userSettings (changed ones only), selectedFilterLists, hiddenSettings,
// whitelist, the dynamic, URL and hostname rules, userFilters as lines)
// from its chrome.storage.local, `storage`. What `storage` doesn't have is
// left out, so Koan's uBO keeps its default.
base::DictValue UBlockBackup(const base::DictValue& storage);

// The chrome.storage.local of a uBlock Origin restored from `backup`, as
// uBO's own "Restore from file" writes it (restoreUserData() in its
// messaging.js) into a cleared storage, but for what `backup` leaves out:
// the user settings, hiddenSettings, netWhitelist, the rules, user-filters
// and selectedFilterLists; lastRestoreFile `restore_file` at `now_ms` (its
// settings pane shows them).
base::DictValue UBlockStorageFromBackup(const base::DictValue& backup,
                                        std::string_view restore_file,
                                        double now_ms);

// How long an extension kept for later is still tried: after that a store
// install, or a uBO restore, would surprise the user long after the import.
inline constexpr base::TimeDelta kPendingExtensionExpiry = base::Days(14);

// Whether `extension`, kept for later, is past kPendingExtensionExpiry at
// `now`. Never for one being imported now.
bool IsPendingExpired(const ImportedExtension& extension, base::Time now);

// Whether Koan has a built-in uBlock Origin (#643: kUBlockOriginId is set),
// so a missing one was removed rather than never there.
bool HasBuiltInUBlock();

// Whether Koan's uBlock Origin, with chrome.storage.local `storage` (at
// least UBlockStorageKeys()) and its packaged lists `assets_json` (its
// assets/assets.json; empty if unread), is as uBO set itself up: never
// restored, no user filters, no changed setting or advanced setting, only
// uBO's own trusted-site directives ("*-scheme"), no rules but uBO's
// defaults, and the lists it selects by itself (assets.json's filter lists
// that aren't "off", and regional ones, which it picks by language; not
// compared without `assets_json`). Settings kept for later are restored only
// into such a uBO, never over the user's own.
bool IsUntouchedUBlock(const base::DictValue& storage,
                       std::string_view assets_json);

// An extension still to install (the store couldn't be reached), as the
// list pref prefs::kImportPendingExtensions keeps it until Koan's next
// start; and back. Nullopt for an entry that isn't one.
base::DictValue PendingExtensionToDict(const ImportedExtension& extension);
std::optional<ImportedExtension> PendingExtensionFromDict(
    const base::DictValue& dict);

// The summary of an extension import: how many came, which are still to
// come (Koan tries again at its next start), which aren't in the Chrome Web
// Store, and which didn't come for another reason (each "Name (why)").
std::u16string ExtensionImportSummary(
    size_t brought,
    base::span<const std::string> pending,
    base::span<const std::string> not_in_store,
    base::span<const std::string> not_brought);

// --- Blocking ---

// The chrome.storage.local (or .sync) of an extension: the values of its
// LevelDB folder `dir` (JSON, as Chromium's value store writes them), only
// those of `keys` when given. Read from a copy, so the source is never
// opened, locked or changed. Nullopt if there is none or it can't be read.
std::optional<base::DictValue> ReadExtensionStorage(
    const base::FilePath& dir,
    const std::optional<std::set<std::string>>& keys = std::nullopt);

// A source profile's extensions (its folder `source_profile_dir`): its
// prefs, the manifests (installed copies; names localized) and uBlock
// Origin's backup. The import's Read step (#656's interface); the Write step
// is WriteExtensions() (koan_extension_import.h).
ImportedExtensions ReadExtensions(const base::FilePath& source_profile_dir);

// Copies the storage of the extensions `ids` from the source profile folder
// `source_profile_dir` to the Koan profile folder `target_profile_dir`:
// chrome.storage.local and .sync (Local and Sync Extension Settings/<id>),
// and their IndexedDB, each only if the target has none, through a
// temporary name so a half copy is never used. Run while nothing has them
// open: before each install (WriteExtensions() does), or before a new Koan
// profile first opens (#656's pre-open step, with every id ReadExtensions()
// found). Policy storage (Managed Extension Settings) stays behind.
void CopyExtensionStorage(const base::FilePath& source_profile_dir,
                          const base::FilePath& target_profile_dir,
                          base::span<const std::string> ids);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_IMPORTED_EXTENSIONS_H_
