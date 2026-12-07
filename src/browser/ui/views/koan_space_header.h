// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_HEADER_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_HEADER_H_

#include <memory>
#include <optional>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "components/tab_groups/tab_group_id.h"
#include "koan/browser/ui/views/koan_space_tunnels.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"

namespace views {
class Button;
class Label;
class LabelButton;
class MenuRunner;
class Textfield;
}  // namespace views

namespace koan {

class KoanWorkspaceController;

// The Space header above the Space's tabs (Zen's current-workspace
// indicator): the active Space's icon and name. Double-click the name to
// rename the Space in place, the icon to change it; right-click (or the
// "..." button shown on hover) opens the Space menu. From the keyboard, the
// header takes focus: Enter (or the menu key) opens the menu, F2 renames.
class KoanSpaceHeaderView : public views::View,
                            public views::ContextMenuController,
                            public views::TextfieldController,
                            public views::ViewObserver,
                            public KoanSpaceTunnels::Observer,
                            public ui::SimpleMenuModel::Delegate {
  METADATA_HEADER(KoanSpaceHeaderView, views::View)

 public:
  explicit KoanSpaceHeaderView(KoanWorkspaceController* controller);
  KoanSpaceHeaderView(const KoanSpaceHeaderView&) = delete;
  KoanSpaceHeaderView& operator=(const KoanSpaceHeaderView&) = delete;
  ~KoanSpaceHeaderView() override;

  // Shows a Space (`icon` empty: none), or nothing while no Space is active.
  void Update(const std::u16string& icon, const std::u16string& name);
  void Clear();
  bool has_space() const { return has_space_; }

  // In-place rename of the active Space, like Zen's (Enter or leaving the
  // field keeps the name, Escape cancels).
  void StartRename();
  void CommitRename();
  void CancelRename();
  bool IsRenaming() const;

  views::View* icon_view();
  // The mark of the Space's SSH tunnel (#470), null-free; visible only while
  // the Space's profile connects over SSH.
  views::LabelButton* remote_view() { return remote_; }
  std::u16string GetName() const;
  std::u16string GetIcon() const;

  // views::View:
  void Layout(PassKey) override;
  bool OnMousePressed(const ui::MouseEvent& event) override;
  bool OnKeyPressed(const ui::KeyEvent& event) override;
  void OnFocus() override;
  void OnBlur() override;
  void OnMouseEntered(const ui::MouseEvent& event) override;
  void OnMouseExited(const ui::MouseEvent& event) override;
  void OnPaintBackground(gfx::Canvas* canvas) override;

  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override;

  // views::TextfieldController:
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& key_event) override;

  // views::ViewObserver:
  void OnViewFocused(views::View* observed_view) override;
  void OnViewBlurred(views::View* observed_view) override;

  // KoanSpaceTunnels::Observer:
  void OnSpaceTunnelsChanged() override;

  // ui::SimpleMenuModel::Delegate (the tunnel's menu):
  void ExecuteCommand(int command_id, int event_flags) override;
  bool IsCommandIdEnabled(int command_id) const override;

 private:
  void FinishRename(bool keep);
  void ShowMenu(const gfx::Point& screen_point);
  // The "..." button shows while the header is hovered or has focus.
  void UpdateActionsVisibility();
  bool IsHighlighted() const;
  // The active Space's tunnel key (KoanSpaceTunnels::StatusFor()): its real
  // profile's folder, else its container, Serialize()d; or empty.
  std::string ActiveContainer() const;
  // Shows the tunnel's state in remote_.
  void UpdateRemote();
  void ShowRemoteMenu();

  const raw_ptr<KoanWorkspaceController> controller_;
  raw_ptr<views::Label> icon_ = nullptr;
  raw_ptr<views::Label> name_ = nullptr;
  raw_ptr<views::Textfield> rename_field_ = nullptr;
  raw_ptr<views::Button> actions_ = nullptr;
  raw_ptr<views::LabelButton> remote_ = nullptr;
  std::unique_ptr<ui::SimpleMenuModel> remote_menu_model_;
  std::unique_ptr<views::MenuRunner> remote_menu_runner_;
  base::ScopedObservation<KoanSpaceTunnels, KoanSpaceTunnels::Observer>
      tunnels_observation_{this};
  bool has_space_ = false;
  bool hovered_ = false;
  // The Space being renamed (it stays the one renamed if the window
  // switches Space meanwhile).
  std::optional<tab_groups::TabGroupId> renaming_;
  bool refocus_after_rename_ = false;

  // The rename field and the "..." button, for their focus.
  base::ScopedMultiSourceObservation<views::View, views::ViewObserver>
      child_observations_{this};
};

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_HEADER_H_
