// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_IMPORTED_SPACES_H_
#define KOAN_BROWSER_IMPORTER_KOAN_IMPORTED_SPACES_H_

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "url/gurl.h"

// The "Spaces and pinned tabs" import (#363): another browser's Spaces, their
// pinned tabs and folders, and its Essentials, as a plan that Koan's Spaces
// carry out (koan/browser/ui/views/koan_space_import.h), as Zen's import
// does with Arc's sidebar (ZenMigrationUtils' import plan). Read from Arc's
// StorableSidebar.json and Zen's zen-sessions.jsonlz4. Pure: unit-tested in
// //koan/test:koan_unittests.
namespace koan::importer {

// A pinned tab, or a folder of them.
struct ImportedItem {
  ImportedItem();
  ImportedItem(const ImportedItem&);
  ImportedItem& operator=(const ImportedItem&);
  ImportedItem(ImportedItem&&);
  ImportedItem& operator=(ImportedItem&&);
  ~ImportedItem();

  // A folder (with `children`), else a tab.
  bool is_folder = false;
  // A tab's page: the URL it was pinned on.
  GURL url;
  // A tab's page title, or a folder's name (empty: unnamed).
  std::u16string title;
  // A tab's own label (Zen's Change Label…), shown instead of its title.
  std::u16string label;
  // A folder shown collapsed.
  bool collapsed = false;
  std::vector<ImportedItem> children;
  // An Essential's profile, as ImportedSpace::profile (a Space's tabs take
  // their Space's).
  std::optional<std::u16string> profile;
  // A tab's back/forward history, from another browser's last session
  // (#646; koan_imported_tabs.h), at `current_navigation`; empty for `url`
  // alone.
  std::vector<sessions::SerializedNavigationEntry> navigations;
  int current_navigation = 0;
  // The tab the source's window had selected (#646): the one its Space
  // shows.
  bool selected = false;
};

struct ImportedSpace {
  ImportedSpace();
  ImportedSpace(const ImportedSpace&);
  ImportedSpace& operator=(const ImportedSpace&);
  ImportedSpace(ImportedSpace&&);
  ImportedSpace& operator=(ImportedSpace&&);
  ~ImportedSpace();

  std::u16string name;
  // An emoji, or empty.
  std::u16string icon;
  // Its theme as Zen's theme object (ZenGradientGenerator's getTheme()) in
  // JSON, the way Koan stores a Space's theme (koan_space_theme.h); empty for
  // the default theme.
  std::string theme;
  // Its pinned tabs and folders, in order.
  std::vector<ImportedItem> items;
  // Its open tabs, in order, after its pinned tabs (#646: another Chromium
  // browser's last session; koan_imported_tabs.h).
  std::vector<ImportedItem> tabs;
  // The profile (Koan's user container, by name) its tabs open in: empty
  // for none (Arc's default profile, Koan's Default); unset where the source
  // says nothing (Zen), so the Space keeps what it has.
  std::optional<std::u16string> profile;
  // Its id in the source's files, which its link rules name (Arc).
  std::string source_id;
};

// A link rule (Arc's Air Traffic Control) as one of Koan's Space routes
// (koan_space_routes.h): links whose URL matches `reference` open in the
// imported Space `space_id` (ImportedSpace::source_id).
struct ImportedRoute {
  enum class Match {
    kContains,  // Koan's "contains".
    kEqualTo,   // Koan's "equal-to".
  };
  std::string reference;
  Match match = Match::kContains;
  std::string space_id;

  bool operator==(const ImportedRoute&) const = default;
};

struct ImportedSpaces {
  ImportedSpaces();
  ImportedSpaces(const ImportedSpaces&);
  ImportedSpaces& operator=(const ImportedSpaces&);
  ImportedSpaces(ImportedSpaces&&);
  ImportedSpaces& operator=(ImportedSpaces&&);
  ~ImportedSpaces();

  bool empty() const { return essentials.empty() && spaces.empty(); }

  // The Essentials (Arc's Favorites). Arc's may be in folders, which the
  // Essentials don't have: their tabs go in order.
  std::vector<ImportedItem> essentials;
  std::vector<ImportedSpace> spaces;
  // Link rules to the Spaces of `spaces`, in order.
  std::vector<ImportedRoute> routes;
  // The Space (its source_id) links from other apps open in, if the source
  // names one of `spaces`.
  std::optional<std::string> external_default;
};

// An Arc profile: its folder in "User Data" ("Default" for the main one)
// and its name (Local State's profile.info_cache).
struct ArcProfile {
  std::string dir;
  std::u16string name;
};

// Arc's Spaces of profile `profile_dir_name` (its folder in "User Data",
// "Default" for the main one) from StorableSidebar.json: the "global"
// container's Spaces with their pinned containers (folders kept, collapsed;
// split views' tabs side by side; empty folders and pages Koan can't open
// left out), title (Arc's default Space "Personal", an untitled one
// "Space <n>"), emoji and window colours, and its Favorites (top apps).
// Little Arc windows' containers and unpinned tabs are left out.
ImportedSpaces ParseArcSpaces(std::string_view json,
                              std::string_view profile_dir_name);

// The same for every profile of `profiles`, in the sidebar's order (Arc's
// sidebar lists every profile's Spaces together), each Space and Favorite
// with its profile: none for "Default", else the profile's name (its folder
// without one), which Koan's import makes a profile of (#481).
ImportedSpaces ParseArcSpaces(std::string_view json,
                              base::span<const ArcProfile> profiles);

// The main profile's folder of a Chromium "User Data" folder (Arc's too).
inline constexpr char kMainProfileDir[] = "Default";

// Whose source profile goes to Koan's Default.
enum class MainProfile {
  // Arc's main profile (#481): its Spaces are the user's own.
  kToKoanDefault,
  // Another Chromium browser's "All profiles" (#607): every profile,
  // the main one too, keeps its cookies and logins apart in a Koan profile
  // of its own, whose storage the import can fill before it first opens.
  kOwnProfile,
};

// The one mapping from a source profile to its Koan profile (a user
// container, by name; #481, #656), for its Space, cookies and site storage,
// history, tabs and extensions: the profile's name (trimmed), its folder
// without one; empty (Koan's Default) for the main one (kMainProfileDir)
// with MainProfile::kToKoanDefault. The import makes the Koan profile or
// reuses the user's of that name (koan_import_targets.h).
std::u16string KoanProfileOf(const ArcProfile& profile, MainProfile main);

// Extensions per Koan profile (#656 with #645): for the source profiles
// whose Koan profiles are `koan_profiles` (KoanProfileOf(), in order) and
// which have the extensions `installed` (ids, same order), the extensions
// to turn off in each Koan profile (its "Extensions off" list, #473): those
// an import brings from any profile but none of that Koan profile's has.
// Koan's Default (empty) has no such list and is left out.
std::map<std::u16string, std::set<std::string>> ExtensionsOffByProfile(
    base::span<const std::u16string> koan_profiles,
    base::span<const std::set<std::string>> installed);

// The Spaces of another Chromium-based browser's "All profiles" import
// (Helium's, Chrome's...; #607), which has no Spaces of its own: one per
// profile of `profiles`, in order, named after it (its folder without a
// name), each in its Koan profile (KoanProfileOf(), MainProfile::kOwnProfile:
// unlike Arc's, the main profile's cookies and logins are its own in that
// browser), which the import makes or reuses, as Arc's (#481); a name twice
// is one Space. No pinned tabs. With MainProfile::kToKoanDefault (Koan's
// real profiles, #758), the main profile's Space, named after it too, is
// Koan's Default's.
ImportedSpaces ChromiumProfileSpaces(
    base::span<const ArcProfile> profiles,
    MainProfile main = MainProfile::kOwnProfile);

// Adds to `plan` Arc's link rules (Air Traffic Control, `json` from
// StorableLinkRouting.json) that send links to one of its Spaces, in order:
// a single "URL contains" or "URL is" condition (urlMatch) and a Space
// destination. Rules for Little Arc or the most recent Space, with another
// condition (the app a link came from, starts with) or several, or for a
// Space not in `plan` are left out; so is a "most recent" default.
// Assumed format (no Arc install was read): .agent/notes/upstream/
// importer.md, D13.
void AddArcLinkRules(std::string_view json, ImportedSpaces& plan);

// Zen's Spaces from its session file (zen-sessions.jsonlz4, decompressed;
// Zen 1.24's ZenSessionManager): every Space of `spaces` in order (name,
// emoji icon, theme), each with its pinned tabs (`tabs` with `pinned`, by
// `zenWorkspace`) at their pinned URL, in their folders (`folders`, nested
// by `parentId`; a split view's tabs in the folder holding it), and the
// Essentials (`zenEssential`). Unpinned tabs, Zen's empty tabs, Glance
// tabs and live folders are left out.
ImportedSpaces ParseZenSessions(std::string_view json);

// The same from a Zen profile folder's zen-sessions.jsonlz4 (blocking);
// empty if it has none or it can't be read.
ImportedSpaces ReadZenSpaces(const base::FilePath& profile_dir);

// Zen's session file, in a profile folder.
inline constexpr char kZenSessionsFile[] = "zen-sessions.jsonlz4";
// Arc's sidebar, beside its "User Data" folder.
inline constexpr char kArcSidebarFile[] = "StorableSidebar.json";
// Arc's link rules (Air Traffic Control), beside the sidebar.
inline constexpr char kArcLinkRoutingFile[] = "StorableLinkRouting.json";

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_IMPORTED_SPACES_H_
