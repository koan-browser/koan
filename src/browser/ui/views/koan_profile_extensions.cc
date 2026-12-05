// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_profile_extensions.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/tab_list/tab_list_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/extensions/extension_keybinding_registry_views.h"
#include "chrome/browser/ui/views/extensions/extensions_toolbar_desktop.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/web_contents.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/extension.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_compact_mode_controller.h"
#include "koan/browser/ui/views/koan_extensions_hooks.h"
#include "koan/browser/ui/views/koan_profile_window.h"
#include "koan/browser/ui/views/koan_sidebar_extensions.h"
#include "koan/browser/ui/views/koan_sidebar_nav_view.h"
#include "ui/base/class_property.h"
#include "ui/views/focus/focus_manager.h"

DEFINE_UI_CLASS_PROPERTY_TYPE(koan::KoanProfileWindow*)

namespace koan {

namespace {

// The profile window the toolbar's extensions container was made over; the
// container owns it, so it lives exactly as long as what was given it.
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(KoanProfileWindow, kKoanProfileWindowKey)

Profile* ProfileOf(content::BrowserContext* context) {
  return Profile::FromBrowserContext(context);
}

Profile* OriginalProfileOf(content::BrowserContext* context) {
  return ProfileOf(context)->GetOriginalProfile();
}

// Whether a window of `window_profile` shows the extensions of its active
// tab's profile.
bool FollowsActiveTab(Profile* window_profile) {
  return real_profiles::IsEnabled() && window_profile &&
         !window_profile->IsOffTheRecord();
}

// Whether `contents` is a tab of the real profile `original` (or its
// off-the-record profile).
bool IsTabOf(content::WebContents* contents, Profile* original) {
  return contents &&
         OriginalProfileOf(contents->GetBrowserContext()) == original;
}

KoanSidebarExtensionsView* PillOf(BrowserView* browser_view) {
  KoanBrowserViewController* controller =
      KoanBrowserViewController::From(browser_view);
  KoanSidebarNavView* nav = controller && controller->compact_mode()
                                ? controller->compact_mode()->sidebar_nav()
                                : nullptr;
  return nav ? nav->extensions() : nullptr;
}

}  // namespace

KoanProfileExtensions::KoanProfileExtensions(BrowserView* browser_view)
    : browser_view_(browser_view), profile_(browser_view->GetProfile()) {}

KoanProfileExtensions::~KoanProfileExtensions() {
  OnBrowserViewDestroying();
}

void KoanProfileExtensions::OnAddedToWidget() {
  // Only a window with the toolbar's extensions container (not a popup, an
  // app's window or one whose toolbar is WebUI's).
  if (following_ || !FollowsActiveTab(browser_view_->GetProfile()) ||
      browser_view_->browser()->GetType() !=
          BrowserWindowInterface::TYPE_NORMAL ||
      !browser_view_->toolbar() ||
      !browser_view_->toolbar()->GetExtensionsButton()) {
    return;
  }
  following_ = true;
  BrowserWindowInterface* browser = browser_view_->browser();
  browser->GetTabStripModel()->AddObserver(this);
  const auto update_commands = base::BindRepeating(
      [](KoanProfileExtensions* self, BrowserWindowInterface*) {
        self->UpdateCommandsActivation();
      },
      base::Unretained(this));
  did_become_active_ = browser->RegisterDidBecomeActive(update_commands);
  did_become_inactive_ = browser->RegisterDidBecomeInactive(update_commands);
  Update();
}

void KoanProfileExtensions::OnBrowserViewDestroying() {
  if (!following_) {
    return;
  }
  following_ = false;
  browser_view_->browser()->GetTabStripModel()->RemoveObserver(this);
  did_become_active_ = {};
  did_become_inactive_ = {};
  profile_window_ = nullptr;
  // Before the focus manager goes. The container (and its profile window)
  // goes with the toolbar.
  commands_.reset();
  profile_observation_.Reset();
}

Profile* KoanProfileExtensions::profile() const {
  return profile_;
}

BrowserWindowInterface* KoanProfileExtensions::window() const {
  return profile_window_ ? profile_window_.get() : browser_view_->browser();
}

void KoanProfileExtensions::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (selection.active_tab_changed() ||
      change.type() == TabStripModelChange::kReplaced) {
    ScheduleUpdate();
  }
}

void KoanProfileExtensions::OnProfileWillBeDestroyed(Profile* profile) {
  // Not a moment longer: its services go next.
  ShowProfile(browser_view_->GetProfile());
}

Profile* KoanProfileExtensions::ActiveProfile() const {
  Profile* window_profile = browser_view_->GetProfile();
  content::WebContents* active =
      browser_view_->browser()->GetTabStripModel()->GetActiveWebContents();
  if (!active) {
    return window_profile;
  }
  Profile* profile = ProfileOf(active->GetBrowserContext());
  // Only a real profile Koan lists (a container's tab is the window's
  // profile's), and never one shutting down.
  if (profile == window_profile || profile->IsOffTheRecord() ||
      profile->ShutdownStarted() || real_profiles::DirOf(profile).empty()) {
    return window_profile;
  }
  return profile;
}

void KoanProfileExtensions::ScheduleUpdate() {
  if (update_pending_) {
    return;
  }
  update_pending_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&KoanProfileExtensions::Update,
                                weak_factory_.GetWeakPtr()));
}

void KoanProfileExtensions::Update() {
  update_pending_ = false;
  // Not while the window closes its tabs.
  BrowserWindowInterface* browser = browser_view_->browser();
  if (!following_ || browser->IsDeleteScheduled() ||
      browser->GetTabStripModel()->closing_all()) {
    return;
  }
  if (Profile* active = ActiveProfile(); active != profile_) {
    ShowProfile(active);
  }
}

void KoanProfileExtensions::ShowProfile(Profile* profile) {
  if (!following_ || profile == profile_) {
    return;
  }
  ToolbarView* toolbar = browser_view_->toolbar();
  if (!toolbar || !toolbar->GetExtensionsButton()) {
    return;
  }
  BrowserWindowInterface* browser = browser_view_->browser();
  KoanSidebarExtensionsView* pill = PillOf(browser_view_);
  // The pill's buttons drive the old container's view models.
  if (pill) {
    pill->WillResetContainer();
  }
  commands_.reset();
  profile_observation_.Reset();
  std::unique_ptr<KoanProfileWindow> profile_window;
  if (profile != browser_view_->GetProfile()) {
    profile_window = std::make_unique<KoanProfileWindow>(browser, profile);
  }
  BrowserWindowInterface* window =
      profile_window ? profile_window.get() : browser;
  ExtensionsToolbarDesktop* container =
      toolbar->ResetExtensionsContainer(window);
  CHECK(container);
  profile_ = profile;
  profile_window_ = profile_window.get();
  if (profile_window) {
    container->SetProperty(kKoanProfileWindowKey, std::move(profile_window));
  }
  if (profile != browser_view_->GetProfile()) {
    profile_observation_.Observe(profile);
    if (views::FocusManager* focus_manager = browser_view_->GetFocusManager()) {
      commands_ = std::make_unique<ExtensionKeybindingRegistryViews>(
          profile, TabListInterface::From(browser),
          extensions::ExtensionKeybindingRegistry::ALL_EXTENSIONS,
          focus_manager);
      UpdateCommandsActivation();
    }
  }
  if (pill) {
    pill->OnContainerReset();
  }
}

void KoanProfileExtensions::UpdateCommandsActivation() {
  // What chrome://extensions' shortcut editor pauses while it records one
  // (ExtensionCommandsGlobalRegistry::registry_for_active_window()), as
  // BrowserView does for the window's own registry.
  if (commands_) {
    commands_->OnHostActivationChanged(browser_view_->browser()->IsActive());
  }
}

bool ShowsOtherProfile(BrowserWindowInterface* window) {
  if (!real_profiles::IsEnabled() || !window) {
    return false;
  }
  content::WebContents* active =
      window->GetTabStripModel()->GetActiveWebContents();
  return active && IsOtherProfilesTab(window->GetProfile(), active);
}

BrowserWindowInterface* UnwrapProfileWindow(BrowserWindowInterface* window) {
  return KoanProfileWindow::Unwrap(window);
}

bool IsOtherProfilesTab(content::BrowserContext* context,
                        content::WebContents* tab) {
  if (!real_profiles::IsEnabled() || !context || !tab) {
    return false;
  }
  return !IsTabOf(tab, OriginalProfileOf(context));
}

bool IsCommandOffInWindow(content::BrowserContext* context,
                          TabListInterface* tab_list) {
  if (!real_profiles::IsEnabled() || !context || !tab_list) {
    return false;
  }
  tabs::TabInterface* tab = tab_list->GetActiveTab();
  return tab && IsOtherProfilesTab(context, tab->GetContents());
}

bool IsOtherProfilesExtension(content::WebContents* contents,
                              const extensions::Extension& extension) {
  if (!real_profiles::IsEnabled() || !contents) {
    return false;
  }
  return extensions::ExtensionRegistry::Get(contents->GetBrowserContext())
             ->enabled_extensions()
             .GetByID(extension.id()) != &extension;
}

BrowserWindowInterface* FindWindowForProfile(Profile* profile) {
  if (!real_profiles::IsEnabled() || !profile ||
      real_profiles::DirOf(profile).empty()) {
    return nullptr;
  }
  Profile* original = profile->GetOriginalProfile();
  BrowserWindowInterface* active_tab = nullptr;
  BrowserWindowInterface* any_tab = nullptr;
  BrowserWindowInterface* any = nullptr;
  // The order only ranks the windows (see the iterator's note); each kind is
  // looked for in every window.
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* window) {
        if (window->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
            window->GetProfile()->IsOffTheRecord() ||
            !FollowsActiveTab(window->GetProfile())) {
          return true;
        }
        if (!any) {
          any = window;
        }
        TabStripModel* tabs = window->GetTabStripModel();
        if (!active_tab && IsTabOf(tabs->GetActiveWebContents(), original)) {
          active_tab = window;
        }
        for (int i = 0; !any_tab && i < tabs->count(); ++i) {
          if (IsTabOf(tabs->GetWebContentsAt(i), original)) {
            any_tab = window;
          }
        }
        return !active_tab;
      });
  return active_tab ? active_tab : any_tab ? any_tab : any;
}

}  // namespace koan
