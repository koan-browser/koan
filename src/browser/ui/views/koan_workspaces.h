// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_WORKSPACES_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_WORKSPACES_H_

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/functional/callback_forward.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/tab_groups/tab_group_color.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tabs/public/tab_interface.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/ui/views/koan_emoji_picker.h"
#include "koan/browser/ui/views/koan_swipe_edge_actions.h"
#include "koan/browser/ui/views/koan_swipe_tracker.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_tracker.h"
#include "ui/views/widget/widget_observer.h"

class BrowserView;
class ExpandOnHoverLock;
class PrefService;
class Profile;
class TabStripModel;

namespace gfx {
class Point;
struct VectorIcon;
}  // namespace gfx

namespace ui {
class EventHandler;
class SimpleMenuModel;
}  // namespace ui

namespace views {
class View;
class Widget;
}  // namespace views

namespace ui {
class Event;
class MouseEvent;
class ScrollEvent;
}  // namespace ui

namespace koan {

class KoanLibraryController;
struct ProfileMoveQuestion;
class KoanSpaceAddSwipeView;
class KoanSpaceSwipe;

class KoanCreateMenu;
class KoanSpaceBarView;
class KoanTabDrag;
class KoanSpaceRouting;
class KoanSpaceCreationView;
class KoanSpaceHeaderView;
class KoanSpaceMenu;
class SlideOutLayers;

// Zen's Spaces for one window, built on upstream tab group focus mode
// (features::kTabGroupsFocusing): a Space is a tab group, the active Space
// is the focused group, so the sidebar shows only its tabs (plus the pinned
// tabs, Koan's Essentials, shared by every Space). Like Zen, the window
// always shows one Space: every unpinned tab belongs to one, and a Space
// whose last tab closes gets a new tab instead of disappearing. Temporary
// agent-created Spaces are the exception: they go with their last tab.
//
// A Space's name and icon are stored in its tab group, and its theme with
// its tabs (see ReadSpace()), so all of it is restored with the session; the
// list is also kept in a profile pref (prefs::kWorkspaceList), for a window
// that opens without a session restore (RecreateStoredSpaces()).
//
// Upstream's focus mode is only the mechanism: its side effects in a Spaces
// window are Koan's (the window colour, ApplySpaceColor(), which the Space
// theme's KoanThemeController sets; no freezing of the other Spaces,
// KeepsOtherSpacesRunning()), and upstream's tab group UI never runs there
// (the group commands and menus, the group editor, collapsed groups). See
// .agent/notes/upstream/tab-groups-omnibox-fullscreen.md.
//
// Owns the Space header above the tabs, the Create-a-Space form and the
// bottom bar of the sidebar. Keyboard shortcuts live in
// KoanShortcutController.
class KoanWorkspaceController : public TabStripModelObserver,
                                public views::ViewObserver,
                                public views::WidgetObserver {
 public:
  // A Space's theme, Zen's gradient from its theme picker
  // (KoanThemeController): a theme family's stored dict as JSON (see
  // theme::GetTokens()), empty for Zen's default theme.
  struct SpaceTheme {
    std::string stored;

    bool is_default() const { return stored.empty(); }
    bool operator==(const SpaceTheme&) const = default;
  };

  // What a Space stores: what the user picks for it.
  struct SpaceData {
    std::u16string name;
    // An emoji, or empty.
    std::u16string icon;
    SpaceTheme theme;
    // Zen's profile (container) of the Space's tabs (#318, #744): one of the
    // user's containers, Serialize()d (koan/browser/containers/
    // koan_user_containers.h), or empty for none, the default partition.
    std::string container;
    // Its real profile (#749, features::kKoanRealProfiles): a listed
    // profile's folder ("Profile N", koan/browser/profiles/
    // koan_real_profiles.h), or empty for Default, the host profile. Set
    // only with the flag on; a Space given one has no container.
    std::string profile;
  };

  // What the UI shows for a Space (the bottom bar, menus, the Library).
  struct SpaceInfo {
    tab_groups::TabGroupId id;
    std::u16string name;
    // An emoji, or empty: Zen shows a dot for a Space without an icon.
    std::u16string icon;
    SpaceTheme theme;
    // SpaceData::container.
    std::string container;
    // SpaceData::profile.
    std::string profile;
    bool active = false;
  };

  // An entry of the bottom bar's "+" menu (Zen's zenCreateNewPopup).
  // Features add theirs (AddCreateMenuEntry()): Spaces' Create Space,
  // folders' New Folder, split view's New Split, ...
  struct CreateMenuEntry {
    CreateMenuEntry();
    CreateMenuEntry(const CreateMenuEntry&);
    CreateMenuEntry& operator=(const CreateMenuEntry&);
    ~CreateMenuEntry();

    std::u16string label;
    raw_ptr<const gfx::VectorIcon> icon = nullptr;
    // The menu's sections, in this order, with a separator between them;
    // entries of a section in the order they were added.
    enum class Section { kCreate, kTabs };
    Section section = Section::kCreate;
    // Null: always enabled.
    base::RepeatingCallback<bool()> is_enabled;
    base::RepeatingClosure run;
    // Names the item for UI DevTools (e2e tests), if set.
    ui::ElementIdentifier element_id;
  };

  explicit KoanWorkspaceController(BrowserView* browser_view);
  // The controller of the window `tab_strip` belongs to, if Spaces are on
  // there.
  static KoanWorkspaceController* FromTabStrip(TabStripModel* tab_strip);

  KoanWorkspaceController(const KoanWorkspaceController&) = delete;
  KoanWorkspaceController& operator=(const KoanWorkspaceController&) = delete;
  ~KoanWorkspaceController() override;

  void OnAddedToWidget();
  void OnBrowserViewDestroying();

  // Whether Spaces apply to this window (feature on, normal window, not
  // private).
  bool IsEnabled() const;

  // The window's last tab closed and an empty tab is on its way (see
  // KeepWindowOnLastTabClosed()): keep the closed Space's data meanwhile.
  void ExpectEmptyTab() { expect_empty_tab_ = true; }
  // The empty tab KeepWindowOnLastTabClosed() added: this very tab is the
  // Space's empty tab (not one found by its URL, which a new tab page set by
  // policy would not show, nor some other blank tab).
  void AdoptEmptyTab(tabs::TabHandle tab) { empty_tab_ = tab; }
  // Whether the tabs that left the strip last were closed (and not moved to
  // another window, which Zen follows by closing this one).
  bool LastTabsWereClosed() const { return last_removal_closed_; }

  // The Spaces in sidebar order, and the active one.
  std::vector<SpaceInfo> GetSpaces() const;
  std::optional<tab_groups::TabGroupId> GetActiveSpace() const;
  // A session is being restored into this window, which showed `data`
  // (kShownSpaceSessionKey's): called before its tabs are added.
  void OnSessionShownRestoring(const std::string& data);
  std::optional<SpaceInfo> GetSpace(const tab_groups::TabGroupId& space) const;
  // Whether Koan is making a Space's group (upstream reports it before Koan
  // has written the Space), and writing a Space (its visuals change after
  // its tabs carry its profile): the tabGroups events of a new Space wait
  // for its profile (koan_profile_extension_tabs.h, #796).
  bool IsCreatingSpace() const { return creating_space_; }
  bool IsWritingSpace() const { return writing_space_; }
  // A Space's id in the stored Spaces (prefs::kWorkspaceList's "id"), made
  // the first time it's asked for and kept while the window is open. A fresh
  // start gives each Space it recreates its stored id back, so what other
  // features store per Space (folders) finds its Space again rather than the
  // one at its old place.
  std::string GetStoredSpaceId(const tab_groups::TabGroupId& space);
  // Runs `callback` (soon, coalesced) whenever the Spaces or the active one
  // change.
  base::CallbackListSubscription AddSpacesChangedCallback(
      base::RepeatingClosure callback);

  // Whether `space` (the window's one Space from before a session restore,
  // or the one an import goes into) is still as the launch made it: the
  // default name, no icon, theme or profile, and no tab pinned in it.
  bool IsLaunchSpace(const tab_groups::TabGroupId& space) const;

  // Shows `space`, on its last active tab.
  void SwitchTo(const tab_groups::TabGroupId& space);
  // The next or previous Space, wrapping around like Zen.
  void Cycle(bool forward);
  // The same for the user's own moves (shortcuts, the wheel, swipes), as
  // Zen's settings say (koan_prefs.h kWorkspacesWrapAround): without
  // wrap-around, nothing past the first or last Space. Returns whether it
  // switched.
  bool Navigate(bool forward);
  // Zen's wrap-around-navigation setting.
  bool WrapsAround() const;
  // The `number`th Space (from 1), Zen's "Switch to Workspace N". False if
  // there is none.
  bool SwitchToNumber(int number);
  // The tab `space` was left on (Zen comes back to it), if it still has it:
  // the one remembered when the window left the Space, else (e.g. after a
  // restart) its most recently shown tab. Upstream's EnterFocusMode() asks
  // through PickSpaceTab() (koan_spaces.h), so every way of switching
  // (including upstream's swipe) lands there without passing through the
  // Space's first tab.
  tabs::TabInterface* GetLastActiveTab(const tab_groups::TabGroupId& space);
  // The tab upstream's EnterFocusMode() shows for `space` (PickSpaceTab()):
  // the active Essential while CreateBackgroundSpace() shows the Space again,
  // else GetLastActiveTab().
  tabs::TabInterface* GetTabToShow(const tab_groups::TabGroupId& space);

  // Creates a Space (with a new tab, right after the active Space) and
  // shows it. `container` is its profile (SpaceData::container), which its
  // empty tab is in when this returns; `profile` its real profile
  // (SpaceData::profile).
  void CreateSpace(const std::u16string& name,
                   const std::u16string& icon,
                   const SpaceTheme& theme,
                   const std::string& container = std::string(),
                   const std::string& profile = std::string());
  // Makes the ungrouped tab at `index` a new Space with `data`, without
  // showing it or changing the active tab, an Essential included, or the
  // Space shown (imports, window sync and agents' tasks).
  tab_groups::TabGroupId CreateBackgroundSpace(int index,
                                               const SpaceData& data);
  // An agent's background Space: removed when its last tab leaves. Tabs the
  // user opens in it keep it alive when the agent's task ends.
  tab_groups::TabGroupId CreateTemporaryBackgroundSpace(int index,
                                                        const SpaceData& data);
  // Makes a Space of the tabs at `indices` (sorted), right after the active
  // Space, and shows it on the last of them (folders' "Convert folder to
  // Space").
  tab_groups::TabGroupId CreateSpaceFromTabs(const std::vector<int>& indices,
                                             const SpaceData& data);
  void RenameSpace(const tab_groups::TabGroupId& space,
                   const std::u16string& name);
  // `icon` empty removes the icon.
  void SetSpaceIcon(const tab_groups::TabGroupId& space,
                    const std::u16string& icon);
  SpaceTheme GetSpaceTheme(const tab_groups::TabGroupId& space) const;
  // Zen's Set Profile (#318): the container the Space's tabs are in
  // (SpaceData::container; empty for none). A tab in a Space is in its
  // profile (Arc's, #744): the Space's tabs reopen in the new one at once
  // (ReopenTabInSpaceProfile()), its empty tab too
  // (MatchEmptyTabsToSpaceContainers()). With kKeep only the empty tab
  // follows: the profile is being deleted, and its tabs close next (#477).
  enum class SpaceTabs { kReopen, kKeep };
  std::string GetSpaceContainer(const tab_groups::TabGroupId& space) const;
  void SetSpaceContainer(const tab_groups::TabGroupId& space,
                         const std::string& container,
                         SpaceTabs tabs = SpaceTabs::kReopen);
  // The Space menu's Set Profile ▸ `profile` (a real profile's folder with
  // kKoanRealProfiles on, else a container): SetSpaceProfile() or
  // SetSpaceContainer(), after Arc's question (#756, ConfirmMoveToSpace())
  // when one of the Space's tabs reopens in another profile.
  void ChangeSpaceProfile(const tab_groups::TabGroupId& space,
                          const std::string& profile);
  // The tabs of `space` that Set Profile ▸ `profile` reopens.
  std::vector<tabs::TabInterface*> TabsReopenedBySetProfile(
      const tab_groups::TabGroupId& space,
      const std::string& profile) const;
  // Those of them that reopening would cost more than their place in their
  // page: unsaved form input or edits, media playing, a capture or a device
  // connection (koan::HoldsPageState()). Set Profile's question says so.
  int CountTabsLosingState(const tab_groups::TabGroupId& space,
                           const std::string& profile) const;
  // Reopens `tab` in its Space's profile if it is in another
  // (koan::ReopenInSpaceProfile(), koan_space_containers.h): what every path
  // that puts a tab into a Space ends with (routing, Move To, a drop, a
  // split, the quick window, ...). Returns the tab in its place (`tab`, or a
  // new tab across real profiles, #756), or null if it didn't reopen it. Not
  // from inside a tab strip's notifications or a tab drag's callbacks.
  tabs::TabInterface* ReopenTabInSpaceProfile(tabs::TabInterface* tab);
  // Arc's ConfirmInterProfileMoveDialog (#756, koan_profile_move_question.h):
  // whether a user's move of `tabs` into `space` asks first: one of them
  // reopens there in another profile (koan::MustReopenInSpaceProfile()),
  // and prefs::kAskBeforeProfileMove is on.
  bool AsksBeforeMove(const std::vector<tabs::TabInterface*>& tabs,
                      const tab_groups::TabGroupId& space) const;
  // Runs `move` at once when AsksBeforeMove() is false. Else asks, from a
  // task (never inside a menu's or a tab drag's callbacks), and runs `move`
  // on Move, if `space` is still there; Cancel leaves the tabs where they
  // are. For the paths a user moves tabs by: Move To, a drop on a Space, a
  // split by drag, a route, the quick window's Move. Not for new tabs (made
  // in their Space's profile), restores or MatchTabsToSpaceProfiles()'s
  // repairs, and not for window sync, which follows a move asked about in
  // the window it was made in. The question shows over this window, or
  // over `parent` (the quick window the page is in).
  void ConfirmMoveToSpace(const std::vector<tabs::TabInterface*>& tabs,
                          const tab_groups::TabGroupId& space,
                          base::OnceClosure move,
                          views::Widget* parent = nullptr);
  // The real profile the Space uses (#749, SpaceData::profile; empty for
  // Default). Setting one (with kKoanRealProfiles on: the Set Profile menu)
  // takes the Space out of its container, and its tabs reopen in the profile
  // (#756), or with kKeep only its empty tab follows: the profile is being
  // deleted, and its tabs close next.
  std::string GetSpaceProfile(const tab_groups::TabGroupId& space) const;
  void SetSpaceProfile(const tab_groups::TabGroupId& space,
                       const std::string& profile,
                       SpaceTabs tabs = SpaceTabs::kReopen);
  // Zen's container-specific Essentials (#479, koan_essentials_profiles.h):
  // which profile's Essentials this window's grid shows, as of the last
  // update.
  const containers::EssentialsProfiles& essentials_profiles() const {
    return essentials_profiles_;
  }
  void SetSpaceTheme(const tab_groups::TabGroupId& space,
                     const SpaceTheme& theme);
  // A Space's stored data. The one place that knows how it is stored (in
  // the tab group: title "<icon> <name>", colour = theme, grey = the
  // default theme); everything else goes through these, so storage richer
  // than a group colour (per-Space themes, #41) changes only them.
  std::optional<SpaceData> ReadSpace(const tab_groups::TabGroupId& space) const;
  void WriteSpace(const tab_groups::TabGroupId& space, const SpaceData& data);
  // Frees the Space's tabs (discards them; they reload when selected), like
  // Zen's Unload Space. Tabs Memory Saver wouldn't discard stay loaded: the
  // tabs on screen, and those playing sound, capturing, with unsaved form
  // input, open in DevTools and so on (a toast says how many).
  void UnloadSpace(const tab_groups::TabGroupId& space);
  void UnloadAllOtherSpaces(const tab_groups::TabGroupId& space);
  // Zen keeps at least one Space.
  bool CanDeleteSpace() const;
  // Has the window take its Space theme's colours again
  // (koan::ApplySpaceColor(), upstream's focus mode): KoanThemeController is
  // their one writer.
  void ApplySpaceColor();
  // Asks, then closes the Space's tabs and shows another Space.
  void DeleteSpace(const tab_groups::TabGroupId& space);
  // Window sync (KoanWindowSyncClient): `space` was deleted in another
  // window. Closes its tabs at once, without asking and without adding them
  // to Recently Closed (that window did).
  void DeleteSpaceForSync(const tab_groups::TabGroupId& space);
  // Puts `space` at position `to` among the Spaces (dragging a card in the
  // Library's Spaces, like Zen's).
  void MoveSpace(const tab_groups::TabGroupId& space, int to);
  // Moves the tabs to `space` and shows it on the last of them (Zen's "Move
  // To" in the tab context menu). Tabs of another profile reopen in the
  // Space's (#744): at once, or with kSoon by the next update, once no tab
  // drag runs (a drop: never inside a tab drag's callbacks).
  enum class ReopenTabs { kNow, kSoon };
  void MoveTabsToSpace(const std::vector<tabs::TabInterface*>& tabs,
                       const tab_groups::TabGroupId& space,
                       ReopenTabs reopen = ReopenTabs::kNow);
  // The same for the tabs of a tab drag dropped in `space` (Zen's drag
  // across Spaces, koan_tab_drag.h): they stay the selection, with the last
  // one active. They reopen with kSoon.
  void MoveDraggedTabsToSpace(const std::vector<tabs::TabInterface*>& tabs,
                              const tab_groups::TabGroupId& space);

  // Upstream's tab group command `command_id` (IDC_CREATE_NEW_TAB_GROUP,
  // IDC_CLOSE_TAB_GROUP, ...) as a Spaces window runs it: Zen's equivalent
  // (the Create form, Delete Space, the Space cycle, Koan's new tab) or
  // nothing. False for any other command. The window's ActionItems and the
  // legacy browser command path both come here (koan_command_policy.cc).
  bool RunGroupCommand(int command_id);

  // Zen's UI entry points.
  // The Create-a-Space form in the sidebar (Ctrl+Alt+N, "+" > Create Space).
  void ShowCreateForm();
  void CloseCreateForm();
  bool IsCreateFormOpen() const;
  // The "+" menu: the entries features added, in sections (Zen's: Create
  // Space, Create Folder | New Split, New Tab).
  void ShowCreateMenu(views::View* anchor);
  void AddCreateMenuEntry(CreateMenuEntry entry);
  const std::vector<CreateMenuEntry>& create_menu_entries() const {
    return create_menu_entries_;
  }
  // The Space menu (right-click on the header or a bottom bar icon). Without
  // `space` it is for the active Space and also lists the Spaces to switch
  // to, like Zen's header menu.
  void ShowSpaceMenu(std::optional<tab_groups::TabGroupId> space,
                     views::View* anchor,
                     const gfx::Point& screen_point);
  // Renames the active Space in place, in the header.
  void StartRename();
  // Zen's emoji picker for the Space's icon.
  void ShowIconPicker(const tab_groups::TabGroupId& space, views::View* anchor);
  // The Spaces menu bar's Change Icon… and Theme… for the active Space
  // (Zen's cmd_zenChangeWorkspaceIcon / cmd_zenOpenZenThemePicker), anchored
  // on the Space's header. Nothing without a visible header.
  void ShowIconPickerForActiveSpace();
  void EditActiveSpaceTheme();
  // Zen's mouse wheel over the sidebar (horizontal, or vertical with the
  // modifier of kWorkspacesScrollModifierKey): one Space per notch, at most
  // every 200 ms; `forward` is the wheel's way (down or right), which
  // kWorkspacesNaturalScroll turns round. Touchpad swipes are
  // KoanSpaceSwipe's on macOS, upstream's VerticalTabStripFocusSwipeController
  // elsewhere.
  void OnSpaceWheel(bool forward);
  // Whether a vertical wheel with these modifiers switches Space.
  bool IsSpaceScrollModifierDown(const ui::Event& event) const;
  // Zen's two-finger swipe (koan_swipe_tracker.h, koan_space_swipe.h): the
  // Space follows the fingers by the gesture `amount` (positive: fingers moving
  // right, the strip moving the same way, as in Zen), then EndSwipe() when
  // they lift, with the last movement's `velocity` (amounts per second): it
  // switches to the next (fingers moved left) or previous Space, or lets the
  // Space spring back. Both do nothing where the sidebar shows no Space to
  // swipe (one Space, the Create form open).
  //
  // With Zen's edge actions (kWorkspacesSwipeEdgeActions,
  // koan_swipe_edge_actions.h) a swipe past the Space next to the Library
  // opens the Library instead, the panel following the fingers; one past the
  // Space at the other end brings in Zen's add-Space badge
  // (koan_space_add_swipe.h) and opens the Create form if it gets far enough;
  // and while the Library is open a swipe only moves the Library (back closes
  // it). Those swipes don't wrap around.
  void UpdateSwipe(float amount);
  void EndSwipe(float amount, float velocity);
  // A touchpad scroll over the sidebar (macOS): whether it is part of a swipe,
  // which then takes it.
  bool OnSwipeScroll(const ui::ScrollEvent& event);
  // A wheel or touchpad scroll over the sidebar, with `event`'s offsets:
  // whether it scrolled the bottom bar's Space switcher, the pointer being
  // over it and its Spaces not fitting (KoanSpaceBarView::ScrollStrip()).
  // Not during a swipe, which it would cut short.
  bool ScrollSpaceStrip(const ui::Event& event, float x, float y, bool precise);
  // Abandons a swipe in progress: the end of the gesture can't be relied on to
  // arrive (the sidebar or its header went away, compact mode toggled, the
  // window lost focus, the fingers rested too long). The Space springs back
  // with `animate`, else is put back at once.
  void CancelSwipe(bool animate);
  // Keeps the tab context menu's "Move To" submenu alive while the menu is
  // open (until the next tab menu: there is one at a time).
  void KeepTabMenuSubmenu(std::unique_ptr<ui::SimpleMenuModel> submenu);
  // Theme...: Zen's theme picker for `space`, where Space themes are
  // on (see KoanThemeController::IsEnabled()).
  void EditSpaceTheme(const tab_groups::TabGroupId& space);
  bool CanEditSpaceTheme() const;
  // The Create-a-Space form's Theme...: the picker for a Space not
  // created yet, from `theme`; `on_done` gets the theme when it closes.
  void EditNewSpaceTheme(const SpaceTheme& theme,
                         base::OnceCallback<void(const SpaceTheme&)> on_done);

  // Splits a group title into its emoji icon (empty for a plain-text name)
  // and name. A leading emoji is one grapheme cluster, so ZWJ sequences and
  // flags stay whole; a symbol that is text by default (e.g. (c), arrows)
  // is only an icon with the emoji variation selector.
  static std::pair<std::u16string, std::u16string> SplitTitle(
      const std::u16string& title);
  static std::u16string JoinTitle(const std::u16string& icon,
                                  const std::u16string& name);

  TabStripModel* tab_strip_model() const;
  BrowserView* browser_view() const { return browser_view_; }
  base::WeakPtr<KoanWorkspaceController> GetWeakPtr();

  // The sidebar's Space views, while they are installed (null otherwise).
  KoanSpaceHeaderView* space_header() const { return header_; }
  KoanSpaceBarView* space_bar() const { return bar_; }
  // Koan's tab drag in the sidebar (koan_tab_drag.h).
  KoanTabDrag* tab_drag() const { return tab_drag_.get(); }
  // A mouse event on its way to a view in the sidebar.
  void OnSidebarMouseEvent(ui::MouseEvent* event);

  // Zen's Space routing (koan_space_routing.h).
  KoanSpaceRouting* space_routing() const { return space_routing_.get(); }
  // Makes `tab` the one switching to `space` lands on (a routed tab, Zen's
  // lastSelectedWorkspaceTabs).
  void SetLastActiveTab(const tab_groups::TabGroupId& space,
                        tabs::TabInterface* tab);

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabChangedAt(tabs::TabInterface* tab,
                      TabChangeType change_type) override;
  void OnTabGroupChanged(const TabGroupChange& change) override;
  void OnTabGroupAdded(const tab_groups::TabGroupId& group_id) override;
  void TabGroupedStateChanged(TabStripModel* tab_strip_model,
                              std::optional<tab_groups::TabGroupId> old_group,
                              std::optional<tab_groups::TabGroupId> new_group,
                              tabs::TabInterface* tab,
                              int index) override;
  void OnTabGroupFocusChanged(
      std::optional<tab_groups::TabGroupId> new_focused_group_id,
      std::optional<tab_groups::TabGroupId> old_focused_group_id) override;

  // views::ViewObserver:
  void OnViewIsDeleting(views::View* observed_view) override;

  // views::WidgetObserver:
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override;
  void OnWidgetDestroying(views::Widget* widget) override;

 private:
  // A Space whose last tab went away; it comes back with a new tab.
  struct ClosedSpace {
    tab_groups::TabGroupId id;
    SpaceData data;
    // The Space it was in front of, if any.
    std::optional<tab_groups::TabGroupId> next;
    bool was_active = false;
  };

  void InstallViews();
  // The "+" menu's own entries (Create Space, New Split, New Tab).
  void AddDefaultCreateMenuEntries();
  // Brings the model back to "one Space shown" soon (coalesced): never from
  // inside a model notification, which can't modify the model.
  void ScheduleUpdate();
  void Update();
  // Brings back closed Spaces, puts loose (ungrouped, unpinned) tabs into a
  // Space and focuses one.
  void EnsureOneSpaceShown();
  // A session restored into this window (Restore after a crash, Koan's or
  // the bubble's) leaves the Space the window started in beside the
  // session's, named as the session's first one may be: its tabs (a URL the
  // launch was given, tabs the user opened while the bubble waited) move to
  // the restored Space shown, its new tab page closes, and it goes (Zen's
  // restore adds no Space, #554). Only that Space, and only while it is the
  // launch's (IsLaunchSpace()); other Spaces made before the restore stay.
  void MergeStartupSpaceAfterRestore();
  // Writes the Space shown and the selected tab to the window's session
  // (kShownSpaceSessionKey) when they changed.
  void StoreShownInSession();
  void OnSessionRestored(Profile* profile, int tab_count);
  // Upstream's group state a Space can't have: collapsed (its tabs hidden,
  // with no header to expand it), and a Chrome colour on a group that didn't
  // come from Koan (an extension's tabs.group, Chrome's group shortcuts): it
  // gets the default theme.
  void NormalizeSpaces();
  // Tabs reopened into a Space that is gone for good (deleted, or living in
  // another window): they join the Space shown, so a deleted Space stays
  // deleted and a group id stays in one window.
  void AdoptResurrectedSpaces();
  // For a window that opened with no Spaces while the profile has no other
  // window (a start that restored no session: startup set to the New Tab page
  // or to pages; macOS's new window after the last one closed): the Spaces
  // from prefs::kWorkspaceList, the active one taking `loose` (the window's
  // first tabs). True if it made any.
  bool RecreateStoredSpaces(const std::vector<int>& loose);
  // The tabs taken out of `space` that bring it back when it closed (its last
  // tabs were ungrouped): the indices of one loose tab, or of a whole split;
  // empty if none.
  std::vector<int> ReclaimUngroupedTabs(const tab_groups::TabGroupId& space);
  // Keeps prefs::kWorkspaceList up to date from the window the user is in.
  void StoreSpaces();
  // Drops the connection a Space has to a saved tab group (an old profile's,
  // opened from the bookmarks bar or the everything menu): no sync, no
  // Chrome "Delete group?" dialog.
  void DisconnectSavedGroups();
  // Closes upstream's tab group editor, which has nothing to edit here.
  void CloseGroupEditors();
  // Debug builds: fails loudly if upstream state leaked into the Spaces
  // (G14 of .agent/notes/upstream/tab-groups-omnibox-fullscreen.md).
  void CheckSpaces();
  // Once, when the window first has tabs: marks the new tab page it opened
  // on as Zen's empty tab (IsEmptyTab()).
  void MarkStartupEmptyTab();
  // Once, when the window first has tabs: puts back the Essential it opened
  // on.
  void KeepStartupEssential();
  void UpdateViews();
  // Remembers the order and looks of the Spaces, to restore a closed one.
  void SnapshotSpaces();
  // A Space's empty tab is in the Space's container (#318): a bookmark or a
  // dropped link can still navigate it in place. One that isn't (made before
  // its Space had its data, adopted, or the Space's container changed) is
  // replaced by a new one in the right partition, at its place and with its
  // selection.
  void MatchEmptyTabsToSpaceContainers();
  // Every other tab of a Space is in the Space's profile too (#744): one that
  // isn't, however it got there (a drop, window sync, a folder or pinned tab
  // regrouped, a tab from another window, the launch's tabs merged into a
  // restored Space), reopens in it (ReopenTabInSpaceProfile()). Not while a
  // session restore runs or tabs are dragged: once the drag is over.
  void MatchTabsToSpaceProfiles();
  // Reopens the tabs that are still there, each in its Space's profile, and
  // puts the tab in each one's place into `tabs` (a new one across real
  // profiles).
  void ReopenTabsInSpaceProfiles(std::vector<tabs::TabHandle>& tabs);
  // Of `tabs`, those a move into `space` reopens in another profile.
  std::vector<tabs::TabInterface*> TabsReopenedByMove(
      const std::vector<tabs::TabInterface*>& tabs,
      const tab_groups::TabGroupId& space) const;
  // Shows Arc's question (#756) from a task; `move` runs on its OK, if
  // `space` is still there.
  void AskBeforeProfileMove(const tab_groups::TabGroupId& space,
                            const ProfileMoveQuestion& question,
                            base::OnceClosure move,
                            views::Widget* parent = nullptr);
  // The name of the profile `profile` names: a real profile's folder with
  // kKoanRealProfiles on, else a container (empty: Default).
  std::u16string ProfileName(const std::string& profile) const;
  // Zen's container-specific Essentials (#479), in
  // koan_essentials_profiles.cc. UpdateEssentialsProfiles() works out which
  // profile's Essentials the grid shows (the active Space's) and lays the
  // grid out again at once when that changed. ShowActiveEssential(): an
  // Essential of another profile that is active (Switch to Tab, an
  // extension, a restored window's selection) shows the first Space of its
  // profile, as Zen's switchTabIfNeeded(); one hidden by a change of the
  // Space's profile or of the setting gives way to the Space's last active
  // tab.
  containers::EssentialsProfiles ComputeEssentialsProfiles() const;
  void UpdateEssentialsProfiles();
  void ShowActiveEssential();
  // The grid `space` shows (empty: the default profile's).
  std::string EssentialsGridOfSpace(const tab_groups::TabGroupId& space) const;

  tab_groups::TabGroupId NewSpaceGroup(const std::vector<int>& indices);
  // UnloadSpace() without the toast; returns how many tabs stayed loaded.
  int DiscardSpaceTabs(const tab_groups::TabGroupId& space);
  void ShowKeptLoadedToast(int kept);
  // The index at which a Space created after `after` starts.
  int InsertionIndexAfter(std::optional<tab_groups::TabGroupId> after) const;

  // Zen's switch animation: the old Space slides out, the new one in.
  void PlaySwitchAnimation(const tab_groups::TabGroupId& from,
                           const tab_groups::TabGroupId& to);
  // The views that slide when the Space changes: the header and the tabs.
  // Gives each a layer for it (dropped by DropSwitchLayers()).
  std::vector<views::View*> GetSlidingViews();
  bool CanSwipe() const;
  // Whether the sidebar shows a Space a swipe can follow at all (CanSwipe()
  // without the other Space or the closed form a switch needs: the edge
  // actions don't).
  bool CanFollowSwipe() const;
  // A swipe's first update: what it may turn into (koan_swipe_edge_actions.h).
  void BeginSwipe();
  // The window's Library, if it has one.
  KoanLibraryController* GetLibrary() const;
  bool IsLibraryOnScreenRight() const;
  void StartLibrarySwipe();
  void StartAddSpaceSwipe();
  void UpdateAddSpaceSwipe(float amount, float width);
  // Lets go of the swipe's edge action: the Library goes back to how the swipe
  // found it, the badge out (`animate`) or away.
  void CancelSwipeEdgeAction(bool animate);
  // Drags the sliding views (GetSlidingViews()) `offset` pixels from rest.
  void SetSlidingOffset(float offset);
  void OnSwipeTimeout();
  // Lets the views the swipe dragged go back to rest, on the switch
  // animation's timing (Zen's: the swipe animates back), then drops their
  // layers. Whatever ended the swipe: fingers lifted short of switching or of
  // the add-Space badge's threshold, the idle timeout, the window going
  // inactive, the Library taking the swipe over.
  void SpringBackSwipe();
  // The sliding views whose layers aren't (or won't be) at rest.
  std::vector<views::View*> GetOffsetViews() const;
  void OnSlideOutDone(SlideOutLayers* slide_out);
  // Drops the layers the animation gave the header and the tabs, and puts
  // any other sliding view back at rest at once.
  void DropSwitchLayers();

  void OnTintPrefChanged();
  void OnUserContainersChanged();
  // The theme the tabs of `space` other than `except` carry (see
  // ReadSpace()), or nullopt if none does.
  std::optional<std::string> ThemeOfTabs(
      const tab_groups::TabGroupId& space,
      const tabs::TabInterface* except) const;
  // The same for any per-Space value kept with the tabs under session data
  // key `key` (the theme, the container).
  std::optional<std::string> SessionValueOfTabs(
      const tab_groups::TabGroupId& space,
      const char* key,
      const tabs::TabInterface* except) const;
  // A swipe's travel or speed, turned round with Zen's natural-scroll
  // setting, so the Space follows the way it will switch.
  float SwipeAmount(float amount) const;
  // The profile's prefs, also for an Incognito window (koan_prefs.h).
  PrefService* GetPrefs() const;

  void OnDeleteConfirmed(const tab_groups::TabGroupId& space, bool confirmed);
  void CloseSpaceTabs(const tab_groups::TabGroupId& space,
                      uint32_t close_types);

  const raw_ptr<BrowserView> browser_view_;
  raw_ptr<KoanSpaceHeaderView> header_ = nullptr;
  raw_ptr<KoanSpaceCreationView> creation_form_ = nullptr;
  raw_ptr<KoanSpaceBarView> bar_ = nullptr;
  // The sidebar (the vertical tab strip region), with the wheel handler.
  raw_ptr<views::View> region_ = nullptr;
  std::unique_ptr<ui::EventHandler> wheel_handler_;
  std::unique_ptr<KoanTabDrag> tab_drag_;
  std::unique_ptr<KoanSpaceRouting> space_routing_;
  // Keeps a collapsed sidebar expanded while the Create form is open.
  std::unique_ptr<ExpandOnHoverLock> create_form_lock_;

  bool update_pending_ = false;
  // window.open()'s tabs in another profile than their Space's, left alone
  // until they ask for their first page (MatchTabsToSpaceProfiles()).
  std::set<tabs::TabHandle> opener_tabs_;
  // Update() is running (its own changes to the model notify the
  // observers).
  bool updating_ = false;
  // The browser view is going away: no more updates.
  bool destroying_ = false;
  // Koan is creating a group for a Space, or writing a Space's data (so the
  // group isn't foreign, the visuals are Koan's).
  bool creating_space_ = false;
  bool writing_space_ = false;
  // The active Essential while CreateBackgroundSpace() shows the Space again:
  // it stays active (GetTabToShow()).
  tabs::TabHandle keep_active_essential_;
  // Tabs taken out of a Space since the last update, and the Space each left
  // (it gets them back).
  std::map<tabs::TabHandle, tab_groups::TabGroupId> ungrouped_from_;
  // Groups created outside Koan, still to get the default theme.
  std::set<tab_groups::TabGroupId> foreign_groups_;
  // Groups added with an id they had before (tab restore, a restored
  // window, Koan's own empty Space), to check in the next update: the id of
  // a Space gone for good (AdoptResurrectedSpaces()).
  std::set<tab_groups::TabGroupId> resurrected_;
  // What prefs::kWorkspaceList last got from this window, and whether this
  // window may write it yet (not after a crash until its Spaces change: the
  // user may still restore the session).
  base::ListValue stored_spaces_;
  std::optional<base::ListValue> first_spaces_;
  bool may_store_spaces_ = true;
  // GetStoredSpaceId()'s ids.
  std::map<tab_groups::TabGroupId, std::string> stored_space_ids_;
  // Spaces in order with their data, as of the last update.
  std::vector<std::pair<tab_groups::TabGroupId, SpaceData>> spaces_snapshot_;
  std::vector<ClosedSpace> closed_spaces_;
  // Spaces being deleted (their tabs are closing).
  std::set<tab_groups::TabGroupId> deleting_;
  // A session restore is adding Spaces to this window (set by its first new
  // Space), the window's only Space from before it, and whether the restore
  // finished, so that Space is merged into the restored ones
  // (MergeStartupSpaceAfterRestore()).
  bool restore_started_ = false;
  std::optional<tab_groups::TabGroupId> pre_restore_space_;
  // Every Space the window had when the restore started: none of them is a
  // target of the merge.
  std::set<tab_groups::TabGroupId> pre_restore_spaces_;
  bool merge_startup_space_ = false;
  // The Space the window's launch made for the tabs it opened with, and
  // those tabs (a URL the launch was given, its New Tab page), until a
  // restore into the window merges it.
  std::optional<tab_groups::TabGroupId> launch_space_;
  std::vector<tabs::TabHandle> launch_tabs_;
  // What the session restored into this window showed
  // (OnSessionShownRestoring()), by place, and the window's Essentials from
  // before that restore.
  struct SessionShown {
    int space = -1;
    int tab = -1;
    int essential = -1;
  };
  std::optional<SessionShown> session_shown_;
  std::vector<tabs::TabHandle> pre_restore_essentials_;
  // The tab selected when the restore into this window started.
  tabs::TabHandle pre_restore_active_;
  // What StoreShownInSession() wrote last.
  std::string stored_shown_;
  base::CallbackListSubscription session_restored_subscription_;
  // The Space shown last, for animating and as a fallback.
  std::optional<tab_groups::TabGroupId> last_space_;
  // Whether the first update with tabs ran, and the Essential selected
  // before it.
  bool started_ = false;
  // The window's first tab while it is a fresh empty page: its startup tab.
  tabs::TabHandle startup_tab_;
  bool expect_empty_tab_ = false;
  tabs::TabHandle empty_tab_;
  bool last_removal_closed_ = false;
  tabs::TabHandle startup_essential_;
  // Each Space's last active tab (switching back restores it).
  std::map<tab_groups::TabGroupId, tabs::TabHandle> last_active_tabs_;

  base::TimeTicks last_wheel_switch_;

  // The swipe: where the Space is dragged to (koan_swipe_tracker.h), the
  // events' tracker, and the watchdog that abandons a swipe whose end never
  // came.
  SwipeDrag drag_;
  // The swipe's edge action: whether its first update came, what it may turn
  // into, what it turned into, the Library's progress as it took the swipe,
  // and the add-Space badge (kept hidden over the tab list between swipes)
  // with its progress.
  bool swipe_begun_ = false;
  SwipeEdgeActions swipe_allowed_;
  SwipeEdgeAction swipe_action_ = SwipeEdgeAction::kNone;
  float library_swipe_start_ = 0;
  raw_ptr<KoanSpaceAddSwipeView> add_space_badge_ = nullptr;
  float add_space_progress_ = 0;
  std::unique_ptr<KoanSpaceSwipe> swipe_;
  base::OneShotTimer swipe_timer_;

  // Zen's container-specific Essentials (#479): the window's grids, the
  // Space they were worked out for and whether they changed without a switch
  // (ShowActiveEssential()), and whether the grid slides with the Space (the
  // two Spaces' profiles differ; Zen's shouldAnimateEssentials) or stays.
  containers::EssentialsProfiles essentials_profiles_;
  std::optional<tab_groups::TabGroupId> essentials_space_;
  bool essentials_changed_in_place_ = false;
  bool slides_essentials_ = false;

  // The old Spaces sliding out, and the views the animation gave a layer.
  std::vector<std::unique_ptr<SlideOutLayers>> slide_outs_;
  std::vector<std::unique_ptr<views::ViewTracker>> switch_layered_views_;

  std::unique_ptr<KoanCreateMenu> create_menu_;
  std::vector<CreateMenuEntry> create_menu_entries_;
  std::unique_ptr<KoanSpaceMenu> space_menu_;
  std::unique_ptr<KoanEmojiPicker::Bubble> icon_picker_;
  std::unique_ptr<ui::SimpleMenuModel> tab_menu_submenu_;

  PrefChangeRegistrar pref_change_registrar_;
  base::RepeatingClosureList spaces_changed_callbacks_;
  // The views above, which go away with the vertical tab strip.
  base::ScopedMultiSourceObservation<views::View, views::ViewObserver>
      view_observations_{this};
  // Cancels a swipe when the window stops being key (#91).
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};

  base::WeakPtrFactory<KoanWorkspaceController> weak_factory_{this};
};

#if BUILDFLAG(IS_MAC)
// Whether the macOS menu bar's Tab > Group Selected Tab is the Option
// alternate of Group Tab (upstream's menu), or a plain item that the menu
// validation hides (a Spaces window is key). koan_workspaces_mac.mm.
void SetTabGroupMenuAlternate(bool alternate);
#endif

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_WORKSPACES_H_
