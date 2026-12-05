// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/window_sync/koan_window_sync_model.h"

#include <algorithm>
#include <string>
#include <vector>

#include "base/strings/string_number_conversions.h"
#include "koan/browser/koan_folder_tree.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::window_sync {
namespace {

using ::testing::ElementsAre;
using ::testing::IsEmpty;
using Kind = ItemRecord::Kind;

SpaceRecord Space(std::string id, std::u16string name = u"Space") {
  return {.id = std::move(id), .name = std::move(name)};
}

ItemRecord Essential(std::string id) {
  return {.id = std::move(id), .url = "https://example.com/"};
}

ItemRecord Pinned(std::string id, std::string space) {
  return {.id = std::move(id),
          .kind = Kind::kPinned,
          .space_id = std::move(space),
          .url = "https://example.org/"};
}

FolderRecord Folder(std::string id,
                    std::string space,
                    std::string parent = std::string()) {
  return {.id = std::move(id),
          .name = u"Folder",
          .space_id = std::move(space),
          .parent_id = std::move(parent)};
}

std::vector<std::string> FolderIds(const WindowSyncModel& model) {
  std::vector<std::string> ids;
  for (const FolderRecord& folder : model.folders()) {
    ids.push_back(folder.id);
  }
  return ids;
}

std::vector<std::string> AddedIds(const Plan<SpaceRecord>& plan) {
  std::vector<std::string> ids;
  for (const auto& [record, index] : plan.add) {
    ids.push_back(record.id + "@" + std::to_string(index));
  }
  return ids;
}

TEST(WindowSyncPlanTest, SameStateNeedsNothing) {
  const std::vector<SpaceRecord> spaces = {Space("a"), Space("b")};
  EXPECT_TRUE(PlanSpaces(spaces, spaces).empty());
}

// A new window (one Space of its own) takes every Space of the others.
TEST(WindowSyncPlanTest, NewWindowTakesTheSpaces) {
  const Plan<SpaceRecord> plan =
      PlanSpaces({Space("own")}, {Space("a"), Space("b"), Space("c")});
  EXPECT_THAT(plan.remove, ElementsAre("own"));
  EXPECT_THAT(AddedIds(plan), ElementsAre("a@0", "b@1", "c@2"));
  EXPECT_THAT(plan.update, IsEmpty());
  EXPECT_FALSE(plan.order);
}

TEST(WindowSyncPlanTest, RenameIsAnUpdate) {
  const Plan<SpaceRecord> plan = PlanSpaces({Space("a", u"Work"), Space("b")},
                                            {Space("a", u"Play"), Space("b")});
  ASSERT_EQ(1u, plan.update.size());
  EXPECT_EQ(u"Play", plan.update[0].name);
  EXPECT_THAT(plan.remove, IsEmpty());
  EXPECT_FALSE(plan.order);
}

// Reordering in one window moves the Spaces of the others; an addition at its
// index alone isn't a reorder.
TEST(WindowSyncPlanTest, OrderOnlyWhenKeptSpacesMove) {
  const Plan<SpaceRecord> moved =
      PlanSpaces({Space("a"), Space("b"), Space("c")},
                 {Space("c"), Space("a"), Space("b")});
  ASSERT_TRUE(moved.order);
  EXPECT_THAT(*moved.order, ElementsAre("c", "a", "b"));

  const Plan<SpaceRecord> added = PlanSpaces(
      {Space("a"), Space("c")}, {Space("a"), Space("b"), Space("c")});
  EXPECT_THAT(AddedIds(added), ElementsAre("b@1"));
  EXPECT_FALSE(added.order);
}

TEST(WindowSyncPlanTest, DuplicateLocalIdIsRemoved) {
  const Plan<SpaceRecord> plan =
      PlanSpaces({Space("a"), Space("a")}, {Space("a")});
  EXPECT_THAT(plan.remove, ElementsAre("a"));
  EXPECT_THAT(plan.add, IsEmpty());
}

TEST(WindowSyncPlanTest, ItemMovingToAnotherSpaceIsAnUpdate) {
  const Plan<ItemRecord> plan =
      PlanItems({Pinned("x", "a")}, {Pinned("x", "b")});
  ASSERT_EQ(1u, plan.update.size());
  EXPECT_EQ("b", plan.update[0].space_id);
}

// A new window's own Space (with its startup tabs) becomes one of the synced
// Spaces rather than being deleted: by name first, then in order.
TEST(WindowSyncPlanTest, JoiningWindowAdoptsItsSpaces) {
  const std::vector<SpaceRecord> target = {
      Space("a", u"Work"), Space("b", u"Home"), Space("c", u"Play")};
  EXPECT_THAT(
      AdoptSpaces({Space("", u"Home"), Space("", u"Other")}, target, {}),
      ElementsAre("b", "a"));
  // Ids the window has already are not adopted twice.
  EXPECT_THAT(AdoptSpaces({Space("", u"Work")}, target, {"a"}),
              ElementsAre("b"));
  // More local Spaces than free targets: the rest adopt nothing.
  EXPECT_THAT(AdoptSpaces({Space(""), Space(""), Space("")}, {Space("a")}, {}),
              ElementsAre("a", "", ""));
}

// The first window of a start (its Spaces restored with new tab group ids)
// takes back only the saved ids of the Spaces it has: no saved Space is
// renamed into another one, and a saved Space it lacks stays unmatched (it
// is not added to the window).
TEST(WindowSyncPlanTest, FirstWindowTakesBackOnlyMatchingSavedIds) {
  const std::vector<SpaceRecord> saved = {
      Space("a", u"Space"), Space("b", u"Work"), Space("c", u"Gone")};
  EXPECT_THAT(AdoptSavedSpaces(
                  {Space("", u"Work"), Space("", u"Space"), Space("", u"New")},
                  saved, {}),
              ElementsAre("b", "a", ""));
  // Two Spaces with one name take the saved ones in order, each once.
  EXPECT_THAT(AdoptSavedSpaces({Space(""), Space(""), Space("")},
                               {Space("a"), Space("b")}, {}),
              ElementsAre("a", "b", ""));
  // A different icon is a different Space; ids the window has aren't taken.
  SpaceRecord rocket = Space("", u"Work");
  rocket.icon = u"\U0001F680";
  EXPECT_THAT(AdoptSavedSpaces({rocket, Space("", u"Space")}, saved, {"a"}),
              ElementsAre("", ""));
}

TEST(WindowSyncModelTest, FirstWindowSeeds) {
  WindowSyncModel model;
  EXPECT_FALSE(model.seeded());
  // A window with no Spaces yet doesn't seed (or wipe) anything.
  EXPECT_FALSE(model.SetSpaces({}));
  EXPECT_FALSE(model.seeded());
  EXPECT_TRUE(model.SetSpaces({Space("a")}));
  EXPECT_TRUE(model.seeded());
  EXPECT_FALSE(model.SetSpaces({Space("a")}));
}

TEST(WindowSyncModelTest, DeletingASpaceDropsItsPinnedTabsAndPages) {
  WindowSyncModel model;
  model.SetSpaces({Space("a"), Space("b")});
  model.SetItems({Essential("e"), Pinned("p", "b")});
  model.SetLive("p", 7);
  model.SetSpaces({Space("a")});
  ASSERT_EQ(1u, model.items().size());
  EXPECT_EQ("e", model.items()[0].id);
  EXPECT_EQ(kNoWindow, model.LiveWindow("p"));
}

TEST(WindowSyncModelTest, ItemsInUnknownSpacesAreDropped) {
  WindowSyncModel model;
  model.SetSpaces({Space("a")});
  ItemRecord essential_with_space = Essential("bad");
  essential_with_space.space_id = "a";
  model.SetItems({Pinned("p", "gone"), essential_with_space, Essential("e"),
                  Essential("e")});
  ASSERT_EQ(1u, model.items().size());
  EXPECT_EQ("e", model.items()[0].id);
}

// Zen keeps one page per synced tab: shown in another window, it moves there.
TEST(WindowSyncModelTest, ShowMovesThePage) {
  WindowSyncModel model;
  model.SetSpaces({Space("a")});
  model.SetItems({Essential("e")});
  EXPECT_EQ(ShowDecision{.kind = ShowDecision::Kind::kLoad},
            model.RequestShow("e", 1));
  model.SetLive("e", 1);
  EXPECT_EQ(ShowDecision{}, model.RequestShow("e", 1));
  EXPECT_EQ((ShowDecision{.kind = ShowDecision::Kind::kMove, .from = 1}),
            model.RequestShow("e", 2));
  // Unknown items and windows ask for nothing.
  EXPECT_EQ(ShowDecision{}, model.RequestShow("nope", 2));
  EXPECT_EQ(ShowDecision{}, model.RequestShow("e", kNoWindow));
  // A page can't be live for an item the model doesn't have.
  model.SetLive("nope", 2);
  EXPECT_EQ(kNoWindow, model.LiveWindow("nope"));
}

TEST(WindowSyncModelTest, ClosingWindowHandsItsPagesOver) {
  WindowSyncModel model;
  model.SetSpaces({Space("a")});
  model.SetItems({Essential("e"), Essential("f"), Pinned("p", "a")});
  model.SetLive("e", 1);
  model.SetLive("f", 2);
  model.SetLive("p", 1);
  EXPECT_THAT(model.OnWindowClosing(1, 2), ElementsAre("e", "p"));
  // The last window, or quitting: nothing to hand over to.
  EXPECT_THAT(model.OnWindowClosing(1, kNoWindow), IsEmpty());
  EXPECT_THAT(model.OnWindowClosing(1, 1), IsEmpty());
  model.OnWindowClosed(1);
  EXPECT_EQ(kNoWindow, model.LiveWindow("e"));
  EXPECT_EQ(2, model.LiveWindow("f"));
}

// A folder lives in a Space's pinned section, inside its parent.
TEST(WindowSyncModelTest, FoldersNeedTheirSpaceAndParent) {
  WindowSyncModel model;
  model.SetSpaces({Space("a"), Space("b")});
  EXPECT_TRUE(model.SetFolders(
      {Folder("f", "a"), Folder("sub", "a", "f"),
       Folder("other-space", "b", "f"), Folder("lost", "a", "nope"),
       Folder("gone", "c"), Folder("child-first", "a", "late"),
       Folder("late", "a")}));
  EXPECT_THAT(FolderIds(model), ElementsAre("f", "sub", "late"));
  EXPECT_FALSE(model.SetFolders(
      {Folder("f", "a"), Folder("sub", "a", "f"), Folder("late", "a")}));
  // Deleting the Space deletes its folders.
  model.SetSpaces({Space("b")});
  EXPECT_THAT(model.folders(), IsEmpty());
}

// #675: a saved state with a chain of 100 000 folders (a damaged or
// hand-edited Preferences file) crashed Koan at every start. The model keeps
// what a window can show: kMaxFolders, nested at most kMaxDepth deep, the
// deeper ones next to the deepest level, in order.
TEST(WindowSyncModelTest, DeepFolderChainFromPrefsIsLimited) {
  base::ListValue chain;
  for (int i = 0; i < 100000; ++i) {
    chain.Append(
        base::DictValue()
            .Set("id", "w" + base::NumberToString(i))
            .Set("name", "W")
            .Set("space", "a")
            .Set("parent", i ? "w" + base::NumberToString(i - 1) : ""));
  }
  WindowSyncModel model;
  model.FromValue(
      base::DictValue()
          .Set("spaces",
               base::ListValue().Append(base::DictValue().Set("id", "a")))
          .Set("folders", std::move(chain))
          .Set("items",
               base::ListValue().Append(base::DictValue()
                                            .Set("id", "p")
                                            .Set("kind", "pinned")
                                            .Set("space", "a")
                                            .Set("folder", "w99999"))));
  const std::vector<FolderRecord>& folders = model.folders();
  ASSERT_EQ(folder_tree::kMaxFolders, folders.size());
  for (size_t i = 0; i < folders.size(); ++i) {
    EXPECT_EQ("w" + base::NumberToString(i), folders[i].id);
    const size_t parent = std::min<size_t>(i, folder_tree::kMaxDepth - 1);
    EXPECT_EQ(i ? "w" + base::NumberToString(parent - 1) : "",
              folders[i].parent_id)
        << i;
  }
  // A tab in a folder that was dropped leaves it.
  ASSERT_EQ(1u, model.items().size());
  EXPECT_EQ("", model.items()[0].folder_id);
  // What is left is stable: a window reporting it back changes nothing.
  EXPECT_FALSE(model.SetFolders(folders));
}

TEST(WindowSyncModelTest, TenThousandFlatFoldersAreLimited) {
  WindowSyncModel model;
  model.SetSpaces({Space("a")});
  std::vector<FolderRecord> folders;
  for (int i = 0; i < 10000; ++i) {
    folders.push_back(Folder("f" + base::NumberToString(i), "a"));
  }
  EXPECT_TRUE(model.SetFolders(folders));
  folders.resize(folder_tree::kMaxFolders);
  EXPECT_EQ(folders, model.folders());
}

// Folders the UI makes, five levels at most, stay exactly as they are.
TEST(WindowSyncModelTest, NormalFoldersAreKept) {
  WindowSyncModel model;
  model.SetSpaces({Space("a")});
  const std::vector<FolderRecord> folders = {
      Folder("1", "a"),      Folder("2", "a", "1"), Folder("3", "a", "2"),
      Folder("4", "a", "3"), Folder("5", "a", "4"), Folder("6", "a", "1"),
      Folder("7", "a")};
  EXPECT_TRUE(model.SetFolders(folders));
  EXPECT_EQ(folders, model.folders());
  // One level too deep moves up next to its parent.
  std::vector<FolderRecord> deeper = folders;
  deeper.push_back(Folder("8", "a", "5"));
  EXPECT_TRUE(model.SetFolders(deeper));
  EXPECT_EQ("4", model.folders().back().parent_id);
}

TEST(WindowSyncModelTest, TabsLeaveFoldersThatAreGone) {
  WindowSyncModel model;
  model.SetSpaces({Space("a"), Space("b")});
  model.SetFolders({Folder("f", "a")});
  ItemRecord in_folder = Pinned("p", "a");
  in_folder.folder_id = "f";
  ItemRecord wrong_space = Pinned("q", "b");
  wrong_space.folder_id = "f";
  ItemRecord essential = Essential("e");
  essential.folder_id = "f";
  model.SetItems({essential, in_folder, wrong_space});
  ASSERT_EQ(3u, model.items().size());
  EXPECT_EQ("", model.items()[0].folder_id);
  EXPECT_EQ("f", model.items()[1].folder_id);
  EXPECT_EQ("", model.items()[2].folder_id);
  // The folder went in another window: its tabs stay, out of it.
  EXPECT_TRUE(model.SetFolders({}));
  EXPECT_EQ("", model.items()[1].folder_id);
}

TEST(WindowSyncPlanTest, RenamingAFolderIsAnUpdate) {
  FolderRecord renamed = Folder("f", "a");
  renamed.name = u"Renamed";
  const Plan<FolderRecord> plan = PlanFolders(
      {Folder("f", "a"), Folder("g", "a")}, {Folder("g", "a"), renamed});
  EXPECT_THAT(plan.remove, IsEmpty());
  EXPECT_THAT(plan.add, IsEmpty());
  ASSERT_EQ(1u, plan.update.size());
  EXPECT_EQ(u"Renamed", plan.update[0].name);
  EXPECT_TRUE(plan.order);
}

// Zen keeps a folder's collapsed state only in the session: a window keeps
// its own, and only a new folder (a new window, a restore) takes it.
TEST(WindowSyncPlanTest, CollapsingAFolderIsNotSyncedLive) {
  FolderRecord collapsed = Folder("f", "a");
  collapsed.collapsed = true;
  Plan<FolderRecord> plan = PlanFolders({Folder("f", "a")}, {collapsed});
  EXPECT_TRUE(plan.empty());
  // With another change it is an update; the client leaves the collapsed
  // state of a folder it has.
  collapsed.name = u"Renamed";
  plan = PlanFolders({Folder("f", "a")}, {collapsed});
  ASSERT_EQ(1u, plan.update.size());
  // A new window gets the folder collapsed.
  plan = PlanFolders({}, {collapsed});
  ASSERT_EQ(1u, plan.add.size());
  EXPECT_TRUE(plan.add[0].first.collapsed);
}

TEST(WindowSyncModelTest, CollapsingAFolderIsSavedButNotAChange) {
  WindowSyncModel model;
  model.SetSpaces({Space("a")});
  EXPECT_TRUE(model.SetFolders({Folder("f", "a")}));
  FolderRecord collapsed = Folder("f", "a");
  collapsed.collapsed = true;
  EXPECT_FALSE(model.SetFolders({collapsed}));
  ASSERT_EQ(1u, model.folders().size());
  EXPECT_TRUE(model.folders()[0].collapsed);
  // And it is restored with the rest.
  WindowSyncModel restored;
  restored.FromValue(model.ToValue());
  ASSERT_EQ(1u, restored.folders().size());
  EXPECT_TRUE(restored.folders()[0].collapsed);
}

// Zen's TabClose and TabUnpinned: a synced tab closed, unpinned or taken out
// of the Essentials in one window closes in every window. The window reports
// all of those in `closed`; an item that leaves without being named there
// stays where its page is.
TEST(WindowSyncModelTest, ClosedOrUnpinnedItemsCloseEverywhere) {
  WindowSyncModel model;
  model.SetSpaces({Space("a")});
  model.SetItems(
      {Essential("e"), Essential("f"), Pinned("p", "a"), Pinned("s", "a")});
  // "e" closed, "f" unpinned, "s" left unnamed (not in `closed`); "p" is
  // still synced, so naming it doesn't count.
  EXPECT_TRUE(model.SetItems({Pinned("p", "a")}, {"e", "f", "p"}));
  EXPECT_TRUE(model.WasClosed("e"));
  EXPECT_TRUE(model.WasClosed("f"));
  EXPECT_FALSE(model.WasClosed("p"));
  EXPECT_FALSE(model.WasClosed("s"));
  // A reopened (or re-pinned) tab keeps its id: it is an item again.
  EXPECT_TRUE(model.SetItems({Essential("e"), Pinned("p", "a")}));
  EXPECT_FALSE(model.WasClosed("e"));
}

TEST(WindowSyncModelTest, RoundTripsThroughPrefs) {
  WindowSyncModel model;
  model.SetSpaces({{.id = "a",
                    .name = u"Work",
                    .icon = u"💼",
                    .theme = "{}",
                    .container = "user:swork"},
                   Space("b")});
  ItemRecord pinned = Pinned("p", "b");
  pinned.custom_title = u"Mail";
  pinned.custom_icon = u"✉️";
  pinned.container = "user:s1";
  pinned.folder_id = "f";
  FolderRecord folder = Folder("f", "b");
  folder.name = u"Reading";
  folder.collapsed = true;
  model.SetFolders({folder, Folder("g", "b", "f")});
  model.SetItems({Essential("e"), pinned});
  model.SetLive("e", 3);

  WindowSyncModel restored;
  restored.FromValue(model.ToValue());
  EXPECT_TRUE(restored.seeded());
  EXPECT_EQ(model.spaces(), restored.spaces());
  // A Space's profile syncs with it (#318).
  EXPECT_EQ("user:swork", restored.spaces()[0].container);
  EXPECT_EQ(model.folders(), restored.folders());
  EXPECT_EQ(model.items(), restored.items());
  EXPECT_EQ("f", restored.items()[1].folder_id);
  // Which window had a page isn't saved: the session decides.
  EXPECT_EQ(kNoWindow, restored.LiveWindow("e"));
}

// A Space's real profile (#749) syncs with it, and a Space of Default is
// saved as before (no "profile" key).
TEST(WindowSyncModelTest, RealProfileRoundTripsOnlyWhenSet) {
  WindowSyncModel model;
  model.SetSpaces(
      {{.id = "a", .name = u"Work", .profile = "Profile 1"}, Space("b")});
  const base::DictValue saved = model.ToValue();
  const base::ListValue* spaces = saved.FindList("spaces");
  ASSERT_TRUE(spaces);
  ASSERT_EQ(2u, spaces->size());
  EXPECT_EQ("Profile 1", *(*spaces)[0].GetDict().FindString("profile"));
  EXPECT_FALSE((*spaces)[1].GetDict().contains("profile"));

  WindowSyncModel restored;
  restored.FromValue(saved);
  EXPECT_EQ(model.spaces(), restored.spaces());
  EXPECT_EQ("Profile 1", restored.spaces()[0].profile);
  EXPECT_EQ("", restored.spaces()[1].profile);
  // A changed profile is a change to sync.
  std::vector<SpaceRecord> moved = model.spaces();
  moved[0].profile = "Profile 2";
  EXPECT_TRUE(model.SetSpaces(moved));
}

// A synced tab's real profile (#752) is saved with it, so a placeholder made
// with no live page is in that profile; Default's tabs are saved as before.
TEST(WindowSyncModelTest, ItemProfileRoundTripsOnlyWhenSet) {
  WindowSyncModel model;
  model.SetSpaces({Space("a")});
  ItemRecord work = Pinned("w", "a");
  work.profile = "Profile 1";
  model.SetItems({Essential("e"), work});
  const base::DictValue saved = model.ToValue();
  const base::ListValue* items = saved.FindList("items");
  ASSERT_TRUE(items);
  ASSERT_EQ(2u, items->size());
  EXPECT_FALSE((*items)[0].GetDict().contains("profile"));
  EXPECT_EQ("Profile 1", *(*items)[1].GetDict().FindString("profile"));

  WindowSyncModel restored;
  restored.FromValue(saved);
  EXPECT_EQ(model.items(), restored.items());
  EXPECT_EQ("", restored.items()[0].profile);
  EXPECT_EQ("Profile 1", restored.items()[1].profile);
}

TEST(WindowSyncModelTest, MalformedPrefsLeaveItUnseeded) {
  WindowSyncModel model;
  model.FromValue(base::DictValue());
  EXPECT_FALSE(model.seeded());
  model.FromValue(base::DictValue().Set("spaces", base::ListValue().Append(3)));
  EXPECT_FALSE(model.seeded());
  model.FromValue(
      base::DictValue()
          .Set("spaces",
               base::ListValue().Append(base::DictValue().Set("id", "a")))
          .Set("items", base::ListValue()
                            .Append(base::DictValue().Set("id", "x").Set(
                                "kind", "weird"))
                            .Append(5)));
  EXPECT_TRUE(model.seeded());
  EXPECT_THAT(model.items(), IsEmpty());
}

}  // namespace
}  // namespace koan::window_sync
