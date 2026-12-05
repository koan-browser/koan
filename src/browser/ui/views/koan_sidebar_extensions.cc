// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_sidebar_extensions.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/extensions/extension_context_menu_model.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/extensions/extensions_container.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/toolbar/toolbar_action_view_model.h"
#include "chrome/browser/ui/views/extensions/browser_action_drag_data.h"
#include "chrome/browser/ui/views/extensions/extension_context_menu_controller.h"
#include "chrome/browser/ui/views/extensions/extensions_container_views.h"
#include "chrome/browser/ui/views/extensions/extensions_menu_coordinator.h"
#include "chrome/browser/ui/views/extensions/extensions_menu_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/toolbar_button_provider.h"
#include "extensions/common/extension_features.h"
#include "koan/browser/containers/koan_container_extensions.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/ui/color/koan_color_id.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_compact_mode.h"
#include "koan/browser/ui/views/koan_compact_mode_controller.h"
#include "koan/browser/ui/views/koan_extension_drop.h"
#include "koan/browser/ui/views/koan_extensions_hooks.h"
#include "koan/browser/ui/views/koan_profile_extensions.h"
#include "koan/browser/ui/views/koan_sidebar_metrics.h"
#include "koan/browser/ui/views/koan_sidebar_nav_view.h"
#include "koan/browser/ui/views/koan_url_bar.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/base/dragdrop/os_exchange_data_provider.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/events/event_handler.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/animation/ink_drop.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/button/menu_button.h"
#include "ui/views/controls/button/menu_button_controller.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"

namespace koan {

namespace {

// Zen's zen.view.overflow-webext-toolbar-threshold: the extensions take at
// most this share of the URL bar.
constexpr int kOverflowThresholdPercent = 55;

// Zen's fade (zen-omnibox.css: opacity 0.15s).
constexpr base::TimeDelta kFadeDuration = base::Milliseconds(150);

// After a click, while the popup is on its way (the toolbar container may
// first pop the extension out), the button stays for its popup to point at.
constexpr base::TimeDelta kPressHold = base::Seconds(1);

const gfx::Size& ButtonSize() {
  static const gfx::Size size(kUrlPillButtonSize, kUrlPillButtonSize);
  return size;
}

}  // namespace

// One extension's button: upstream's ToolbarActionView in the pill's look,
// driving the same view model.
class KoanSidebarExtensionsView::Button
    : public views::MenuButton,
      public views::ContextMenuController,
      public ExtensionContextMenuController::Observer {
  METADATA_HEADER(Button, views::MenuButton)

 public:
  Button(KoanSidebarExtensionsView* owner,
         ToolbarActionsModel::ActionId action_id)
      : owner_(owner),
        owner_weak_(owner->GetWeakPtr()),
        action_id_(std::move(action_id)) {
    SetCallback(base::BindRepeating(&KoanSidebarExtensionsView::OnButtonPressed,
                                    base::Unretained(owner_),
                                    base::Unretained(this)));
    // Like ToolbarActionView: on release, so a drag doesn't open the popup.
    button_controller()->set_notify_action(
        views::ButtonController::NotifyAction::kOnRelease);
    SetHorizontalAlignment(gfx::ALIGN_CENTER);
    SetBorder(views::CreateEmptyBorder(gfx::Insets()));
    SetPreferredSize(ButtonSize());
    SetHasInkDropActionOnClick(true);
    views::InkDrop::Get(this)->SetMode(views::InkDropHost::InkDropMode::ON);
    views::InkDrop::Get(this)->SetBaseColor(kColorKoanUrlPillForeground);
    views::InstallCircleHighlightPathGenerator(this);
    set_context_menu_controller(this);
    set_drag_controller(owner_);
  }
  Button(const Button&) = delete;
  Button& operator=(const Button&) = delete;
  ~Button() override {
    set_drag_controller(nullptr);
    set_context_menu_controller(nullptr);
  }

  const ToolbarActionsModel::ActionId& action_id() const { return action_id_; }

  bool IsMenuRunning() const { return menu_ && menu_->IsMenuRunning(); }

  // The extension is going away: its context menu (which its view model
  // owns) closes.
  void ResetMenu() { menu_.reset(); }

  void Update(ToolbarActionViewModel* model, content::WebContents* contents) {
    if (model != observed_model_) {
      observed_model_ = model;
      icon_subscription_ = model->RegisterIconUpdateObserver(
          base::BindRepeating(&KoanSidebarExtensionsView::UpdateButtons,
                              owner_->weak_factory_.GetWeakPtr()));
    }
    SetImageModel(views::Button::STATE_NORMAL,
                  model->GetIcon(contents, ButtonSize()));
    SetTooltipText(model->GetTooltip(contents));
    GetViewAccessibility().SetName(model->GetAccessibleName(contents));
  }

  // views::ContextMenuController: Chromium's menu for the extension.
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override {
    ToolbarActionViewModel* model = owner_->GetModel(action_id_);
    if (!model || IsMenuRunning()) {
      return;
    }
    menu_ = std::make_unique<ExtensionContextMenuController>(
        model, this,
        extensions::ExtensionContextMenuModel::ContextMenuSource::
            kToolbarAction);
    menu_->ShowContextMenuForView(source, point, source_type);
  }

  // views::View:
  void OnDragDone() override {
    views::MenuButton::OnDragDone();
    owner_->OnButtonDragDone();
  }
  // A button that has focus keeps the buttons shown. (Through the weak
  // pointer: the focus goes as the buttons are removed, which includes the
  // owner's destruction, when its members are gone.)
  void OnFocus() override {
    views::MenuButton::OnFocus();
    if (owner_weak_) {
      owner_weak_->UpdateReveal();
    }
  }
  void OnBlur() override {
    views::MenuButton::OnBlur();
    if (owner_weak_) {
      owner_weak_->UpdateReveal();
    }
  }

  // ExtensionContextMenuController::Observer:
  void OnContextMenuShown() override { owner_->UpdateReveal(); }
  void OnContextMenuClosed() override { owner_->UpdateReveal(); }

 private:
  const raw_ptr<KoanSidebarExtensionsView> owner_;
  const base::WeakPtr<KoanSidebarExtensionsView> owner_weak_;
  const ToolbarActionsModel::ActionId action_id_;
  // Only to tell whether the subscription is for the current model; never
  // dereferenced (the container owns the models).
  raw_ptr<const ToolbarActionViewModel, DisableDanglingPtrDetection>
      observed_model_ = nullptr;
  base::CallbackListSubscription icon_subscription_;
  std::unique_ptr<ExtensionContextMenuController> menu_;
};

BEGIN_METADATA(KoanSidebarExtensionsView, Button)
END_METADATA

// The sidebar region's pointer enter and exit (they come to the region, not
// its children), like Zen's toolbox hover.
class KoanSidebarExtensionsView::SidebarHoverHandler : public ui::EventHandler {
 public:
  SidebarHoverHandler(KoanSidebarExtensionsView* owner, views::View* region)
      : owner_(owner), region_(region) {
    region_->AddPreTargetHandler(this);
  }
  SidebarHoverHandler(const SidebarHoverHandler&) = delete;
  SidebarHoverHandler& operator=(const SidebarHoverHandler&) = delete;
  ~SidebarHoverHandler() override { region_->RemovePreTargetHandler(this); }

  // ui::EventHandler:
  void OnMouseEvent(ui::MouseEvent* event) override {
    if (event->target() != region_.get()) {
      return;
    }
    if (event->type() == ui::EventType::kMouseEntered) {
      owner_->OnSidebarHovered(true);
    } else if (event->type() == ui::EventType::kMouseExited) {
      owner_->OnSidebarHovered(false);
    }
  }

 private:
  const raw_ptr<KoanSidebarExtensionsView> owner_;
  const raw_ptr<views::View> region_;
};

KoanSidebarExtensionsView::KoanSidebarExtensionsView(BrowserView* browser_view)
    : browser_view_(browser_view) {
  // Hidden until the sidebar is hovered (and there is something to show).
  SetVisible(false);
  SetPaintToLayer();
  layer()->SetFillsBoundsOpaquely(false);
  layer()->SetOpacity(0.0f);
  if (ToolbarActionsModel* model = ToolbarActionsModel::Get(GetProfile())) {
    model_observation_.Observe(model);
  }
  browser_view_->browser()->GetTabStripModel()->AddObserver(this);
  pref_change_registrar_.Init(
      browser_view_->GetProfile()->GetOriginalProfile()->GetPrefs());
  pref_change_registrar_.Add(
      prefs::kUserContainers,
      base::BindRepeating(&KoanSidebarExtensionsView::ScheduleRebuild,
                          base::Unretained(this)));
  Rebuild();
}

KoanSidebarExtensionsView::~KoanSidebarExtensionsView() {
  browser_view_->browser()->GetTabStripModel()->RemoveObserver(this);
  hover_handler_.reset();
}

views::View* KoanSidebarExtensionsView::GetButtonForAction(
    std::string_view action_id) const {
  if (!revealed_) {
    return nullptr;
  }
  for (size_t i = 0; i < buttons_.size() && i < fitting_; ++i) {
    Button* button = buttons_[i];
    if (button->action_id() == action_id && button->IsDrawn() &&
        !button->GetVisibleBounds().IsEmpty()) {
      return button;
    }
  }
  return nullptr;
}

base::WeakPtr<KoanSidebarExtensionsView>
KoanSidebarExtensionsView::GetWeakPtr() {
  return weak_factory_.GetWeakPtr();
}

std::vector<std::string> KoanSidebarExtensionsView::GetActionIdsForTesting()
    const {
  std::vector<std::string> ids;
  for (const Button* button : buttons_) {
    ids.push_back(button->action_id());
  }
  return ids;
}

base::CallbackListSubscription
KoanSidebarExtensionsView::AddSidebarHoverCallback(
    base::RepeatingClosure callback) {
  return sidebar_hover_callbacks_.Add(std::move(callback));
}

views::Widget* KoanSidebarExtensionsView::ShowExtensionsMenuAt(
    views::View* anchor) {
  KoanBrowserViewController* controller =
      KoanBrowserViewController::From(browser_view_);
  BrowserWindowInterface* browser = GetWindow();
  ExtensionsContainer* container = GetContainer();
  ExtensionsContainerViews* container_views =
      browser_view_->toolbar_button_provider()
          ? browser_view_->toolbar_button_provider()
                ->GetExtensionsContainerViews()
          : nullptr;
  if (!controller || !anchor || !anchor->GetWidget() || !container ||
      !container_views) {
    return nullptr;
  }
  // The menu points at the peeked sidebar (compact mode): keep it out.
  controller->compact_mode()->HoldSidebarForBubble();
  // Upstream's two menus, as the puzzle button shows them
  // (ExtensionsToolbarButton::ToggleExtensionsMenu()), at `anchor`.
  views::Widget* menu = nullptr;
  if (base::FeatureList::IsEnabled(
          extensions_features::kExtensionsMenuAccessControl)) {
    if (!menu_coordinator_) {
      menu_coordinator_ =
          std::make_unique<ExtensionsMenuCoordinator>(browser, container);
    }
    if (menu_coordinator_->IsShowing()) {
      menu_coordinator_->Hide();
    }
    menu_coordinator_->Show(views::BubbleAnchor(anchor), container_views);
    menu = menu_coordinator_->GetExtensionsMenuWidget();
  } else {
    if (ExtensionsMenuView::IsShowing()) {
      ExtensionsMenuView::Hide();
    }
    menu = ExtensionsMenuView::ShowBubble(views::BubbleAnchor(anchor), browser,
                                          container, container_views);
  }
  // Into the window from the sidebar's edge, not out of it.
  views::BubbleDialogDelegate* bubble =
      menu && menu->widget_delegate()
          ? menu->widget_delegate()->AsBubbleDialogDelegate()
          : nullptr;
  if (bubble) {
    bubble->SetArrow(IsSidebarOnRight(anchor) ? views::BubbleBorder::TOP_RIGHT
                                              : views::BubbleBorder::TOP_LEFT);
  }
  return menu;
}

void KoanSidebarExtensionsView::AddedToWidget() {
  // The sidebar: the vertical tab strip region this view is in. Its pointer
  // enter and exit come to it (not its children), like Zen's toolbox hover.
  views::View* region = browser_view_->tab_strip_view();
  if (region && region->Contains(this) && region_ != region) {
    hover_handler_.reset();
    region_ = region;
    hover_handler_ = std::make_unique<SidebarHoverHandler>(this, region);
    sidebar_hovered_ = region_->IsMouseHovered();
  }
  if (parent()) {
    parent_observation_.Reset();
    parent_observation_.Observe(parent());
  }
  UpdateFit();
  sidebar_hover_callbacks_.Notify();
}

void KoanSidebarExtensionsView::RemovedFromWidget() {
  hover_handler_.reset();
  region_ = nullptr;
  parent_observation_.Reset();
  sidebar_hovered_ = false;
}

gfx::Size KoanSidebarExtensionsView::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return gfx::Size(static_cast<int>(fitting_) * ButtonSize().width(),
                   ButtonSize().height());
}

void KoanSidebarExtensionsView::Layout(PassKey) {
  for (size_t i = fitting_; i < buttons_.size(); ++i) {
    buttons_[i]->SetVisible(false);
  }
  // A dragged button shows where it would drop.
  std::vector<size_t> order;
  if (const std::optional<size_t> from =
          drop_preview_ ? FittingIndexOf(drop_preview_->action_id)
                        : std::nullopt) {
    order = ExtensionDropOrder(fitting_, *from, drop_preview_->slot);
  } else {
    for (size_t i = 0; i < fitting_; ++i) {
      order.push_back(i);
    }
  }
  int x = 0;
  for (const size_t i : order) {
    Button* button = buttons_[i];
    button->SetVisible(true);
    button->SetBounds(x, (height() - ButtonSize().height()) / 2,
                      ButtonSize().width(), ButtonSize().height());
    x += ButtonSize().width();
  }
}

bool KoanSidebarExtensionsView::GetDropFormats(
    int* formats,
    std::set<ui::ClipboardFormatType>* format_types) {
  return BrowserActionDragData::GetDropFormats(format_types);
}

bool KoanSidebarExtensionsView::AreDropTypesRequired() {
  return BrowserActionDragData::AreDropTypesRequired();
}

bool KoanSidebarExtensionsView::CanDrop(const ui::OSExchangeData& data) {
  return BrowserActionDragData::CanDrop(data, GetProfile());
}

int KoanSidebarExtensionsView::OnDragUpdated(const ui::DropTargetEvent& event) {
  BrowserActionDragData data;
  // Only along the buttons the drag can move between (the extension may
  // also have gone meanwhile).
  if (!data.Read(event.data()) || !FittingIndexOf(data.id()) ||
      !GetModel(data.id())) {
    ClearDropPreview();
    return ui::DragDropTypes::DRAG_NONE;
  }
  const size_t slot = ExtensionDropSlot(GetMirroredXInView(event.x()),
                                        ButtonSize().width(), fitting_);
  if (!drop_preview_ || drop_preview_->action_id != data.id() ||
      drop_preview_->slot != slot) {
    drop_preview_ = DropPreview{data.id(), slot};
    InvalidateLayout();
  }
  return ui::DragDropTypes::DRAG_MOVE;
}

void KoanSidebarExtensionsView::OnDragExited() {
  ClearDropPreview();
}

views::View::DropCallback KoanSidebarExtensionsView::GetDropCallback(
    const ui::DropTargetEvent& event) {
  BrowserActionDragData data;
  if (!data.Read(event.data()) || !drop_preview_ ||
      drop_preview_->action_id != data.id()) {
    ClearDropPreview();
    return base::NullCallback();
  }
  return base::BindOnce(&KoanSidebarExtensionsView::MovePinnedAction,
                        weak_factory_.GetWeakPtr(), drop_preview_->action_id,
                        drop_preview_->slot);
}

void KoanSidebarExtensionsView::WriteDragDataForView(views::View* sender,
                                                     const gfx::Point& press_pt,
                                                     ui::OSExchangeData* data) {
  auto it = std::ranges::find_if(
      buttons_, [sender](const Button* button) { return button == sender; });
  if (it == buttons_.end()) {
    return;
  }
  Button* button = *it;
  // As the toolbar's (ExtensionsToolbarDesktop::WriteDragDataForView()).
  if (ToolbarActionViewModel* model = GetModel(button->action_id())) {
    data->provider().SetDragImage(
        model->GetIcon(GetActiveContents(), ButtonSize())
            .Rasterize(GetColorProvider()),
        press_pt.OffsetFromOrigin());
  }
  BrowserActionDragData(button->action_id(),
                        static_cast<size_t>(it - buttons_.begin()))
      .Write(GetProfile(), data);
  // Shown until the drag ends, wherever the pointer goes.
  dragged_id_ = button->action_id();
  UpdateReveal();
}

int KoanSidebarExtensionsView::GetDragOperationsForView(views::View* sender,
                                                        const gfx::Point& p) {
  // As the toolbar: Incognito doesn't change the profile's order.
  return GetProfile()->IsOffTheRecord() ? ui::DragDropTypes::DRAG_NONE
                                        : ui::DragDropTypes::DRAG_MOVE;
}

bool KoanSidebarExtensionsView::CanStartDragForView(views::View* sender,
                                                    const gfx::Point& press_pt,
                                                    const gfx::Point& p) {
  // As ExtensionsToolbarViewModel::IsActionDraggable(): pinned (every
  // button is), not in Incognito, not force-pinned (ToolbarActionsModel
  // keeps those at the end).
  auto it = std::ranges::find_if(
      buttons_, [sender](const Button* button) { return button == sender; });
  const ToolbarActionsModel* model = model_observation_.IsObserving()
                                         ? model_observation_.GetSource()
                                         : nullptr;
  return it != buttons_.end() && model && !GetProfile()->IsOffTheRecord() &&
         !model->IsActionForcePinned((*it)->action_id());
}

std::optional<size_t> KoanSidebarExtensionsView::FittingIndexOf(
    std::string_view action_id) const {
  for (size_t i = 0; i < buttons_.size() && i < fitting_; ++i) {
    if (buttons_[i]->action_id() == action_id) {
      return i;
    }
  }
  return std::nullopt;
}

void KoanSidebarExtensionsView::OnButtonDragDone() {
  dragged_id_.reset();
  ClearDropPreview();
  UpdateReveal();
}

void KoanSidebarExtensionsView::ClearDropPreview() {
  if (drop_preview_) {
    drop_preview_.reset();
    InvalidateLayout();
  }
}

void KoanSidebarExtensionsView::MovePinnedAction(
    std::string action_id,
    size_t slot,
    const ui::DropTargetEvent& event,
    ui::mojom::DragOperation& output_drag_op,
    std::unique_ptr<ui::LayerTreeOwner> drag_image) {
  ToolbarActionsModel* model = model_observation_.IsObserving()
                                   ? model_observation_.GetSource()
                                   : nullptr;
  if (!model || GetProfile()->IsOffTheRecord() || slot >= fitting_ ||
      !FittingIndexOf(action_id)) {
    ClearDropPreview();
    return;
  }
  // The slot's button's place in the model: the moved one goes there, the
  // ones between shift over (pinned extensions without a button, which the
  // model may list, stay put relative to the others).
  const std::vector<ToolbarActionsModel::ActionId>& pinned =
      model->pinned_action_ids();
  const auto target = std::ranges::find(pinned, buttons_[slot]->action_id());
  if (target == pinned.end() ||
      std::ranges::find(pinned, action_id) == pinned.end()) {
    ClearDropPreview();
    return;
  }
  model->MovePinnedAction(action_id,
                          static_cast<size_t>(target - pinned.begin()));
  output_drag_op = ui::mojom::DragOperation::kMove;
  // In the model's order now, without the preview's jump back.
  Rebuild();
}

void KoanSidebarExtensionsView::OnToolbarActionAdded(
    const ToolbarActionsModel::ActionId& action_id) {
  ScheduleRebuild();
}

void KoanSidebarExtensionsView::OnToolbarActionRemoved(
    const ToolbarActionsModel::ActionId& action_id) {
  // Now, before the container lets go of the view model the menu uses.
  for (Button* button : buttons_) {
    if (button->action_id() == action_id) {
      button->ResetMenu();
    }
  }
  ScheduleRebuild();
}

void KoanSidebarExtensionsView::OnToolbarActionUpdated(
    const ToolbarActionsModel::ActionId& action_id) {
  UpdateButtons();
}

void KoanSidebarExtensionsView::OnToolbarModelInitialized() {
  ScheduleRebuild();
}

void KoanSidebarExtensionsView::OnToolbarPinnedActionsChanged() {
  ScheduleRebuild();
}

void KoanSidebarExtensionsView::OnToolbarActionsModelShutdown() {
  model_observation_.Reset();
  for (Button* button : buttons_) {
    button->ResetMenu();
  }
  buttons_.clear();
  RemoveAllChildViews();
  UpdateFit();
}

void KoanSidebarExtensionsView::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  // Which buttons there are depends on the active tab's profile.
  if (selection.active_tab_changed()) {
    Rebuild();
  }
}

void KoanSidebarExtensionsView::OnPopupClosed() {
  UpdateReveal();
}

void KoanSidebarExtensionsView::WillResetContainer() {
  menu_coordinator_.reset();
  if (ExtensionsMenuView::IsShowing()) {
    ExtensionsMenuView::Hide();
  }
  for (Button* button : buttons_) {
    button->ResetMenu();
  }
  model_observation_.Reset();
  dragged_id_.reset();
  drop_preview_.reset();
  buttons_.clear();
  RemoveAllChildViews();
}

void KoanSidebarExtensionsView::OnContainerReset() {
  if (ToolbarActionsModel* model = ToolbarActionsModel::Get(GetProfile())) {
    model_observation_.Observe(model);
  }
  Rebuild();
}

void KoanSidebarExtensionsView::OnSidebarHovered(bool hovered) {
  sidebar_hovered_ = hovered;
  UpdateReveal();
  sidebar_hover_callbacks_.Notify();
}

void KoanSidebarExtensionsView::OnViewBoundsChanged(
    views::View* observed_view) {
  UpdateFit();
}

ExtensionsContainer* KoanSidebarExtensionsView::GetContainer() const {
  return ExtensionsContainer::From(*browser_view_->browser());
}

Profile* KoanSidebarExtensionsView::GetProfile() const {
  KoanBrowserViewController* controller =
      KoanBrowserViewController::From(browser_view_);
  return controller && controller->profile_extensions()
             ? controller->profile_extensions()->profile()
             : browser_view_->GetProfile();
}

BrowserWindowInterface* KoanSidebarExtensionsView::GetWindow() const {
  KoanBrowserViewController* controller =
      KoanBrowserViewController::From(browser_view_);
  return controller && controller->profile_extensions()
             ? controller->profile_extensions()->window()
             : browser_view_->browser();
}

content::WebContents* KoanSidebarExtensionsView::GetActiveContents() const {
  return browser_view_->browser()->GetTabStripModel()->GetActiveWebContents();
}

ToolbarActionViewModel* KoanSidebarExtensionsView::GetModel(
    const std::string& action_id) const {
  ExtensionsContainer* container = GetContainer();
  return container ? container->GetActionForId(action_id) : nullptr;
}

void KoanSidebarExtensionsView::ScheduleRebuild() {
  if (rebuild_pending_) {
    return;
  }
  // The container makes and drops its view models in its own observer of the
  // same change, which may run after this one.
  rebuild_pending_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&KoanSidebarExtensionsView::Rebuild,
                                weak_factory_.GetWeakPtr()));
}

void KoanSidebarExtensionsView::Rebuild() {
  rebuild_pending_ = false;
  drop_preview_.reset();
  const ToolbarActionsModel* model = model_observation_.IsObserving()
                                         ? model_observation_.GetSource()
                                         : nullptr;
  // In the toolbar's order (the user's).
  std::vector<ToolbarActionsModel::ActionId> ids;
  content::WebContents* contents = GetActiveContents();
  // None while the container is still another profile's than the tab's.
  if (model && model->actions_initialized() &&
      !ShowsOtherProfile(GetWindow())) {
    for (const ToolbarActionsModel::ActionId& id : model->pinned_action_ids()) {
      if (GetModel(id) && !containers::IsExtensionOffInContents(contents, id)) {
        ids.push_back(id);
      }
    }
  }
  // The buttons that stay are kept, not remade: one may be the source of a
  // drag that is running (a view removed from its widget gets no
  // OnDragDone()).
  std::vector<raw_ptr<Button>> buttons;
  for (size_t i = 0; i < ids.size(); ++i) {
    auto it = std::ranges::find_if(buttons_, [&](const Button* button) {
      return button->action_id() == ids[i];
    });
    Button* button = it != buttons_.end()
                         ? it->get()
                         : AddChildView(std::make_unique<Button>(this, ids[i]));
    if (it != buttons_.end()) {
      buttons_.erase(it);
    }
    ReorderChildView(button, i);
    buttons.push_back(button);
  }
  // (The buttons that go lose their focus as they are removed, which looks at
  // `buttons_`: only the ones that stay are in it by then.)
  std::vector<Button*> gone(buttons_.begin(), buttons_.end());
  buttons_ = std::move(buttons);
  for (Button* button : gone) {
    button->ResetMenu();
    RemoveChildViewT(button);
  }
  if (dragged_id_ && std::ranges::find(ids, *dragged_id_) == ids.end()) {
    dragged_id_.reset();
  }
  InvalidateLayout();
  UpdateButtons();
  UpdateFit();
}

void KoanSidebarExtensionsView::UpdateButtons() {
  content::WebContents* contents = GetActiveContents();
  for (Button* button : buttons_) {
    if (ToolbarActionViewModel* model = GetModel(button->action_id())) {
      button->Update(model, contents);
    }
  }
}

void KoanSidebarExtensionsView::UpdateFit() {
  const int room =
      parent() ? parent()->width() * kOverflowThresholdPercent / 100 : 0;
  const size_t fitting =
      std::min(buttons_.size(),
               static_cast<size_t>(std::max(0, room / ButtonSize().width())));
  if (fitting != fitting_) {
    fitting_ = fitting;
    PreferredSizeChanged();
    InvalidateLayout();
  }
  UpdateReveal();
}

bool KoanSidebarExtensionsView::ShouldReveal() const {
  if (fitting_ == 0) {
    return false;
  }
  if (sidebar_hovered_ || dragged_id_ || press_hold_timer_.IsRunning()) {
    return true;
  }
  for (Button* button : buttons_) {
    if (button->HasFocus() || button->IsMenuRunning()) {
      return true;
    }
    if (ToolbarActionViewModel* model = GetModel(button->action_id());
        model && model->IsShowingPopup()) {
      return true;
    }
  }
  return false;
}

void KoanSidebarExtensionsView::UpdateReveal() {
  const bool reveal = ShouldReveal();
  if (reveal == revealed_) {
    return;
  }
  revealed_ = reveal;
  layer()->GetAnimator()->AbortAllAnimations();
  if (!gfx::Animation::ShouldRenderRichAnimation()) {
    layer()->SetOpacity(reveal ? 1.0f : 0.0f);
    SetVisible(reveal);
    return;
  }
  if (reveal) {
    SetVisible(true);
    views::AnimationBuilder()
        .Once()
        .SetDuration(kFadeDuration)
        .SetOpacity(this, 1.0f, gfx::Tween::LINEAR);
    return;
  }
  // Zen: the fade, then the room goes.
  views::AnimationBuilder()
      .OnEnded(base::BindOnce(
          [](base::WeakPtr<KoanSidebarExtensionsView> view) {
            if (view && !view->revealed_) {
              view->SetVisible(false);
            }
          },
          weak_factory_.GetWeakPtr()))
      .Once()
      .SetDuration(kFadeDuration)
      .SetOpacity(this, 0.0f, gfx::Tween::LINEAR);
}

void KoanSidebarExtensionsView::OnButtonPressed(Button* button) {
  ToolbarActionViewModel* model = GetModel(button->action_id());
  if (!model) {
    return;
  }
  // The popup points at the button: keep it (and, in compact mode, the
  // peeked sidebar) there while it opens.
  press_hold_timer_.Start(FROM_HERE, kPressHold, this,
                          &KoanSidebarExtensionsView::UpdateReveal);
  UpdateReveal();
  if (KoanBrowserViewController* controller =
          KoanBrowserViewController::From(browser_view_)) {
    controller->compact_mode()->HoldSidebarForBubble();
  }
  // As ToolbarActionView::ButtonPressed(): an extension that can't run here
  // shows its menu.
  if (model->IsEnabled(GetActiveContents())) {
    model->ExecuteUserAction(
        ToolbarActionViewModel::InvocationSource::kToolbarButton);
  } else {
    button->ShowContextMenuForView(button,
                                   button->GetKeyboardContextMenuLocation(),
                                   ui::mojom::MenuSourceType::kNone);
  }
}

BEGIN_METADATA(KoanSidebarExtensionsView)
END_METADATA

namespace {

// The sidebar's extension buttons of the window the toolbar's extensions
// container `container` is in, if there are any.
KoanSidebarExtensionsView* GetSidebarExtensions(const views::View* container) {
  if (!container->GetWidget()) {
    return nullptr;
  }
  auto* browser_view =
      views::AsViewClass<BrowserView>(container->GetWidget()->client_view());
  KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  KoanSidebarNavView* nav =
      controller ? controller->compact_mode()->sidebar_nav() : nullptr;
  return nav ? nav->extensions() : nullptr;
}

}  // namespace

views::View* GetExtensionsAnchorView(const views::View* container,
                                     std::string_view action_id) {
  // Also where the toolbar is there (null), and to have compact mode look
  // at what is open.
  views::View* fallback = GetBubbleAnchorView(container);
  if (!fallback || action_id.empty()) {
    return fallback;
  }
  KoanSidebarExtensionsView* extensions = GetSidebarExtensions(container);
  views::View* button =
      extensions ? extensions->GetButtonForAction(action_id) : nullptr;
  return button ? button : fallback;
}

void OnExtensionPopupClosed(const views::View* container) {
  if (KoanSidebarExtensionsView* extensions = GetSidebarExtensions(container)) {
    extensions->OnPopupClosed();
  }
}

}  // namespace koan
