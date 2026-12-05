// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_BROWSER_VIEW_CONTROLLER_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_BROWSER_VIEW_CONTROLLER_H_

#include <map>
#include <memory>
#include <string>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "build/build_config.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

class BrowserView;
class BrowserWindowInterface;

namespace koan {

class AiStarterPackFilter;
class KoanActiveProfileController;
class KoanAgentIndicator;
class KoanBookmarkSpaces;
class KoanColorSchemeSync;
class KoanCommandPalette;
class KoanCompactModeController;
class KoanDownloadAnimation;
class KoanFolderController;
class KoanGlanceController;
class KoanPinnedTabController;
class KoanQuickWindowController;
class KoanLibraryController;
class KoanLoadingIndicator;
class KoanMediaController;
class KoanProfileExtensions;
class KoanShortcutController;
class KoanSplitHeaderController;
#if BUILDFLAG(IS_LINUX)
class KoanSystemThemeLock;
#endif
class KoanSessionTitles;
class KoanSidebarTabsController;
class KoanSpaceExtensionsGuard;
class KoanTabActivationTracker;
class KoanTabAutoCloser;
class KoanToast;
class KoanThemeController;
class KoanUrlBarController;
class KoanVerticalTabsPolicy;
class KoanWelcome;
class KoanWindowDragController;
class KoanWindowSyncClient;
class KoanWorkspaceController;

// Per-window Koan state and behaviour. Owned by its BrowserView through a
// ui::ClassProperty; created and destroyed by the hooks in
// koan_browser_view_hooks.h. Compact mode and sidebar styling hang off this.
//
// Teardown runs once, at the first of:
// - the browser's close being final (RegisterBrowserDidClose(), from
//   UnloadController::OnWindowCloseComplete(): unload handlers ran and the
//   tabs are closed), the usual case: the widget, the widgets it owns
//   (Koan's overlays, bubbles) and the browser's window features are all
//   still there. On macOS it is the only one before the widget goes: the
//   browser is deleted, and with it the widget (DeleteBrowserWindow()),
//   before its NSWindow closes, so OnWidgetDestroying() comes from ~Widget,
//   after ~BrowserWidget;
// - the window's widget being destroyed (OnWidgetDestroying()), for a widget
//   whose native window closes without the browser closing first;
// - ~BrowserView (DestroyFor()), for a widget deleted without its native
//   window closing first. By then BrowserView::DeleteBrowserWindow() has
//   nulled browser_widget(), the owned widgets are closed and the browser's
//   window features are torn down (BrowserWidget::~BrowserWidget()): the #153
//   crash came from UI work at that point.
class KoanBrowserViewController : public views::ViewObserver,
                                  public views::WidgetObserver {
 public:
  explicit KoanBrowserViewController(BrowserView* browser_view);
  KoanBrowserViewController(const KoanBrowserViewController&) = delete;
  KoanBrowserViewController& operator=(const KoanBrowserViewController&) =
      delete;
  ~KoanBrowserViewController() override;

  static void CreateFor(BrowserView* browser_view);
  static void DestroyFor(BrowserView* browser_view);

  // Returns null for a BrowserView that has no controller.
  static KoanBrowserViewController* From(const BrowserView* browser_view);

  BrowserView* browser_view() const { return browser_view_; }
  KoanCompactModeController* compact_mode() const {
    return compact_mode_.get();
  }
  // What the sidebar's state machine may do in this window.
  KoanVerticalTabsPolicy* vertical_tabs() const { return vertical_tabs_.get(); }
  KoanToast* toast() const { return toast_.get(); }
  KoanUrlBarController* url_bar() const { return url_bar_.get(); }
  KoanWorkspaceController* workspaces() const { return workspaces_.get(); }
  KoanSidebarTabsController* sidebar_tabs() const {
    return sidebar_tabs_.get();
  }
  KoanPinnedTabController* pinned_tabs() const { return pinned_tabs_.get(); }
  KoanFolderController* folders() const { return folders_.get(); }
  KoanThemeController* theme() const { return theme_.get(); }
  KoanGlanceController* glance() const { return glance_.get(); }
  KoanSplitHeaderController* split_header() const {
    return split_header_.get();
  }
  KoanLibraryController* library() const { return library_.get(); }
  KoanShortcutController* shortcuts() const { return shortcuts_.get(); }
  KoanMediaController* media() const { return media_.get(); }
  // The extensions UI's profile: the active tab's (koan_profile_extensions.h).
  KoanProfileExtensions* profile_extensions() const {
    return profile_extensions_.get();
  }
  KoanTabAutoCloser* tab_auto_closer() const { return tab_auto_closer_.get(); }
  KoanDownloadAnimation* download_animation() const {
    return download_animation_.get();
  }
  // The profile the window's own UI shows (real profiles, #755).
  KoanActiveProfileController* active_profile() const {
    return active_profile_.get();
  }
  KoanWelcome* welcome() const { return welcome_.get(); }
  KoanWindowSyncClient* window_sync() const { return window_sync_.get(); }
  KoanCommandPalette* command_palette() const { return command_palette_.get(); }
  // Agent control's indicator (it also marks the sidebar's agent tabs).
  KoanAgentIndicator* agent_indicator() const { return agent_indicator_.get(); }
  // A quick window's own UI (koan_quick_window_controller.h); null in other
  // windows.
  KoanQuickWindowController* quick_window() const {
    return quick_window_.get();
  }
  // Koan features' data for this window's session (koan_session_data.h).
  std::map<std::string, std::string>& session_data() { return session_data_; }

  base::WeakPtr<KoanBrowserViewController> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  // Number of live controllers, i.e. open browser windows.
  static int live_count();

 private:
  // views::ViewObserver:
  void OnViewAddedToWidget(views::View* observed_view) override;
  void OnViewBoundsChanged(views::View* observed_view) override;

  // views::WidgetObserver:
  void OnWidgetDestroying(views::Widget* widget) override;

  // The browser's close is final (RegisterBrowserDidClose()).
  void OnBrowserDidClose(BrowserWindowInterface* browser);

  // Lets every controller go of the window's UI, once. Nothing is forwarded
  // to the controllers afterwards.
  void TearDown();

  // Rounds the content card's corners when it is shown, restores upstream's
  // corners otherwise. Runs after each layout of the contents area, since the
  // card depends on tab strip mode and fullscreen state.
  void UpdateContentCard();

  const raw_ptr<BrowserView> browser_view_;
  // First: compact mode and the rest ask it to change the sidebar's state.
  std::unique_ptr<KoanVerticalTabsPolicy> vertical_tabs_;
  std::unique_ptr<KoanCompactModeController> compact_mode_;
  std::unique_ptr<KoanToast> toast_;
  std::unique_ptr<KoanSidebarTabsController> sidebar_tabs_;
  // After compact_mode_, which it works with.
  std::unique_ptr<KoanUrlBarController> url_bar_;
  std::unique_ptr<KoanWorkspaceController> workspaces_;
  std::unique_ptr<KoanPinnedTabController> pinned_tabs_;
  std::unique_ptr<KoanFolderController> folders_;
  std::unique_ptr<KoanThemeController> theme_;
  std::unique_ptr<KoanColorSchemeSync> color_scheme_sync_;
#if BUILDFLAG(IS_LINUX)
  std::unique_ptr<KoanSystemThemeLock> system_theme_lock_;
#endif
  std::unique_ptr<KoanGlanceController> glance_;
  std::unique_ptr<KoanLibraryController> library_;
  std::unique_ptr<KoanTabActivationTracker> tab_activation_;
  std::unique_ptr<KoanSessionTitles> session_titles_;
  std::unique_ptr<KoanTabAutoCloser> tab_auto_closer_;
  // Extensions off in a Space's profile: the side panel and toolbar (#473).
  std::unique_ptr<KoanSpaceExtensionsGuard> space_extensions_;
  std::unique_ptr<KoanProfileExtensions> profile_extensions_;
  std::unique_ptr<KoanMediaController> media_;
  std::unique_ptr<KoanDownloadAnimation> download_animation_;
  std::unique_ptr<KoanActiveProfileController> active_profile_;
  std::unique_ptr<KoanLoadingIndicator> loading_indicator_;
  // After Glance, which it asks whether it is open.
  std::unique_ptr<KoanSplitHeaderController> split_header_;
  std::unique_ptr<KoanWindowDragController> window_drag_;
  std::unique_ptr<KoanWelcome> welcome_;
  // Zen's window sync: after the Spaces and pinned tabs it reconciles.
  std::unique_ptr<KoanWindowSyncClient> window_sync_;
  // Bookmarks per Space: follows the Spaces and window sync's ids for them.
  std::unique_ptr<KoanBookmarkSpaces> bookmark_spaces_;
  // "An agent is connected"; it also starts agent control with the first
  // window (koan/browser/agent/koan_agent_service.h).
  std::unique_ptr<KoanAgentIndicator> agent_indicator_;
  // Quick windows only.
  std::unique_ptr<KoanQuickWindowController> quick_window_;
  // Last: it calls into the controllers above.
  std::unique_ptr<KoanShortcutController> shortcuts_;
  // Its commands run the shortcuts above.
  std::unique_ptr<KoanCommandPalette> command_palette_;
  std::map<std::string, std::string> session_data_;
  bool torn_down_ = false;
  base::ScopedMultiSourceObservation<views::View, views::ViewObserver>
      observations_{this};
  // The window's widget. BrowserView observes it from its AddedToWidget(),
  // before Koan does, so its OnWidgetDestroying() (which closes the
  // remaining tabs) runs before Koan's teardown.
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::CallbackListSubscription browser_did_close_subscription_;
  // Keeps Chromium's AI search shortcuts off (see the constructor).
  std::unique_ptr<AiStarterPackFilter> ai_starter_pack_filter_;
  base::WeakPtrFactory<KoanBrowserViewController> weak_factory_{this};
};

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_BROWSER_VIEW_CONTROLLER_H_
