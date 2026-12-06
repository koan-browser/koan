// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/browser/koan_vertical_tabs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <utility>

#include "base/auto_reset.h"
#include "base/check.h"
#include "base/containers/span.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/uuid.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search/search.h"
#include "chrome/browser/sessions/exit_type_service.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/tab_group_sync/tab_group_sync_service_factory.h"
#include "chrome/browser/tab_list/tab_removed_reason.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabrestore.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/simple_message_box.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_delegate.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/ui_features.h"
#include "chrome/browser/ui/unload_controller.h"
#include "chrome/browser/ui/views/frame/base_tab_strip_region_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/browser_widget.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_strip_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_view.h"
#include "chrome/browser/ui/views/tabs/groups/tab_group_editor_bubble_view.h"
#include "chrome/browser/ui/views/tabs/shared/tab_strip_types.h"
#include "chrome/common/webui_url_constants.h"
#include "components/bookmarks/common/bookmark_pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/saved_tab_groups/public/tab_group_sync_service.h"
#include "components/saved_tab_groups/public/types.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/serialized_user_agent_override.h"
#include "components/tab_groups/tab_group_visual_data.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_group.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"
#include "koan/browser/containers/koan_containers.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/koan_space_title.h"
#include "koan/browser/profiles/koan_profile_migration_logic.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/vector_icons/vector_icons.h"
#include "koan/browser/ui/views/koan_bookmark_spaces.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_compact_mode.h"
#include "koan/browser/ui/views/koan_emoji_picker.h"
#include "koan/browser/ui/views/koan_essentials_profiles.h"
#include "koan/browser/ui/views/koan_folders.h"
#include "koan/browser/ui/views/koan_glance_controller.h"
#include "koan/browser/ui/views/koan_haptics.h"
#include "koan/browser/ui/views/koan_library.h"
#include "koan/browser/ui/views/koan_pinned_tabs.h"
#include "koan/browser/ui/views/koan_profile_move_question.h"
#include "koan/browser/ui/views/koan_session_data.h"
#include "koan/browser/ui/views/koan_sidebar_animation.h"
#include "koan/browser/ui/views/koan_sidebar_tabs.h"
#include "koan/browser/ui/views/koan_space_add_swipe.h"
#include "koan/browser/ui/views/koan_space_bar.h"
#include "koan/browser/ui/views/koan_space_containers.h"
#include "koan/browser/ui/views/koan_space_creation.h"
#include "koan/browser/ui/views/koan_space_header.h"
#include "koan/browser/ui/views/koan_space_menu.h"
#include "koan/browser/ui/views/koan_space_navigation.h"
#include "koan/browser/ui/views/koan_space_profile_menu.h"
#include "koan/browser/ui/views/koan_space_routes.h"
#include "koan/browser/ui/views/koan_space_routing.h"
#include "koan/browser/ui/views/koan_space_swipe.h"
#include "koan/browser/ui/views/koan_space_tunnels.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_stored_tab.h"
#include "koan/browser/ui/views/koan_swipe_input.h"
#include "koan/browser/ui/views/koan_tab_drag.h"
#include "koan/browser/ui/views/koan_tab_strip_batch.h"
#include "koan/browser/ui/views/koan_tab_unload.h"
#include "koan/browser/ui/views/koan_theme_controller.h"
#include "koan/browser/ui/views/koan_toast.h"
#include "koan/browser/ui/views/koan_vertical_tabs_policy.h"
#include "koan/browser/ui/views/koan_window_sync.h"
#include "koan/browser/ui/views/koan_zen_toasts.h"
#include "ui/actions/actions.h"
#include "ui/base/models/list_selection_model.h"
#include "ui/base/mojom/themes.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animation_observer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/compositor/layer_owner.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/compositor/scoped_layer_animation_settings.h"
#include "ui/events/event.h"
#include "ui/events/event_handler.h"
#include "ui/events/event_target.h"
#include "ui/events/event_utils.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/range/range.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/interaction/element_tracker_views.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace koan {

namespace {

// A page with nothing on it: a new tab page or about:blank.
bool IsEmptyPageUrl(const GURL& url) {
  // Parsed once: the sidebar's layout asks for every tab (#674).
  static const base::NoDestructor<GURL> new_tab_url(chrome::kChromeUINewTabURL);
  return url.is_empty() || url.IsAboutBlank() || url == *new_tab_url;
}

// Marks the tab at `index` as Zen's empty tab (kept with the session, so it
// is one again after a restart): see IsEmptyTab(). The tab strip's observers
// are told, since a tab that has loaded already (one adopted) changes nothing
// else: compact mode holds the sidebar out for it, the sidebar hides its row.
constexpr char kEmptyTabKey[] = "koan.empty_tab";
void MarkEmptyTab(TabStripModel* model, int index) {
  SetTabSessionData(model->GetWebContentsAt(index), kEmptyTabKey, "1");
  model->NotifyTabChanged(model->GetTabAtIndex(index), TabChangeType::kAll);
}

// The Space's pinned tabs, for its stored entry (StoreSpaces()), so that a
// start without a session restore brings them back (Z20).
base::ListValue StoredPinnedTabs(TabStripModel* model,
                                 const tab_groups::TabGroupId& space) {
  base::ListValue list;
  // One pass over the tabs (by index it was quadratic in them, #674).
  for (tabs::TabInterface* tab : *model) {
    if (tab->GetGroup() != space || !IsPinnedInSpace(tab)) {
      continue;
    }
    content::WebContents* contents = tab->GetContents();
    // Also while it isn't loaded (restored, unloaded or imported).
    const GURL url = contents ? CurrentTabUrl(contents) : GURL();
    if (!contents || !url.is_valid()) {
      continue;
    }
    // A folder's tabs are stored with their folder (koan.folders.list), which
    // brings them back into it.
    if (features::IsFoldersEnabled() &&
        !GetTabSessionData(contents, kFolderSessionKey).empty()) {
      continue;
    }
    list.Append(
        StoredTab(url, contents->GetTitle(), GetTabSessionData(contents))
            .ToValue());
  }
  return list;
}

// Adds a Space's stored pinned tabs at its start, unloaded, with their Koan
// session data (pinned URL, label, icon, container), as Zen restores only
// the pinned tabs when it doesn't resume the session.
void AddStoredPinnedTabs(BrowserWindowInterface* browser,
                         TabStripModel* model,
                         const tab_groups::TabGroupId& space,
                         const std::vector<StoredTab>& tabs) {
  int index = static_cast<int>(
      model->group_model()->GetTabGroup(space)->ListTabs().start());
  for (const StoredTab& tab : tabs) {
    sessions::SerializedNavigationEntry navigation;
    navigation.set_index(0);
    navigation.set_virtual_url(tab.url);
    navigation.set_title(tab.title);
    navigation.set_timestamp(base::Time::Now());
    chrome::AddRestoredTab(
        browser, base::span_from_ref(navigation), index++,
        /*selected_navigation=*/0, /*extension_app_id=*/std::string(), space,
        /*select=*/false, /*pin=*/false, base::TimeTicks(), base::Time(),
        /*storage_namespace=*/nullptr, sessions::SerializedUserAgentOverride(),
        tab.data, /*from_session_restore=*/true,
        /*is_active_browser=*/std::nullopt);
  }
}

// zen.workspaces.switch-animation-duration.
constexpr base::TimeDelta kSwitchAnimationDuration = base::Milliseconds(250);

// zen.workspaces wheel switching: one switch per 200 ms.
constexpr base::TimeDelta kWheelSwitchCooldown = base::Milliseconds(200);

// A swipe whose events stop for this long is abandoned: its end may never
// reach the sidebar (it went away, the window lost focus), which would leave
// the Space dragged aside. Fingers resting on the touchpad send nothing, so
// this is generous.
constexpr base::TimeDelta kSwipeIdleTimeout = base::Milliseconds(2000);

// The name Zen gives a Space it creates by itself.
constexpr char16_t kDefaultSpaceName[] = u"Space";

// Of `tabs`, those a reopen would cost more than their place in their page
// (koan::HoldsPageState()).
int CountTabsHoldingState(const std::vector<tabs::TabInterface*>& tabs) {
  return static_cast<int>(
      std::ranges::count_if(tabs, [](tabs::TabInterface* tab) {
        return HoldsPageState(tab->GetContents());
      }));
}

// Arc's question's last sentence when `losing` of the tabs (`one` tab, or
// more) hold what a reload loses (#744's Set Profile question).
std::u16string LosingStateText(int losing, bool one) {
  if (losing == 0) {
    return std::u16string();
  }
  return base::StrCat(
      {one ? u" It holds"
           : (losing == 1 ? u" One of them holds"
                          : base::StrCat({u" ", base::NumberToString16(losing),
                                          u" of them hold"})),
       u" something a reload loses, like text typed into a form."});
}

// Spaces' tab groups are grey: the colour doesn't show (a Space's look is
// its theme).
constexpr tab_groups::TabGroupColorId kSpaceGroupColor =
    tab_groups::TabGroupColorId::kGrey;

// Where a Space's theme is kept: with each of its tabs, in their session
// data (koan_session_data.h), so it comes back with the tabs; "{}" for the
// default theme. A tab that joins a Space takes its theme (see
// TabGroupedStateChanged()).
constexpr char kSpaceThemeSessionKey[] = "koan.space_theme";
constexpr char kDefaultThemeData[] = "{}";

// Where a Space's container is kept (#318), in the same way: a Serialize()d
// user container, "none" for none.
constexpr char kSpaceContainerSessionKey[] = "koan.space_container";
constexpr char kNoSpaceContainer[] = "none";

// Where a Space's real profile is kept (#749), in the same way: a listed
// profile's folder. A Space that uses Default has none, so its tabs' data is
// as it was before kKoanRealProfiles.
constexpr char kSpaceProfileSessionKey[] = "koan.space_profile";

// The migration of containers to profiles rewrites them in restored tabs
// (#757).
static_assert(std::string_view(kSpaceContainerSessionKey) ==
              real_profiles::migration::kTabSpaceContainerKey);
static_assert(std::string_view(kNoSpaceContainer) ==
              real_profiles::migration::kNoSpaceContainer);
static_assert(std::string_view(kSpaceProfileSessionKey) ==
              real_profiles::migration::kTabSpaceProfileKey);

// A Space's container as SpaceData has it: a valid saved user container,
// Serialize()d, or empty.
std::string NormalizeSpaceContainer(std::string_view stored) {
  const std::optional<containers::ContainerId> container =
      containers::SpaceContainerFromString(stored);
  return container ? containers::Serialize(*container) : std::string();
}

// The ids of the Spaces deleted (Delete Space) since the browser started, in
// any window: a tab reopened from one doesn't bring it back
// (AdoptResurrectedSpaces()). Group ids are unique, so one set does.
std::set<tab_groups::TabGroupId>& DeletedSpaces() {
  static base::NoDestructor<std::set<tab_groups::TabGroupId>> deleted;
  return *deleted;
}

// Agent-created Spaces go with their last tab instead of acquiring an empty
// tab. Track their ids, not their names or icons; the set is shared by windows
// so moving a whole Space doesn't change its lifetime.
std::set<tab_groups::TabGroupId>& TemporarySpaces() {
  static base::NoDestructor<std::set<tab_groups::TabGroupId>> temporary;
  return *temporary;
}

// Before the tint was per window, Koan made the Space's colour the profile's
// user colour and kept the user's own in prefs. A profile still showing that
// tint gets its own colour back, once.
void MigrateWorkspaceTint(Profile* profile) {
  PrefService* prefs = profile->GetPrefs();
  if (!prefs->HasPrefPath(prefs::kWorkspaceTintApplied)) {
    return;
  }
  const SkColor applied =
      static_cast<SkColor>(prefs->GetInteger(prefs::kWorkspaceTintApplied));
  ThemeService* theme = ThemeServiceFactory::GetForProfile(profile);
  if (theme && applied && theme->GetUserColor() == applied) {
    const SkColor saved = static_cast<SkColor>(
        prefs->GetInteger(prefs::kWorkspaceTintSavedColor));
    const auto variant = static_cast<ui::mojom::BrowserColorVariant>(
        prefs->GetInteger(prefs::kWorkspaceTintSavedVariant));
    if (saved) {
      theme->SetUserColorAndBrowserColorVariant(saved, variant);
    } else {
      theme->SetUserColor(std::nullopt);
      theme->SetBrowserColorVariant(variant);
    }
  }
  prefs->ClearPref(prefs::kWorkspaceTintApplied);
  prefs->ClearPref(prefs::kWorkspaceTintSavedColor);
  prefs->ClearPref(prefs::kWorkspaceTintSavedVariant);
}

// The Spaces of `browser`'s window, if it has them.
KoanWorkspaceController* SpacesOf(const BrowserWindowInterface* browser) {
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  KoanWorkspaceController* spaces =
      controller ? controller->workspaces() : nullptr;
  return spaces && spaces->IsEnabled() ? spaces : nullptr;
}

// Gives `to_clone`'s children (recursively) new layers and puts the old ones
// under `parent`, which keeps showing them as they were.
void RecreateChildLayers(ui::Layer* to_clone, ui::Layer* parent) {
  const std::vector<raw_ptr<ui::Layer, VectorExperimental>> children(
      to_clone->children());
  for (ui::Layer* child : children) {
    ui::LayerOwner* owner = child->owner();
    if (!owner) {
      continue;
    }
    ui::Layer* old_layer = owner->RecreateLayer().release();
    parent->Add(old_layer);
    RecreateChildLayers(owner->layer(), old_layer);
  }
}

// Recreates the layers of `root` and its subtree and returns the old ones,
// which keep showing the old content (see wm::RecreateLayers(), Aura-only).
std::unique_ptr<ui::LayerTreeOwner> RecreateLayers(ui::LayerOwner* root) {
  auto old_layers = std::make_unique<ui::LayerTreeOwner>(root->RecreateLayer());
  RecreateChildLayers(root->layer(), old_layers->root());
  return old_layers;
}

// Shows or hides the Space's tabs and the rows above them (New Tab, Clear).
void SetSpaceRowsVisible(TabStripView* tab_strip, bool visible) {
  tab_strip->unpinned_tabs_scroll_view()->SetVisible(visible);
  for (views::View* child : tab_strip->children()) {
    if (IsSidebarTabRowsView(child)) {
      child->SetVisible(visible);
    }
  }
}

// Zen's mouse wheel over the sidebar (ZenSpaceManager's toolbox "wheel"
// listener): a horizontal wheel, or a vertical one with the modifier of
// zen.workspaces.scroll-modifier-key (Ctrl by default), switches Space; on
// macOS and Linux also Zen's two-finger swipe. Runs before upstream's swipe
// controller on the same view.
class SpaceWheelHandler : public ui::EventHandler {
 public:
  explicit SpaceWheelHandler(KoanWorkspaceController* controller)
      : controller_(controller) {}

  // ui::EventHandler:
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
  // The touchpad's scrolling comes as scroll events, and its horizontal
  // swipes are KoanSpaceSwipe's (through the controller). macOS sends the
  // mouse wheel as scroll events too; only a wheel has ticks. Linux sends it
  // as wheel events (OnMouseEvent()), on Wayland and X11 alike, and turns each
  // touchpad scroll into wheel events too, taken or not (TouchpadWheels).
  void OnScrollEvent(ui::ScrollEvent* event) override {
#if BUILDFLAG(IS_MAC)
    if (event->type() == ui::EventType::kScroll && event->HasNativeEvent() &&
        !ui::GetMouseWheelTick120ths(event->native_event()).IsZero()) {
      if (!Handle(event->x_offset(), event->y_offset(), event)) {
        // A plain vertical wheel over the Space switcher scrolls it.
        ScrollStrip(event->x_offset(), event->y_offset(), /*precise=*/false,
                    event);
      }
      return;
    }
#endif
#if BUILDFLAG(IS_LINUX)
    const bool taken = TakeTouchpadScroll(event);
    if (event->type() == ui::EventType::kScroll) {
      touchpad_wheels_.OnScroll(event->time_stamp(), taken);
    }
#else
    TakeTouchpadScroll(event);
#endif
  }
#endif

  void OnMouseEvent(ui::MouseEvent* event) override {
    // A tab pressed and dragged (Koan's tab drag, koan_tab_drag.h).
    controller_->OnSidebarMouseEvent(event);
#if BUILDFLAG(IS_MAC)
    // Wheels are handled above; what comes here is touchpad scrolling,
    // which Zen leaves alone (only line scrolling switches).
#else
    // A horizontal wheel is upstream's swipe, which switches Space too
    // (through PickSpaceTab() and WrapsSpaces()); the modifier with a vertical
    // wheel is Zen's. On Linux the touchpad's scrolls come here too, as wheel
    // events made from them: never a switch.
    if (!event->IsMouseWheelEvent()) {
      return;
    }
#if BUILDFLAG(IS_LINUX)
    switch (touchpad_wheels_.Classify(event->time_stamp())) {
      case TouchpadWheels::Kind::kTakenScroll:
        // The swipe's or the switcher's: not also upstream's wheel switch,
        // nor the tab list's.
        event->SetHandled();
        event->StopPropagation();
        return;
      case TouchpadWheels::Kind::kLeftScroll:
        // The tab list's (Zen switches Space with line scrolling only).
        return;
      case TouchpadWheels::Kind::kMouseWheel:
        break;
    }
#endif
    const ui::MouseWheelEvent* wheel = event->AsMouseWheelEvent();
    const bool precise = event->flags() & ui::EF_PRECISION_SCROLLING_DELTA;
    if (!precise && controller_->IsSpaceScrollModifierDown(*event) &&
        Handle(wheel->x_offset(), wheel->y_offset(), event)) {
      return;
    }
    // Otherwise, over the Space switcher with Spaces that don't fit, the
    // touchpad or a vertical wheel scrolls it (before upstream's swipe).
    ScrollStrip(wheel->x_offset(), wheel->y_offset(), precise, event);
#endif
  }

 private:
  bool ScrollStrip(float x, float y, bool precise, ui::Event* event) {
    if (!controller_->ScrollSpaceStrip(*event, x, y, precise)) {
      return false;
    }
    event->SetHandled();
    event->StopPropagation();
    return true;
  }

#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
  // The touchpad's scroll `event` over the sidebar: the Space switcher's when
  // its Spaces don't fit (Zen's overflow-x: auto), else the swipe's if it is
  // one. Returns whether either took it.
  bool TakeTouchpadScroll(ui::ScrollEvent* event) {
    if (event->type() == ui::EventType::kScroll &&
        ScrollStrip(event->x_offset(), event->y_offset(), /*precise=*/true,
                    event)) {
      return true;
    }
    if (!controller_->OnSwipeScroll(*event)) {
      return false;
    }
    event->SetHandled();
    event->StopPropagation();
    return true;
  }
#endif

  // Zen's wheel switch; returns whether it took the event.
  bool Handle(float x, float y, ui::Event* event) {
    float delta = 0;
    if (x != 0 && y == 0) {
      delta = -x;
    } else if (y != 0 && x == 0 &&
               controller_->IsSpaceScrollModifierDown(*event)) {
      delta = -y;
    }
    if (delta == 0) {
      return false;
    }
    // Wheel down or right: the next Space (unless natural scroll is on).
    controller_->OnSpaceWheel((delta > 0) != base::i18n::IsRTL());
    event->SetHandled();
    event->StopPropagation();
    return true;
  }

  const raw_ptr<KoanWorkspaceController> controller_;
#if BUILDFLAG(IS_LINUX)
  TouchpadWheels touchpad_wheels_;
#endif
};

}  // namespace

// Keeps the old Space's layers alive while they slide out.
class SlideOutLayers : public ui::ImplicitAnimationObserver {
 public:
  using DoneCallback = base::OnceCallback<void(SlideOutLayers*)>;

  SlideOutLayers(std::unique_ptr<ui::LayerTreeOwner> layers, DoneCallback done)
      : layers_(std::move(layers)), done_(std::move(done)) {}
  // Deleting animating layers aborts their animations, which would call
  // back here.
  ~SlideOutLayers() override { StopObservingImplicitAnimations(); }

  ui::Layer* root() { return layers_->root(); }

  // ui::ImplicitAnimationObserver:
  void OnImplicitAnimationsCompleted() override {
    // Deletes this.
    std::move(done_).Run(this);
  }

 private:
  std::unique_ptr<ui::LayerTreeOwner> layers_;
  DoneCallback done_;
};

KoanWorkspaceController::CreateMenuEntry::CreateMenuEntry() = default;
KoanWorkspaceController::CreateMenuEntry::CreateMenuEntry(
    const CreateMenuEntry&) = default;
KoanWorkspaceController::CreateMenuEntry&
KoanWorkspaceController::CreateMenuEntry::operator=(const CreateMenuEntry&) =
    default;
KoanWorkspaceController::CreateMenuEntry::~CreateMenuEntry() = default;

KoanWorkspaceController::KoanWorkspaceController(BrowserView* browser_view)
    : browser_view_(browser_view),
      tab_drag_(std::make_unique<KoanTabDrag>(this, browser_view)),
      space_routing_(std::make_unique<KoanSpaceRouting>(this, browser_view)),
      swipe_(std::make_unique<KoanSpaceSwipe>(this)) {
  // A deleted profile's tabs don't restore into it (#477), in any window.
  containers::InstallUserContainerCheck();
  if (IsEnabled()) {
    // Agent control opens agents' tabs in containers, in windows like this.
    containers::InstallAgentTabOpener();
    tab_strip_model()->AddObserver(this);
    session_restored_subscription_ =
        SessionRestore::RegisterOnSessionRestoredCallback(
            base::BindRepeating(&KoanWorkspaceController::OnSessionRestored,
                                base::Unretained(this)));
  }
  AddDefaultCreateMenuEntries();
}

KoanWorkspaceController::~KoanWorkspaceController() {
  slide_outs_.clear();
}

// static
KoanWorkspaceController* KoanWorkspaceController::FromTabStrip(
    TabStripModel* tab_strip) {
  return SpacesOf(tab_strip && tab_strip->delegate()
                      ? tab_strip->delegate()->GetBrowserWindowInterface()
                      : nullptr);
}

bool KoanWorkspaceController::IsEnabled() const {
  // Like Zen, private windows have no Spaces.
  // Nor Zen's New Blank Window (koan_window_sync.h).
  return features::IsWorkspacesEnabled() &&
         !browser_view_->GetProfile()->IsOffTheRecord() &&
         !IsBlankWindow(browser_view_) &&
         base::FeatureList::IsEnabled(::features::kTabGroupsFocusing) &&
         browser_view_->GetIsNormalType() &&
         browser_view_->browser()->GetTabStripModel()->SupportsTabGroups();
}

base::WeakPtr<KoanWorkspaceController> KoanWorkspaceController::GetWeakPtr() {
  return weak_factory_.GetWeakPtr();
}

TabStripModel* KoanWorkspaceController::tab_strip_model() const {
  return browser_view_->browser()->GetTabStripModel();
}

void KoanWorkspaceController::OnAddedToWidget() {
  if (!IsEnabled()) {
#if BUILDFLAG(IS_MAC)
    // Only for the menu bar, which each window sets as it becomes key
    // (OnWidgetActivationChanged()).
    widget_observation_.Observe(browser_view_->GetWidget());
#endif
    return;
  }
  InstallViews();
  ScheduleUpdate();
  // A swipe's end may not reach a window that isn't key (#91).
  widget_observation_.Observe(browser_view_->GetWidget());
  Profile* profile = browser_view_->GetProfile()->GetOriginalProfile();
  MigrateWorkspaceTint(profile);
  // Spaces aren't saved tab groups (koan::SavesTabGroups()): the bookmarks
  // bar doesn't list Chrome's saved groups (an old profile may have some)
  // unless the user turns that on. (The pref is registered after Koan's
  // prefs, so its default changes here.)
  profile->GetPrefs()->SetDefaultPrefValue(
      bookmarks::prefs::kShowTabGroupsInBookmarkBar, base::Value(false));
  // The window takes its Space's colour from the start (upstream may have
  // given it the group's before Koan was there).
  ApplySpaceColor();
  // The tint can be switched in Koan's settings.
  pref_change_registrar_.Init(profile->GetPrefs());
  pref_change_registrar_.Add(
      prefs::kWorkspaceTint,
      base::BindRepeating(&KoanWorkspaceController::OnTintPrefChanged,
                          base::Unretained(this)));
  // Zen's container-specific Essentials, from Koan's settings (#479).
  pref_change_registrar_.Add(
      prefs::kWorkspacesSeparateEssentials,
      base::BindRepeating(&KoanWorkspaceController::ScheduleUpdate,
                          base::Unretained(this)));
  // A profile renamed, recoloured or deleted in Settings (#477).
  pref_change_registrar_.Add(
      prefs::kUserContainers,
      base::BindRepeating(&KoanWorkspaceController::OnUserContainersChanged,
                          base::Unretained(this)));
}

void KoanWorkspaceController::OnTintPrefChanged() {
  ApplySpaceColor();
}

void KoanWorkspaceController::OnUserContainersChanged() {
  // The colour lines (PaintSidebarTab()) take the new colours.
  TabStripModel* model = tab_strip_model();
  for (int i = 0; i < model->count(); ++i) {
    tabs::TabInterface* tab = model->GetTabAtIndex(i);
    const std::optional<containers::ContainerId> container =
        tab->GetContents() ? containers::ContainerOf(tab->GetContents())
                           : std::nullopt;
    if (container && container->kind == containers::ContainerKind::kUser) {
      model->NotifyTabChanged(tab, TabChangeType::kAll);
    }
  }
  // A deleted profile's Spaces are Default now: their empty tabs follow
  // (MatchEmptyTabsToSpaceContainers()), and the bar and menus redraw.
  ScheduleUpdate();
}

void KoanWorkspaceController::OnWidgetActivationChanged(views::Widget* widget,
                                                        bool active) {
#if BUILDFLAG(IS_MAC)
  // The menu bar is shared: the key window's kind decides Tab > Group
  // Selected Tab's state (SetTabGroupMenuAlternate()).
  if (active) {
    SetTabGroupMenuAlternate(/*alternate=*/!IsEnabled());
  }
#endif
  if (!IsEnabled()) {
    return;
  }
  // The window the user comes to stores its Spaces (StoreSpaces()).
  if (active) {
    stored_spaces_.clear();
    ScheduleUpdate();
  } else {
    // A swipe's end may not reach a window that isn't key.
    CancelSwipe(/*animate=*/true);
  }
}

void KoanWorkspaceController::OnWidgetDestroying(views::Widget* widget) {
  widget_observation_.Reset();
}

void KoanWorkspaceController::OnBrowserViewDestroying() {
  session_restored_subscription_ = base::CallbackListSubscription();
  destroying_ = true;
  space_routing_->OnBrowserViewDestroying();
  CancelSwipe(/*animate=*/false);
  widget_observation_.Reset();
  slide_outs_.clear();
  switch_layered_views_.clear();
  // The window is closing: the browser's animation controller is gone (the
  // lock's release would collapse the sidebar with an animation), and this
  // runs after KoanCompactModeController's teardown. Same for the menus' holds,
  // which release their locks the same way when they are destroyed below.
  ReleaseExpandOnHoverLockSoon(create_form_lock_);
  if (region_) {
    region_->RemovePreTargetHandler(wheel_handler_.get());
    region_ = nullptr;
  }
  space_menu_.reset();
  create_menu_.reset();
  icon_picker_.reset();
  tab_menu_submenu_.reset();
  view_observations_.RemoveAllObservations();
  // Its promo is one of the sidebar's views.
  tab_drag_->Reset();
  // Null the pointers first, so none dangles while the views go.
  const std::array<views::View*, 3> views = {creation_form_.get(),
                                             header_.get(), bar_.get()};
  creation_form_ = nullptr;
  header_ = nullptr;
  bar_ = nullptr;
  for (views::View* view : views) {
    if (view) {
      view->parent()->RemoveChildViewT(view);
    }
  }
  // Unconditional: removing an observer that was never added is a no-op.
  tab_strip_model()->RemoveObserver(this);
}

void KoanWorkspaceController::InstallViews() {
  if (header_) {
    return;
  }
  views::View* region = browser_view_->tab_strip_view();
  if (!region || region->GetClassName() != "VerticalTabStripRegionView") {
    return;
  }
  // The wheel switches Spaces anywhere over the sidebar, like Zen's
  // toolbox. Before upstream's swipe controller (default priority).
  if (region_ != region) {
    if (region_) {
      region_->RemovePreTargetHandler(wheel_handler_.get());
      view_observations_.RemoveObservation(region_);
    }
    region_ = region;
    view_observations_.AddObservation(region_);
    if (!wheel_handler_) {
      wheel_handler_ = std::make_unique<SpaceWheelHandler>(this);
    }
    region_->AddPreTargetHandler(wheel_handler_.get(),
                                 ui::EventTarget::Priority::kSystem);
  }
  // The header goes into the tab strip, between the pinned tabs (Essentials)
  // and the Space's tabs; TabStripViewLayout places it (see
  // PlaceSpaceHeader()).
  auto* tab_strip = views::AsViewClass<TabStripView>(
      static_cast<BaseTabStripRegionView*>(region)->GetTabStripView());
  if (!tab_strip) {
    return;
  }
  header_ =
      tab_strip->AddChildViewAt(std::make_unique<KoanSpaceHeaderView>(this), 1);
  view_observations_.AddObservation(header_);
  // The bottom bar goes at the bottom of the vertical tab strip's content area
  // (a FlexLayoutView whose new-tab container flexes to fill the space, so
  // anything appended after it sits at the bottom of the sidebar).
  if (views::View* column = GetSidebarContentColumn(browser_view_)) {
    bar_ = column->AddChildView(std::make_unique<KoanSpaceBarView>(this));
    // The Library's button, in the room Zen keeps on the bar's leading side.
    bar_->SetLeadingButton(CreateLibraryButton(browser_view_));
    view_observations_.AddObservation(bar_);
  }
}

void KoanWorkspaceController::OnSidebarMouseEvent(ui::MouseEvent* event) {
  if (region_ && !destroying_ && IsEnabled()) {
    tab_drag_->OnRegionMouseEvent(region_, event);
  }
}

void KoanWorkspaceController::SetLastActiveTab(
    const tab_groups::TabGroupId& space,
    tabs::TabInterface* tab) {
  last_active_tabs_[space] = tab->GetHandle();
}

bool KoanWorkspaceController::RunGroupCommand(int command_id) {
  switch (command_id) {
    // ⌘⌃P "New tab group": Zen's Create Space form.
    case IDC_CREATE_NEW_TAB_GROUP:
      ShowCreateForm();
      return true;
    // ⌘⌃W "Close group": Delete Space, which asks first (Zen's).
    case IDC_CLOSE_TAB_GROUP:
      if (std::optional<tab_groups::TabGroupId> active = GetActiveSpace()) {
        DeleteSpace(*active);
      }
      return true;
    // ⌘⌃X / ⌘⌃Z: the next or previous Space.
    case IDC_FOCUS_NEXT_TAB_GROUP:
      Navigate(/*forward=*/true);
      return true;
    case IDC_FOCUS_PREV_TAB_GROUP:
      Navigate(/*forward=*/false);
      return true;
    // ⌘⌃C "New tab in group": a new tab is always in the Space, so Koan's new
    // tab (the URL bar, as ⌘T).
    case IDC_ADD_NEW_TAB_TO_GROUP:
    case IDC_ADD_NEW_TAB_RECENT_GROUP:
      chrome::ExecuteCommand(browser_view_->browser(), IDC_NEW_TAB);
      return true;
    // Tab > Group Tab (and its ⌥ alternate), "Group ungrouped tabs": a tab is
    // always in a Space; "Move To" moves it to another.
    case IDC_WINDOW_GROUP_TAB:
    case IDC_GROUP_TARGET_TAB:
    case IDC_GROUP_UNGROUPED_TABS:
      return true;
    default:
      return false;
  }
}

// Spaces.

std::pair<std::u16string, std::u16string> KoanWorkspaceController::SplitTitle(
    const std::u16string& raw_title) {
  return SplitSpaceTitle(raw_title);
}

std::u16string KoanWorkspaceController::JoinTitle(const std::u16string& icon,
                                                  const std::u16string& name) {
  return JoinSpaceTitle(icon, name);
}

std::vector<KoanWorkspaceController::SpaceInfo>
KoanWorkspaceController::GetSpaces() const {
  TabStripModel* model = tab_strip_model();
  if (!IsEnabled() || !model->group_model()) {
    return {};
  }
  std::vector<tab_groups::TabGroupId> groups =
      model->group_model()->ListTabGroups();
  // Upstream's ephemeral groups (e.g. a focused tab's temporary group)
  // aren't Spaces.
  std::erase_if(groups, [model](const tab_groups::TabGroupId& id) {
    return model->IsEphemeralTabGroup(id);
  });
  // In tab strip order: each group's first index, from one pass over the
  // tabs (TabGroup::ListTabs() walks the group's tabs: per group and per
  // comparison that was quadratic in them, #674).
  std::map<tab_groups::TabGroupId, int> starts;
  int index = 0;
  for (const tabs::TabInterface* tab : *model) {
    if (const std::optional<tab_groups::TabGroupId> group = tab->GetGroup()) {
      starts.try_emplace(*group, index);
    }
    ++index;
  }
  std::ranges::sort(groups, {}, [&starts](const tab_groups::TabGroupId& id) {
    const auto it = starts.find(id);
    return it == starts.end() ? 0 : it->second;
  });
  std::vector<SpaceInfo> spaces;
  for (const tab_groups::TabGroupId& id : groups) {
    spaces.push_back(*GetSpace(id));
  }
  return spaces;
}

std::optional<tab_groups::TabGroupId> KoanWorkspaceController::GetActiveSpace()
    const {
  return tab_strip_model()->GetFocusedGroup();
}

std::optional<KoanWorkspaceController::SpaceInfo>
KoanWorkspaceController::GetSpace(const tab_groups::TabGroupId& space) const {
  std::optional<SpaceData> data = ReadSpace(space);
  if (!data) {
    return std::nullopt;
  }
  return SpaceInfo{.id = space,
                   .name = data->name.empty() ? kDefaultSpaceName : data->name,
                   .icon = data->icon,
                   .theme = data->theme,
                   .container = data->container,
                   .profile = data->profile,
                   .active = GetActiveSpace() == space};
}

std::string KoanWorkspaceController::GetStoredSpaceId(
    const tab_groups::TabGroupId& space) {
  auto [it, inserted] = stored_space_ids_.try_emplace(space);
  if (inserted) {
    it->second = base::Uuid::GenerateRandomV4().AsLowercaseString();
  }
  return it->second;
}

base::CallbackListSubscription
KoanWorkspaceController::AddSpacesChangedCallback(
    base::RepeatingClosure callback) {
  return spaces_changed_callbacks_.Add(std::move(callback));
}

void KoanWorkspaceController::SwitchTo(const tab_groups::TabGroupId& space) {
  TabStripModel* model = tab_strip_model();
  if (!GetSpace(space) || model->GetFocusedGroup() == space) {
    return;
  }
  // Upstream activates the Space's last active tab (PickSpaceTab()).
  model->EnterFocusMode(space);
}

bool KoanWorkspaceController::SwitchToNumber(int number) {
  const std::vector<SpaceInfo> spaces = GetSpaces();
  if (number < 1 || number > static_cast<int>(spaces.size())) {
    return false;
  }
  SwitchTo(spaces[number - 1].id);
  return true;
}

tabs::TabInterface* KoanWorkspaceController::GetLastActiveTab(
    const tab_groups::TabGroupId& space) {
  TabStripModel* model = tab_strip_model();
  auto it = last_active_tabs_.find(space);
  tabs::TabInterface* last =
      it == last_active_tabs_.end() ? nullptr : it->second.Get();
  if (last && last->GetGroup() == space &&
      model->GetIndexOfTab(last) != TabStripModel::kNoTab) {
    return last;
  }
  // (It moved to another Space or window.)
  last = nullptr;
  // Not left since the window opened: the tab shown last (session restore
  // keeps when each tab was).
  if (!model->group_model() || !model->group_model()->ContainsTabGroup(space)) {
    return nullptr;
  }
  const gfx::Range range = model->group_model()->GetTabGroup(space)->ListTabs();
  for (size_t i = range.start(); i < range.end(); ++i) {
    tabs::TabInterface* tab = model->GetTabAtIndex(static_cast<int>(i));
    content::WebContents* contents = tab->GetContents();
    if (!last || contents->GetLastActiveTime() >
                     last->GetContents()->GetLastActiveTime()) {
      last = tab;
    }
  }
  return last;
}

tabs::TabInterface* KoanWorkspaceController::GetTabToShow(
    const tab_groups::TabGroupId& space) {
  tabs::TabInterface* essential = keep_active_essential_.Get();
  if (essential && essential == tab_strip_model()->GetActiveTab()) {
    return essential;
  }
  return GetLastActiveTab(space);
}

void KoanWorkspaceController::Cycle(bool forward) {
  const std::vector<SpaceInfo> spaces = GetSpaces();
  if (spaces.size() < 2) {
    return;
  }
  auto it = std::ranges::find(spaces, true, &SpaceInfo::active);
  const size_t index =
      it == spaces.end() ? 0 : static_cast<size_t>(it - spaces.begin());
  const size_t next = forward ? (index + 1) % spaces.size()
                              : (index + spaces.size() - 1) % spaces.size();
  SwitchTo(spaces[next].id);
}

bool KoanWorkspaceController::Navigate(bool forward) {
  const std::vector<SpaceInfo> spaces = GetSpaces();
  auto it = std::ranges::find(spaces, true, &SpaceInfo::active);
  const size_t index =
      it == spaces.end() ? 0 : static_cast<size_t>(it - spaces.begin());
  const std::optional<size_t> next =
      NextSpaceIndex(index, spaces.size(), forward, WrapsAround());
  if (!next) {
    return false;
  }
  SwitchTo(spaces[*next].id);
  return true;
}

bool KoanWorkspaceController::WrapsAround() const {
  return GetPrefs()->GetBoolean(prefs::kWorkspacesWrapAround);
}

bool KoanWorkspaceController::IsSpaceScrollModifierDown(
    const ui::Event& event) const {
  return koan::IsSpaceScrollModifierDown(
      GetPrefs()->GetString(prefs::kWorkspacesScrollModifierKey),
      event.IsControlDown(), event.IsAltDown(), event.IsShiftDown(),
      event.IsCommandDown());
}

float KoanWorkspaceController::SwipeAmount(float amount) const {
  return GetPrefs()->GetBoolean(prefs::kWorkspacesNaturalScroll) ? -amount
                                                                 : amount;
}

PrefService* KoanWorkspaceController::GetPrefs() const {
  return browser_view_->GetProfile()->GetOriginalProfile()->GetPrefs();
}

void KoanWorkspaceController::CreateSpace(const std::u16string& name,
                                          const std::u16string& icon,
                                          const SpaceTheme& theme,
                                          const std::string& container,
                                          const std::string& profile) {
  // Zen's new Space shows its empty state: the empty tab, with no row.
  tabs::TabInterface* tab =
      EnsureEmptyTab(browser_view_->browser(), std::nullopt,
                     InsertionIndexAfter(GetActiveSpace()),
                     /*foreground=*/false);
  if (!tab) {
    return;
  }
  CreateSpaceFromTabs({tab_strip_model()->GetIndexOfTab(tab)},
                      {.name = name,
                       .icon = icon,
                       .theme = theme,
                       .container = container,
                       .profile = profile});
  // Its empty tab, made before the Space had its container, moves into it
  // now, not with the next update: a tab opened or a link dropped on the
  // empty tab in between would load in another partition (#543).
  MatchEmptyTabsToSpaceContainers();
}

tab_groups::TabGroupId KoanWorkspaceController::CreateSpaceFromTabs(
    const std::vector<int>& indices,
    const SpaceData& data) {
  TabStripModel* model = tab_strip_model();
  // Zen puts a new Space right after the active one. (Creating a group
  // leaves focus mode, so remember which one that is.)
  const std::optional<tab_groups::TabGroupId> active = GetActiveSpace();
  const tabs::TabHandle tab = model->GetTabAtIndex(indices.back())->GetHandle();
  const tab_groups::TabGroupId space = NewSpaceGroup(indices);
  SpaceData stored = data;
  if (stored.name.empty()) {
    stored.name = kDefaultSpaceName;
  }
  WriteSpace(space, stored);
  // The tabs were in the active Space, or a new one opened there, and
  // grouping them may have moved them past the next one.
  if (active && GetSpace(*active)) {
    const int after_active = InsertionIndexAfter(active);
    if (static_cast<int>(
            model->group_model()->GetTabGroup(space)->ListTabs().start()) !=
        after_active) {
      model->MoveGroupTo(space, after_active);
    }
  }
  last_active_tabs_[space] = tab;
  SwitchTo(space);
  return space;
}

tab_groups::TabGroupId KoanWorkspaceController::CreateBackgroundSpace(
    int index,
    const SpaceData& data) {
  TabStripModel* model = tab_strip_model();
  // Making a group leaves focus mode (upstream's AddToNewGroup()), and the
  // next update would show the last Space on its own tab: with an Essential
  // active, a tab of that Space instead of the Essential (#691). The Space
  // shown and the active tab stay as they were, now, so no update sees the
  // window without a Space. (The callers' tab is a background one; were it
  // the active tab, the update would show its new Space, as before.)
  const std::optional<tab_groups::TabGroupId> shown =
      model->active_index() != index ? model->GetFocusedGroup() : std::nullopt;
  tabs::TabInterface* active = model->GetActiveTab();
  const tabs::TabHandle essential =
      active && active->IsPinned() ? active->GetHandle() : tabs::TabHandle();
  const tab_groups::TabGroupId space = NewSpaceGroup({index});
  WriteSpace(space, data);
  if (shown && GetSpace(*shown)) {
    // Upstream selects one of the Space's tabs when the active tab isn't in
    // it: an active Essential is the one it picks (PickSpaceTab()), so it is
    // never left, not even for a moment (its fullscreen, its page's
    // visibility).
    base::AutoReset<tabs::TabHandle> keep(&keep_active_essential_, essential);
    SwitchTo(*shown);
  }
  return space;
}

tab_groups::TabGroupId KoanWorkspaceController::CreateTemporaryBackgroundSpace(
    int index,
    const SpaceData& data) {
  const tab_groups::TabGroupId space = CreateBackgroundSpace(index, data);
  TemporarySpaces().insert(space);
  return space;
}

tab_groups::TabGroupId KoanWorkspaceController::NewSpaceGroup(
    const std::vector<int>& indices) {
  // (Not a foreign group, see OnTabGroupAdded().)
  base::AutoReset<bool> creating(&creating_space_, true);
  return tab_strip_model()->AddToNewGroup(indices);
}

int KoanWorkspaceController::InsertionIndexAfter(
    std::optional<tab_groups::TabGroupId> after) const {
  TabStripModel* model = tab_strip_model();
  if (after && model->group_model()->ContainsTabGroup(*after)) {
    return static_cast<int>(
        model->group_model()->GetTabGroup(*after)->ListTabs().end());
  }
  return model->count();
}

std::optional<KoanWorkspaceController::SpaceData>
KoanWorkspaceController::ReadSpace(const tab_groups::TabGroupId& space) const {
  TabGroupModel* groups = tab_strip_model()->group_model();
  if (!groups || !groups->ContainsTabGroup(space)) {
    return std::nullopt;
  }
  const tab_groups::TabGroupVisualData* visuals =
      groups->GetTabGroup(space)->visual_data();
  auto [icon, name] = SplitTitle(visuals->title());
  std::string theme =
      ThemeOfTabs(space, /*except=*/nullptr).value_or(kDefaultThemeData);
  return SpaceData{
      .name = std::move(name),
      .icon = std::move(icon),
      .theme = SpaceTheme{.stored = theme == kDefaultThemeData ? std::string()
                                                               : theme},
      .container = SpaceContainerIfListed(
          browser_view_->GetProfile(),
          SessionValueOfTabs(space, kSpaceContainerSessionKey,
                             /*except=*/nullptr)
              .value_or(std::string())),
      .profile = real_profiles::SpaceProfileIfListed(
          SessionValueOfTabs(space, kSpaceProfileSessionKey,
                             /*except=*/nullptr)
              .value_or(std::string()))};
}

std::optional<std::string> KoanWorkspaceController::ThemeOfTabs(
    const tab_groups::TabGroupId& space,
    const tabs::TabInterface* except) const {
  return SessionValueOfTabs(space, kSpaceThemeSessionKey, except);
}

std::optional<std::string> KoanWorkspaceController::SessionValueOfTabs(
    const tab_groups::TabGroupId& space,
    const char* key,
    const tabs::TabInterface* except) const {
  TabStripModel* model = tab_strip_model();
  TabGroupModel* groups = model->group_model();
  if (!groups || !groups->ContainsTabGroup(space)) {
    return std::nullopt;
  }
  const gfx::Range range = groups->GetTabGroup(space)->ListTabs();
  for (size_t index = range.start(); index < range.end(); ++index) {
    tabs::TabInterface* tab = model->GetTabAtIndex(static_cast<int>(index));
    if (tab == except || !tab->GetContents()) {
      continue;
    }
    std::string data = GetTabSessionData(tab->GetContents(), key);
    if (!data.empty()) {
      return data;
    }
  }
  return std::nullopt;
}

void KoanWorkspaceController::WriteSpace(const tab_groups::TabGroupId& space,
                                         const SpaceData& data) {
  TabGroupModel* groups = tab_strip_model()->group_model();
  if (!groups || !groups->ContainsTabGroup(space)) {
    return;
  }
  base::AutoReset<bool> writing(&writing_space_, true);
  const std::string theme =
      data.theme.is_default() ? kDefaultThemeData : data.theme.stored;
  const std::string normalized = NormalizeSpaceContainer(data.container);
  const std::string container =
      normalized.empty() ? kNoSpaceContainer : normalized;
  const std::string profile = real_profiles::SpaceProfileIfListed(data.profile);
  TabStripModel* model = tab_strip_model();
  const gfx::Range range = groups->GetTabGroup(space)->ListTabs();
  bool container_changed = false;
  for (size_t index = range.start(); index < range.end(); ++index) {
    tabs::TabInterface* tab = model->GetTabAtIndex(static_cast<int>(index));
    content::WebContents* contents = tab->GetContents();
    if (!contents) {
      continue;
    }
    if (GetTabSessionData(contents, kSpaceThemeSessionKey) != theme) {
      SetTabSessionData(contents, kSpaceThemeSessionKey, theme);
    }
    if (GetTabSessionData(contents, kSpaceProfileSessionKey) != profile) {
      SetTabSessionData(contents, kSpaceProfileSessionKey, profile);
    }
    const std::string old_container =
        GetTabSessionData(contents, kSpaceContainerSessionKey);
    if (old_container == container) {
      continue;
    }
    SetTabSessionData(contents, kSpaceContainerSessionKey, container);
    if (NormalizeSpaceContainer(old_container) != normalized) {
      // Its container line (PaintSidebarTab()) compares with the Space's.
      model->NotifyTabChanged(tab, TabChangeType::kAll);
      container_changed = true;
    }
  }
  // A Space is never collapsed (NormalizeSpaces()). After its tabs have its
  // profile: a new Space's tabGroups.onCreated is sent here, to its
  // profile's extensions (koan_profile_extension_tabs.h, #796).
  tab_strip_model()->ChangeTabGroupVisuals(
      space, tab_groups::TabGroupVisualData(JoinTitle(data.icon, data.name),
                                            kSpaceGroupColor,
                                            /*is_collapsed=*/false));
  // The Space's empty tab moves into the new container.
  if (container_changed) {
    ScheduleUpdate();
  }
}

void KoanWorkspaceController::RenameSpace(const tab_groups::TabGroupId& space,
                                          const std::u16string& name) {
  std::optional<SpaceData> data = ReadSpace(space);
  std::u16string trimmed;
  base::TrimWhitespace(name, base::TRIM_ALL, &trimmed);
  // Zen ignores an empty name.
  if (!data || trimmed.empty() || trimmed == data->name) {
    return;
  }
  // Routes name their Space: they follow it (Zen's keep its id).
  PrefService* prefs =
      browser_view_->GetProfile()->GetOriginalProfile()->GetPrefs();
  std::vector<SpaceRoute> routes =
      ParseSpaceRoutes(prefs->GetList(prefs::kSpaceRoutes));
  if (RenameSpaceInRoutes(routes, data->name, trimmed)) {
    prefs->SetList(prefs::kSpaceRoutes, SpaceRoutesToValue(routes));
  }
  if (prefs->GetString(prefs::kSpaceRoutingExternalDefault) ==
      base::UTF16ToUTF8(data->name)) {
    prefs->SetString(prefs::kSpaceRoutingExternalDefault,
                     base::UTF16ToUTF8(trimmed));
  }
  data->name = trimmed;
  WriteSpace(space, *data);
  // Zen's toast when a rename in the header finishes.
  if (KoanBrowserViewController* controller =
          KoanBrowserViewController::From(browser_view_)) {
    controller->toast()->Show(kWorkspaceRenamedToast);
  }
}

void KoanWorkspaceController::SetSpaceIcon(const tab_groups::TabGroupId& space,
                                           const std::u16string& icon) {
  std::optional<SpaceData> data = ReadSpace(space);
  if (!data) {
    return;
  }
  // A Space without a name shows (and keeps) Zen's default one.
  if (data->name.empty()) {
    data->name = kDefaultSpaceName;
  }
  data->icon = icon;
  WriteSpace(space, *data);
}

std::string KoanWorkspaceController::GetSpaceContainer(
    const tab_groups::TabGroupId& space) const {
  std::optional<SpaceData> data = ReadSpace(space);
  return data ? data->container : std::string();
}

void KoanWorkspaceController::SetSpaceContainer(
    const tab_groups::TabGroupId& space,
    const std::string& container,
    SpaceTabs tabs) {
  std::optional<SpaceData> data = ReadSpace(space);
  if (!data) {
    return;
  }
  // A Space without a name shows (and keeps) Zen's default one.
  if (data->name.empty()) {
    data->name = kDefaultSpaceName;
  }
  data->container = NormalizeSpaceContainer(container);
  WriteSpace(space, *data);
  // Its empty tab follows now, as in CreateSpace().
  MatchEmptyTabsToSpaceContainers();
  if (tabs == SpaceTabs::kKeep) {
    return;
  }
  // And its other tabs (#744). By handle: each reopen replaces the tab's
  // WebContents, not the tab.
  std::vector<tabs::TabHandle> handles;
  for (tabs::TabInterface* tab : *tab_strip_model()) {
    if (tab->GetGroup() == space) {
      handles.push_back(tab->GetHandle());
    }
  }
  ReopenTabsInSpaceProfiles(handles);
}

void KoanWorkspaceController::ChangeSpaceProfile(
    const tab_groups::TabGroupId& space,
    const std::string& profile) {
  const std::optional<SpaceInfo> info = GetSpace(space);
  if (!info) {
    return;
  }
  base::OnceClosure set = base::BindOnce(
      [](base::WeakPtr<KoanWorkspaceController> controller,
         tab_groups::TabGroupId space, std::string profile) {
        if (!controller) {
          return;
        }
        if (real_profiles::IsEnabled()) {
          controller->SetSpaceProfile(space, profile);
        } else {
          controller->SetSpaceContainer(space, profile);
        }
      },
      weak_factory_.GetWeakPtr(), space, profile);
  const std::vector<tabs::TabInterface*> reopened =
      TabsReopenedBySetProfile(space, profile);
  if (reopened.empty() ||
      !GetPrefs()->GetBoolean(prefs::kAskBeforeProfileMove)) {
    // After the menu has gone: the reopen inserts and deletes tabs.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(FROM_HERE,
                                                             std::move(set));
    return;
  }
  const bool one = reopened.size() == 1;
  AskBeforeProfileMove(
      space,
      {.title = u"Change Profile?",
       .text = base::StrCat(
           {ProfileName(profile), u" is a different profile, so ",
            one ? u"the tab in "
                : base::StrCat({u"the ",
                                base::NumberToString16(
                                    static_cast<int>(reopened.size())),
                                u" tabs in "}),
            info->name,
            one ? u" reopens there and you might get logged out or lose your "
                  u"progress in it."
                : u" reopen there and you might get logged out or lose your "
                  u"progress in them.",
            LosingStateText(CountTabsHoldingState(reopened), one)}),
       .ok = u"Change Profile"},
      std::move(set));
}

std::vector<tabs::TabInterface*>
KoanWorkspaceController::TabsReopenedBySetProfile(
    const tab_groups::TabGroupId& space,
    const std::string& profile) const {
  // Where the Space's tabs will be: with real profiles, the profile picked
  // (the window's until it is loaded, as ProfileForSpaceTab() has it), and
  // no container (SetSpaceProfile() takes the Space out of its own); else
  // the window's profile and the container picked.
  Profile* target = browser_view_->GetProfile();
  std::string container;
  if (real_profiles::IsEnabled()) {
    const std::string dir = real_profiles::SpaceProfileIfListed(profile);
    if (Profile* loaded =
            dir.empty() ? nullptr : real_profiles::GetLoadedProfile(dir)) {
      target = loaded;
    }
  } else {
    container = NormalizeSpaceContainer(profile);
  }
  std::vector<tabs::TabInterface*> reopened;
  for (tabs::TabInterface* tab : *tab_strip_model()) {
    if (tab->GetGroup() == space && !IsEmptyTab(tab) &&
        koan::MustReopenInSpaceProfile(tab, target, container)) {
      reopened.push_back(tab);
    }
  }
  return reopened;
}

int KoanWorkspaceController::CountTabsLosingState(
    const tab_groups::TabGroupId& space,
    const std::string& profile) const {
  return CountTabsHoldingState(TabsReopenedBySetProfile(space, profile));
}

tabs::TabInterface* KoanWorkspaceController::ReopenTabInSpaceProfile(
    tabs::TabInterface* tab) {
  const std::optional<tab_groups::TabGroupId> space =
      tab ? tab->GetGroup() : std::nullopt;
  if (!space || !IsEnabled() || IsEmptyTab(tab)) {
    return nullptr;
  }
  const tabs::TabHandle old_tab = tab->GetHandle();
  tabs::TabInterface* reopened =
      koan::ReopenInSpaceProfile(tab, GetSpaceContainer(*space));
  // Across real profiles a new tab takes its place (#756): it is the Space's
  // last active one if the old tab was.
  if (reopened && reopened->GetHandle() != old_tab) {
    for (auto& [id, handle] : last_active_tabs_) {
      if (handle == old_tab) {
        handle = reopened->GetHandle();
      }
    }
  }
  return reopened;
}

void KoanWorkspaceController::ReopenTabsInSpaceProfiles(
    std::vector<tabs::TabHandle>& tabs) {
  // The sidebar lays out once, after the last tab.
  const ScopedTabStripBatch batch(tabs.size());
  for (tabs::TabHandle& handle : tabs) {
    if (tabs::TabInterface* reopened = ReopenTabInSpaceProfile(handle.Get())) {
      handle = reopened->GetHandle();
    }
  }
}

bool KoanWorkspaceController::AsksBeforeMove(
    const std::vector<tabs::TabInterface*>& tabs,
    const tab_groups::TabGroupId& space) const {
  return GetPrefs()->GetBoolean(prefs::kAskBeforeProfileMove) &&
         !TabsReopenedByMove(tabs, space).empty();
}

std::vector<tabs::TabInterface*> KoanWorkspaceController::TabsReopenedByMove(
    const std::vector<tabs::TabInterface*>& tabs,
    const tab_groups::TabGroupId& space) const {
  std::vector<tabs::TabInterface*> reopened;
  if (!GetSpace(space)) {
    return reopened;
  }
  const std::string container = GetSpaceContainer(space);
  for (tabs::TabInterface* tab : tabs) {
    // (Essentials and the Space's empty tab don't move; a tab in the Space
    // already stays.)
    if (!tab || tab->IsPinned() || IsEmptyTab(tab) ||
        (tab->GetGroup() == space &&
         tab->GetBrowserWindowInterface() == browser_view_->browser())) {
      continue;
    }
    if (koan::MustReopenInSpaceProfile(
            tab,
            koan::ProfileForSpaceTab(browser_view_->browser(), space,
                                     tab->GetContents()->GetVisibleURL()),
            container)) {
      reopened.push_back(tab);
    }
  }
  return reopened;
}

void KoanWorkspaceController::ConfirmMoveToSpace(
    const std::vector<tabs::TabInterface*>& tabs,
    const tab_groups::TabGroupId& space,
    base::OnceClosure move,
    views::Widget* parent) {
  const std::vector<tabs::TabInterface*> reopened =
      TabsReopenedByMove(tabs, space);
  const std::optional<SpaceInfo> info = GetSpace(space);
  if (reopened.empty() || !info ||
      !GetPrefs()->GetBoolean(prefs::kAskBeforeProfileMove)) {
    std::move(move).Run();
    return;
  }
  const bool one = reopened.size() == 1;
  const std::u16string count =
      base::NumberToString16(static_cast<int>(reopened.size()));
  // Arc's text: "… is using a different Profile, so you might get logged
  // out or lose your progress in …".
  AskBeforeProfileMove(
      space,
      {.title = one ? base::StrCat({u"Move Tab to ", info->name, u"?"})
                    : base::StrCat(
                          {u"Move ", count, u" Tabs to ", info->name, u"?"}),
       .text = base::StrCat(
           {info->name, u" uses a different profile (",
            ProfileName(real_profiles::IsEnabled() ? info->profile
                                                   : info->container),
            one ? u"), so the tab reopens there and you might get logged out "
                  u"or lose your progress in it."
                : u"), so the tabs reopen there and you might get logged out "
                  u"or lose your progress in them.",
            LosingStateText(CountTabsHoldingState(reopened), one)}),
       .ok = u"Move"},
      std::move(move), parent);
}

void KoanWorkspaceController::AskBeforeProfileMove(
    const tab_groups::TabGroupId& space,
    const ProfileMoveQuestion& question,
    base::OnceClosure move,
    views::Widget* parent) {
  if (!parent) {
    parent = browser_view_->GetWidget();
  }
  if (!parent) {
    return;
  }
  // From a task: a menu's or a tab drag's callbacks may be on the stack.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<KoanWorkspaceController> controller,
             base::WeakPtr<views::Widget> parent, tab_groups::TabGroupId space,
             ProfileMoveQuestion question, base::OnceClosure move) {
            if (!controller || controller->destroying_ ||
                !controller->GetSpace(space) || !parent || parent->IsClosed()) {
              return;
            }
            ShowProfileMoveQuestion(
                parent->GetNativeWindow(), controller->GetPrefs(), question,
                base::BindOnce(
                    [](base::WeakPtr<KoanWorkspaceController> controller,
                       tab_groups::TabGroupId space, base::OnceClosure move,
                       bool ok) {
                      if (ok && controller && !controller->destroying_ &&
                          controller->GetSpace(space)) {
                        std::move(move).Run();
                      }
                    },
                    controller, space, std::move(move)));
          },
          weak_factory_.GetWeakPtr(), parent->GetWeakPtr(), space, question,
          std::move(move)));
}

std::u16string KoanWorkspaceController::ProfileName(
    const std::string& profile) const {
  return real_profiles::IsEnabled()
             ? RealSpaceProfileName(
                   real_profiles::SpaceProfileIfListed(profile))
             : SpaceProfileName(browser_view_->GetProfile(),
                                NormalizeSpaceContainer(profile));
}

std::string KoanWorkspaceController::GetSpaceProfile(
    const tab_groups::TabGroupId& space) const {
  std::optional<SpaceData> data = ReadSpace(space);
  return data ? data->profile : std::string();
}

void KoanWorkspaceController::SetSpaceProfile(
    const tab_groups::TabGroupId& space,
    const std::string& profile,
    SpaceTabs tabs) {
  std::optional<SpaceData> data = ReadSpace(space);
  if (!data) {
    return;
  }
  if (data->name.empty()) {
    data->name = kDefaultSpaceName;
  }
  data->profile = real_profiles::SpaceProfileIfListed(profile);
  // A profile in place of a container (#757 moves the others).
  const bool had_container = !data->container.empty();
  data->container.clear();
  WriteSpace(space, *data);
  if (had_container) {
    MatchEmptyTabsToSpaceContainers();
  }
  if (tabs == SpaceTabs::kKeep) {
    return;
  }
  // Its other tabs reopen in the profile (#756): new tabs, by handle.
  std::vector<tabs::TabHandle> handles;
  for (tabs::TabInterface* tab : *tab_strip_model()) {
    if (tab->GetGroup() == space) {
      handles.push_back(tab->GetHandle());
    }
  }
  ReopenTabsInSpaceProfiles(handles);
}

KoanWorkspaceController::SpaceTheme KoanWorkspaceController::GetSpaceTheme(
    const tab_groups::TabGroupId& space) const {
  std::optional<SpaceData> data = ReadSpace(space);
  return data ? data->theme : SpaceTheme();
}

void KoanWorkspaceController::SetSpaceTheme(const tab_groups::TabGroupId& space,
                                            const SpaceTheme& theme) {
  std::optional<SpaceData> data = ReadSpace(space);
  if (!data) {
    return;
  }
  data->theme = theme;
  WriteSpace(space, *data);
}

void KoanWorkspaceController::UnloadSpace(const tab_groups::TabGroupId& space) {
  ShowKeptLoadedToast(DiscardSpaceTabs(space));
}

int KoanWorkspaceController::DiscardSpaceTabs(
    const tab_groups::TabGroupId& space) {
  TabStripModel* model = tab_strip_model();
  // Handles: discarding swaps a tab's WebContents.
  std::vector<tabs::TabHandle> handles;
  for (tabs::TabInterface* tab : *model) {
    if (tab->GetGroup() == space) {
      handles.push_back(tab->GetHandle());
    }
  }
  // The sidebar lays out once, after the last tab (#674).
  const ScopedTabStripBatch batch(handles.size());
  int kept = 0;
  for (const tabs::TabHandle& handle : handles) {
    tabs::TabInterface* tab = handle.Get();
    if (!tab) {
      continue;
    }
    content::WebContents* contents = tab->GetContents();
    // Like Zen, skip tabs that aren't loaded.
    if (IsTabUnloaded(contents)) {
      continue;
    }
    // The tabs on screen (the active one and its split view partner), and
    // tabs Memory Saver keeps (sound, capture, form input, ...).
    if (model->selection_model().IsSelected(tab) || IsTabInUse(contents)) {
      ++kept;
      continue;
    }
    UnloadTab(contents);
  }
  return kept;
}

void KoanWorkspaceController::UnloadAllOtherSpaces(
    const tab_groups::TabGroupId& space) {
  // One layout for all of them (each Space's batch counts its own tabs).
  const ScopedTabStripBatch batch(
      static_cast<size_t>(tab_strip_model()->count()));
  int kept = 0;
  for (const SpaceInfo& other : GetSpaces()) {
    if (other.id != space) {
      kept += DiscardSpaceTabs(other.id);
    }
  }
  ShowKeptLoadedToast(kept);
}

bool KoanWorkspaceController::CanDeleteSpace() const {
  return GetSpaces().size() > 1;
}

void KoanWorkspaceController::DeleteSpace(const tab_groups::TabGroupId& space) {
  std::optional<SpaceInfo> info = GetSpace(space);
  if (!info || !CanDeleteSpace()) {
    return;
  }
  chrome::ShowQuestionMessageBoxAsync(
      browser_view_->GetWidget()->GetNativeWindow(), u"Delete Space?",
      base::StrCat({u"Are you sure you want to delete ", info->name,
                    u"? This action cannot be undone."}),
      base::BindOnce(
          [](base::WeakPtr<KoanWorkspaceController> controller,
             tab_groups::TabGroupId space, chrome::MessageBoxResult result) {
            if (controller) {
              controller->OnDeleteConfirmed(
                  space, result == chrome::MESSAGE_BOX_RESULT_YES);
            }
          },
          weak_factory_.GetWeakPtr(), space));
}

void KoanWorkspaceController::OnDeleteConfirmed(
    const tab_groups::TabGroupId& space,
    bool confirmed) {
  if (confirmed) {
    if (GetSpace(space) && CanDeleteSpace()) {
      // Zen's bookmarks of the Space go back to no Space.
      KoanBookmarkSpaces::OnSpaceDeleted(browser_view_, space);
    }
    CloseSpaceTabs(space, TabCloseTypes::CLOSE_USER_GESTURE);
  }
}

void KoanWorkspaceController::DeleteSpaceForSync(
    const tab_groups::TabGroupId& space) {
  CloseSpaceTabs(space, TabCloseTypes::CLOSE_NONE);
}

void KoanWorkspaceController::CloseSpaceTabs(
    const tab_groups::TabGroupId& space,
    uint32_t close_types) {
  if (!GetSpace(space) || !CanDeleteSpace()) {
    return;
  }
  TabStripModel* model = tab_strip_model();
  if (GetActiveSpace() == space) {
    Cycle(/*forward=*/false);
  }
  deleting_.insert(space);
  last_active_tabs_.erase(space);
  // By handle, last first, as before; found in one pass (by index that was
  // quadratic in the tabs, #674).
  std::vector<tabs::TabHandle> handles;
  for (tabs::TabInterface* tab : *model) {
    if (tab->GetGroup() == space) {
      handles.push_back(tab->GetHandle());
    }
  }
  // The sidebar lays out once, after the last tab.
  const ScopedTabStripBatch batch(handles.size());
  for (auto it = handles.rbegin(); it != handles.rend(); ++it) {
    tabs::TabInterface* tab = it->Get();
    const int index = tab ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
    if (index != TabStripModel::kNoTab) {
      model->CloseWebContentsAt(index, close_types);
    }
  }
}

void KoanWorkspaceController::MoveSpace(const tab_groups::TabGroupId& space,
                                        int to) {
  TabStripModel* model = tab_strip_model();
  std::vector<tab_groups::TabGroupId> others;
  for (const SpaceInfo& info : GetSpaces()) {
    if (info.id != space) {
      others.push_back(info.id);
    }
  }
  if (!GetSpace(space) || others.empty() || to < 0) {
    return;
  }
  const auto range_of = [model](const tab_groups::TabGroupId& id) {
    return model->group_model()->GetTabGroup(id)->ListTabs();
  };
  const gfx::Range moved = range_of(space);
  // TabStripModel::MoveGroupTo() takes where the group's first tab ends up,
  // counted without the group's own tabs.
  const auto without_moved = [&moved](int index) {
    return index > static_cast<int>(moved.start())
               ? index - static_cast<int>(moved.length())
               : index;
  };
  const int index =
      to < static_cast<int>(others.size())
          ? without_moved(static_cast<int>(range_of(others[to]).start()))
          : without_moved(static_cast<int>(range_of(others.back()).end()));
  model->MoveGroupTo(space, index);
}

void KoanWorkspaceController::MoveTabsToSpace(
    const std::vector<tabs::TabInterface*>& tabs,
    const tab_groups::TabGroupId& space,
    ReopenTabs reopen) {
  TabStripModel* model = tab_strip_model();
  if (tabs.empty() || !GetSpace(space)) {
    return;
  }
  std::vector<tabs::TabHandle> handles;
  for (tabs::TabInterface* tab : tabs) {
    handles.push_back(tab->GetHandle());
  }
  std::vector<int> indices;
  for (const tabs::TabHandle& handle : handles) {
    // Essentials belong to no Space.
    if (tabs::TabInterface* tab = handle.Get(); tab && !tab->IsPinned()) {
      indices.push_back(model->GetIndexOfTab(tab));
    }
  }
  if (indices.empty()) {
    return;
  }
  std::ranges::sort(indices);
  model->AddToExistingGroup(indices, space, /*add_to_end=*/true);
  // (A tab pinned to its Space stays pinned, among the new Space's pinned
  // tabs: KoanPinnedTabController sees it change group.)
  // In the Space's profile (#744): reopened in place before it shows, or
  // after a drop by the update the move scheduled
  // (MatchTabsToSpaceProfiles(), which waits for the drag to end).
  if (reopen == ReopenTabs::kNow) {
    ReopenTabsInSpaceProfiles(handles);
  }
  // Zen shows the Space on the last moved tab. Activated first, so the
  // Space's remembered tab never shows (and loads, if it was unloaded).
  if (tabs::TabInterface* last = handles.back().Get();
      last && last->GetGroup() == space) {
    model->ActivateTabAt(model->GetIndexOfTab(last));
  }
  SwitchTo(space);
}

void KoanWorkspaceController::MoveDraggedTabsToSpace(
    const std::vector<tabs::TabInterface*>& tabs,
    const tab_groups::TabGroupId& space) {
  std::vector<tabs::TabHandle> handles;
  for (tabs::TabInterface* tab : tabs) {
    handles.push_back(tab->GetHandle());
  }
  MoveTabsToSpace(tabs, space, ReopenTabs::kSoon);
  // MoveTabsToSpace() shows the Space on one tab, which selects only it.
  TabStripModel* model = tab_strip_model();
  tabs::TabInterface* active = model->GetActiveTab();
  if (!active || active->GetGroup() != space) {
    return;
  }
  ui::ListSelectionModel selection;
  for (const tabs::TabHandle& handle : handles) {
    // (Essentials stay out of Spaces, and out of a drag of Space tabs.)
    if (tabs::TabInterface* tab = handle.Get();
        tab && tab->GetGroup() == space) {
      selection.AddIndexToSelection(
          static_cast<size_t>(model->GetIndexOfTab(tab)));
    }
  }
  const size_t active_index = static_cast<size_t>(model->GetIndexOfTab(active));
  selection.AddIndexToSelection(active_index);
  selection.set_active(active_index);
  selection.set_anchor(active_index);
  model->SetSelectionFromModel(std::move(selection));
}

void KoanWorkspaceController::ShowKeptLoadedToast(int kept) {
  KoanBrowserViewController* controller =
      KoanBrowserViewController::From(browser_view_);
  if (kept == 0 || !controller) {
    return;
  }
  // Zen unloads without a word; Koan says why some tabs are still loaded.
  controller->toast()->Show(
      kept == 1 ? u"1 tab in use stayed loaded"
                : base::StrCat({base::NumberToString16(kept),
                                u" tabs in use stayed loaded"}));
}

// Zen's UI.

void KoanWorkspaceController::ShowCreateForm() {
  if (creation_form_ || !header_) {
    return;
  }
  auto* tab_strip = views::AsViewClass<TabStripView>(header_->parent());
  // A collapsed sidebar (icons only, or compact mode's hidden one) has no
  // room for the form: keep it expanded, over the page, while it's open.
  auto* state =
      tabs::VerticalTabStripStateController::From(browser_view_->browser());
  if (state && state->IsCollapsed()) {
    create_form_lock_ = TakeSidebarExpandedLock(browser_view_);
  }
  creation_form_ = tab_strip->AddChildViewAt(
      std::make_unique<KoanSpaceCreationView>(this), 2);
  view_observations_.AddObservation(creation_form_);
  // The form takes the place of the Space (header, tab rows and tabs), like
  // Zen's.
  SetSpaceRowsVisible(tab_strip, false);
  tab_strip->InvalidateLayout();
  creation_form_->FocusName();
}

void KoanWorkspaceController::CloseCreateForm() {
  if (!creation_form_) {
    return;
  }
  auto* tab_strip = views::AsViewClass<TabStripView>(creation_form_->parent());
  KoanSpaceCreationView* form = creation_form_.get();
  creation_form_ = nullptr;
  tab_strip->RemoveChildViewT(form);
  SetSpaceRowsVisible(tab_strip, true);
  tab_strip->InvalidateLayout();
  create_form_lock_.reset();
}

bool KoanWorkspaceController::IsCreateFormOpen() const {
  return creation_form_ != nullptr;
}

void KoanWorkspaceController::KeepTabMenuSubmenu(
    std::unique_ptr<ui::SimpleMenuModel> submenu) {
  tab_menu_submenu_ = std::move(submenu);
}

void KoanWorkspaceController::AddCreateMenuEntry(CreateMenuEntry entry) {
  create_menu_entries_.push_back(std::move(entry));
}

void KoanWorkspaceController::AddDefaultCreateMenuEntries() {
  // The browser view outlives this controller.
  BrowserWindowInterface* browser = browser_view_->browser();
  CreateMenuEntry create_space;
  create_space.label = u"Create Space";
  create_space.icon = &kKoanPlusIcon;
  create_space.run = base::BindRepeating(
      &KoanWorkspaceController::ShowCreateForm, base::Unretained(this));
  AddCreateMenuEntry(std::move(create_space));
  // (Folders add "Create Folder" after it: KoanFolderController.)
  const auto command = [&](std::u16string label, const gfx::VectorIcon& icon,
                           int id) {
    CreateMenuEntry entry;
    entry.label = std::move(label);
    entry.icon = &icon;
    entry.section = CreateMenuEntry::Section::kTabs;
    entry.is_enabled = base::BindRepeating(
        [](BrowserWindowInterface* browser, int id) {
          return chrome::IsCommandEnabled(browser, id);
        },
        base::Unretained(browser), id);
    entry.run =
        base::BindRepeating([](BrowserWindowInterface* browser,
                               int id) { chrome::ExecuteCommand(browser, id); },
                            base::Unretained(browser), id);
    AddCreateMenuEntry(std::move(entry));
  };
  command(u"New Split", kSplitSceneIcon, IDC_NEW_SPLIT_TAB);
  command(u"New Tab", kAddIcon, IDC_NEW_TAB);
}

void KoanWorkspaceController::ShowCreateMenu(views::View* anchor) {
  create_menu_ = std::make_unique<KoanCreateMenu>(this);
  create_menu_->RunMenuAt(anchor);
}

void KoanWorkspaceController::ShowSpaceMenu(
    std::optional<tab_groups::TabGroupId> space,
    views::View* anchor,
    const gfx::Point& screen_point) {
  if (!space && !GetActiveSpace()) {
    return;
  }
  space_menu_ = std::make_unique<KoanSpaceMenu>(this, space);
  space_menu_->RunMenuAt(anchor, screen_point);
}

void KoanWorkspaceController::StartRename() {
  if (header_) {
    header_->StartRename();
  }
}

void KoanWorkspaceController::ShowIconPicker(
    const tab_groups::TabGroupId& space,
    views::View* anchor) {
  std::optional<SpaceInfo> info = GetSpace(space);
  if (!info || !anchor) {
    return;
  }
  icon_picker_ = KoanEmojiPicker::Show(
      anchor, /*allow_none=*/!info->icon.empty(), /*close_on_pick=*/false,
      base::BindRepeating(&KoanWorkspaceController::SetSpaceIcon,
                          weak_factory_.GetWeakPtr(), space));
}

void KoanWorkspaceController::EditSpaceTheme(
    const tab_groups::TabGroupId& space) {
  if (!GetSpace(space) || !CanEditSpaceTheme()) {
    return;
  }
  KoanBrowserViewController::From(browser_view_)
      ->theme()
      ->ShowThemePicker(space);
}

void KoanWorkspaceController::EditNewSpaceTheme(
    const SpaceTheme& theme,
    base::OnceCallback<void(const SpaceTheme&)> on_done) {
  if (!CanEditSpaceTheme()) {
    return;
  }
  KoanBrowserViewController::From(browser_view_)
      ->theme()
      ->ShowThemePickerForNewSpace(
          theme.stored,
          base::BindOnce(
              [](base::OnceCallback<void(const SpaceTheme&)> on_done,
                 std::string stored) {
                std::move(on_done).Run(SpaceTheme{.stored = std::move(stored)});
              },
              std::move(on_done)));
}

bool KoanWorkspaceController::CanEditSpaceTheme() const {
  const KoanBrowserViewController* controller =
      KoanBrowserViewController::From(browser_view_);
  return controller && controller->theme()->IsEnabled();
}

void KoanWorkspaceController::ShowIconPickerForActiveSpace() {
  const std::optional<tab_groups::TabGroupId> active = GetActiveSpace();
  if (active && header_ && header_->GetVisible()) {
    ShowIconPicker(*active, header_);
  }
}

void KoanWorkspaceController::EditActiveSpaceTheme() {
  const std::optional<tab_groups::TabGroupId> active = GetActiveSpace();
  if (active && header_ && header_->GetVisible()) {
    EditSpaceTheme(*active);
  }
}

void KoanWorkspaceController::OnSpaceWheel(bool forward) {
  const base::TimeTicks now = base::TimeTicks::Now();
  if (now - last_wheel_switch_ >= kWheelSwitchCooldown) {
    last_wheel_switch_ = now;
    Navigate(forward !=
             GetPrefs()->GetBoolean(prefs::kWorkspacesNaturalScroll));
  }
}

// Keeping one Space shown.

void KoanWorkspaceController::ScheduleUpdate() {
  if (update_pending_) {
    return;
  }
  update_pending_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&KoanWorkspaceController::Update,
                                weak_factory_.GetWeakPtr()));
}

void KoanWorkspaceController::Update() {
  update_pending_ = false;
  base::AutoReset<bool> updating(&updating_, true);
  if (!IsEnabled() || destroying_) {
    ungrouped_from_.clear();
    return;
  }
  // The views go away with the vertical tab strip (switching to horizontal
  // tabs) and come back with it.
  InstallViews();
  MarkStartupEmptyTab();
  EnsureOneSpaceShown();
  MatchEmptyTabsToSpaceContainers();
  MatchTabsToSpaceProfiles();
  DisconnectSavedGroups();
  KeepStartupEssential();
  UpdateEssentialsProfiles();
  ShowActiveEssential();
  SnapshotSpaces();
  StoreSpaces();
  StoreShownInSession();
  CloseGroupEditors();
  // Also where upstream set the group's colour without asking Koan (the
  // horizontal tab strip's controller has no hook).
  ApplySpaceColor();
  UpdateViews();
  spaces_changed_callbacks_.Notify();
  CheckSpaces();
}

void KoanWorkspaceController::MarkStartupEmptyTab() {
  // Zen swaps the new tab page a window opens on for its empty tab
  // (ZenSpaceManager.handleInitialTab(), selectStartPage()): a new window,
  // the first launch, a start on the New Tab page. Not a restored tab, nor
  // the user's own new tab later (startup_tab_ is only the window's first).
  tabs::TabInterface* tab =
      std::exchange(startup_tab_, tabs::TabHandle()).Get();
  TabStripModel* model = tab_strip_model();
  const int index = tab ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
  if (!started_ && index != TabStripModel::kNoTab && !tab->IsPinned() &&
      IsEmptyPageUrl(tab->GetContents()->GetVisibleURL())) {
    MarkEmptyTab(model, index);
  }
}

void KoanWorkspaceController::KeepStartupEssential() {
  TabStripModel* model = tab_strip_model();
  if (started_ || model->empty()) {
    return;
  }
  started_ = true;
  // Like Zen when a window opens: an Essential that was selected stays
  // selected, although showing a Space (session restore's, or the one
  // above) selected one of its tabs.
  tabs::TabInterface* essential =
      std::exchange(startup_essential_, tabs::TabHandle()).Get();
  if (essential && essential->IsPinned() &&
      model->GetActiveTab() != essential) {
    model->ActivateTabAt(model->GetIndexOfTab(essential));
  }
}

void KoanWorkspaceController::OnSessionRestored(Profile* profile,
                                                int tab_count) {
  if (profile == browser_view_->GetProfile()) {
    // Its tabs are back: their profiles' unused session data can go.
    DeleteStaleProfileSessionData();
  }
  if (restore_started_ && profile == browser_view_->GetProfile()) {
    restore_started_ = false;
    merge_startup_space_ = pre_restore_space_.has_value();
    if (!merge_startup_space_) {
      session_shown_.reset();
      pre_restore_essentials_.clear();
      pre_restore_active_ = tabs::TabHandle();
    }
    ScheduleUpdate();
  }
}

bool KoanWorkspaceController::IsLaunchSpace(
    const tab_groups::TabGroupId& space) const {
  const std::optional<SpaceInfo> info = GetSpace(space);
  if (!info || info->name != kDefaultSpaceName || !info->icon.empty() ||
      !info->theme.is_default() || !info->container.empty()) {
    return false;
  }
  // The user's own pinned tabs stay in their Space.
  TabStripModel* model = tab_strip_model();
  const gfx::Range tabs = model->group_model()->GetTabGroup(space)->ListTabs();
  for (size_t i = tabs.start(); i < tabs.end(); ++i) {
    if (IsPinnedInSpace(model->GetTabAtIndex(static_cast<int>(i)))) {
      return false;
    }
  }
  return true;
}

void KoanWorkspaceController::MergeStartupSpaceAfterRestore() {
  const std::optional<tab_groups::TabGroupId> space =
      std::exchange(pre_restore_space_, std::nullopt);
  const std::set<tab_groups::TabGroupId> before =
      std::exchange(pre_restore_spaces_, {});
  const std::vector<tabs::TabHandle> launch_tabs =
      std::exchange(launch_tabs_, {});
  launch_space_.reset();
  const std::optional<SessionShown> session =
      std::exchange(session_shown_, std::nullopt);
  const std::vector<tabs::TabHandle> essentials_before =
      std::exchange(pre_restore_essentials_, {});
  const tabs::TabHandle active_before =
      std::exchange(pre_restore_active_, tabs::TabHandle());
  // Gone: the restore replaced its one New Tab page, and selected the
  // session's tab itself (upstream does only in a window it restores into
  // empty).
  if (!space || !GetSpace(*space)) {
    return;
  }
  // The restored Spaces, in the session's order.
  std::vector<tab_groups::TabGroupId> restored;
  for (const SpaceInfo& info : GetSpaces()) {
    if (info.id != *space && !before.contains(info.id)) {
      restored.push_back(info.id);
    }
  }
  if (restored.empty()) {
    return;
  }
  TabStripModel* model = tab_strip_model();
  // The Space the session showed (its place in the session), else the
  // restored Space shown, else the first one. Never a Space from before the
  // restore: one the user made while the crash bubble waited stays as it is.
  std::optional<tab_groups::TabGroupId> target;
  if (session && session->space >= 0 &&
      session->space < static_cast<int>(restored.size())) {
    target = restored[session->space];
  } else if (const std::optional<tab_groups::TabGroupId> active =
                 GetActiveSpace();
             active && std::ranges::contains(restored, *active)) {
    target = active;
  } else {
    target = restored.front();
  }
  // The session's selected tab: in that Space, or one of its Essentials
  // (pinned tabs the window didn't have before the restore).
  tabs::TabInterface* session_tab = nullptr;
  if (session && session->essential >= 0) {
    int essential = 0;
    for (int i = 0; i < model->count() && model->IsTabPinned(i); ++i) {
      tabs::TabInterface* tab = model->GetTabAtIndex(i);
      if (std::ranges::contains(essentials_before, tab->GetHandle())) {
        continue;
      }
      if (essential++ == session->essential) {
        session_tab = tab;
        break;
      }
    }
  } else if (session && session->tab >= 0) {
    const gfx::Range tabs =
        model->group_model()->GetTabGroup(*target)->ListTabs();
    if (session->tab < static_cast<int>(tabs.length())) {
      session_tab =
          model->GetTabAtIndex(static_cast<int>(tabs.start()) + session->tab);
    }
  }
  // The tab the launch showed (a URL it was given): the one selected when
  // the restore started, if it was in the launch's Space. (The restore can
  // take focus away from that Space without selecting another tab, so
  // neither the Space shown now nor its remembered tab says.) Else the
  // Space's remembered tab. Not a tab the user opened while the crash
  // bubble waited.
  tabs::TabInterface* launch_tab = active_before.Get();
  if (!launch_tab || launch_tab->GetGroup() != space) {
    launch_tab = nullptr;
    if (auto it = last_active_tabs_.find(*space);
        it != last_active_tabs_.end()) {
      launch_tab = it->second.Get();
    }
  }
  if (launch_tab &&
      !std::ranges::contains(launch_tabs, launch_tab->GetHandle())) {
    launch_tab = nullptr;
  }
  // A new tab page the launch opened on, with nothing to go back to, closes
  // (the restore replaces it, as upstream's does when it is the window's
  // only tab); every other tab moves. Only while the Space is the launch's.
  std::vector<tabs::TabHandle> to_move;
  std::vector<tabs::TabHandle> to_close;
  if (IsLaunchSpace(*space)) {
    const gfx::Range tabs =
        model->group_model()->GetTabGroup(*space)->ListTabs();
    for (size_t i = tabs.start(); i < tabs.end(); ++i) {
      tabs::TabInterface* tab = model->GetTabAtIndex(static_cast<int>(i));
      content::WebContents* contents = tab->GetContents();
      const bool empty =
          (contents->GetURL() == chrome::ChromeUINewTabURLAsGURL() ||
           search::IsInstantNTP(contents)) &&
          !contents->GetController().CanGoBack();
      (empty ? to_close : to_move).push_back(tab->GetHandle());
    }
    deleting_.insert(*space);
    last_active_tabs_.erase(*space);
  }
  // The session comes back as it was: the Space it showed is shown, not the
  // one the user was on while the bubble waited.
  if (GetActiveSpace() != target) {
    SwitchTo(*target);
  }
  std::vector<int> indices;
  for (const tabs::TabHandle& handle : to_move) {
    if (tabs::TabInterface* tab = handle.Get()) {
      indices.push_back(model->GetIndexOfTab(tab));
    }
  }
  std::ranges::sort(indices);
  if (!indices.empty()) {
    model->AddToExistingGroup(indices, *target, /*add_to_end=*/true);
  }
  for (const tabs::TabHandle& handle : to_close) {
    if (tabs::TabInterface* tab = handle.Get()) {
      model->CloseWebContentsAt(model->GetIndexOfTab(tab),
                                TabCloseTypes::CLOSE_USER_GESTURE);
    }
  }
  // A launch URL's tab is selected in its new Space, as a start that
  // restores the session shows the URLs it was given; else the session's
  // selected tab (an Essential stays selected in a shown Space).
  tabs::TabInterface* select =
      launch_tab && std::ranges::contains(to_move, launch_tab->GetHandle())
          ? launch_tab
          : session_tab;
  const int index =
      select ? model->GetIndexOfTab(select) : TabStripModel::kNoTab;
  if (index != TabStripModel::kNoTab) {
    model->ActivateTabAt(index);
  }
}

void KoanWorkspaceController::OnSessionShownRestoring(const std::string& data) {
  session_shown_.reset();
  pre_restore_essentials_.clear();
  TabStripModel* model = tab_strip_model();
  // Only a session restored into this window as it is: upstream selects the
  // session's tab and Space itself in a window it creates.
  if (model->empty()) {
    return;
  }
  if (tabs::TabInterface* active = model->GetActiveTab()) {
    pre_restore_active_ = active->GetHandle();
  }
  const std::optional<base::Value> value =
      base::JSONReader::Read(data, base::JSON_PARSE_RFC);
  const base::DictValue* dict = value ? value->GetIfDict() : nullptr;
  const std::optional<int> space = dict ? dict->FindInt("space") : std::nullopt;
  if (!space) {
    return;
  }
  session_shown_ =
      SessionShown{.space = *space,
                   .tab = dict->FindInt("tab").value_or(-1),
                   .essential = dict->FindInt("essential").value_or(-1)};
  for (int i = 0; i < model->count() && model->IsTabPinned(i); ++i) {
    pre_restore_essentials_.push_back(model->GetTabAtIndex(i)->GetHandle());
  }
}

void KoanWorkspaceController::StoreShownInSession() {
  TabStripModel* model = tab_strip_model();
  // Not while a restore is bringing this window's tabs (the session's copy
  // is still to be read), nor a window going away.
  if (restore_started_ || merge_startup_space_ || model->empty() ||
      model->closing_all() || browser_view_->browser()->IsDeleteScheduled() ||
      SessionRestore::IsRestoring(browser_view_->GetProfile())) {
    return;
  }
  tabs::TabInterface* active = model->GetActiveTab();
  const std::optional<tab_groups::TabGroupId> shown = GetActiveSpace();
  if (!active || !shown) {
    return;
  }
  const std::vector<SpaceInfo> spaces = GetSpaces();
  const auto it = std::ranges::find(spaces, *shown, &SpaceInfo::id);
  if (it == spaces.end()) {
    return;
  }
  base::DictValue dict;
  dict.Set("space", static_cast<int>(it - spaces.begin()));
  const int index = model->GetIndexOfTab(active);
  if (active->IsPinned()) {
    // Essentials come first in the tab strip.
    dict.Set("essential", index);
  } else if (active->GetGroup() == shown) {
    dict.Set(
        "tab",
        index -
            static_cast<int>(
                model->group_model()->GetTabGroup(*shown)->ListTabs().start()));
  }
  std::string data = base::WriteJson(dict).value_or(std::string());
  if (data == stored_shown_) {
    return;
  }
  stored_shown_ = data;
  SetWindowSessionData(browser_view_->browser(), kShownSpaceSessionKey,
                       std::move(data));
}

void KoanWorkspaceController::EnsureOneSpaceShown() {
  TabStripModel* model = tab_strip_model();
  // The last tab closed and the window stays: the empty tab arrives soon, in
  // the Space that closed with it.
  if (model->empty() && expect_empty_tab_ && !model->closing_all()) {
    return;
  }
  if (model->empty() || model->closing_all() ||
      browser_view_->browser()->IsDeleteScheduled()) {
    expect_empty_tab_ = false;
    closed_spaces_.clear();
    ungrouped_from_.clear();
    return;
  }
  expect_empty_tab_ = false;
  // A Space whose tabs didn't all close (a page's "Leave site?" was
  // cancelled, which clears its close gesture) stays a normal Space.
  std::erase_if(deleting_, [model](const tab_groups::TabGroupId& id) {
    if (!model->group_model()->ContainsTabGroup(id)) {
      return false;
    }
    for (const tabs::TabInterface* tab : *model) {
      if (tab->GetGroup() == id &&
          tab->GetContents()->GetClosedByUserGesture()) {
        return false;
      }
    }
    return true;
  });
  AdoptResurrectedSpaces();
  NormalizeSpaces();

  // A Space whose last tab closed comes back with a new tab: Zen keeps
  // empty Spaces.
  for (const ClosedSpace& closed : std::exchange(closed_spaces_, {})) {
    if (model->group_model()->ContainsTabGroup(closed.id)) {
      continue;
    }
    int index = model->count();
    if (closed.next && model->group_model()->ContainsTabGroup(*closed.next)) {
      index = static_cast<int>(
          model->group_model()->GetTabGroup(*closed.next)->ListTabs().start());
    }
    // Its last tabs were only taken out of it (chrome.tabs.ungroup()): they
    // bring it back, as no new tab is needed. Else Zen's empty tab: an empty
    // page already there (the window's fallback tab, which upstream adds when
    // a Space with every tab closes, or the one added when the window's last
    // tab closed) becomes the Space's tab, not a second one; else a new tab.
    std::vector<int> indices = ReclaimUngroupedTabs(closed.id);
    if (indices.empty()) {
      // The tab KeepWindowOnLastTabClosed() added, exactly; else an empty
      // page already there (the window's fallback tab, which upstream adds
      // when a Space with every tab closes).
      int new_index = TabStripModel::kNoTab;
      if (tabs::TabInterface* adopted = empty_tab_.Get()) {
        new_index = model->GetIndexOfTab(adopted);
        if (new_index != TabStripModel::kNoTab &&
            (model->IsTabPinned(new_index) ||
             model->GetTabGroupForTab(new_index))) {
          new_index = TabStripModel::kNoTab;
        }
      }
      if (new_index == TabStripModel::kNoTab && !empty_tab_.Get()) {
        int i = 0;
        for (const tabs::TabInterface* tab : *model) {
          if (!tab->IsPinned() && !tab->GetGroup() &&
              IsEmptyPageUrl(tab->GetContents()->GetVisibleURL())) {
            new_index = i;
            break;
          }
          ++i;
        }
      }
      empty_tab_ = tabs::TabHandle();
      if (new_index != TabStripModel::kNoTab) {
        const int target =
            std::min(index > new_index ? index - 1 : index, model->count() - 1);
        if (target != new_index) {
          model->MoveWebContentsAt(new_index, target,
                                   /*select_after_move=*/false);
          new_index = target;
        }
        MarkEmptyTab(model, new_index);
      } else {
        tabs::TabInterface* tab =
            EnsureEmptyTab(browser_view_->browser(), std::nullopt, index,
                           /*foreground=*/false);
        if (!tab) {
          continue;
        }
        new_index = model->GetIndexOfTab(tab);
      }
      indices = {new_index};
    }
    // Same id, so whatever refers to the Space still does.
    model->AddToGroupForRestore(indices, closed.id);
    WriteSpace(closed.id, closed.data);
    // Zen shows the empty tab only when nothing else is left to show: with
    // Essentials the window keeps what it shows (zen.workspaces.open-new-tab-
    // if-last-unpinned-tab-is-closed is off by default), the Essential that
    // closing selected, and the emptied Space stays the one shown. That has
    // to happen here: left to the end of this function, SwitchTo() would
    // select the Space's only tab, the empty tab.
    if (closed.was_active && !model->GetFocusedGroup()) {
      tabs::TabInterface* active_tab = model->GetActiveTab();
      const bool on_essential = active_tab && active_tab->IsPinned();
      const bool has_essentials = model->IndexOfFirstNonPinnedTab() > 0;
      if (on_essential || !has_essentials) {
        SwitchTo(closed.id);
        // Entering the Space selected its tab; an Essential may stay
        // selected in a shown Space (IsTabValidInFocusedGroup()).
        if (on_essential) {
          model->ActivateTabAt(model->GetIndexOfTab(active_tab));
        }
      }
    }
  }

  // The handed-over empty tab was for the loop above (or not needed: the last
  // tab was loose); a later emptied Space must not adopt it.
  empty_tab_ = tabs::TabHandle();

  // Loose tabs (dragged in from another window, unpinned, from an older
  // Koan) join the active Space, or a new one.
  std::vector<int> loose;
  int tab_index = 0;
  for (const tabs::TabInterface* tab : *model) {
    if (!tab->IsPinned() && !tab->GetGroup()) {
      loose.push_back(tab_index);
    }
    ++tab_index;
  }
  std::vector<SpaceInfo> spaces = GetSpaces();
  if (spaces.empty() && loose.empty()) {
    // Only Essentials: the window still has a Space, with its empty tab.
    if (tabs::TabInterface* tab =
            EnsureEmptyTab(browser_view_->browser(), std::nullopt,
                           model->count(), /*foreground=*/false)) {
      loose.push_back(model->GetIndexOfTab(tab));
    }
  }
  // A window that opened with no Spaces (none restored) while the profile has
  // no other: it takes the stored ones.
  if (!started_ && spaces.empty() && RecreateStoredSpaces(loose)) {
    loose.clear();
    spaces = GetSpaces();
  }
  if (!loose.empty()) {
    std::optional<tab_groups::TabGroupId> target = model->GetFocusedGroup();
    if (!target && last_space_ && GetSpace(*last_space_)) {
      target = last_space_;
    }
    if (!target && !spaces.empty()) {
      target = spaces.front().id;
    }
    // A tab taken out of its Space (chrome.tabs.ungroup(), upstream's group
    // commands) goes back to that Space; the others to `target`. By handle:
    // each move shifts the indices.
    std::map<std::optional<tab_groups::TabGroupId>,
             std::vector<tabs::TabHandle>>
        by_space;
    for (int index : loose) {
      tabs::TabInterface* tab = model->GetTabAtIndex(index);
      auto it = ungrouped_from_.find(tab->GetHandle());
      std::optional<tab_groups::TabGroupId> space = target;
      if (it != ungrouped_from_.end() && GetSpace(it->second)) {
        space = it->second;
      }
      by_space[space].push_back(tab->GetHandle());
    }
    for (const auto& [space, handles] : by_space) {
      std::vector<int> indices;
      for (const tabs::TabHandle& handle : handles) {
        if (tabs::TabInterface* tab = handle.Get()) {
          indices.push_back(model->GetIndexOfTab(tab));
        }
      }
      std::ranges::sort(indices);
      if (indices.empty()) {
        continue;
      }
      if (space) {
        model->AddToExistingGroup(indices, *space, /*add_to_end=*/true);
      } else {
        const tab_groups::TabGroupId id = NewSpaceGroup(indices);
        WriteSpace(id, {.name = kDefaultSpaceName});
        // The window's first Space, made for the tabs it opened with (no
        // stored Spaces; a window a restore makes has its tabs in Spaces): a
        // restore into the window merges it (MergeStartupSpaceAfterRestore()).
        // Also while that restore runs already: Koan's after a crash is
        // posted from the launch's first tab, and may start before this.
        if (!started_) {
          launch_space_ = id;
          launch_tabs_ = handles;
        }
      }
    }
    spaces = GetSpaces();
  }
  ungrouped_from_.clear();
  if (std::exchange(merge_startup_space_, false)) {
    MergeStartupSpaceAfterRestore();
    spaces = GetSpaces();
  }

  if (model->GetFocusedGroup() || spaces.empty()) {
    return;
  }
  // Upstream left focus mode because a tab of another Space was activated
  // (switch-to-tab, tab search, an extension, back to the opener): show
  // that Space, on that tab. Otherwise the Space shown last.
  tabs::TabInterface* active = model->GetActiveTab();
  std::optional<tab_groups::TabGroupId> target =
      active ? active->GetGroup() : std::nullopt;
  if (!target && last_space_ && GetSpace(*last_space_)) {
    target = last_space_;
  }
  SwitchTo(target.value_or(spaces.front().id));
}

void KoanWorkspaceController::SnapshotSpaces() {
  spaces_snapshot_.clear();
  for (const SpaceInfo& space : GetSpaces()) {
    spaces_snapshot_.emplace_back(space.id, *ReadSpace(space.id));
  }
}

void KoanWorkspaceController::MatchEmptyTabsToSpaceContainers() {
  Profile* profile = browser_view_->GetProfile();
  // A restore is still bringing the Spaces' tabs (and their data) back; it
  // ends with an update.
  if (profile->IsOffTheRecord() || SessionRestore::IsRestoring(profile)) {
    return;
  }
  TabStripModel* model = tab_strip_model();
  // Each Space's empty tab, from one pass over the tabs (by index, per Space,
  // that was quadratic in them, #674).
  std::map<tab_groups::TabGroupId, tabs::TabInterface*> empty_tabs;
  for (tabs::TabInterface* tab : *model) {
    if (const std::optional<tab_groups::TabGroupId> group = tab->GetGroup();
        group && IsEmptyTab(tab)) {
      empty_tabs.try_emplace(*group, tab);
    }
  }
  for (const SpaceInfo& space : GetSpaces()) {
    const std::optional<containers::ContainerId> container =
        containers::SpaceContainerFromString(space.container);
    const auto found = empty_tabs.find(space.id);
    tabs::TabInterface* empty =
        found == empty_tabs.end() ? nullptr : found->second;
    // (Also in the window's profile: a Space's empty tab is the host's with
    // real profiles too, ProfileForNavigation(), #750. Not New Split's empty
    // pane, which a page soon takes the place of: the split stays whole.)
    if (!empty || (containers::ContainerOf(empty->GetContents()) == container &&
                   (empty->IsSplit() ||
                    empty->GetContents()->GetBrowserContext() == profile))) {
      continue;
    }
    // A new blank page in the Space's partition, where the old one is, then
    // the old one goes (the Space never has no tab).
    const bool active = model->GetActiveTab() == empty;
    content::WebContents::CreateParams params(
        profile,
        container ? containers::CreateSiteInstance(profile, *container, GURL())
                  : nullptr);
    params.initially_hidden = !active;
    std::unique_ptr<content::WebContents> contents =
        content::WebContents::Create(params);
    content::NavigationController::LoadURLParams load{
        GURL(chrome::kChromeUINewTabURL)};
    load.transition_type = ui::PAGE_TRANSITION_AUTO_TOPLEVEL;
    contents->GetController().LoadURLWithParams(load);
    const int index = model->GetIndexOfTab(empty);
    model->InsertWebContentsAt(
        index, std::move(contents),
        active ? AddTabTypes::ADD_ACTIVE : AddTabTypes::ADD_NONE, space.id);
    MarkEmptyTab(model, index);
    model->CloseWebContentsAt(model->GetIndexOfTab(empty),
                              TabCloseTypes::CLOSE_NONE);
  }
}

void KoanWorkspaceController::MatchTabsToSpaceProfiles() {
  Profile* profile = browser_view_->GetProfile();
  TabStripModel* model = tab_strip_model();
  // A restore is still bringing the Spaces' tabs (and their data) back; it
  // ends with an update.
  if (profile->IsOffTheRecord() || SessionRestore::IsRestoring(profile) ||
      model->closing_all()) {
    return;
  }
  std::map<tab_groups::TabGroupId, std::string> containers;
  for (const SpaceInfo& space : GetSpaces()) {
    containers.emplace(space.id, space.container);
  }
  std::vector<tabs::TabHandle> handles;
  opener_tabs_.clear();
  for (tabs::TabInterface* tab : *model) {
    const std::optional<tab_groups::TabGroupId> group = tab->GetGroup();
    const auto found = group ? containers.find(*group) : containers.end();
    // (The empty tab: MatchEmptyTabsToSpaceContainers(). A tab a route or
    // #775's placement is about to take to another Space: once it is there.)
    if (found == containers.end() || IsEmptyTab(tab) ||
        koan::IsAwaitingSpace(tab->GetContents())) {
      continue;
    }
    if (koan::MustReopenInSpaceProfile(tab, found->second)) {
      handles.push_back(tab->GetHandle());
      continue;
    }
    // window.open()'s tab of another profile, left alone until it asks for
    // its first page: OnTabChangedAt() looks at it again then.
    content::WebContents* contents = tab->GetContents();
    const std::optional<containers::ContainerId> container =
        containers::ContainerOf(contents);
    if (contents->HasOpener() &&
        ((container ? containers::Serialize(*container) : std::string()) !=
             found->second ||
         Profile::FromBrowserContext(contents->GetBrowserContext()) !=
             koan::ProfileForSpaceTab(browser_view_->browser(), group,
                                      contents->GetVisibleURL()))) {
      opener_tabs_.insert(tab->GetHandle());
    }
  }
  if (handles.empty()) {
    return;
  }
  // Never under a tab drag (it holds the dragged tabs' WebContents): again
  // once it is over.
  if (IsUpstreamTabDragRunning() || (tab_drag_ && tab_drag_->IsDragging())) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&KoanWorkspaceController::ScheduleUpdate,
                       weak_factory_.GetWeakPtr()),
        base::Milliseconds(250));
    return;
  }
  ReopenTabsInSpaceProfiles(handles);
}

std::vector<int> KoanWorkspaceController::ReclaimUngroupedTabs(
    const tab_groups::TabGroupId& space) {
  TabStripModel* model = tab_strip_model();
  for (const auto& [handle, from] : ungrouped_from_) {
    tabs::TabInterface* tab = handle.Get();
    // Still loose, and in this window (it may have been moved to another).
    if (from != space || !tab || tab->GetGroup() || tab->IsPinned() ||
        model->GetIndexOfTab(tab) == TabStripModel::kNoTab) {
      continue;
    }
    if (!tab->IsSplit()) {
      return {model->GetIndexOfTab(tab)};
    }
    // A split comes back whole: AddToGroupForRestore(), unlike
    // AddToExistingGroup(), doesn't unsplit a split it gets only part of, so
    // one of its tabs alone would make a one-tab split. If its other tab isn't
    // loose here too, leave the split to the loose tabs' heal
    // (AddToExistingGroup()) and give the Space a new tab.
    std::vector<int> indices;
    for (tabs::TabInterface* split_tab :
         model->GetSplitData(*tab->GetSplit())->ListTabs()) {
      if (split_tab->GetGroup() || split_tab->IsPinned() ||
          model->GetIndexOfTab(split_tab) == TabStripModel::kNoTab) {
        return {};
      }
      indices.push_back(model->GetIndexOfTab(split_tab));
    }
    std::ranges::sort(indices);
    return indices;
  }
  return {};
}

void KoanWorkspaceController::NormalizeSpaces() {
  TabGroupModel* groups = tab_strip_model()->group_model();
  for (const SpaceInfo& space : GetSpaces()) {
    const bool collapsed =
        groups->GetTabGroup(space.id)->visual_data()->is_collapsed();
    const bool foreign = foreign_groups_.contains(space.id);
    if (!collapsed && !foreign) {
      continue;
    }
    // Upstream collapses a group from its header (hidden here), an old
    // profile's session or an extension (tabGroups.update()): expanded, as
    // WriteSpace() writes it. A group from outside Koan gets Zen's default
    // theme, not Chrome's next group colour.
    SpaceData data = *ReadSpace(space.id);
    if (foreign) {
      data.theme = SpaceTheme();
      if (data.name.empty()) {
        data.name = kDefaultSpaceName;
      }
    }
    WriteSpace(space.id, data);
  }
  foreign_groups_.clear();
}

void KoanWorkspaceController::AdoptResurrectedSpaces() {
  TabStripModel* model = tab_strip_model();
  Profile* profile = browser_view_->GetProfile();
  const auto in_another_window = [&](const tab_groups::TabGroupId& id) {
    for (BrowserWindowInterface* browser : GetAllBrowserWindowInterfaces()) {
      TabStripModel* other = browser->GetTabStripModel();
      if (browser != browser_view_->browser() &&
          browser->GetProfile() == profile && other && other->group_model() &&
          other->group_model()->ContainsTabGroup(id)) {
        return true;
      }
    }
    return false;
  };
  for (const tab_groups::TabGroupId& id : std::exchange(resurrected_, {})) {
    if (!model->group_model()->ContainsTabGroup(id) ||
        (!DeletedSpaces().contains(id) && !in_another_window(id))) {
      continue;
    }
    // Tab restore (⌘⇧T, History) put the tab back in its Space's group, by
    // id, with the Space's old looks. Zen reopens a tab in its Space if
    // that still exists, else in the Space shown.
    std::optional<tab_groups::TabGroupId> target =
        last_space_ != id ? last_space_ : std::nullopt;
    if (!target || !GetSpace(*target)) {
      target.reset();
      for (const SpaceInfo& space : GetSpaces()) {
        if (space.id != id) {
          target = space.id;
          break;
        }
      }
    }
    if (!target) {
      // The window has no other Space: this one stays, as a new Space.
      WriteSpace(id, {.name = kDefaultSpaceName});
      continue;
    }
    model->AddToExistingGroup(
        model->group_model()->GetTabGroup(id)->ListTabs().ToIntVector(),
        *target, /*add_to_end=*/true);
  }
}

bool KoanWorkspaceController::RecreateStoredSpaces(
    const std::vector<int>& loose) {
  Profile* profile = browser_view_->GetProfile();
  // Not while a session is restored (its windows have their Spaces), nor
  // after a crash (the user may still pick Restore, into this window).
  if (SessionRestore::IsRestoring(profile) ||
      ExitTypeService::GetLastSessionExitType(profile) == ExitType::kCrashed) {
    return false;
  }
  // Only the profile's one window: a start that restored no session (startup
  // set to the New Tab page or to pages, or a session with no window), or
  // macOS's new window after the last one closed. A window opened next to
  // another (⌘N, a tab torn off or moved to a new window) starts with one
  // Space, as before (Zen would sync the other window's; Koan's Spaces are
  // per window).
  for (BrowserWindowInterface* browser : GetAllBrowserWindowInterfaces()) {
    if (browser != browser_view_->browser() &&
        browser->GetProfile() == profile && SpacesOf(browser)) {
      return false;
    }
  }
  std::vector<std::pair<SpaceData, bool>> stored;
  std::vector<std::string> stored_ids;
  std::vector<std::vector<StoredTab>> pinned;
  for (const base::Value& entry :
       profile->GetPrefs()->GetList(prefs::kWorkspaceList)) {
    const base::DictValue* dict = entry.GetIfDict();
    const std::string* title = dict ? dict->FindString("title") : nullptr;
    const std::optional<int> color =
        dict ? dict->FindInt("color") : std::nullopt;
    if (!title || !color || *color < 0 ||
        *color >= static_cast<int>(tab_groups::TabGroupColorId::kNumEntries)) {
      continue;
    }
    auto [icon, name] = SplitTitle(base::UTF8ToUTF16(*title));
    // The Space's theme (Zen's theme object, as in its tabs' session data;
    // none before #62, whose group colours were only a stand-in tint).
    const std::string* theme = dict->FindString("theme");
    // Its profile (#318; none before), and its real profile (#749).
    const real_profiles::StoredSpaceProfile stored_profile =
        real_profiles::ReadSpaceProfile(*dict);
    stored.emplace_back(
        SpaceData{.name = std::move(name),
                  .icon = std::move(icon),
                  .theme = {.stored = theme ? *theme : std::string()},
                  .container =
                      SpaceContainerIfListed(profile, stored_profile.container),
                  .profile = real_profiles::SpaceProfileIfListed(
                      stored_profile.profile)},
        dict->FindBool("active").value_or(false));
    // Its id (none in an entry stored before Spaces had ids; a duplicate in
    // a hand-edited pref is dropped).
    const std::string* stored_id = dict->FindString("id");
    stored_ids.push_back(
        stored_id && base::Uuid::ParseLowercase(*stored_id).is_valid() &&
                !std::ranges::contains(stored_ids, *stored_id)
            ? *stored_id
            : std::string());
    pinned.push_back(StoredTab::FromList(dict->FindList("pinned")));
  }
  if (stored.empty()) {
    return false;
  }
  TabStripModel* model = tab_strip_model();
  size_t active = 0;
  for (size_t i = 0; i < stored.size(); ++i) {
    if (stored[i].second) {
      active = i;
    }
  }
  // The startup tabs (the New Tab page, or the startup pages) go to the
  // Space that was active, which is shown; every other Space gets a new tab,
  // as Zen's empty Spaces have.
  std::vector<tab_groups::TabGroupId> ids;
  for (size_t i = 0; i < stored.size(); ++i) {
    std::vector<int> indices = i == active ? loose : std::vector<int>();
    if (indices.empty()) {
      tabs::TabInterface* tab =
          EnsureEmptyTab(browser_view_->browser(), std::nullopt, model->count(),
                         /*foreground=*/false);
      if (!tab) {
        return !ids.empty();
      }
      indices = {model->GetIndexOfTab(tab)};
    }
    const tab_groups::TabGroupId id = NewSpaceGroup(indices);
    WriteSpace(id, stored[i].first);
    if (!stored_ids[i].empty()) {
      stored_space_ids_[id] = stored_ids[i];
    }
    AddStoredPinnedTabs(browser_view_->browser(), model, id, pinned[i]);
    ids.push_back(id);
  }
  // In the stored order (the startup tabs' Space was made where they were).
  for (size_t i = 0; i < ids.size(); ++i) {
    MoveSpace(ids[i], static_cast<int>(i));
  }
  SwitchTo(ids[std::min(active, ids.size() - 1)]);
  return true;
}

void KoanWorkspaceController::StoreSpaces() {
  TabStripModel* model = tab_strip_model();
  if (model->empty() || model->closing_all() ||
      browser_view_->browser()->IsDeleteScheduled()) {
    return;
  }
  // (The ids of Spaces gone since go too.)
  TabGroupModel* groups = model->group_model();
  std::erase_if(stored_space_ids_, [groups](const auto& entry) {
    return !groups || !groups->ContainsTabGroup(entry.first);
  });
  base::ListValue list;
  for (const auto& [id, data] : spaces_snapshot_) {
    base::DictValue entry =
        base::DictValue()
            .Set("id", GetStoredSpaceId(id))
            .Set("title", JoinTitle(data.icon, data.name))
            .Set("color", static_cast<int>(kSpaceGroupColor))
            .Set("theme", data.theme.stored)
            .Set(real_profiles::kSpaceContainerKey, data.container)
            .Set("active", GetActiveSpace() == id)
            .Set("pinned", StoredPinnedTabs(model, id));
    real_profiles::WriteSpaceProfile(entry, data.profile);
    list.Append(std::move(entry));
  }
  if (list.empty()) {
    return;
  }
  // After a crash the session may still be restored (into this window): the
  // stored Spaces stay until this window's change.
  if (!first_spaces_) {
    first_spaces_ = list.Clone();
    may_store_spaces_ = ExitTypeService::GetLastSessionExitType(
                            browser_view_->GetProfile()) != ExitType::kCrashed;
  }
  if (!may_store_spaces_) {
    if (list == *first_spaces_) {
      return;
    }
    may_store_spaces_ = true;
  }
  // The window the user is in, or was in last.
  const views::Widget* widget = browser_view_->GetWidget();
  const BrowserWindowInterface* last_active =
      GetLastActiveBrowserWindowInterfaceWithAnyProfile();
  if (list == stored_spaces_ ||
      !((widget && widget->IsActive()) || !last_active ||
        last_active == browser_view_->browser())) {
    return;
  }
  stored_spaces_ = list.Clone();
  browser_view_->GetProfile()->GetPrefs()->SetList(prefs::kWorkspaceList,
                                                   std::move(list));
}

void KoanWorkspaceController::DisconnectSavedGroups() {
  // Spaces aren't saved groups (koan::SavesTabGroups()), but an old profile
  // may have saved groups already, and opening one (the everything menu, a
  // bookmarks bar chip) makes a Space connected to it. Connected, its
  // renames sync, a remote delete closes its tabs and closing it asks
  // Chrome's "Delete group?". Koan drops the connection (the saved group
  // stays, as closed): upstream's dialog only asks for a group the service
  // maps (SavedTabGroupUtils::MaybeShowSavedTabGroupDeletionDialog()), and a
  // sync change only reaches a mapped one.
  tab_groups::TabGroupSyncService* service =
      tab_groups::TabGroupSyncServiceFactory::GetForProfile(
          browser_view_->GetProfile());
  if (!service) {
    return;
  }
  for (const SpaceInfo& space : GetSpaces()) {
    if (service->GetGroup(space.id)) {
      service->RemoveLocalTabGroupMapping(space.id,
                                          tab_groups::ClosingSource::kUnknown);
    }
  }
}

void KoanWorkspaceController::CloseGroupEditors() {
  views::Widget* widget = browser_view_->GetWidget();
  if (!widget) {
    return;
  }
  // Upstream opens its group editor for a new group (⌘⌃P, Group Tab) and
  // from the group header; neither runs here (koan_command_policy.cc, the
  // hidden header), so this is a backstop for any other way.
  for (views::View* view :
       views::ElementTrackerViews::GetInstance()->GetAllMatchingViews(
           TabGroupEditorBubbleView::kTabGroupEditorBubbleViewId,
           views::ElementTrackerViews::GetContextForWidget(widget))) {
    if (views::Widget* bubble = view->GetWidget();
        bubble && !bubble->IsClosed()) {
      bubble->CloseWithReason(views::Widget::ClosedReason::kUnspecified);
    }
  }
}

void KoanWorkspaceController::CheckSpaces() {
#if DCHECK_IS_ON()
  TabStripModel* model = tab_strip_model();
  BrowserWidget* widget = browser_view_->browser_widget();
  // Only a window at rest. Every state a valid window passes through on its
  // way somewhere else is skipped, so the check never fires falsely:
  // - another update is due: this one changed the model, or something
  //   changed it after (a new Space's group leaves focus mode until the next
  //   update: NewSpaceGroup(); loose tabs, a closed Space coming back);
  // - the window goes away (destroying, closed, delete scheduled, closing
  //   all tabs), or has no tabs or no Space yet (first update, Essentials
  //   only);
  // - tabs of a Space being deleted are closing (a "Leave site?" may hold
  //   them);
  // - a tab is dragged: dragged tabs leave and rejoin Spaces;
  // - a session is being restored, into this window or another;
  // - the Create-a-Space form is open: the Space rows are hidden and the new
  //   Space is made when the form is done;
  // - Glance is open or closing: its page isn't a tab until it expands, and
  //   expanding or splitting it inserts a tab next to its source (an
  //   Essential's is loose until the next update);
  // - a split is being made: its tabs may be in different groups, or one
  //   pinned, until the split settles;
  // - upstream's ephemeral group ("Focus tabs", a flag) is focused.
  // The Space switch animation, the swipe and the sidebar's collapse change
  // no model state. Popups and Incognito have no Spaces, so no Update().
  const KoanBrowserViewController* koan =
      KoanBrowserViewController::From(browser_view_);
  const KoanGlanceController* glance = koan ? koan->glance() : nullptr;
  const auto split_settling = [model] {
    for (int i = 0; i < model->count(); ++i) {
      tabs::TabInterface* tab = model->GetTabAtIndex(i);
      if (!tab->IsSplit()) {
        continue;
      }
      for (tabs::TabInterface* other :
           model->GetSplitData(*tab->GetSplit())->ListTabs()) {
        if (other->GetGroup() != tab->GetGroup() ||
            other->IsPinned() != tab->IsPinned()) {
          return true;
        }
      }
    }
    return false;
  };
  if (destroying_ || update_pending_ || !widget || widget->IsClosed() ||
      model->empty() || model->closing_all() || !deleting_.empty() ||
      browser_view_->browser()->IsDeleteScheduled() ||
      widget->tab_drag_kind() != TabDragKind::kNone ||
      SessionRestore::IsRestoring(browser_view_->GetProfile()) ||
      GetSpaces().empty() || creation_form_ ||
      (glance && (glance->is_open() || glance->is_closing())) ||
      split_settling() ||
      (model->GetFocusedGroup() &&
       model->IsEphemeralTabGroup(*model->GetFocusedGroup()))) {
    return;
  }
  std::string leak;
  if (!model->GetFocusedGroup()) {
    leak += " no Space is shown (focus mode is off);";
  }
  for (int i = 0; i < model->count(); ++i) {
    if (!model->IsTabPinned(i) && !model->GetTabGroupForTab(i)) {
      leak += " a tab is in no Space;";
      break;
    }
  }
  for (const SpaceInfo& space : GetSpaces()) {
    if (model->group_model()
            ->GetTabGroup(space.id)
            ->visual_data()
            ->is_collapsed()) {
      leak += " a Space is collapsed;";
    }
  }
  for (views::View* view :
       views::ElementTrackerViews::GetInstance()->GetAllMatchingViews(
           TabGroupEditorBubbleView::kTabGroupEditorBubbleViewId,
           views::ElementTrackerViews::GetContextForWidget(widget))) {
    if (view->GetWidget() && !view->GetWidget()->IsClosed()) {
      leak += " upstream's group editor is open;";
    }
  }
  // The window's colours are only the ones its Space theme set
  // (KoanThemeController::ApplyWindowColors()).
  if (KoanBrowserViewController* controller =
          KoanBrowserViewController::From(browser_view_.get());
      controller && !controller->theme()->HasAppliedWindowColors()) {
    leak += " the window has a colour Koan didn't set;";
  }
  if (TabStripRegionView* region = browser_view_->tab_strip_view()) {
    for (int i = 0; i < model->count(); ++i) {
      auto* tab_view = views::AsViewClass<TabView>(
          region->GetTabAnchorView(model->GetTabAtIndex(i)->GetHandle()));
      if (tab_view &&
          tab_view->HasFreezingVote(FreezingVoteReason::kFocusedGroup)) {
        leak += " a tab of another Space is frozen by focus mode;";
        break;
      }
    }
  }
  // Upstream's tab group state leaked into the Spaces (a new upstream entry
  // point, or a hook that no longer runs after a Chromium update): see
  // .agent/notes/upstream/tab-groups-omnibox-fullscreen.md.
  DCHECK(leak.empty()) << "Spaces:" << leak;
#endif  // DCHECK_IS_ON()
}

void KoanWorkspaceController::UpdateViews() {
  const std::optional<tab_groups::TabGroupId> active = GetActiveSpace();
  if (header_) {
    if (std::optional<SpaceInfo> info =
            active ? GetSpace(*active) : std::nullopt) {
      header_->Update(info->icon, info->name);
    } else {
      header_->Clear();
    }
  }
  if (bar_) {
    bar_->Update(GetSpaces());
  }
}

void KoanWorkspaceController::PlaySwitchAnimation(
    const tab_groups::TabGroupId& from,
    const tab_groups::TabGroupId& to) {
  if (!header_ || !header_->GetVisible() || !header_->has_space() ||
      !gfx::Animation::ShouldRenderRichAnimation()) {
    return;
  }
  auto* tab_strip = views::AsViewClass<TabStripView>(header_->parent());
  if (!tab_strip->GetWidget() || tab_strip->width() == 0) {
    return;
  }
  // Like Zen, the shorter way round: with wrap-around, going from the last
  // Space to the first moves forward.
  const std::vector<SpaceInfo> spaces = GetSpaces();
  const auto index_of = [&spaces](const tab_groups::TabGroupId& id) {
    return static_cast<int>(std::ranges::find(spaces, id, &SpaceInfo::id) -
                            spaces.begin());
  };
  const int diff =
      SpaceSwitchSteps(index_of(from), index_of(to),
                       static_cast<int>(spaces.size()), WrapsAround());
  // Moving forward, the new Space comes in from the right (in LTR).
  const float distance = static_cast<float>(tab_strip->width()) *
                         ((diff > 0) != base::i18n::IsRTL() ? 1.f : -1.f);
  // A swipe that was dragging the Space: both slide on from where it is. (0
  // for any other switch, and for a swipe that was abandoned.)
  const float dragged = drag_.TakeSlideOffset();
  swipe_timer_.Stop();
  // Zen: the Essentials slide with the Space when its profile's grid isn't
  // the old one's, else they stay put.
  slides_essentials_ = EssentialsGridOfSpace(from) != EssentialsGridOfSpace(to);

  // TabStripView clips its layer to its bounds, so the Spaces slide
  // within the sidebar.
  for (views::View* view : GetSlidingViews()) {
    // Switching again mid-slide: the old Space slides on from where it is.
    view->layer()->GetAnimator()->AbortAllAnimations();
    // The old layers keep showing the old Space while it slides out.
    std::unique_ptr<ui::LayerTreeOwner> old_layers = RecreateLayers(view);
    if (!old_layers) {
      continue;
    }
    auto slide_out = std::make_unique<SlideOutLayers>(
        std::move(old_layers),
        base::BindOnce(&KoanWorkspaceController::OnSlideOutDone,
                       weak_factory_.GetWeakPtr()));
    ui::Layer* old_root = slide_out->root();
    {
      ui::ScopedLayerAnimationSettings settings(old_root->GetAnimator());
      settings.SetTransitionDuration(kSwitchAnimationDuration);
      settings.SetTweenType(gfx::Tween::EASE_OUT);
      settings.AddObserver(slide_out.get());
      gfx::Transform out;
      out.Translate(-distance, 0);
      old_root->SetTransform(out);
    }
    slide_outs_.push_back(std::move(slide_out));
    ui::Layer* layer = view->layer();
    gfx::Transform in;
    in.Translate(distance + dragged, 0);
    layer->SetTransform(in);
    ui::ScopedLayerAnimationSettings settings(layer->GetAnimator());
    settings.SetTransitionDuration(kSwitchAnimationDuration);
    settings.SetTweenType(gfx::Tween::EASE_OUT);
    layer->SetTransform(gfx::Transform());
  }
}

void KoanWorkspaceController::OnSlideOutDone(SlideOutLayers* slide_out) {
  std::erase_if(slide_outs_, [slide_out](const auto& entry) {
    return entry.get() == slide_out;
  });
  if (slide_outs_.empty()) {
    // Not from inside the animation step that just ended.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&KoanWorkspaceController::DropSwitchLayers,
                                  weak_factory_.GetWeakPtr()));
  }
}

std::vector<views::View*> KoanWorkspaceController::GetSlidingViews() {
  auto* tab_strip = views::AsViewClass<TabStripView>(header_->parent());
  std::vector<views::View*> views = {header_.get(),
                                     tab_strip->unpinned_tabs_scroll_view()};
  // (Zen's container-specific Essentials, #479.)
  if (slides_essentials_ && tab_strip->pinned_tabs_scroll_view()) {
    views.push_back(tab_strip->pinned_tabs_scroll_view());
  }
  for (views::View* view : views) {
    if (!view->layer()) {
      view->SetPaintToLayer();
      view->layer()->SetFillsBoundsOpaquely(false);
      // Only for the animation (DropSwitchLayers()).
      switch_layered_views_.push_back(
          std::make_unique<views::ViewTracker>(view));
    }
  }
  return views;
}

bool KoanWorkspaceController::CanFollowSwipe() const {
  return header_ && header_->GetVisible() && header_->has_space() &&
         slide_outs_.empty() && header_->parent() &&
         header_->parent()->width() > 0;
}

bool KoanWorkspaceController::CanSwipe() const {
  return CanFollowSwipe() && !creation_form_ && GetSpaces().size() >= 2;
}

bool KoanWorkspaceController::OnSwipeScroll(const ui::ScrollEvent& event) {
  return swipe_->OnScrollEvent(event);
}

bool KoanWorkspaceController::ScrollSpaceStrip(const ui::Event& event,
                                               float x,
                                               float y,
                                               bool precise) {
  return bar_ && !drag_.live() && IsEnabled() &&
         bar_->ScrollStrip(static_cast<const views::View*>(event.target()), x,
                           y, precise);
}

KoanLibraryController* KoanWorkspaceController::GetLibrary() const {
  KoanBrowserViewController* controller =
      KoanBrowserViewController::From(browser_view_);
  KoanLibraryController* library = controller ? controller->library() : nullptr;
  return library && library->IsAvailable() ? library : nullptr;
}

bool KoanWorkspaceController::IsLibraryOnScreenRight() const {
  KoanLibraryController* library = GetLibrary();
  return library && library->IsOnScreenRight();
}

void KoanWorkspaceController::BeginSwipe() {
  swipe_begun_ = true;
  swipe_->ReleaseScrolls();
  KoanLibraryController* library = GetLibrary();
  const std::vector<SpaceInfo> spaces = GetSpaces();
  auto it = std::ranges::find(spaces, true, &SpaceInfo::active);
  SwipeEdgeContext context;
  context.index =
      it == spaces.end() ? 0 : static_cast<size_t>(it - spaces.begin());
  context.count = it == spaces.end() ? 0 : spaces.size();
  context.edge_actions =
      library && GetPrefs()->GetBoolean(prefs::kWorkspacesSwipeEdgeActions);
  context.library_open = library && library->is_open();
  context.library_on_screen_right = IsLibraryOnScreenRight();
  context.rtl = base::i18n::IsRTL();
  context.creating_space = creation_form_ != nullptr;
  swipe_allowed_ = AllowedSwipeEdgeActions(context);
  swipe_action_ = InitialSwipeEdgeAction(context.library_open);
  if (swipe_action_ == SwipeEdgeAction::kLibrary) {
    StartLibrarySwipe();
  }
}

void KoanWorkspaceController::StartLibrarySwipe() {
  KoanLibraryController* library = GetLibrary();
  if (!library) {
    swipe_action_ = SwipeEdgeAction::kNone;
    return;
  }
  // The Library's window comes up under the fingers with the gesture going
  // on, and AppKit may then send the rest of it anywhere (the page: #453).
  if (views::Widget* widget = browser_view_->GetWidget()) {
    swipe_->CaptureScrolls(widget->GetNativeWindow());
  }
  library_swipe_start_ = static_cast<float>(library->StartSwipe());
  // The Space goes back to rest while the Library moves (Zen puts the strip
  // at 0).
  SpringBackSwipe();
}

void KoanWorkspaceController::StartAddSpaceSwipe() {
  // The Essentials stay while the Space makes way for the badge.
  slides_essentials_ = false;
  auto* tab_strip = views::AsViewClass<TabStripView>(header_->parent());
  if (add_space_badge_ && add_space_badge_->parent() != tab_strip) {
    // The sidebar was rebuilt: the old one goes with its tab strip.
    view_observations_.RemoveObservation(add_space_badge_.get());
    add_space_badge_ = nullptr;
  }
  if (!add_space_badge_) {
    add_space_badge_ =
        tab_strip->AddChildView(std::make_unique<KoanSpaceAddSwipeView>());
    add_space_badge_->SetProperty(views::kViewIgnoredByLayoutKey, true);
    view_observations_.AddObservation(add_space_badge_.get());
  }
  // Over the Space's tab list (Zen's #tabbrowser-tabs), on top.
  add_space_badge_->SetBoundsRect(tab_strip->GetLocalBounds());
  tab_strip->ReorderChildView(add_space_badge_, tab_strip->children().size());
  add_space_badge_->Start(/*on_right=*/!IsLibraryOnScreenRight());
  add_space_progress_ = 0;
}

void KoanWorkspaceController::UpdateAddSpaceSwipe(float amount, float width) {
  const bool library_right = IsLibraryOnScreenRight();
  const float progress = AddSpaceSwipeProgress(amount, library_right);
  // Zen ticks the trackpad as the badge becomes ready, and as it stops being.
  if (AddSpaceSwipeCrossedReady(add_space_progress_, progress)) {
    PlayHapticFeedback();
  }
  add_space_progress_ = progress;
  if (add_space_badge_) {
    add_space_badge_->SetProgress(progress);
  }
  // The Space makes way for the badge.
  SetSlidingOffset(SwipeOffsetPixels(
      AddSpaceSwipeSpaceTranslate(progress, library_right), width));
}

void KoanWorkspaceController::SetSlidingOffset(float offset) {
  if (!gfx::Animation::ShouldRenderRichAnimation()) {
    return;
  }
  gfx::Transform transform;
  transform.Translate(offset, 0);
  const std::vector<views::View*> sliding = GetSlidingViews();
  for (views::View* view : sliding) {
    view->layer()->GetAnimator()->AbortAllAnimations();
    view->layer()->SetTransform(transform);
  }
  // The Essentials stay where they are when they don't go with the Space (the
  // swipe turned toward a Space of the same profile).
  for (views::View* view : GetOffsetViews()) {
    if (!std::ranges::contains(sliding, view)) {
      view->layer()->GetAnimator()->AbortAllAnimations();
      view->layer()->SetTransform(gfx::Transform());
    }
  }
}

void KoanWorkspaceController::UpdateSwipe(float amount) {
  if (!swipe_begun_) {
    BeginSwipe();
  }
  if (!CanFollowSwipe()) {
    // Whatever was dragged lets go (another Space is sliding in, the sidebar
    // went...).
    if (drag_.live() || swipe_action_ != SwipeEdgeAction::kNone) {
      CancelSwipe(/*animate=*/true);
    }
    return;
  }
  amount = SwipeAmount(amount);
  // Until the swipe turns into an edge action, each update asks whether it
  // does now (Zen's #decideAction()).
  if (swipe_action_ == SwipeEdgeAction::kNone) {
    swipe_action_ =
        DecideSwipeEdgeAction(swipe_allowed_, amount, IsLibraryOnScreenRight());
    if (swipe_action_ == SwipeEdgeAction::kLibrary) {
      StartLibrarySwipe();
    } else if (swipe_action_ == SwipeEdgeAction::kAddSpace) {
      StartAddSpaceSwipe();
    }
  }
  if (swipe_action_ == SwipeEdgeAction::kNone && !CanSwipe()) {
    // No other Space to go to, or the form opened: what was dragged lets go.
    if (drag_.live()) {
      CancelSwipe(/*animate=*/true);
    }
    return;
  }
  const float width = static_cast<float>(header_->parent()->width());
  // The drag goes on under an edge action too: its translateX is the one the
  // Library follows.
  const float offset = drag_.Update(amount, width);
  swipe_timer_.Start(FROM_HERE, kSwipeIdleTimeout, this,
                     &KoanWorkspaceController::OnSwipeTimeout);
  switch (swipe_action_) {
    case SwipeEdgeAction::kLibrary:
      if (KoanLibraryController* library = GetLibrary()) {
        library->SwipeTo(LibrarySwipeProgress(library_swipe_start_,
                                              drag_.translate(), width,
                                              IsLibraryOnScreenRight()));
      }
      return;
    case SwipeEdgeAction::kAddSpace:
      UpdateAddSpaceSwipe(amount, width);
      return;
    case SwipeEdgeAction::kNone: {
      // Zen's swipe moves the Essentials along only toward a Space of
      // another profile (#479).
      const std::vector<SpaceInfo> spaces = GetSpaces();
      auto it = std::ranges::find(spaces, true, &SpaceInfo::active);
      const std::optional<size_t> next =
          it == spaces.end()
              ? std::nullopt
              : NextSpaceIndex(
                    static_cast<size_t>(it - spaces.begin()), spaces.size(),
                    SwipeGoesToNextSpace(amount, base::i18n::IsRTL()),
                    WrapsAround());
      slides_essentials_ = next && EssentialsGridOfSpace(it->id) !=
                                       EssentialsGridOfSpace(spaces[*next].id);
      SetSlidingOffset(offset);
      return;
    }
  }
}

void KoanWorkspaceController::EndSwipe(float amount, float velocity) {
  swipe_timer_.Stop();
  const SwipeEdgeAction action = swipe_action_;
  swipe_begun_ = false;
  swipe_action_ = SwipeEdgeAction::kNone;
  if (!drag_.live()) {
    swipe_action_ = action;
    CancelSwipeEdgeAction(/*animate=*/true);
    // (Whatever the swipe left off its place goes back too.)
    SpringBackSwipe();
    return;
  }
  drag_.Release();
  if (!header_ || !header_->parent()) {
    drag_.Reset();
    swipe_action_ = action;
    CancelSwipeEdgeAction(/*animate=*/false);
    return;
  }
  amount = SwipeAmount(amount);
  velocity = SwipeAmount(velocity);
  switch (action) {
    case SwipeEdgeAction::kLibrary: {
      // Zen's thresholds (SwipeSucceeds()): far or fast enough opens or
      // closes it the way the swipe went, else it goes back.
      drag_.Reset();
      DropSwitchLayers();
      KoanLibraryController* library = GetLibrary();
      if (library) {
        library->EndSwipe(
            SwipeSucceeds(amount, velocity)
                ? LibrarySwipeOpens(amount, IsLibraryOnScreenRight())
                : library->is_open());
      }
      return;
    }
    case SwipeEdgeAction::kAddSpace:
      drag_.Reset();
      if (AddSpaceSwipeSucceeds(add_space_progress_)) {
        // Zen's badge leaves its ready state here, with another tick.
        PlayHapticFeedback();
        if (add_space_badge_) {
          add_space_badge_->Stop();
        }
        add_space_progress_ = 0;
        DropSwitchLayers();
        ShowCreateForm();
        return;
      }
      swipe_action_ = action;
      CancelSwipeEdgeAction(/*animate=*/true);
      SpringBackSwipe();
      return;
    case SwipeEdgeAction::kNone:
      break;
  }
  // Fingers moving left (a negative amount) go to the next Space, the strip
  // following them to the left, as Zen's does (ZenSpacesSwipe
  // #handleSwipeEnd()). The slide takes the dragged offset
  // (PlaySwitchAnimation()). Past the last or first Space without
  // wrap-around, the drag springs back.
  if (SwipeSucceeds(amount, velocity) && CanSwipe() &&
      Navigate(SwipeGoesToNextSpace(amount, base::i18n::IsRTL()))) {
    // If there was no slide (no animation, no other Space), the drag is over.
    drag_.Reset();
    DropSwitchLayers();
    return;
  }
  drag_.Reset();
  SpringBackSwipe();
}

void KoanWorkspaceController::CancelSwipeEdgeAction(bool animate) {
  const SwipeEdgeAction action = swipe_action_;
  swipe_begun_ = false;
  swipe_action_ = SwipeEdgeAction::kNone;
  // (The window's other controllers are going too when it closes.)
  if (action == SwipeEdgeAction::kLibrary && !destroying_) {
    if (KoanLibraryController* library = GetLibrary()) {
      library->EndSwipe(library->is_open());
    }
  }
  if (add_space_badge_) {
    if (animate) {
      add_space_badge_->AnimateOut(kSwitchAnimationDuration);
    } else {
      add_space_badge_->Stop();
    }
  }
  add_space_progress_ = 0;
}

void KoanWorkspaceController::CancelSwipe(bool animate) {
  swipe_timer_.Stop();
  swipe_->Cancel();
  CancelSwipeEdgeAction(animate);
  // Whatever the swipe moved (the drag, the add-Space swipe's offset) goes
  // back to rest: on the spring-back's timing, or at once while the sidebar
  // goes. A slide in progress isn't this swipe's to stop (both leave it).
  drag_.Reset();
  if (animate && header_) {
    SpringBackSwipe();
  } else {
    DropSwitchLayers();
  }
}

void KoanWorkspaceController::OnSwipeTimeout() {
  CancelSwipe(/*animate=*/true);
}

void KoanWorkspaceController::SpringBackSwipe() {
  // (A slide under way isn't the swipe's: it ends at rest by itself.)
  if (!slide_outs_.empty()) {
    return;
  }
  // Every view the swipe moved, also one that had a layer of its own before
  // (which switch_layered_views_ doesn't track).
  std::vector<views::View*> views = GetOffsetViews();
  if (views.empty() || !gfx::Animation::ShouldRenderRichAnimation()) {
    DropSwitchLayers();
    return;
  }
  views::AnimationBuilder builder;
  builder.SetPreemptionStrategy(
      ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET);
  // Once at rest, the layers go if nothing needs them. (Cut short by a new
  // drag or slide, those keep the layers and put the views where they want.)
  builder.OnEnded(base::BindOnce(&KoanWorkspaceController::DropSwitchLayers,
                                 weak_factory_.GetWeakPtr()));
  auto& rest = builder.Once().SetDuration(kSwitchAnimationDuration);
  for (views::View* view : views) {
    rest.SetTransform(view, gfx::Transform(), gfx::Tween::EASE_OUT);
  }
}

std::vector<views::View*> KoanWorkspaceController::GetOffsetViews() const {
  std::vector<views::View*> views;
  const auto add = [&views](views::View* view) {
    // Off rest now, or on the way somewhere (a spring-back under way counts:
    // a second one takes it on from where it is).
    if (view && view->layer() && !std::ranges::contains(views, view) &&
        (!view->layer()->transform().IsIdentity() ||
         !view->layer()->GetTargetTransform().IsIdentity())) {
      views.push_back(view);
    }
  };
  for (const std::unique_ptr<views::ViewTracker>& tracker :
       switch_layered_views_) {
    add(tracker->view());
  }
  if (header_) {
    add(header_.get());
    if (auto* tab_strip = views::AsViewClass<TabStripView>(header_->parent())) {
      add(tab_strip->unpinned_tabs_scroll_view());
      add(tab_strip->pinned_tabs_scroll_view());
    }
  }
  return views;
}

void KoanWorkspaceController::DropSwitchLayers() {
  if (!slide_outs_.empty() || drag_.live()) {
    return;
  }
  // A view that had a layer before the swipe keeps it, at rest.
  for (views::View* view : GetOffsetViews()) {
    view->layer()->GetAnimator()->AbortAllAnimations();
    view->layer()->SetTransform(gfx::Transform());
  }
  for (const std::unique_ptr<views::ViewTracker>& tracker :
       std::exchange(switch_layered_views_, {})) {
    if (views::View* view = tracker->view(); view && view->layer()) {
      view->DestroyLayer();
    }
  }
}

// TabStripModelObserver.

void KoanWorkspaceController::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  // A profile's SSH tunnel runs while it has tabs (koan_space_tunnels.h).
  if (change.type() != TabStripModelChange::kSelectionOnly) {
    KoanSpaceTunnels::TabsChanged(browser_view_->GetProfile());
  }
  // The Essential a restored window opened on (see KeepStartupEssential()):
  // the last tab selected before the first update, not one only on the way
  // there. A restore into a new window selects its first tab (an Essential,
  // if it has any) as it inserts it, then the session's selected tab (e.g. a
  // split view's). Not a selection that shows a Space (the update's own, or
  // the restore's focused group: focus mode entered, not told yet).
  const std::optional<tab_groups::TabGroupId> focused =
      tab_strip_model->GetFocusedGroup();
  const bool shows_space = updating_ || (focused && focused != last_space_);
  if (!started_ && !shows_space && selection.active_tab_changed()) {
    startup_essential_ = selection.new_tab && selection.new_tab->IsPinned()
                             ? selection.new_tab->GetHandle()
                             : tabs::TabHandle();
  }
  // Each Space remembers its last active tab: the one it had when the window
  // left it.
  if (selection.active_tab_changed() && selection.old_tab &&
      change.type() != TabStripModelChange::kRemoved) {
    const std::optional<tab_groups::TabGroupId> old_space =
        selection.old_tab->GetGroup();
    const std::optional<tab_groups::TabGroupId> new_space =
        selection.new_tab ? selection.new_tab->GetGroup() : std::nullopt;
    if (old_space && old_space != new_space) {
      last_active_tabs_[*old_space] = selection.old_tab->GetHandle();
    }
  }
  // A container's tab carries its container in the session, and a real
  // profile's tab its profile (#752).
  if (change.type() == TabStripModelChange::kInserted) {
    for (const TabStripModelChange::ContentsWithIndex& inserted :
         change.GetInsert()->contents) {
      containers::OnTabInserted(inserted.contents);
      RecordTabProfile(inserted.contents);
      // The tab the window opened with, if made with it (not restored, nor
      // adopted from another window: those have pages already). Marked as
      // the empty tab by the first update (MarkStartupEmptyTab()).
      if (!started_ && tab_strip_model->count() == 1 &&
          inserted.contents->GetController().IsInitialBlankNavigation()) {
        startup_tab_ = inserted.tab->GetHandle();
      }
      // Zen's Space routing: a new page may belong in another Space.
      space_routing_->OnTabInserted(inserted.tab, selection.old_tab);
    }
  }
  // The session's selected tab is an index, and upstream writes it only when
  // the selection changes, a tab is inserted before it or one is removed. A
  // move that takes the selected tab along (pinning it, adding it to the
  // Essentials, a drag) left the old index, so a restart selected the tab
  // that took its place (#614).
  if (change.type() == TabStripModelChange::kMoved &&
      tab_strip_model->active_index() != TabStripModel::kNoTab) {
    if (SessionService* session =
            SessionServiceFactory::GetForProfileIfExisting(
                browser_view_->GetProfile())) {
      session->SetSelectedTabInWindow(browser_view_->browser()->GetSessionID(),
                                      tab_strip_model->active_index());
    }
  }
  if (change.type() == TabStripModelChange::kRemoved) {
    // Closed, or moved to another window (a drag, "Move to another window",
    // chrome.tabs.move): only a close keeps the window (see
    // KeepWindowOnLastTabClosed(); TabStripEmpty() fires for both).
    last_removal_closed_ = std::ranges::all_of(
        change.GetRemove()->contents, [](const auto& removed) {
          return TabRemoveReasonUtils::WillDeleteWebContents(
              removed.remove_reason);
        });
  }
  // An Essential of a grid the window doesn't show (Zen's container-specific
  // Essentials): its Space shows (ShowActiveEssential()).
  if (selection.active_tab_changed() && selection.new_tab &&
      !IsEssentialShown(selection.new_tab)) {
    ScheduleUpdate();
  }
  if (change.type() != TabStripModelChange::kSelectionOnly) {
    ScheduleUpdate();
  } else if (selection.active_tab_changed()) {
    // (Writes the session only: it doesn't change the model.)
    StoreShownInSession();
  }
}

void KoanWorkspaceController::OnTabChangedAt(tabs::TabInterface* tab,
                                             TabChangeType change_type) {
  // The empty tab that navigated in place is an ordinary tab from then on.
  // (Here, not in the sidebar's controller, which runs only with the sidebar.)
  if (change_type == TabChangeType::kAll) {
    ClearEmptyTabMarkIfNavigated(tab);
    // window.open()'s tab of another profile, left alone until it asked for
    // its first page (MatchTabsToSpaceProfiles()): it may reopen in its
    // Space's now (#744).
    if (opener_tabs_.contains(tab->GetHandle())) {
      ScheduleUpdate();
    }
    // A pinned tab's page is part of its Space's stored entry: stored by
    // the next update, after its snapshot of the Spaces.
    if (IsEnabled() && IsPinnedInSpace(tab)) {
      ScheduleUpdate();
    }
  }
}

void KoanWorkspaceController::OnTabGroupChanged(const TabGroupChange& change) {
  if (change.type == TabGroupChange::kCreated && !restore_started_ &&
      SessionRestore::IsRestoring(browser_view_->GetProfile())) {
    // The first Space a restore adds. The Space the window's launch made is
    // to be merged into the restored ones, also when the user made other
    // Spaces meanwhile (the crash bubble's Restore, answered late): those
    // stay. Else the window's only Space until now, which is the one it
    // started with (a window the restore creates has none). Spaces the user
    // made are never replaced.
    restore_started_ = true;
    std::vector<SpaceInfo> before = GetSpaces();
    std::erase_if(
        before, [&](const SpaceInfo& info) { return info.id == change.group; });
    pre_restore_spaces_.clear();
    for (const SpaceInfo& info : before) {
      pre_restore_spaces_.insert(info.id);
    }
    // (A session saved before kShownSpaceSessionKey has no hook call.)
    if (!pre_restore_active_.Get()) {
      if (tabs::TabInterface* active = change.model->GetActiveTab()) {
        pre_restore_active_ = active->GetHandle();
      }
    }
    if (launch_space_ && pre_restore_spaces_.contains(*launch_space_)) {
      pre_restore_space_ = launch_space_;
    } else {
      pre_restore_space_ = before.size() == 1
                               ? std::make_optional(before.front().id)
                               : std::nullopt;
    }
  }
  if (change.type == TabGroupChange::kCreated) {
    // Not a group moved here from another window (a whole Space, which
    // leaves that one): one restored or recreated with a known id (tab
    // restore, Koan's own empty Space), checked in the next update.
    const TabGroupChange::CreateChange* create = change.GetCreateChange();
    if (!create || create->reason() != TabGroupChange::TabGroupCreationReason::
                                           kInsertedFromAnotherTabstrip) {
      resurrected_.insert(change.group);
    }
  }
  if (change.type == TabGroupChange::kVisualsChanged && !writing_space_) {
    // A foreign group whose creator set its looks itself (an extension's
    // tabGroups.update() after tabs.group()) keeps them.
    foreign_groups_.erase(change.group);
  }
  if (change.type == TabGroupChange::kClosed) {
    const bool deleted = deleting_.erase(change.group);
    const TabGroupChange::CloseChange* close = change.GetCloseChange();
    const bool moved_away =
        close &&
        close->reason() ==
            TabGroupChange::TabGroupClosureReason::kDetachedToAnotherTabstrip;
    const bool temporary = !moved_away && TemporarySpaces().erase(change.group);
    if (deleted || temporary) {
      DeletedSpaces().insert(change.group);
    }
    auto it = std::ranges::find(spaces_snapshot_, change.group,
                                &decltype(spaces_snapshot_)::value_type::first);
    // A session restored into this window (Restore after a crash) closes the
    // tab the window started on: that Space goes, the restored Spaces stay.
    // Zen's restore never adds a Space.
    const bool replaced_by_restore =
        restore_started_ && pre_restore_space_ == change.group;
    if (!deleted && !temporary && !moved_away && !replaced_by_restore &&
        it != spaces_snapshot_.end()) {
      std::optional<tab_groups::TabGroupId> next;
      if (it + 1 != spaces_snapshot_.end()) {
        next = (it + 1)->first;
      }
      closed_spaces_.push_back(
          {.id = change.group,
           .data = it->second,
           .next = next,
           .was_active = change.model->GetFocusedGroup() == change.group ||
                         (last_space_ == change.group &&
                          !change.model->GetFocusedGroup())});
    }
    last_active_tabs_.erase(change.group);
  }
  if (change.type == TabGroupChange::kVisualsChanged &&
      change.group == GetActiveSpace()) {
    if (header_) {
      std::optional<SpaceInfo> info = GetSpace(change.group);
      header_->Update(info->icon, info->name);
    }
    ApplySpaceColor();
  }
  ScheduleUpdate();
}

void KoanWorkspaceController::TabGroupedStateChanged(
    TabStripModel* tab_strip_model,
    std::optional<tab_groups::TabGroupId> old_group,
    std::optional<tab_groups::TabGroupId> new_group,
    tabs::TabInterface* tab,
    int index) {
  // A tab leaving its group without moving (chrome.tabs.ungroup() of a
  // Space's last tab, upstream's Remove from group) changes no tab strip
  // contents (OnTabStripModelChanged() isn't called), so nothing else would
  // bring it back into a Space. It goes back to the one it left
  // (EnsureOneSpaceShown()). (Folders, #60: a feature that leaves a tab
  // ungrouped on purpose must opt out of this heal, e.g. by pinning it or
  // through a check here.)
  if (old_group && !new_group && tab) {
    ungrouped_from_.insert_or_assign(tab->GetHandle(), *old_group);
  }
  // A tab that joins a Space takes its theme. The first tab of a Space that
  // is being restored (its other tabs have none yet) keeps the theme it
  // brought back, which is the Space's.
  if (new_group && tab && tab->GetContents()) {
    if (std::optional<std::string> theme = ThemeOfTabs(*new_group, tab);
        theme && GetTabSessionData(tab->GetContents(), kSpaceThemeSessionKey) !=
                     *theme) {
      SetTabSessionData(tab->GetContents(), kSpaceThemeSessionKey, *theme);
    }
    // And its container (#318; the tab keeps its own partition). A Space
    // whose other tabs carry none is one from before #318, with no
    // container: the tab mustn't bring its old Space's.
    const TabGroup* group =
        tab_strip_model->group_model() &&
                tab_strip_model->group_model()->ContainsTabGroup(*new_group)
            ? tab_strip_model->group_model()->GetTabGroup(*new_group)
            : nullptr;
    const std::string container =
        SessionValueOfTabs(*new_group, kSpaceContainerSessionKey, tab)
            .value_or(group && group->tab_count() > 1 ? kNoSpaceContainer
                                                      : std::string());
    if (!container.empty() &&
        GetTabSessionData(tab->GetContents(), kSpaceContainerSessionKey) !=
            container) {
      SetTabSessionData(tab->GetContents(), kSpaceContainerSessionKey,
                        container);
    }
    // And its real profile (#749): Default (none) where the Space's other
    // tabs carry none, except for the first tab of a Space being restored.
    const std::optional<std::string> space_profile =
        SessionValueOfTabs(*new_group, kSpaceProfileSessionKey, tab);
    if ((space_profile || (group && group->tab_count() > 1)) &&
        GetTabSessionData(tab->GetContents(), kSpaceProfileSessionKey) !=
            space_profile.value_or(std::string())) {
      SetTabSessionData(tab->GetContents(), kSpaceProfileSessionKey,
                        space_profile.value_or(std::string()));
    }
  }
  ScheduleUpdate();
}

void KoanWorkspaceController::OnTabGroupAdded(
    const tab_groups::TabGroupId& group_id) {
  // Upstream's AddToNewGroup() from outside Koan: Chrome's group shortcuts
  // and menus, an extension's tabs.group(), a promoted ephemeral group. It
  // becomes a Space (NormalizeSpaces()).
  if (!creating_space_ && !tab_strip_model()->IsEphemeralTabGroup(group_id)) {
    foreign_groups_.insert(group_id);
    ScheduleUpdate();
  }
}

void KoanWorkspaceController::OnTabGroupFocusChanged(
    std::optional<tab_groups::TabGroupId> new_focused_group_id,
    std::optional<tab_groups::TabGroupId> old_focused_group_id) {
  if (!new_focused_group_id) {
    if (old_focused_group_id) {
      last_space_ = old_focused_group_id;
    }
    ScheduleUpdate();
    return;
  }
  const std::optional<tab_groups::TabGroupId> from =
      old_focused_group_id ? old_focused_group_id : last_space_;
  last_space_ = new_focused_group_id;
  // The header shows the new Space right away, so that it slides in. A
  // rename in progress keeps the name typed so far, as leaving the field
  // does.
  std::optional<SpaceInfo> info = GetSpace(*new_focused_group_id);
  if (header_ && info) {
    header_->CommitRename();
    header_->Update(info->icon, info->name);
  }
  if (from && *from != *new_focused_group_id && GetSpace(*from)) {
    PlaySwitchAnimation(*from, *new_focused_group_id);
    // Screen readers hear where they are.
    if (header_ && info) {
      header_->GetViewAccessibility().AnnouncePolitely(
          base::StrCat({info->name, u" Space"}));
    }
  }
  // The new Space's Essentials in the same frame (after the old ones' layers
  // went to the slide), so that they slide in with it.
  UpdateEssentialsProfiles();
  // (Upstream's own focus-mode colour comes through ApplySpaceColor() too;
  // this covers the order the observers run in.)
  ApplySpaceColor();
  ScheduleUpdate();
}

void KoanWorkspaceController::OnViewIsDeleting(views::View* observed_view) {
  view_observations_.RemoveObservation(observed_view);
  if (observed_view == header_) {
    CancelSwipe(/*animate=*/false);
    header_ = nullptr;
  } else if (observed_view == add_space_badge_) {
    add_space_badge_ = nullptr;
  } else if (observed_view == bar_) {
    bar_ = nullptr;
  } else if (observed_view == creation_form_) {
    creation_form_ = nullptr;
  } else if (observed_view == region_) {
    CancelSwipe(/*animate=*/false);
    region_->RemovePreTargetHandler(wheel_handler_.get());
    region_ = nullptr;
    create_form_lock_.reset();
  }
}

// Colour.

void KoanWorkspaceController::ApplySpaceColor() {
  // The window's colours are its Space theme's, from KoanThemeController,
  // their one writer: a per-window user colour and colour mode, as
  // upstream's focus mode sets for a focused group, so the profile's colour
  // and theme stay the user's. (As upstream: browser_widget(), which is null
  // once the window is being deleted, and not a closed one; the hook can run
  // during window close.)
  BrowserWidget* widget = browser_view_->browser_widget();
  if (!widget || widget->IsClosed() || destroying_ || !IsEnabled()) {
    return;
  }
  if (KoanBrowserViewController* controller =
          KoanBrowserViewController::From(browser_view_.get())) {
    controller->theme()->ApplyWindowColors();
  }
}

// Hooks (koan_spaces.h).

tabs::TabInterface* PickSpaceTab(TabStripModel* tab_strip,
                                 const tab_groups::TabGroupId& group) {
  KoanWorkspaceController* spaces =
      KoanWorkspaceController::FromTabStrip(tab_strip);
  tabs::TabInterface* tab = spaces ? spaces->GetTabToShow(group) : nullptr;
  // Only one of the group's own tabs, or the active Essential (upstream's
  // selection must stay valid: a pinned tab is, in any focused group).
  return tab &&
                 (tab->GetGroup() == group ||
                  (tab->IsPinned() && tab == tab_strip->GetActiveTab())) &&
                 tab_strip->GetIndexOfTab(tab) != TabStripModel::kNoTab
             ? tab
             : nullptr;
}

void PlaceUnindexedTab(TabStripModel* tab_strip,
                       bool pinned,
                       int& index,
                       std::optional<tab_groups::TabGroupId>& group) {
  const std::optional<tab_groups::TabGroupId> space =
      tab_strip->GetFocusedGroup();
  if (pinned || group || !space ||
      !KoanWorkspaceController::FromTabStrip(tab_strip) ||
      !tab_strip->group_model()->ContainsTabGroup(*space)) {
    return;
  }
  // As the New Tab row (KoanSidebarTabsController::OpenNewTab()): at the top
  // of the Space, or with Zen's zen.view.show-newtab-button-top off at its
  // end.
  const gfx::Range tabs =
      tab_strip->group_model()->GetTabGroup(*space)->ListTabs();
  index = static_cast<int>(
      tab_strip->profile()->GetPrefs()->GetBoolean(prefs::kShowNewTabButtonTop)
          ? tabs.start()
          : tabs.end());
  group = space;
}

bool WrapsSpaces(TabStripModel* tab_strip) {
  return KoanWorkspaceController::FromTabStrip(tab_strip) != nullptr;
}

void OnRestoringShownSpace(BrowserWindowInterface* browser,
                           const std::string& data,
                           bool from_session_restore) {
  if (KoanWorkspaceController* spaces = SpacesOf(browser);
      spaces && from_session_restore) {
    spaces->OnSessionShownRestoring(data);
  }
}

bool IsEmptyTab(const tabs::TabInterface* tab) {
  if (!features::IsWorkspacesEnabled() || !tab || tab->IsPinned()) {
    return false;
  }
  content::WebContents* contents = tab->GetContents();
  // Marked when Koan made it, and an empty page still: it never navigates
  // (what is opened from it opens in a new tab). The mark first: most tabs
  // have none.
  return contents && !GetTabSessionData(contents, kEmptyTabKey).empty() &&
         IsEmptyPageUrl(contents->GetVisibleURL());
}

void ClearEmptyTabMarkIfNavigated(tabs::TabInterface* tab) {
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  if (contents && !IsEmptyPageUrl(contents->GetVisibleURL()) &&
      !GetTabSessionData(contents, kEmptyTabKey).empty()) {
    SetTabSessionData(contents, kEmptyTabKey, std::string());
  }
}

tabs::TabInterface* EnsureEmptyTab(
    BrowserWindowInterface* browser,
    const std::optional<tab_groups::TabGroupId>& space,
    int index,
    bool foreground) {
  TabStripModel* model = browser->GetTabStripModel();
  const bool spaces = SpacesOf(browser) != nullptr;
  const TabGroup* group = space && model->group_model() &&
                                  model->group_model()->ContainsTabGroup(*space)
                              ? model->group_model()->GetTabGroup(*space)
                              : nullptr;
  if (group) {
    const gfx::Range tabs = group->ListTabs();
    for (size_t i = tabs.start(); i < tabs.end(); ++i) {
      if (IsEmptyTab(model->GetTabAtIndex(static_cast<int>(i)))) {
        if (foreground) {
          model->ActivateTabAt(static_cast<int>(i));
        }
        return model->GetTabAtIndex(static_cast<int>(i));
      }
    }
    if (index < 0) {
      index = static_cast<int>(tabs.end());
    }
  }
  content::WebContents* contents = chrome::AddAndReturnTabAt(
      browser, GURL(), index, foreground,
      group ? space : std::optional<tab_groups::TabGroupId>());
  const int new_index =
      contents ? model->GetIndexOfWebContents(contents) : TabStripModel::kNoTab;
  if (new_index == TabStripModel::kNoTab) {
    return nullptr;
  }
  if (spaces) {
    MarkEmptyTab(model, new_index);
  }
  return model->GetTabAtIndex(new_index);
}

bool KeepAsEmptyTabInsteadOfClosing(tabs::TabInterface* tab) {
  if (!tab || tab->IsPinned() || IsEmptyTab(tab) ||
      !SpacesOf(tab->GetBrowserWindowInterface())) {
    return false;
  }
  const std::optional<tab_groups::TabGroupId> space = tab->GetGroup();
  TabStripModel* model = tab->GetBrowserWindowInterface()->GetTabStripModel();
  content::WebContents* contents = tab->GetContents();
  if (!space || !model->group_model() ||
      !model->group_model()->ContainsTabGroup(*space) ||
      model->group_model()->GetTabGroup(*space)->tab_count() != 1 ||
      !contents || !IsEmptyPageUrl(contents->GetVisibleURL()) ||
      contents->GetController().CanGoBack() ||
      contents->GetController().CanGoForward()) {
    return false;
  }
  MarkEmptyTab(model, model->GetIndexOfTab(tab));
  return true;
}

bool KeepWindowOnLastTabClosed(BrowserWindowInterface* browser) {
  if (!features::IsWorkspacesEnabled() ||
      browser->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      browser->GetProfile()->IsOffTheRecord() || browser->IsDeleteScheduled() ||
      browser->GetTabStripModel()->closing_all()) {
    return false;
  }
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  if (!controller) {
    return false;
  }
  // A window without Spaces, Zen's New Blank Window (an unsynced window,
  // also what a link or CDP opens in a new window with Zen's
  // open-link-in-new-unsynced-window on): it closes with its last tab, as
  // Zen's gZenWorkspaces.shouldCloseWindow() closes an unsynced window.
  if (!controller->workspaces()->IsEnabled()) {
    VLOG(1) << "Koan: the last tab closed in a window without Spaces (a New "
               "Blank Window): it closes";
    return false;
  }
  // The tab strip also empties when its last tab moves to another window: a
  // drag (which hides this window on macOS and relies on the empty strip
  // closing it), "Move to another window", chrome.tabs.move. Those removals
  // are never closes, so no separate check for a drag in progress: a global
  // one would also close this window when its last tab *closes* while a drag
  // runs in another window.
  if (!controller->workspaces()->LastTabsWereClosed()) {
    VLOG(1) << "Koan: the last tab left the window (not closed): it closes";
    return false;
  }
  // A window whose close is under way (its tabs' beforeunload or unload
  // handlers run) closes, as upstream's. Asked before UnloadController sees
  // the empty strip: Browser observes the tab strip first (its constructor,
  // before BrowserWindowFeatures makes the UnloadController).
  if (const UnloadController* unload = UnloadController::From(browser);
      unload && unload->is_attempting_to_close_browser()) {
    VLOG(1) << "Koan: the last tab closed with the window: it closes";
    return false;
  }
  VLOG(1) << "Koan: the last tab closed: the window stays, on an empty tab";
  controller->workspaces()->ExpectEmptyTab();
  // Not from inside the tab strip's close: it can't be modified there.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> window,
             base::WeakPtr<KoanBrowserViewController> controller) {
            if (!window || !controller || window->IsDeleteScheduled() ||
                !window->GetTabStripModel()->empty()) {
              return;
            }
            // UnloadController::TabStripEmpty() took the empty strip for the
            // window's close (kUnloadCompleted, "attempting to close"). The
            // window stays, so it is idle again; else the next tab closed
            // finishes that close (TabDetachedImpl() -> ProcessPendingTabs()
            // -> OnWindowClosing()), and Cmd+W on the page opened from the
            // empty state closed the window. As upstream does when a close
            // like this is cancelled (its download warning).
            if (UnloadController* unload = UnloadController::From(window.get());
                unload && unload->is_attempting_to_close_browser()) {
              unload->CancelWindowClose();
            }
            // Marked at once, so it never shows a row.
            if (tabs::TabInterface* tab =
                    EnsureEmptyTab(window.get(), std::nullopt, -1,
                                   /*foreground=*/true)) {
              controller->workspaces()->AdoptEmptyTab(tab->GetHandle());
            }
          },
          browser->GetWeakPtr(), controller->GetWeakPtr()));
  return true;
}

bool ShowsSpaceHeader(const views::View* tab_group_view) {
  const views::Widget* widget = tab_group_view->GetWidget();
  BrowserView* browser_view = widget
                                  ? BrowserView::GetBrowserViewForNativeWindow(
                                        widget->GetNativeWindow())
                                  : nullptr;
  KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  return controller && controller->workspaces()->IsEnabled();
}

bool ApplySpaceColor(TabStripModel* tab_strip) {
  KoanWorkspaceController* spaces =
      KoanWorkspaceController::FromTabStrip(tab_strip);
  if (!spaces) {
    return false;
  }
  spaces->ApplySpaceColor();
  return true;
}

bool HasSpaces(TabStripModel* tab_strip) {
  return KoanWorkspaceController::FromTabStrip(tab_strip) != nullptr;
}

std::optional<tab_groups::TabGroupId> CreateBackgroundSpace(
    TabStripModel* tab_strip,
    int index,
    const std::u16string& name,
    const std::u16string& icon,
    const std::string& profile) {
  KoanWorkspaceController* spaces =
      KoanWorkspaceController::FromTabStrip(tab_strip);
  if (!spaces || !spaces->IsEnabled()) {
    return std::nullopt;
  }
  return spaces->CreateTemporaryBackgroundSpace(
      index, {.name = name, .icon = icon, .profile = profile});
}

bool IsAgentSpace(const tab_groups::TabGroupId& space) {
  return TemporarySpaces().contains(space);
}

bool KeepsOtherSpacesRunning(const tabs::TabInterface* tab) {
  return tab && SpacesOf(tab->GetBrowserWindowInterface()) != nullptr;
}

bool CopiesTabBackgroundColor(content::WebContents* old_contents,
                              content::WebContents* new_contents) {
  if (!new_contents->GetController().IsInitialNavigation()) {
    return false;
  }
  const tabs::TabInterface* old_tab =
      tabs::TabInterface::MaybeGetFromContents(old_contents);
  const tabs::TabInterface* new_tab =
      tabs::TabInterface::MaybeGetFromContents(new_contents);
  if (!old_tab || !new_tab || !SpacesOf(new_tab->GetBrowserWindowInterface())) {
    return true;
  }
  // A Space is a tab group; Essentials are in none.
  return old_tab->GetGroup() == new_tab->GetGroup();
}

}  // namespace koan
