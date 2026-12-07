// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_PROFILES_KOAN_PROFILE_MIGRATION_H_
#define KOAN_BROWSER_PROFILES_KOAN_PROFILE_MIGRATION_H_

#include <cstddef>
#include <optional>

#include "base/functional/callback_forward.h"
#include "koan/browser/profiles/koan_profile_migration_logic.h"

class Profile;

// The migration of the user's containers to real profiles, the browser side
// (#757, tracker #742, .agent/notes/upstream/real-profiles.md "Migration").
// With features::kKoanRealProfiles on, at the first start each saved user
// container (#318) becomes a Koan profile, "User Data/Profile N", with its
// name and colour, its cookies and site storage, its history, the
// extensions that were on in it (with their chrome.storage), and a copy of
// the host's passwords, autofill and bookmarks; its Spaces, Essentials and
// open tabs follow. A container with a proxy of its own (#445, #470) takes
// it to its profile (#795, koan_profile_proxy.h), from version 2 on: a
// start whose migration was done at version 1, which kept those as
// containers, migrates them then. Off, nothing here runs.
//
// It is crash-safe and runs once (prefs::kProfileMigration):
// 1. Before any profile loads (MigrateContainersBeforeProfilesLoad()):
//    a journal in "User Data" names each container's new folder; each
//    container's partition folder becomes it (a rename), with a copy of the
//    host's shared files and of its extensions' storage; then the profiles
//    are registered (Chromium's attributes, Koan's list) and listed as the
//    containers' (prefs::kProfileMigration). A crash in between resumes at
//    the next start; a failure rolls every container back, so they keep
//    working.
// 2. Once the profiles are loaded, before the windows restore
//    (FinishContainerMigration()): the host's Spaces, window sync and closed
//    tabs name the profiles, the containers leave the host's list, and in
//    the background each container's history moves into its profile and its
//    extensions are installed there. Again at each start until all of it is
//    done; then the journal goes.
// The session needs no rewrite: a restored tab of a migrated container
// opens in its profile (MigratedContainerProfiles(), koan_session_data.cc).
namespace koan::real_profiles {

// Startup, before any profile loads (RealProfilesMainParts::
// PreProfileInit()): step 1 above, while blocking is allowed.
void MigrateContainersBeforeProfilesLoad();

// Startup, once the host (`host`) and every Koan profile are loaded and
// before the windows restore (RealProfilesMainParts::PostProfileInit()):
// step 2 above. Returns whether its background work runs in this run (it
// installs the migrated profiles' extensions, those left pending by an
// earlier run included).
bool FinishContainerMigration(Profile* host);

// The profile each migrated container became; empty with the flag off.
migration::ContainerProfiles MigratedContainerProfiles();

// Whether the migration is done (or had nothing to do).
bool IsContainerMigrationDone();

// --- For tests ---

// Step 1 stops after moving `moves` containers' folders, as if Koan were
// killed there: nothing more is done or rolled back in this run.
void SetContainerMigrationStopForTesting(std::optional<size_t> moves);
// Step 1 fails to move the container at `index`, and rolls back.
void SetContainerMigrationFailureForTesting(std::optional<size_t> index);
// Runs `done` once step 2's background work of this run is over (at once if
// there is none).
void WaitForContainerMigrationForTesting(base::OnceClosure done);

}  // namespace koan::real_profiles

#endif  // KOAN_BROWSER_PROFILES_KOAN_PROFILE_MIGRATION_H_
