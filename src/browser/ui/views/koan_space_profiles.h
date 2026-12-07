// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_PROFILES_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_PROFILES_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/files/file_path.h"
#include "base/functional/callback_forward.h"
#include "ui/color/color_id.h"

class GURL;
class Profile;

namespace content {
class WebContents;
}

// Settings > Tab Management > Profiles (#477,
// .agent/notes/upstream/space-containers.md "Managing profiles"): the user's
// profiles (Zen's containers per Space, koan_space_profile_menu.h), what uses
// them, and renaming, recolouring, clearing and deleting them. `profile` is
// the regular profile the settings page is in; for any other these list
// nothing and change nothing. A profile is named by its Serialize()d id
// (koan/browser/containers/koan_container_partition.h). With
// kKoanRealProfiles on, the same over Koan's real profiles (#749,
// koan/browser/profiles/koan_real_profiles.h), named by their folder: their
// Spaces are those with that SpaceData::profile, their tabs those whose
// page is in that profile.
namespace koan {

struct SpaceProfileInfo {
  SpaceProfileInfo();
  SpaceProfileInfo(const SpaceProfileInfo&);
  SpaceProfileInfo& operator=(const SpaceProfileInfo&);
  ~SpaceProfileInfo();

  std::string id;
  std::string name;
  // A tab_groups::TabGroupColorId, one of GetSpaceProfileColors().
  int color = 0;
  // A real profile (#749): no extension list of a container; its proxy is
  // its own (#795).
  bool real = false;
  // The Spaces that use it, by name, each once, in sidebar order.
  std::vector<std::u16string> spaces;
  // With kKoanRealProfiles, each of them by its id in a window
  // (tab_groups::TabGroupId::ToString(), unique across windows), for
  // MoveSpaceToProfile(): the first window's that has it, `first`'s if it
  // has it (GetSpaceProfiles()). Agents' Spaces (#760) aren't listed.
  std::vector<std::string> space_ids;
  // Its open tabs, in every window, Essentials too (not the Spaces' hidden
  // empty tabs; a synced Essential or pinned tab once, not each window's
  // copy).
  int open_tabs = 0;
  // Of those, its Essentials (#510: the profile's own grid) and its pinned
  // tabs, which the question names: they close too.
  int essentials = 0;
  int pinned_tabs = 0;
  // Its proxy (#445, koan_container_proxy.h): the saved server, empty for
  // none (its tabs connect as every other tab does, "Direct").
  std::string proxy;
  // Or the SSH host its tunnel goes to (#470), and the tunnel's state in
  // words (KoanSpaceTunnels::DescribeState()).
  std::string proxy_ssh;
  std::u16string proxy_state;
  // Whether its tabs can't connect at all right now: --koan-container-proxy's
  // "disconnected" for this run, or a proxy whose server is only known at
  // runtime and isn't up.
  bool proxy_disconnected = false;
  // The extensions that are off in it (#473), those the Extensions... dialog
  // lists, by name. (An id of an extension that is no longer installed isn't
  // one.)
  struct OffExtension {
    std::string id;
    std::u16string name;
  };
  std::vector<OffExtension> extensions_off;
};

// The profiles, in the order they were made. `first`: the window whose
// Spaces are looked at first (the settings page's), or null.
std::vector<SpaceProfileInfo> GetSpaceProfiles(
    Profile* profile,
    content::WebContents* first = nullptr);

// The colours a profile can have, in Firefox's order, with Firefox's names
// and the colour of their dot (as in the Set Profile menu).
struct SpaceProfileColor {
  int color;
  const char* name;
  ui::ColorId dot;
};
std::vector<SpaceProfileColor> GetSpaceProfileColors();

// How much each profile keeps on disk, in bytes, by id; runs `done`
// asynchronously.
void GetSpaceProfileSizes(
    Profile* profile,
    base::OnceCallback<void(base::flat_map<std::string, int64_t>)> done);

// The Space menu's Extensions... (ShowSpaceExtensions()) for a Space that
// uses the profile `id`, over the window of `from` (the settings page), or
// over another window with Spaces if that one has none. False (and nothing
// shown) when no Space uses it: the list is edited for a Space.
bool ShowSpaceProfileExtensions(Profile* profile,
                                content::WebContents* from,
                                const std::string& id);

// New Profile in Settings, with kKoanRealProfiles on (#749): makes a real
// profile named `name` and returns its id. Nullopt for a refused name, or
// with the flag off (a container is made from a Space's Set Profile menu).
std::optional<std::string> CreateSpaceProfile(Profile* profile,
                                              const std::u16string& name);

// Rename and change colour: every window follows (the colour line, the Set
// Profile menu, the Create-a-Space form). False for a refused name or colour,
// or a profile the list doesn't have.
bool RenameSpaceProfile(Profile* profile,
                        const std::string& id,
                        const std::u16string& name);
bool SetSpaceProfileColor(Profile* profile, const std::string& id, int color);

// Clear this profile's data: signs out of everything in its Spaces. Its tabs
// stay open. Runs `done` when it is cleared; false (and never runs `done`)
// for a profile the list doesn't have.
bool ClearSpaceProfileData(Profile* profile,
                           const std::string& id,
                           base::OnceClosure done);

// Delete profile...
//
// With kKoanRealProfiles (#759), Arc's rule: Default can't be deleted (its
// id isn't listed), nor a profile any Space uses (false, nothing done):
// Settings lists those Spaces, and each moves to another profile first
// (MoveSpaceToProfile()). Then its tabs left in Koan's windows (Essentials,
// a tab in another profile's Space, an agent's) close without a Recently
// Closed entry and without asking (the profile can't outlive them:
// delete_profile_helper.cc closes only its own windows), its closed tabs
// leave Recently Closed (#781's kTabProfileSessionKey), it leaves the list
// and Chromium deletes it, folder and all: its cookies, history,
// preferences, logins and extensions.
//
// With the flag off: in every window, the Spaces that use it go back to
// Default (Zen's rule when a container is deleted; their empty tabs move into
// Default at once), it leaves the list, its tabs close (Firefox's), its
// Essentials and pinned tabs too, and the notifications it shows; its visits
// and closed tabs are forgotten (ForgetSpaceProfileHistory()) and its data
// is deleted, folder and all (koan::containers::DeleteUserContainerData()).
// Its extension list (#473) was part of its entry in the list. Nothing of
// another profile or of the default partition is touched. Runs `done` when the
// data is gone; false (and nothing done) for a profile the list doesn't have.
bool DeleteSpaceProfile(Profile* profile,
                        const std::string& id,
                        base::OnceClosure done);

// --- Per-profile settings, with kKoanRealProfiles on (#759) ---
//
// Settings > Tab Management > Profiles shows each profile's own search
// engine, downloads folder, extensions, passwords and addresses and cards,
// Default's too (as kDefaultSpaceProfileId): Chromium keeps them per profile,
// as Arc does. Koan's own settings stay the host's (koan_host_prefs.h).

// The id Settings gives Default, the host profile: it is in no list and has
// no name, colour or delete of Koan's.
inline constexpr char kDefaultSpaceProfileId[] = "Default";

// The profile `id` names in Settings: a listed, loaded real profile, or the
// host for kDefaultSpaceProfileId. Null with the flag off, for any other id,
// or when `profile` isn't the host.
Profile* SpaceProfileOf(Profile* profile, const std::string& id);

struct SpaceProfileSettings {
  SpaceProfileSettings();
  SpaceProfileSettings(const SpaceProfileSettings&);
  SpaceProfileSettings& operator=(const SpaceProfileSettings&);
  ~SpaceProfileSettings();

  struct SearchEngine {
    // TemplateURL::sync_guid().
    std::string id;
    std::u16string name;
  };
  // The engines Chromium's Settings offers as the default
  // (TemplateURLService::ShowInDefaultList()), the default first. Empty
  // until the profile's search engines have loaded.
  std::vector<SearchEngine> search_engines;
  // The default's id; empty for none.
  std::string search_engine;
  // Set by policy or an extension: not the user's to change here.
  bool search_engine_managed = false;
  // Where its downloads go (DownloadPrefs).
  base::FilePath download_folder;
  bool download_folder_managed = false;
};
std::optional<SpaceProfileSettings> GetSpaceProfileSettings(
    Profile* profile,
    const std::string& id);

// Makes `engine` (a SearchEngine::id) the profile's default search engine,
// as Chromium's Settings does. False for one it doesn't offer, or a default
// that is managed.
bool SetSpaceProfileSearchEngine(Profile* profile,
                                 const std::string& id,
                                 const std::string& engine);
// Its downloads (and Save Page As) go to `folder`, as Chromium's Settings'
// Change does. False when the folder is managed.
bool SetSpaceProfileDownloadFolder(Profile* profile,
                                   const std::string& id,
                                   const base::FilePath& folder);

// A profile's own page: chrome://extensions, its passwords
// (chrome://password-manager) and its addresses and cards
// (chrome://settings/autofill).
enum class SpaceProfilePage { kExtensions, kPasswords, kAutofill };
GURL SpaceProfilePageURL(SpaceProfilePage page);
// Opens it as a tab of that profile, in a Space of it (#751's
// OpenTabInProfileSpace()); Default's in a Default Space of the window of
// `from` (the settings page). Returns the tab's page, or null.
content::WebContents* ShowSpaceProfilePage(Profile* profile,
                                           content::WebContents* from,
                                           const std::string& id,
                                           SpaceProfilePage page);

// Delete's first step (Arc's rule): the Space `space` (a
// SpaceProfileInfo::space_ids entry) uses `target` (a listed profile, or
// kDefaultSpaceProfileId) instead, through the Space menu's Set Profile
// (KoanWorkspaceController::ChangeSpaceProfile(): Arc's question, #756, and
// its tabs reopen there). False for a Space or profile that isn't there.
bool MoveSpaceToProfile(Profile* profile,
                        const std::string& space,
                        const std::string& target);

// A real profile's proxy (#795, koan/browser/profiles/koan_profile_proxy.h),
// with kKoanRealProfiles on: none (its tabs connect as Default's do), a proxy
// server `text` (socks5://, http:// or https://host:port,
// containers::CanonicalProxyServer()), or an SSH host `text` Koan runs a
// tunnel to (containers::CanonicalSshHost()). Its tabs switch at once. False
// (nothing changed) for a refused server or host, or a profile the list
// doesn't have. SpaceProfileInfo's proxy fields show it.
enum class SpaceProfileProxyKind { kDirect, kServer, kSsh };
bool SetSpaceProfileProxy(Profile* profile,
                          const std::string& id,
                          SpaceProfileProxyKind kind,
                          const std::string& text);
// Reconnect for a real profile's SSH tunnel. False if it has none.
bool ReconnectSpaceProfileProxy(Profile* profile, const std::string& id);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_PROFILES_H_
