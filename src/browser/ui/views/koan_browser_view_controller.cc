// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_browser_view_controller.h"

#include <algorithm>
#include <memory>
#include <vector>

#include "base/functional/bind.h"

#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "build/build_config.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#if BUILDFLAG(IS_MAC)
#include "chrome/browser/ui/fullscreen_util_mac.h"
#endif
#if BUILDFLAG(IS_LINUX)
#include "chrome/browser/app_mode/app_mode_utils.h"
#include "chrome/browser/ui/exclusive_access/exclusive_access_manager.h"
#include "chrome/browser/ui/exclusive_access/fullscreen_controller.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#endif
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/profiles/avatar_toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_data.h"
#include "components/search_engines/template_url_service.h"
#include "components/search_engines/template_url_service_observer.h"
#include "components/search_engines/template_url_starter_pack_data.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/ui/views/koan_agent_indicator.h"
#include "koan/browser/ui/views/koan_bookmark_spaces.h"
#include "koan/browser/ui/views/koan_color_scheme_sync.h"
#include "koan/browser/ui/views/koan_command_palette.h"
#include "koan/browser/ui/views/koan_command_policy.h"
#include "koan/browser/ui/views/koan_compact_mode.h"
#include "koan/browser/ui/views/koan_compact_mode_controller.h"
#include "koan/browser/ui/views/koan_content_card.h"
#include "koan/browser/ui/views/koan_download_animation.h"
#include "koan/browser/ui/views/koan_folder_controller.h"
#include "koan/browser/ui/views/koan_glance_controller.h"
#include "koan/browser/ui/views/koan_import_summary.h"
#include "koan/browser/ui/views/koan_library.h"
#include "koan/browser/ui/views/koan_loading_indicator.h"
#include "koan/browser/ui/views/koan_media_controller.h"
#include "koan/browser/ui/views/koan_pinned_tabs.h"
#include "koan/browser/ui/views/koan_quick_window_controller.h"
#include "koan/browser/ui/views/koan_session_data.h"
#include "koan/browser/ui/views/koan_session_titles.h"
#include "koan/browser/ui/views/koan_shortcuts.h"
#include "koan/browser/ui/views/koan_sidebar_metrics.h"
#include "koan/browser/ui/views/koan_sidebar_tabs_controller.h"
#include "koan/browser/ui/views/koan_space_extensions.h"
#include "koan/browser/ui/views/koan_split_header.h"
#include "koan/browser/ui/views/koan_tab_activation.h"
#include "koan/browser/ui/views/koan_tab_auto_closer.h"
#include "koan/browser/ui/views/koan_theme_controller.h"
#include "koan/browser/ui/views/koan_toast.h"
#include "koan/browser/ui/views/koan_updates.h"
#include "koan/browser/ui/views/koan_url_bar_controller.h"
#include "koan/browser/ui/views/koan_vertical_tabs_policy.h"
#include "koan/browser/ui/views/koan_welcome.h"
#include "koan/browser/ui/views/koan_window_drag.h"
#include "koan/browser/ui/views/koan_window_sync.h"
#include "koan/browser/ui/views/koan_window_sync_client.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "ui/base/class_property.h"
#include "ui/views/widget/widget.h"

#if BUILDFLAG(IS_LINUX)
#include "koan/browser/ui/views/koan_system_theme_lock_linux.h"
#endif

DEFINE_UI_CLASS_PROPERTY_TYPE(koan::KoanBrowserViewController*)

namespace koan {

// Zen has no Google AI: Chromium's @gemini and @aimode search shortcuts (the
// starter pack) are kept switched off, once the search engines have loaded
// and whenever they change, so Settings > Search engine can't switch them back
// on. (Audit O6, .agents/notes/upstream/omnibox-lockdown.md.)
class AiStarterPackFilter : public TemplateURLServiceObserver {
 public:
  explicit AiStarterPackFilter(TemplateURLService* service)
      : service_(service) {
    observation_.Observe(service);
    if (service->loaded()) {
      ScheduleApply();
    }
  }

  // TemplateURLServiceObserver (also called once the service has loaded):
  void OnTemplateURLServiceChanged() override { ScheduleApply(); }

 private:
  // Not from the notification itself: deactivating a search engine runs the
  // service's own Update(), which notifies and touches other observer lists
  // that forbid re-entrancy (a CHECK failure at startup when done inside the
  // "loaded" notification).
  void ScheduleApply() {
    if (apply_scheduled_) {
      return;
    }
    apply_scheduled_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&AiStarterPackFilter::Apply,
                                  weak_factory_.GetWeakPtr()));
  }

  void Apply() {
    apply_scheduled_ = false;
    using template_url_starter_pack_data::StarterPackId;
    // Deactivating one notifies the observers again, which schedules another
    // pass; that pass finds nothing left to do.
    std::vector<raw_ptr<TemplateURL>> to_deactivate;
    for (TemplateURL* url : service_->GetTemplateURLs()) {
      const StarterPackId id = url->starter_pack_id();
      if ((id == StarterPackId::kGemini || id == StarterPackId::kAiMode) &&
          url->is_active() != TemplateURLData::ActiveStatus::kFalse) {
        to_deactivate.emplace_back(url);
      }
    }
    for (TemplateURL* url : to_deactivate) {
      service_->SetIsActiveTemplateURL(url, /*is_active=*/false);
    }
  }

  const raw_ptr<TemplateURLService> service_;
  bool apply_scheduled_ = false;
  base::ScopedObservation<TemplateURLService, TemplateURLServiceObserver>
      observation_{this};
  base::WeakPtrFactory<AiStarterPackFilter> weak_factory_{this};
};

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(KoanBrowserViewController,
                                   kKoanBrowserViewControllerKey)

int g_live_count = 0;

}  // namespace

KoanBrowserViewController::KoanBrowserViewController(BrowserView* browser_view)
    : browser_view_(browser_view),
      vertical_tabs_(std::make_unique<KoanVerticalTabsPolicy>(browser_view)),
      compact_mode_(std::make_unique<KoanCompactModeController>(browser_view)),
      toast_(std::make_unique<KoanToast>(browser_view)),
      sidebar_tabs_(std::make_unique<KoanSidebarTabsController>(browser_view)),
      url_bar_(std::make_unique<KoanUrlBarController>(browser_view,
                                                      compact_mode_.get())),
      workspaces_(std::make_unique<KoanWorkspaceController>(browser_view)),
      pinned_tabs_(std::make_unique<KoanPinnedTabController>(browser_view)),
      folders_(std::make_unique<KoanFolderController>(browser_view)),
      theme_(std::make_unique<KoanThemeController>(browser_view)),
      color_scheme_sync_(
          std::make_unique<KoanColorSchemeSync>(browser_view->GetProfile())),
#if BUILDFLAG(IS_LINUX)
      system_theme_lock_(
          std::make_unique<KoanSystemThemeLock>(browser_view->GetProfile())),
#endif
      glance_(std::make_unique<KoanGlanceController>(browser_view)),
      library_(std::make_unique<KoanLibraryController>(browser_view)),
      tab_activation_(std::make_unique<KoanTabActivationTracker>(
          browser_view->browser()->GetTabStripModel())),
      session_titles_(std::make_unique<KoanSessionTitles>(
          browser_view->browser()->GetTabStripModel())),
      tab_auto_closer_(std::make_unique<KoanTabAutoCloser>(browser_view)),
      space_extensions_(
          std::make_unique<KoanSpaceExtensionsGuard>(browser_view)),
      media_(std::make_unique<KoanMediaController>(browser_view)),
      download_animation_(
          std::make_unique<KoanDownloadAnimation>(browser_view)),
      loading_indicator_(std::make_unique<KoanLoadingIndicator>(browser_view)),
      split_header_(std::make_unique<KoanSplitHeaderController>(browser_view)),
      // Page presses are where downloads fly from. Unretained: the
      // animation outlives the drag controller (declared before it).
      window_drag_(std::make_unique<KoanWindowDragController>(
          browser_view,
          base::BindRepeating(&KoanDownloadAnimation::OnPagePressed,
                              base::Unretained(download_animation_.get())))),
      welcome_(std::make_unique<KoanWelcome>(browser_view)),
      window_sync_(std::make_unique<KoanWindowSyncClient>(browser_view)),
      bookmark_spaces_(std::make_unique<KoanBookmarkSpaces>(browser_view)),
      agent_indicator_(std::make_unique<KoanAgentIndicator>(browser_view)),
      shortcuts_(std::make_unique<KoanShortcutController>(browser_view, this)),
      command_palette_(std::make_unique<KoanCommandPalette>(this)) {
  ++g_live_count;
  if (IsQuickWindow(browser_view)) {
    quick_window_ = std::make_unique<KoanQuickWindowController>(browser_view);
  }
  if (TemplateURLService* service = TemplateURLServiceFactory::GetForProfile(
          browser_view->browser()->GetProfile())) {
    ai_starter_pack_filter_ = std::make_unique<AiStarterPackFilter>(service);
  }
  observations_.AddObservation(browser_view);
  if (MultiContentsView* contents = browser_view->multi_contents_view()) {
    observations_.AddObservation(contents);
  }
  browser_did_close_subscription_ =
      browser_view->browser()->RegisterBrowserDidClose(
          base::BindRepeating(&KoanBrowserViewController::OnBrowserDidClose,
                              base::Unretained(this)));
  VLOG(1) << "Koan: window created (" << g_live_count << " open)";
  SetUpTestWindowData(this);
}

KoanBrowserViewController::~KoanBrowserViewController() {
  --g_live_count;
  VLOG(1) << "Koan: window destroyed (" << g_live_count << " open)";
}

// static
void KoanBrowserViewController::CreateFor(BrowserView* browser_view) {
  CHECK(!From(browser_view));
  // Before the controllers, which ask whether the window has Spaces.
  MarkBlankWindowIfRequested(browser_view);
  MarkQuickWindowIfRequested(browser_view);
  browser_view->SetProperty(
      kKoanBrowserViewControllerKey,
      std::make_unique<KoanBrowserViewController>(browser_view));
  // Once From() finds the controller: the policy's rows ask it which of
  // them this window has (Spaces).
  InstallCommandPolicy(browser_view);
  // An earlier import's extensions still to install (#645).
  ResumePendingExtensionImport(browser_view->GetProfile());
}

// static
void KoanBrowserViewController::DestroyFor(BrowserView* browser_view) {
  if (KoanBrowserViewController* controller = From(browser_view)) {
    controller->TearDown();
  }
  browser_view->ClearProperty(kKoanBrowserViewControllerKey);
}

void KoanBrowserViewController::TearDown() {
  if (torn_down_) {
    return;
  }
  torn_down_ = true;
  VLOG(1) << "Koan: window torn down"
          << (browser_view_->browser_widget() ? "" : " (widget gone)");
  widget_observation_.Reset();
  observations_.RemoveAllObservations();
  // First: from here on nothing touches the sidebar's state.
  vertical_tabs_->OnBrowserViewDestroying();
  // Before the Spaces and pinned tabs it reconciles go.
  window_sync_->OnBrowserViewDestroying();
  bookmark_spaces_->OnBrowserViewDestroying();
  command_palette_->OnBrowserViewDestroying();
  shortcuts_->OnBrowserViewDestroying();
  compact_mode_->OnBrowserViewDestroying();
  sidebar_tabs_->OnBrowserViewDestroying();
  workspaces_->OnBrowserViewDestroying();
  pinned_tabs_->OnBrowserViewDestroying();
  folders_->OnBrowserViewDestroying();
  theme_->OnBrowserViewDestroying();
  glance_->OnBrowserViewDestroying();
  library_->OnBrowserViewDestroying();
  toast_->Close();
  tab_auto_closer_->OnBrowserViewDestroying();
  media_->OnBrowserViewDestroying();
  download_animation_->OnBrowserViewDestroying();
  loading_indicator_->OnBrowserViewDestroying();
  split_header_->OnBrowserViewDestroying();
  window_drag_->OnBrowserViewDestroying();
  welcome_->OnBrowserViewDestroying();
  agent_indicator_->OnBrowserViewDestroying();
  if (quick_window_) {
    quick_window_->OnBrowserViewDestroying();
  }
}

// static
KoanBrowserViewController* KoanBrowserViewController::From(
    const BrowserView* browser_view) {
  return browser_view->GetProperty(kKoanBrowserViewControllerKey);
}

// static
int KoanBrowserViewController::live_count() {
  return g_live_count;
}

void KoanBrowserViewController::OnViewAddedToWidget(
    views::View* observed_view) {
  if (observed_view == browser_view_) {
    VLOG(1) << "Koan: window attached to widget";
    if (views::Widget* widget = browser_view_->GetWidget();
        widget && !widget_observation_.IsObserving()) {
      widget_observation_.Observe(widget);
    }
    // Z15: Zen's toolbar has no account or profile button (its Firefox
    // account button isn't placed; the private window label is hidden), so
    // the multiple-toolbars layout has no avatar. ToolbarView::Init() (just
    // run) is the only place upstream sets its visibility.
    ToolbarView* toolbar = browser_view_->toolbar();
    if (AvatarToolbarButton* avatar =
            toolbar ? toolbar->avatar_toolbar_button() : nullptr) {
      avatar->SetVisible(false);
    }
    vertical_tabs_->OnAddedToWidget();
    compact_mode_->OnAddedToWidget();
    sidebar_tabs_->OnAddedToWidget();
    workspaces_->OnAddedToWidget();
    folders_->OnAddedToWidget();
    // Once the window's Spaces are set up.
    window_sync_->OnAddedToWidget();
    bookmark_spaces_->OnAddedToWidget();
    theme_->OnAddedToWidget();
    shortcuts_->OnAddedToWidget();
    command_palette_->OnAddedToWidget();
    // After the workspace switcher: the media cards go above it.
    media_->OnAddedToWidget();
    // The agent chip too.
    agent_indicator_->OnAddedToWidget();
    // Zen's update notification goes above the switcher too.
    updates::OnBrowserWindowShown(browser_view_);
    download_animation_->OnAddedToWidget();
    loading_indicator_->OnAddedToWidget();
    // After the loading indicator: the headers go above it.
    split_header_->OnAddedToWidget();
    welcome_->OnAddedToWidget();
    // After the welcome: both post a task, and the URL bar's must run after
    // the welcome's (FIFO) so it sees whether the welcome is showing.
    url_bar_->OnAddedToWidget();
    if (quick_window_) {
      quick_window_->OnAddedToWidget();
    }
  }
}

void KoanBrowserViewController::OnViewBoundsChanged(
    views::View* observed_view) {
  if (observed_view == browser_view_->multi_contents_view()) {
    UpdateContentCard();
  }
  compact_mode_->OnBrowserViewLayout();
  glance_->OnBrowserViewLayout();
  library_->OnBrowserViewLayout();
  toast_->OnBrowserViewLayout();
  media_->OnBrowserViewLayout();
  download_animation_->OnBrowserViewLayout();
  loading_indicator_->OnBrowserViewLayout();
  split_header_->OnBrowserViewLayout();
  welcome_->OnBrowserViewLayout();
  agent_indicator_->OnBrowserViewLayout();
  if (quick_window_) {
    quick_window_->OnBrowserViewLayout();
  }
}

void KoanBrowserViewController::OnWidgetDestroying(views::Widget* widget) {
  TearDown();
}

void KoanBrowserViewController::OnBrowserDidClose(
    BrowserWindowInterface* browser) {
  TearDown();
}

void KoanBrowserViewController::UpdateContentCard() {
  MultiContentsView* contents = browser_view_->multi_contents_view();
  if (!contents || contents->IsInSplitView()) {
    return;
  }
  // MultiContentsView applies the same radii on tab and split changes (see
  // the hooks in multi_contents_view.cc); this covers layout-only changes
  // such as fullscreen or switching the tab strip mode.
  contents->GetActiveContentsContainerView()->SetRoundedCorners(
      ActiveContentsRadii(browser_view_, contents->GetBackgroundRadii()));
}

bool IsWindowFullscreen(const BrowserView* browser_view) {
  return browser_view && browser_view->browser_widget() &&
         browser_view->IsFullscreen();
}

#if BUILDFLAG(IS_LINUX)
namespace {

// Whether the page of `browser`'s window is fullscreen, or about to be (a
// video, or an extension's fullscreen): the same test as macOS'
// fullscreen_utils::IsInContentFullscreen(), which only macOS builds.
bool IsPageFullscreenOrPending(BrowserWindowInterface* browser) {
  auto* const manager = ExclusiveAccessManager::From(browser);
  const FullscreenController* const controller =
      manager ? manager->fullscreen_controller() : nullptr;
  return controller && (controller->IsWindowFullscreenForTabOrPending() ||
                        controller->IsExtensionFullscreenOrPending());
}

}  // namespace
#endif

bool IsContentFullscreen(const BrowserView* browser_view) {
#if BUILDFLAG(IS_MAC)
  return IsWindowFullscreen(browser_view) &&
         fullscreen_utils::IsInContentFullscreen(browser_view->browser());
#elif BUILDFLAG(IS_LINUX)
  // (ExclusiveAccessManager isn't const-correct, as macOS' test says.)
  return IsWindowFullscreen(browser_view) &&
         IsPageFullscreenOrPending(
             const_cast<BrowserView*>(browser_view)->browser());
#else
  return false;
#endif
}

bool KeepsLayoutInFullscreen(BrowserWindowInterface* browser) {
#if BUILDFLAG(IS_LINUX)
  // UseContentCard()'s window, asked of the browser rather than of its views,
  // which ask this (BrowserView::ShouldDrawVerticalTabStrip()). Not in kiosk
  // mode (--kiosk), a fullscreen without any browser UI.
  if (!browser || !features::IsSidebarEnabled() ||
      browser->GetType() != BrowserWindowInterface::Type::TYPE_NORMAL ||
      IsRunningInAppMode()) {
    return false;
  }
  const auto* const strip =
      tabs::VerticalTabStripStateController::From(browser);
  return strip && strip->ShouldDisplayVerticalTabs() &&
         !IsPageFullscreenOrPending(browser);
#else
  return false;
#endif
}

bool IsCompactModeActive(const views::View* browser_view) {
  const auto* view = views::AsViewClass<BrowserView>(browser_view);
  const KoanBrowserViewController* controller =
      view ? KoanBrowserViewController::From(view) : nullptr;
  return controller && controller->compact_mode()->hides_sidebar();
}

bool KeepsSidebarNav(const views::View* browser_view) {
  const auto* view = views::AsViewClass<BrowserView>(browser_view);
  const KoanBrowserViewController* controller =
      view ? KoanBrowserViewController::From(view) : nullptr;
  return controller && controller->compact_mode()->keeps_sidebar_nav();
}

bool IsToolbarHidden(const views::View* browser_view) {
  const auto* view = views::AsViewClass<BrowserView>(browser_view);
  const KoanBrowserViewController* controller =
      view ? KoanBrowserViewController::From(view) : nullptr;
  return controller && controller->compact_mode()->hides_toolbar();
}

bool KeepsTopContainerInFullscreen(const BrowserView* browser_view) {
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
  return browser_view && UseContentCard(browser_view);
#else
  return false;
#endif
}

bool HidesFullscreenTopChrome(const views::View* browser_view) {
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
  const auto* view = views::AsViewClass<BrowserView>(browser_view);
  return view && IsWindowFullscreen(view) &&
         KeepsTopContainerInFullscreen(view);
#else
  return false;
#endif
}

bool IsCaptionStripCollapsed(const views::View* browser_view) {
  const auto* view = views::AsViewClass<BrowserView>(browser_view);
  const KoanBrowserViewController* controller =
      view ? KoanBrowserViewController::From(view) : nullptr;
  return controller && controller->compact_mode()->caption_strip_collapsed();
}

bool IsSidebarOnRight(const views::View* view) {
  // Also takes a view inside the window (e.g. in the sidebar).
  const auto* browser_view = views::AsViewClass<BrowserView>(view);
  if (!browser_view && view && view->GetWidget()) {
    browser_view =
        views::AsViewClass<BrowserView>(view->GetWidget()->client_view());
  }
  const KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  // Only a normal window with Koan's sidebar (vertical tabs) has a side to
  // be on; others (horizontal tabs, popups, apps) aren't mirrored.
  return controller && controller->compact_mode()->tabs_on_right() &&
         features::IsSidebarEnabled() && browser_view->GetIsNormalType() &&
         browser_view->ShouldDrawVerticalTabStrip();
}

int GetHiddenToolbarRowHeight(int caption_buttons_height) {
#if BUILDFLAG(IS_MAC)
  return std::max(caption_buttons_height, kMacSidebarTopRowHeight);
#else
  return caption_buttons_height;
#endif
}

int GetDockedBookmarksBarHeight(const views::View* browser_view) {
  const auto* view = views::AsViewClass<BrowserView>(browser_view);
  const KoanBrowserViewController* controller =
      view ? KoanBrowserViewController::From(view) : nullptr;
  return controller ? controller->compact_mode()->docked_bookmarks_bar_height()
                    : 0;
}

int GetRevealedToolbarSidebarInset(const views::View* browser_view) {
  const auto* view = views::AsViewClass<BrowserView>(browser_view);
  const KoanBrowserViewController* controller =
      view ? KoanBrowserViewController::From(view) : nullptr;
  const views::View* region = view ? view->tab_strip_view() : nullptr;
  // Also the bookmarks bar docked above the page (Zen's top bar) beside a
  // visible sidebar.
  const KoanCompactModeController* compact =
      controller ? controller->compact_mode() : nullptr;
  return compact &&
                 (compact->reveals_toolbar_beside_sidebar() ||
                  (compact->docked_bookmarks_bar_height() &&
                   !compact->hides_sidebar())) &&
                 region && region->GetVisible()
             ? region->width()
             : 0;
}

}  // namespace koan
