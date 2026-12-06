// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// Koan's real profiles (#749, features::kKoanRealProfiles,
// .agent/notes/upstream/real-profiles.md): with the flag on, a profile made
// in Settings is a Chromium profile of its own ("User Data/Profile N"),
// omitted from Chromium's lists, renamed and recoloured in Koan's list and
// Chromium's attributes, kept loaded with no window (the audit's crash row
// 3, profiles-arc-audit.md), loaded again at the next start before the
// windows, and deleted with its tabs closed first; a Space stores it. With
// the flag off nothing of it runs.

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/keep_alive/profile_keep_alive_types.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/prefs/pref_service.h"
#include "components/tab_groups/tab_group_color.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/test_utils.h"
#include "koan/browser/containers/koan_visible_profiles.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_space_profile_menu.h"
#include "koan/browser/ui/views/koan_space_profiles.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "ui/menus/simple_menu_model.h"

namespace koan {

namespace {

// The folder the PRE_ steps make their profile in: a fresh "User Data" has
// only Default, so Chromium's next multi-profile folder is "Profile 1".
constexpr char kFirstDir[] = "Profile 1";

class KoanRealProfilesBrowserTest : public InProcessBrowserTest {
 public:
  KoanRealProfilesBrowserTest() {
    features_.InitAndEnableFeature(features::kKoanRealProfiles);
  }

 protected:
  Profile* host() { return browser()->GetProfile(); }

  ProfileAttributesStorage& storage() {
    return g_browser_process->profile_manager()->GetProfileAttributesStorage();
  }
  ProfileAttributesEntry* EntryOf(const std::string& dir) {
    return storage().GetProfileAttributesWithPath(real_profiles::PathOf(dir));
  }

  // Settings' New Profile, then its load (in the background).
  Profile* Create(const std::u16string& name, std::string* dir) {
    const std::optional<std::string> made = CreateSpaceProfile(host(), name);
    if (!made) {
      return nullptr;
    }
    *dir = *made;
    if (!base::test::RunUntil([&] {
          return real_profiles::GetLoadedProfile(*made) != nullptr;
        })) {
      return nullptr;
    }
    return real_profiles::GetLoadedProfile(*made);
  }

  // The window's Space named `name`.
  std::optional<KoanWorkspaceController::SpaceInfo> SpaceNamed(
      const std::u16string& name) {
    for (const auto& space : GetSpaces(browser())->GetSpaces()) {
      if (space.name == name) {
        return space;
      }
    }
    return std::nullopt;
  }

  // The stored Spaces' profiles (prefs::kWorkspaceList), by title.
  std::map<std::string, std::string> StoredProfiles() {
    std::map<std::string, std::string> profiles;
    for (const base::Value& entry :
         host()->GetPrefs()->GetList(prefs::kWorkspaceList)) {
      const base::DictValue& dict = entry.GetDict();
      const std::string* title = dict.FindString("title");
      const std::string* profile = dict.FindString("profile");
      if (title) {
        profiles[*title] = profile ? *profile : std::string();
      }
    }
    return profiles;
  }

  // Opens a tab of `profile` in the host window, as #750's Spaces will.
  content::WebContents* AppendTabOf(Profile* profile) {
    std::unique_ptr<content::WebContents> contents =
        content::WebContents::Create(
            content::WebContents::CreateParams(profile));
    content::WebContents* raw = contents.get();
    browser()->GetTabStripModel()->AppendWebContents(std::move(contents),
                                                     /*foreground=*/false);
    return raw;
  }

  void CommitPrefs() {
    base::RunLoop local_state;
    g_browser_process->local_state()->CommitPendingWrite(
        local_state.QuitClosure());
    local_state.Run();
    base::RunLoop prefs;
    host()->GetPrefs()->CommitPendingWrite(prefs.QuitClosure());
    prefs.Run();
    FlushSession(browser());
  }

 private:
  base::test::ScopedFeatureList features_;
};

// Create, rename, recolour; a Space uses it. Then the next start loads it.
IN_PROC_BROWSER_TEST_F(KoanRealProfilesBrowserTest,
                       PRE_CreateRenameRecolourAndReload) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  Profile* work = Create(u"  Work  ", &dir);
  ASSERT_TRUE(work);
  EXPECT_EQ(kFirstDir, dir);
  EXPECT_NE(host(), work);
  EXPECT_FALSE(work->IsOffTheRecord());
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    EXPECT_TRUE(base::DirectoryExists(real_profiles::PathOf(dir)));
  }
  // Listed by Koan, hidden from Chromium's lists and its launch picker, and
  // not ephemeral (it survives the restart).
  ASSERT_EQ(1u, real_profiles::GetProfiles().size());
  EXPECT_EQ("Work", real_profiles::GetProfiles()[0].name);
  ASSERT_TRUE(EntryOf(dir));
  EXPECT_TRUE(EntryOf(dir)->IsOmitted());
  EXPECT_FALSE(EntryOf(dir)->IsEphemeral());
  EXPECT_EQ(1u, containers::CountVisibleProfiles(storage()));
  EXPECT_EQ(dir, real_profiles::DirOf(work));
  EXPECT_EQ("", real_profiles::DirOf(host()));

  // Settings lists it as a real profile.
  std::vector<SpaceProfileInfo> listed = GetSpaceProfiles(host());
  ASSERT_EQ(1u, listed.size());
  EXPECT_EQ(dir, listed[0].id);
  EXPECT_TRUE(listed[0].real);

  // Rename: Koan's list and Chromium's name; a refused name changes nothing.
  EXPECT_TRUE(RenameSpaceProfile(host(), dir, u"Day job"));
  EXPECT_EQ("Day job", real_profiles::FindProfile(dir)->name);
  EXPECT_EQ(u"Day job", EntryOf(dir)->GetLocalProfileName());
  EXPECT_FALSE(RenameSpaceProfile(host(), dir, u"   "));
  EXPECT_FALSE(RenameSpaceProfile(host(), "Profile 9", u"Nobody"));
  EXPECT_EQ("Day job", real_profiles::FindProfile(dir)->name);

  // Recolour.
  EXPECT_TRUE(SetSpaceProfileColor(
      host(), dir, static_cast<int>(tab_groups::TabGroupColorId::kPurple)));
  EXPECT_EQ(tab_groups::TabGroupColorId::kPurple,
            real_profiles::FindProfile(dir)->color);
  EXPECT_FALSE(SetSpaceProfileColor(host(), dir, 999));

  // A Space made with it stores it, and has no container.
  KoanWorkspaceController* spaces = GetSpaces(browser());
  spaces->CreateSpace(u"Office", u"", {}, /*container=*/std::string(), dir);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  ASSERT_TRUE(SpaceNamed(u"Office"));
  EXPECT_EQ(dir, SpaceNamed(u"Office")->profile);
  EXPECT_EQ("", SpaceNamed(u"Office")->container);
  EXPECT_EQ(std::vector<std::u16string>{u"Office"},
            GetSpaceProfiles(host())[0].spaces);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return StoredProfiles()["Office"] == kFirstDir; }));
  // The other Space, Default, stores no profile key at all.
  for (const base::Value& entry :
       host()->GetPrefs()->GetList(prefs::kWorkspaceList)) {
    if (*entry.GetDict().FindString("title") != "Office") {
      EXPECT_FALSE(entry.GetDict().contains("profile"));
    }
  }
  CommitPrefs();
}

IN_PROC_BROWSER_TEST_F(KoanRealProfilesBrowserTest,
                       CreateRenameRecolourAndReload) {
  // Loaded by the time the first window is up (the startup load runs before
  // the windows), with nothing waited for.
  Profile* work = real_profiles::GetLoadedProfile(kFirstDir);
  ASSERT_TRUE(work);
  EXPECT_TRUE(g_browser_process->profile_manager()->HasKeepAliveForTesting(
      work, ProfileKeepAliveOrigin::kHeadlessCommand));
  // Omitted again (Chromium doesn't store it), so one window, no picker.
  ASSERT_TRUE(EntryOf(kFirstDir));
  EXPECT_TRUE(EntryOf(kFirstDir)->IsOmitted());
  EXPECT_EQ(1u, containers::CountVisibleProfiles(storage()));
  // Its name and colour.
  ASSERT_EQ(1u, real_profiles::GetProfiles().size());
  EXPECT_EQ("Day job", real_profiles::GetProfiles()[0].name);
  EXPECT_EQ(tab_groups::TabGroupColorId::kPurple,
            real_profiles::GetProfiles()[0].color);
  // The stored Space still names it, and the Space comes back with it.
  EXPECT_EQ(kFirstDir, StoredProfiles()["Office"]);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return SpaceNamed(u"Office").has_value(); }));
  EXPECT_EQ(kFirstDir, SpaceNamed(u"Office")->profile);
}

// The audit's crash row 3: a profile with no window of its own stays loaded,
// with no tab, and after its last tab in a host window closes.
IN_PROC_BROWSER_TEST_F(KoanRealProfilesBrowserTest,
                       StaysLoadedWithNoTabsAndAfterItsLastTabCloses) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  base::WeakPtr<Profile> weak = work->GetWeakPtr();
  ProfileManager* manager = g_browser_process->profile_manager();
  EXPECT_TRUE(manager->HasKeepAliveForTesting(
      work, ProfileKeepAliveOrigin::kHeadlessCommand));

  // No tab.
  content::RunAllTasksUntilIdle();
  EXPECT_TRUE(weak);
  EXPECT_EQ(work, real_profiles::GetLoadedProfile(dir));

  // One tab in the host window, then closed.
  content::WebContents* tab = AppendTabOf(work);
  TabStripModel* tab_strip = browser()->GetTabStripModel();
  const int index = tab_strip->GetIndexOfWebContents(tab);
  ASSERT_NE(TabStripModel::kNoTab, index);
  tab_strip->CloseWebContentsAt(index, TabCloseTypes::CLOSE_NONE);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return tab_strip->GetIndexOfWebContents(tab) == TabStripModel::kNoTab;
  }));
  content::RunAllTasksUntilIdle();
  EXPECT_TRUE(weak);
  EXPECT_EQ(work, real_profiles::GetLoadedProfile(dir));
  EXPECT_TRUE(manager->HasKeepAliveForTesting(
      work, ProfileKeepAliveOrigin::kHeadlessCommand));
}

// Clear Data finishes (its observer is the remover's), and refuses a profile
// that isn't listed.
IN_PROC_BROWSER_TEST_F(KoanRealProfilesBrowserTest, ClearDataFinishes) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  ASSERT_TRUE(Create(u"Work", &dir));
  base::test::TestFuture<void> cleared;
  ASSERT_TRUE(ClearSpaceProfileData(host(), dir, cleared.GetCallback()));
  EXPECT_TRUE(cleared.Wait());
  EXPECT_FALSE(ClearSpaceProfileData(host(), "Profile 9", base::DoNothing()));
  // The profile stays.
  EXPECT_TRUE(real_profiles::GetLoadedProfile(dir));
}

// Delete (Arc's rule, #759): refused while its Space uses it; once the Space
// is Default's, its tabs left in the host window go first, it leaves the
// list and Chromium deletes it; the next start has none of it.
IN_PROC_BROWSER_TEST_F(KoanRealProfilesBrowserTest,
                       PRE_DeleteClosesItsTabsAndStaysGone) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  KoanWorkspaceController* spaces = GetSpaces(browser());
  spaces->CreateSpace(u"Office", u"", {}, std::string(), dir);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  content::WebContents* tab = AppendTabOf(work);
  TabStripModel* tab_strip = browser()->GetTabStripModel();
  ASSERT_NE(TabStripModel::kNoTab, tab_strip->GetIndexOfWebContents(tab));
  EXPECT_EQ(1, GetSpaceProfiles(host())[0].open_tabs);

  // Office uses it: refused.
  EXPECT_FALSE(DeleteSpaceProfile(host(), dir, base::DoNothing()));
  EXPECT_TRUE(real_profiles::FindProfile(dir));
  ASSERT_TRUE(SpaceNamed(u"Office"));
  spaces->SetSpaceProfile(SpaceNamed(u"Office")->id, std::string(),
                          KoanWorkspaceController::SpaceTabs::kKeep);

  base::test::TestFuture<void> deleted;
  ASSERT_TRUE(DeleteSpaceProfile(host(), dir, deleted.GetCallback()));
  ASSERT_TRUE(deleted.Wait());
  // Its tab closed before the profile went; its Space is Default.
  EXPECT_EQ(TabStripModel::kNoTab, tab_strip->GetIndexOfWebContents(tab));
  ASSERT_TRUE(SpaceNamed(u"Office"));
  EXPECT_EQ("", SpaceNamed(u"Office")->profile);
  EXPECT_TRUE(real_profiles::GetProfiles().empty());
  EXPECT_TRUE(GetSpaceProfiles(host()).empty());
  // Chromium deletes it: out of its attributes, unloaded.
  EXPECT_TRUE(base::test::RunUntil([&] {
    return !EntryOf(dir) &&
           !g_browser_process->profile_manager()->GetProfileByPath(
               real_profiles::PathOf(dir));
  }));
  // Deleting it again, or an unknown profile, does nothing.
  EXPECT_FALSE(DeleteSpaceProfile(host(), dir, base::DoNothing()));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return StoredProfiles()["Office"].empty(); }));
  CommitPrefs();
}

IN_PROC_BROWSER_TEST_F(KoanRealProfilesBrowserTest,
                       DeleteClosesItsTabsAndStaysGone) {
  EXPECT_TRUE(real_profiles::GetProfiles().empty());
  EXPECT_FALSE(EntryOf(kFirstDir));
  EXPECT_FALSE(g_browser_process->profile_manager()->GetProfileByPath(
      real_profiles::PathOf(kFirstDir)));
  EXPECT_TRUE(base::test::RunUntil([&] {
    base::ScopedAllowBlockingForTesting allow_blocking;
    return !base::DirectoryExists(real_profiles::PathOf(kFirstDir));
  }));
  EXPECT_EQ("", StoredProfiles()["Office"]);
}

// The Set Profile menu lists the real profiles and sets the Space's profile,
// which takes it out of its container.
IN_PROC_BROWSER_TEST_F(KoanRealProfilesBrowserTest, SetProfileMenuPicksOne) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  ASSERT_TRUE(Create(u"Work", &dir));
  KoanWorkspaceController* spaces = GetSpaces(browser());
  const tab_groups::TabGroupId space = spaces->GetSpaces()[0].id;
  // (Arc's question before the Space's tabs reopen in the profile is
  // koan_profile_move_browsertest.cc's.)
  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kAskBeforeProfileMove,
                                                  false);
  KoanSpaceProfileMenu menu(
      browser(), spaces->GetSpaceProfile(space),
      base::BindRepeating(&KoanWorkspaceController::ChangeSpaceProfile,
                          spaces->GetWeakPtr(), space));
  ui::SimpleMenuModel* model = menu.model();
  // Default (checked), a separator, Work, a separator, New Profile....
  ASSERT_EQ(5u, model->GetItemCount());
  EXPECT_EQ(u"Default", model->GetLabelAt(0));
  EXPECT_TRUE(model->IsItemCheckedAt(0));
  EXPECT_EQ(u"Work", model->GetLabelAt(2));
  EXPECT_FALSE(model->IsItemCheckedAt(2));
  model->ActivatedAt(2);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return spaces->GetSpaceProfile(space) == dir; }));
  EXPECT_EQ(u"Work", RealSpaceProfileName(dir));
  // Back to Default.
  model->ActivatedAt(0);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return spaces->GetSpaceProfile(space).empty(); }));
}

// With the flag off nothing of it runs: no real profile is made, Settings
// lists the containers as before, and Spaces store no profile.
class KoanRealProfilesOffBrowserTest : public InProcessBrowserTest {
 public:
  KoanRealProfilesOffBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanRealProfiles);
  }

 private:
  base::test::ScopedFeatureList features_;
};

IN_PROC_BROWSER_TEST_F(KoanRealProfilesOffBrowserTest, NothingRuns) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  Profile* host = browser()->GetProfile();
  const size_t profiles =
      g_browser_process->profile_manager()->GetNumberOfProfiles();
  EXPECT_FALSE(CreateSpaceProfile(host, u"Work"));
  EXPECT_FALSE(real_profiles::CreateProfile(u"Work"));
  EXPECT_EQ(profiles,
            g_browser_process->profile_manager()->GetNumberOfProfiles());
  EXPECT_TRUE(real_profiles::GetProfiles().empty());
  EXPECT_TRUE(GetSpaceProfiles(host).empty());
  KoanWorkspaceController* spaces = GetSpaces(browser());
  spaces->CreateSpace(u"Office", u"", {});
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  for (const auto& space : spaces->GetSpaces()) {
    EXPECT_EQ("", space.profile);
  }
  ASSERT_TRUE(base::test::RunUntil([&] {
    return host->GetPrefs()->GetList(prefs::kWorkspaceList).size() == 2u;
  }));
  for (const base::Value& entry :
       host->GetPrefs()->GetList(prefs::kWorkspaceList)) {
    EXPECT_FALSE(entry.GetDict().contains("profile"));
  }
}

}  // namespace

}  // namespace koan
