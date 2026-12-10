// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_profile_menu.h"

#include <memory>
#include <optional>

#include "chrome/browser/ui/browser_element_identifiers.h"
#include "chrome/browser/ui/interaction/browser_elements.h"
#include "chrome/browser/ui/toolbar/app_menu_model.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "ui/base/interaction/element_tracker.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/controls/menu/menu_item_view.h"
#include "ui/views/controls/menu/menu_model_adapter.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/controls/menu/menu_types.h"

namespace koan {

namespace {

// The open profile menu of one window, kept by its shell's WebContents (as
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
    Close();
    // The whole app menu is built for its "Your Koan" submenu: that submenu's
    // model is private to app_menu_model.cc, and it hands its commands to
    // AppMenuModel (add, manage, guest, customize, close; another profile is
    // opened by the submenu itself).
    app_menu_ = std::make_unique<AppMenuModel>(accelerators, browser);
    app_menu_->Init();
    const std::optional<size_t> index =
        app_menu_->GetIndexOfCommandId(AppMenuModel::kProfileMenuPlaceholder);
    if (!index) {
      Close();
      return;
    }
    ui::MenuModel* profiles = app_menu_->GetSubmenuModelAt(*index);
    if (!profiles) {
      Close();
      return;
    }
    adapter_ = std::make_unique<views::MenuModelAdapter>(profiles);
    runner_ = std::make_unique<views::MenuRunner>(
        adapter_->CreateMenu(), views::MenuRunner::HAS_MNEMONICS);
    // As the app menu: below the button when there is room, else above it
    // (the menu controller flips it), so a footer button gets it above.
    runner_->RunMenuAt(parent, /*button_controller=*/nullptr, anchor,
                       views::MenuAnchorPosition::kTopRight,
                       ui::mojom::MenuSourceType::kMouse);
  }

 private:
  friend class content::WebContentsUserData<ProfileMenu>;

  explicit ProfileMenu(content::WebContents* contents)
      : content::WebContentsUserData<ProfileMenu>(*contents) {}

  // The runner goes first: it cancels a menu still open, which uses the
  // adapter and the model.
  void Close() {
    runner_.reset();
    adapter_.reset();
    app_menu_.reset();
  }

  // Declared in the order they are made, so they are destroyed in reverse.
  std::unique_ptr<AppMenuModel> app_menu_;
  std::unique_ptr<views::MenuModelAdapter> adapter_;
  std::unique_ptr<views::MenuRunner> runner_;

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
