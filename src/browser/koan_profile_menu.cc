// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_profile_menu.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/auto_reset.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/ui/browser_element_identifiers.h"
#include "chrome/browser/ui/interaction/browser_elements.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/toolbar/app_menu_model.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "koan/browser/koan_profile_menu_slot.h"
#include "ui/base/interaction/element_tracker.h"
#include "ui/base/models/image_model.h"
#include "ui/base/models/menu_model.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/text_elider.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/controls/menu/menu_item_view.h"
#include "ui/views/controls/menu/menu_model_adapter.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/controls/menu/menu_types.h"

namespace koan {

namespace {

// The profile submenu with a title row on top that names this window's
// profile (the label and avatar of the app menu's "Your Koan" row), and with
// every chosen command posted, so it runs once the menu's own code has left
// the stack.
class ProfileMenuAdapter : public views::MenuModelAdapter {
 public:
  ProfileMenuAdapter(ui::MenuModel* profiles,
                     std::u16string profile_name,
                     ui::ImageModel avatar,
                     base::RepeatingClosure on_menu_closed)
      : views::MenuModelAdapter(profiles, std::move(on_menu_closed)),
        profile_name_(std::move(profile_name)),
        avatar_(std::move(avatar)) {}
  ProfileMenuAdapter(const ProfileMenuAdapter&) = delete;
  ProfileMenuAdapter& operator=(const ProfileMenuAdapter&) = delete;
  ~ProfileMenuAdapter() override = default;

  // Drops the commands posted and not run yet.
  void DropPendingCommands() { weak_factory_.InvalidateWeakPtrs(); }

  // True while a posted command is executing on the stack.
  bool is_in_command() const { return in_command_; }

  // views::MenuModelAdapter:
  void BuildMenu(views::MenuItemView* menu) override {
    views::MenuModelAdapter::BuildMenu(menu);
    if (profile_name_.empty()) {
      return;
    }
    // Truncate long profile names the same way ProfileSubMenuModel truncates
    // other-profile rows, and disable mnemonic parsing so an `&` in a user's
    // profile name is shown literally.
    const std::u16string title_text = gfx::TruncateString(
        profile_name_,
        static_cast<size_t>(
            GetLayoutConstant(LayoutConstant::kAppMenuMaximumCharacterLength)),
        gfx::CHARACTER_BREAK);
    // A title, as the submenu's own headings: not selectable, no command.
    views::MenuItemView* title = menu->AddMenuItemAt(
        0, ui::MenuModel::kTitleId, title_text, std::u16string(),
        std::u16string(), ui::ImageModel(), avatar_,
        views::MenuItemView::Type::kTitle, ui::NORMAL_SEPARATOR);
    title->set_may_have_mnemonics(false);
    title->SetEnabled(false);
    menu->AddSeparatorAt(1);
    menu->ChildrenChanged();
  }

 protected:
  // views::MenuModelAdapter:
  bool IsCommandVisible(int id) const override {
    // The title row is not in the model (a Guest or Incognito submenu has no
    // title of its own), so the model cannot say it is visible.
    return id == ui::MenuModel::kTitleId ||
           views::MenuModelAdapter::IsCommandVisible(id);
  }

  void ExecuteCommand(int id) override {
    ExecuteCommand(id, /*mouse_event_flags=*/0);
  }

  // MenuRunner runs this from inside its OnMenuClosed(), with the runner,
  // this adapter and the models on the stack. A command such as "Close this
  // profile" may close the window, and so destroy the shell's WebContents and
  // the ProfileMenu that owns them, so it is posted instead.
  void ExecuteCommand(int id, int mouse_event_flags) override {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&ProfileMenuAdapter::RunCommand,
                       weak_factory_.GetWeakPtr(), id, mouse_event_flags));
  }

 private:
  void RunCommand(int id, int mouse_event_flags) {
    base::AutoReset<bool> in_command(&in_command_, true);
    views::MenuModelAdapter::ExecuteCommand(id, mouse_event_flags);
  }

  const std::u16string profile_name_;
  const ui::ImageModel avatar_;
  bool in_command_ = false;
  base::WeakPtrFactory<ProfileMenuAdapter> weak_factory_{this};
};

// One open (or just closed) profile menu. Members are destroyed in reverse:
// the runner first (it cancels a menu still open, which uses the adapter and
// the models), then the adapter, then the models.
class OpenMenu : public ProfileMenuSession {
 public:
  OpenMenu() = default;
  ~OpenMenu() override = default;

  // ProfileMenuSession:
  bool IsRunning() const override { return runner && runner->IsRunning(); }
  bool IsInCommand() const override {
    return adapter && adapter->is_in_command();
  }
  void Cancel() override {
    if (runner) {
      runner->Cancel();
    }
  }
  void DropPendingCommands() override {
    if (adapter) {
      adapter->DropPendingCommands();
    }
  }

  std::unique_ptr<AppMenuModel> app_menu;
  std::unique_ptr<ProfileMenuAdapter> adapter;
  std::unique_ptr<views::MenuRunner> runner;
};

// The profile menu of one window, kept by its shell's WebContents (as
// WebUIBrowserPageHandler keeps the app menu's model and runner).
class ProfileMenu : public content::WebContentsUserData<ProfileMenu> {
 public:
  ProfileMenu(const ProfileMenu&) = delete;
  ProfileMenu& operator=(const ProfileMenu&) = delete;
  ~ProfileMenu() override = default;

  void Show(BrowserWindowInterface* browser,
            ui::AcceleratorProvider* accelerators,
            views::Widget* parent,
            const gfx::Rect& anchor) {
    // Called from the shell's mojo handler, never from the menu: the menu
    // still open (if any) can go now. Its runner cancels it first, so the
    // new one is not refused as a second active menu.
    const uint64_t generation = slot_.Reset();

    auto menu = std::make_unique<OpenMenu>();
    // The whole app menu is built for its "Your Koan" submenu: that submenu's
    // model is private to app_menu_model.cc, and it hands its commands to
    // AppMenuModel (add, manage, guest, customize, close; another profile is
    // opened by the submenu itself).
    menu->app_menu = std::make_unique<AppMenuModel>(accelerators, browser);
    menu->app_menu->Init();
    const std::optional<size_t> index = menu->app_menu->GetIndexOfCommandId(
        AppMenuModel::kProfileMenuPlaceholder);
    if (!index) {
      return;
    }
    ui::MenuModel* profiles = menu->app_menu->GetSubmenuModelAt(*index);
    if (!profiles) {
      return;
    }
    // The "Your Koan" row's label is this window's profile name ("Guest",
    // "Incognito" for those windows) and its icon the profile's avatar.
    menu->adapter = std::make_unique<ProfileMenuAdapter>(
        profiles, menu->app_menu->GetLabelAt(*index),
        menu->app_menu->GetIconAt(*index),
        base::BindRepeating(&ProfileMenuSlot::ScheduleRelease,
                            slot_.GetWeakPtr(), generation));
    menu->runner = std::make_unique<views::MenuRunner>(
        menu->adapter->CreateMenu(), views::MenuRunner::HAS_MNEMONICS);
    views::MenuRunner* runner = menu->runner.get();
    slot_.Set(std::move(menu));
    // A bubble anchor that opens above: MenuController puts a kBubbleTopRight
    // menu above the anchor when it fits between the anchor and the top of
    // the screen, else below, and starts it at the button's left edge so it
    // reaches towards the page (to the left of the button when it would pass
    // the screen's right edge). It compares with the screen, not the window;
    // the button is at the bottom of the window, so above is inside it. On
    // Wayland the compositor places the menu from the xdg_positioner request,
    // which Koan's menu_controller.cc hook makes "above, flip if it does not
    // fit" for this anchor (upstream asks below-first for every menu).
    runner->RunMenuAt(parent, /*button_controller=*/nullptr, anchor,
                      views::MenuAnchorPosition::kBubbleTopRight,
                      ui::mojom::MenuSourceType::kMouse);
  }

 private:
  friend class content::WebContentsUserData<ProfileMenu>;

  explicit ProfileMenu(content::WebContents* contents)
      : content::WebContentsUserData<ProfileMenu>(*contents) {}

  ProfileMenuSlot slot_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(ProfileMenu);

}  // namespace

bool ShowProfileMenu(BrowserWindowInterface* browser,
                     ui::AcceleratorProvider* accelerators,
                     views::Widget* parent,
                     content::WebContents* shell) {
  if (!browser || !parent || !shell) {
    return false;
  }
  ui::TrackedElement* button =
      BrowserElements::From(browser)->GetElement(kToolbarAvatarButtonElementId);
  if (!button) {
    return false;
  }
  ProfileMenu::GetOrCreateForWebContents(shell)->Show(
      browser, accelerators, parent, button->GetScreenBounds());
  return true;
}

}  // namespace koan
