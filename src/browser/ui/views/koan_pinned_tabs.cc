// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// Contains material ported from Zen Browser, Copyright the Zen Browser
// contributors (https://github.com/zen-browser/desktop), MPL-2.0:
//   ZenPinnedTabManager.mjs
//   zen-general.ftl (strings)
// Koan's changes, Copyright 2026 The Koan Authors, are under the same
// licence.

#include "koan/browser/ui/views/koan_pinned_tabs.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "base/auto_reset.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/resource_coordinator/lifecycle_unit_state.mojom.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_external.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/dialogs/browser_dialogs.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/tabs/tab_data.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/tabs/dragging/tab_drag_controller.h"
#include "chrome/grit/generated_resources.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/performance_manager/public/decorators/page_live_state_decorator.h"
#include "components/prefs/pref_service.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_context_menu_command.h"
#include "components/tabs/public/tab_group.h"
#include "components/url_formatter/url_fixer.h"
#include "content/public/browser/invalidate_type.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "content/public/common/referrer.h"
#include "koan/browser/agent/koan_agent_lease.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/koan_tab_hooks.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_essentials_profiles.h"
#include "koan/browser/ui/views/koan_folder_controller.h"
#include "koan/browser/ui/views/koan_pinned.h"
#include "koan/browser/ui/views/koan_pinned_tab_views.h"
#include "koan/browser/ui/views/koan_pinned_tabs_hooks.h"
#include "koan/browser/ui/views/koan_session_data.h"
#include "koan/browser/ui/views/koan_sidebar_metrics.h"
#include "koan/browser/ui/views/koan_sidebar_tabs.h"
#include "koan/browser/ui/views/koan_space_drag_logic.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_tab_menu.h"
#include "koan/browser/ui/views/koan_toast.h"
#include "koan/browser/ui/views/koan_window_sync.h"
#include "ui/base/base_window.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/page_transition_types.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/image/canvas_image_source.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/view.h"

namespace koan {

// Koan's tab menu items and the Edit Pinned URL field, findable by name
// (UI DevTools "id:" search, used by the e2e test).
DECLARE_ELEMENT_IDENTIFIER_VALUE(kKoanAddToEssentialsMenuItem);
DEFINE_ELEMENT_IDENTIFIER_VALUE(kKoanAddToEssentialsMenuItem);
DECLARE_ELEMENT_IDENTIFIER_VALUE(kKoanRemoveFromEssentialsMenuItem);
DEFINE_ELEMENT_IDENTIFIER_VALUE(kKoanRemoveFromEssentialsMenuItem);
DECLARE_ELEMENT_IDENTIFIER_VALUE(kKoanChangeLabelMenuItem);
DEFINE_ELEMENT_IDENTIFIER_VALUE(kKoanChangeLabelMenuItem);
DECLARE_ELEMENT_IDENTIFIER_VALUE(kKoanChangeIconMenuItem);
DEFINE_ELEMENT_IDENTIFIER_VALUE(kKoanChangeIconMenuItem);
DECLARE_ELEMENT_IDENTIFIER_VALUE(kKoanUnloadMenuItem);
DEFINE_ELEMENT_IDENTIFIER_VALUE(kKoanUnloadMenuItem);
DECLARE_ELEMENT_IDENTIFIER_VALUE(kKoanReplaceWithCurrentUrlMenuItem);
DEFINE_ELEMENT_IDENTIFIER_VALUE(kKoanReplaceWithCurrentUrlMenuItem);
DECLARE_ELEMENT_IDENTIFIER_VALUE(kKoanEditPinnedUrlMenuItem);
DEFINE_ELEMENT_IDENTIFIER_VALUE(kKoanEditPinnedUrlMenuItem);
DECLARE_ELEMENT_IDENTIFIER_VALUE(kKoanResetPinnedTabMenuItem);
DEFINE_ELEMENT_IDENTIFIER_VALUE(kKoanResetPinnedTabMenuItem);
DECLARE_ELEMENT_IDENTIFIER_VALUE(kKoanEditPinnedUrlSubmenu);
DEFINE_ELEMENT_IDENTIFIER_VALUE(kKoanEditPinnedUrlSubmenu);
DECLARE_ELEMENT_IDENTIFIER_VALUE(kKoanEditPinnedUrlField);
DEFINE_ELEMENT_IDENTIFIER_VALUE(kKoanEditPinnedUrlField);
// Upstream's Duplicate, Close Other Tabs and Close Tabs Below, tagged for the
// e2e test.
DECLARE_ELEMENT_IDENTIFIER_VALUE(kKoanDuplicateMenuItem);
DEFINE_ELEMENT_IDENTIFIER_VALUE(kKoanDuplicateMenuItem);
DECLARE_ELEMENT_IDENTIFIER_VALUE(kKoanCloseOtherTabsMenuItem);
DEFINE_ELEMENT_IDENTIFIER_VALUE(kKoanCloseOtherTabsMenuItem);
DECLARE_ELEMENT_IDENTIFIER_VALUE(kKoanCloseTabsBelowMenuItem);
DEFINE_ELEMENT_IDENTIFIER_VALUE(kKoanCloseTabsBelowMenuItem);

namespace {

// Pinned tabs' tab context menu commands (koan_tab_menu.h).
enum KoanTabMenuCommand {
  kAddToEssentials = FirstTabMenuCommand(TabMenuFeatureId::kPinnedTabs),
  kRemoveFromEssentials,
  kChangeLabel,
  kChangeIcon,
  kUnload,
  kReplaceWithCurrentUrl,
  kEditPinnedUrl,
  kResetPinnedTab,
  kEditPinnedUrlSubmenu,
  kFirstKoanCommand = kAddToEssentials,
  kLastKoanCommand = kEditPinnedUrlSubmenu,
};

// Keys of the serialized KoanTabState.
constexpr char kPinnedUrlKey[] = "pinned_url";
constexpr char kPinnedInSpaceKey[] = "pinned_in_space";
constexpr char kResetPendingKey[] = "reset";
constexpr char kCustomTitleKey[] = "title";
constexpr char kCustomIconKey[] = "icon";

// Zen's close-shortcut behaviours; the last is Zen's default.
constexpr std::string_view kCloseBehaviors[] = {
    "close",        "reset",         "switch",
    "reset-switch", "unload-switch", "reset-unload-switch",
};
constexpr std::string_view kDefaultCloseBehavior = "reset-unload-switch";

// How long moves must pause before Koan re-checks the pinned tabs: a drag
// moves the tab on every step.
constexpr base::TimeDelta kNormalizeDelay = base::Milliseconds(400);

class KoanTabData : public content::WebContentsUserData<KoanTabData> {
 public:
  ~KoanTabData() override = default;

  KoanTabState& state() { return state_; }

 private:
  friend WebContentsUserData;
  explicit KoanTabData(content::WebContents* contents)
      : WebContentsUserData(*contents) {}

  KoanTabState state_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(KoanTabData);

KoanTabState& GetOrCreateTabState(content::WebContents* contents) {
  return KoanTabData::GetOrCreateForWebContents(contents)->state();
}

// The URL the tab shows: its last committed entry, which a restored tab has
// before it loads.
GURL CurrentUrl(content::WebContents* contents) {
  content::NavigationEntry* entry =
      contents->GetController().GetLastCommittedEntry();
  return entry ? entry->GetURL() : GURL();
}

// Whether the tab shows `url` left the pinned URL, for the reset button:
// like Zen, a different fragment is still the pinned page, and an empty page
// in between doesn't count as leaving it. (Resetting doesn't ignore the
// fragment.)
bool LeftPinnedUrl(const GURL& url, const GURL& pinned_url) {
  if (url.is_empty() || url.IsAboutBlank()) {
    return false;
  }
  return !url.EqualsIgnoringRef(pinned_url);
}

// Whether the tab isn't loaded: discarded, or restored on demand and not
// shown yet (Koan's notion of a pending tab, as for Ctrl+Tab).
bool IsPending(content::WebContents* contents) {
  return contents->WasDiscarded() || contents->GetController().NeedsReload();
}

std::string_view CloseBehavior(const Profile* profile) {
  const std::string& behavior =
      profile->GetPrefs()->GetString(prefs::kPinnedTabCloseShortcutBehavior);
  for (std::string_view known : kCloseBehaviors) {
    if (behavior == known) {
      return known;
    }
  }
  // A value Koan doesn't know (edited by hand, or from a later Koan).
  return kDefaultCloseBehavior;
}

// The entries of a tab reset to `url`: only that one, like Zen's reset.
std::vector<std::unique_ptr<content::NavigationEntry>> PinnedUrlEntries(
    const GURL& url,
    content::BrowserContext* context) {
  std::vector<std::unique_ptr<content::NavigationEntry>> entries;
  entries.push_back(content::NavigationController::CreateNavigationEntry(
      url, content::Referrer(), /*initiator_origin=*/std::nullopt,
      /*initiator_base_url=*/std::nullopt, ui::PAGE_TRANSITION_AUTO_BOOKMARK,
      /*is_renderer_initiated=*/false, /*extra_headers=*/std::string(), context,
      /*blob_url_loader_factory=*/nullptr));
  return entries;
}

// Paints an emoji as a favicon.
class EmojiImageSource : public gfx::CanvasImageSource {
 public:
  EmojiImageSource(std::u16string emoji, SkColor color)
      : gfx::CanvasImageSource(gfx::Size(kPinnedIconSize, kPinnedIconSize)),
        emoji_(std::move(emoji)),
        color_(color) {}

  // gfx::CanvasImageSource:
  void Draw(gfx::Canvas* canvas) override {
    const gfx::FontList font_list;
    canvas->DrawStringRectWithFlags(
        emoji_,
        font_list.DeriveWithSizeDelta(kCustomIconFontSize -
                                      font_list.GetFontSize()),
        color_, gfx::Rect(size()), gfx::Canvas::TEXT_ALIGN_CENTER);
  }

 private:
  const std::u16string emoji_;
  // For emoji the font has no colour glyph of.
  const SkColor color_;
};

ui::ImageModel EmojiIcon(const std::u16string& emoji) {
  return ui::ImageModel::FromImageGenerator(
      base::BindRepeating(
          [](const std::u16string& emoji, const ui::ColorProvider* colors) {
            return gfx::CanvasImageSource::MakeImageSkia<EmojiImageSource>(
                emoji, colors ? colors->GetColor(kColorToolbarText)
                              : gfx::kPlaceholderColor);
          },
          emoji),
      gfx::Size(kPinnedIconSize, kPinnedIconSize));
}

// Pinned tabs, like Essentials, are never frozen or discarded by Memory
// Saver (both exempt the pages Chromium knows as pinned tabs). Neither is a
// tab an agent holds a lease on (koan/browser/agent/koan_agent_lease.h): the
// bit is the two composed, never one of them alone.
void UpdateFreezingExemption(tabs::TabInterface* tab) {
  performance_manager::PageLiveStateDecorator::SetIsPinnedTab(
      tab->GetContents(),
      IsPinnedForUser(tab) || agent::IsAgentLeased(tab->GetContents()));
}

// Zen's toast in `browser_view`'s window.
void ShowToast(BrowserView* browser_view, const std::u16string& text) {
  if (KoanBrowserViewController* controller =
          KoanBrowserViewController::From(browser_view)) {
    controller->toast()->Show(text);
  }
}

// `tab`, or both tabs of its split view, in order.
std::vector<tabs::TabInterface*> WithSplitOf(const TabStripModel* model,
                                             tabs::TabInterface* tab) {
  if (std::optional<split_tabs::SplitTabId> split = tab->GetSplit()) {
    if (split_tabs::SplitTabData* data = model->GetSplitData(*split)) {
      return data->ListTabs();
    }
  }
  return {tab};
}

// The tabs a context menu command on `tab` applies to: the selection if
// `tab` is part of it, like upstream's commands.
std::vector<tabs::TabInterface*> TabsForCommand(TabStripModel* model,
                                                tabs::TabInterface* tab) {
  const int index = model->GetIndexOfTab(tab);
  if (index == TabStripModel::kNoTab || !model->IsTabSelected(index)) {
    return {tab};
  }
  std::vector<tabs::TabInterface*> tabs;
  for (int i = 0; i < model->count(); ++i) {
    if (model->IsTabSelected(i)) {
      tabs.push_back(model->GetTabAtIndex(i));
    }
  }
  return tabs;
}

std::vector<tabs::TabHandle> HandlesOf(
    const std::vector<tabs::TabInterface*>& tabs) {
  std::vector<tabs::TabHandle> handles;
  for (tabs::TabInterface* tab : tabs) {
    handles.push_back(tab->GetHandle());
  }
  return handles;
}

// Inserts `command_id` with `label` at `index` and tags it for tests.
size_t InsertItem(ui::SimpleMenuModel* model,
                  size_t index,
                  int command_id,
                  const std::u16string& label,
                  ui::ElementIdentifier id) {
  model->InsertItemAt(index, command_id, label);
  model->SetElementIdentifierAt(index, id);
  return index + 1;
}

}  // namespace

// Discards a tab once the navigation back to its pinned URL is done, for
// Zen's "reset, unload and switch": the tab ends up unloaded at its pinned
// URL with a fresh history.
class KoanPinnedTabController::DiscardAfterReset
    : public content::WebContentsObserver {
 public:
  DiscardAfterReset(KoanPinnedTabController* controller,
                    content::WebContents* contents)
      : content::WebContentsObserver(contents), controller_(controller) {}

  // content::WebContentsObserver:
  void DidFinishNavigation(content::NavigationHandle* handle) override {
    // Any end, committed or not (an error, a download, a 204), so the tab
    // never stays loaded.
    if (!handle->IsInPrimaryMainFrame()) {
      return;
    }
    // Never synchronously: the discard replaces the WebContents notifying us.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<KoanPinnedTabController> controller,
                          base::WeakPtr<content::WebContents> contents) {
                         if (controller && contents) {
                           controller->Discard(contents.get());
                         }
                       },
                       controller_->weak_factory_.GetWeakPtr(),
                       web_contents()->GetWeakPtr()));
  }

  void WebContentsDestroyed() override {
    controller_->discard_after_reset_.erase(web_contents());
  }

 private:
  const raw_ptr<KoanPinnedTabController> controller_;
};

KoanTabState::KoanTabState() = default;
KoanTabState::KoanTabState(const KoanTabState&) = default;
KoanTabState& KoanTabState::operator=(const KoanTabState&) = default;
KoanTabState::~KoanTabState() = default;

bool KoanTabState::empty() const {
  return pinned_url.is_empty() && !pinned_in_space && custom_title.empty() &&
         custom_icon.empty();
}

std::string KoanTabState::Serialize() const {
  if (empty()) {
    return std::string();
  }
  base::DictValue dict;
  if (pinned_url.is_valid()) {
    dict.Set(kPinnedUrlKey, pinned_url.spec());
  }
  if (pinned_in_space) {
    dict.Set(kPinnedInSpaceKey, true);
  }
  if (reset_pending) {
    dict.Set(kResetPendingKey, true);
  }
  if (!custom_title.empty()) {
    dict.Set(kCustomTitleKey, custom_title);
  }
  if (!custom_icon.empty()) {
    dict.Set(kCustomIconKey, custom_icon);
  }
  std::string json;
  base::JSONWriter::Write(dict, &json);
  return json;
}

// static
KoanTabState KoanTabState::Deserialize(std::string_view json) {
  KoanTabState state;
  std::optional<base::DictValue> dict =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  if (!dict) {
    return state;
  }
  if (const std::string* url = dict->FindString(kPinnedUrlKey)) {
    state.pinned_url = GURL(*url);
  }
  state.pinned_in_space = dict->FindBool(kPinnedInSpaceKey).value_or(false) &&
                          state.pinned_url.is_valid();
  state.reset_pending = dict->FindBool(kResetPendingKey).value_or(false) &&
                        state.pinned_url.is_valid();
  if (const std::string* title = dict->FindString(kCustomTitleKey)) {
    state.custom_title = base::UTF8ToUTF16(*title);
  }
  if (const std::string* icon = dict->FindString(kCustomIconKey)) {
    state.custom_icon = base::UTF8ToUTF16(*icon);
  }
  return state;
}

KoanTabState* GetTabState(content::WebContents* contents) {
  KoanTabData* data =
      contents ? KoanTabData::FromWebContents(contents) : nullptr;
  return data ? &data->state() : nullptr;
}

void CopyTabState(content::WebContents* from, content::WebContents* to) {
  if (KoanTabState* state = GetTabState(from)) {
    GetOrCreateTabState(to) = *state;
  }
}

KoanTabState* GetTabState(const tabs::TabInterface* tab) {
  return tab ? GetTabState(tab->GetContents()) : nullptr;
}

bool IsPinnedInSpace(const tabs::TabInterface* tab) {
  const KoanTabState* state = GetTabState(tab);
  return state && state->pinned_in_space && !tab->IsPinned();
}

bool IsPinnedForUser(const tabs::TabInterface* tab) {
  return tab && (tab->IsPinned() ||
                 (features::IsPinnedTabsEnabled() && IsPinnedInSpace(tab)));
}

bool IsPinnedForUser(content::WebContents* contents) {
  return contents &&
         IsPinnedForUser(tabs::TabInterface::MaybeGetFromContents(contents));
}

bool IsAwayFromPinnedUrl(const tabs::TabInterface* tab) {
  const KoanTabState* state = GetTabState(tab);
  return IsPinnedForUser(tab) && state && state->pinned_url.is_valid() &&
         !state->reset_pending &&
         LeftPinnedUrl(CurrentUrl(tab->GetContents()), state->pinned_url);
}

bool IsPendingTab(const tabs::TabInterface* tab) {
  return tab && IsPending(tab->GetContents());
}

GURL CurrentTabUrl(content::WebContents* contents) {
  return CurrentUrl(contents);
}

bool CloseButtonUnloads(const tabs::TabInterface* tab) {
  // Like HandleCloseRequest(): an unloaded pinned tab closes.
  if (!features::IsPinnedTabsEnabled() || !IsPinnedInSpace(tab) ||
      IsPending(tab->GetContents())) {
    return false;
  }
  // The window's setting, as the close itself reads (a tab of a Space's real
  // profile, #780, is in a window of the host, whose settings Koan's are
  // until #759).
  const BrowserWindowInterface* window = tab->GetBrowserWindowInterface();
  return CloseBehavior(window ? window->GetProfile()
                              : Profile::FromBrowserContext(
                                    tab->GetContents()->GetBrowserContext())) !=
         "close";
}

KoanPinnedTabController::KoanPinnedTabController(BrowserView* browser_view)
    : browser_view_(browser_view) {
  // Releasing an agent's lease restores the user's own bit.
  agent::SetUserPinnedQuery(
      static_cast<bool (*)(content::WebContents*)>(&IsPinnedForUser));
  if (features::IsPinnedTabsEnabled()) {
    tab_strip_model()->AddObserver(this);
  }
}

KoanPinnedTabController::~KoanPinnedTabController() = default;

// static
KoanPinnedTabController* KoanPinnedTabController::ForTab(
    const tabs::TabInterface* tab) {
  if (!tab || !features::IsPinnedTabsEnabled()) {
    return nullptr;
  }
  const BrowserWindowInterface* browser = tab->GetBrowserWindowInterface();
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  return controller ? controller->pinned_tabs() : nullptr;
}

void KoanPinnedTabController::OnBrowserViewDestroying() {
  // Unconditional: removing an observer that was never added is a no-op.
  tab_strip_model()->RemoveObserver(this);
  discard_after_reset_.clear();
  normalize_timer_.Stop();
  favicon_tracker_.TryCancelAll();
}

TabStripModel* KoanPinnedTabController::tab_strip_model() const {
  return browser_view_->browser()->GetTabStripModel();
}

int KoanPinnedTabController::EssentialsCount() const {
  const containers::EssentialsProfiles& profiles =
      GetEssentialsProfiles(browser_view_);
  return profiles.separate ? EssentialsCountIn(profiles.shown)
                           : tab_strip_model()->IndexOfFirstNonPinnedTab();
}

int KoanPinnedTabController::EssentialsCountIn(std::string_view grid) const {
  const containers::EssentialsProfiles& profiles =
      GetEssentialsProfiles(browser_view_);
  TabStripModel* model = tab_strip_model();
  const int essentials = model->IndexOfFirstNonPinnedTab();
  if (!profiles.separate) {
    return essentials;
  }
  int count = 0;
  for (int i = 0; i < essentials; ++i) {
    if (profiles.GridOf(EssentialsProfileOf(model->GetWebContentsAt(i))) ==
        grid) {
      ++count;
    }
  }
  return count;
}

bool KoanPinnedTabController::HasRoomInEssentials(std::string_view grid,
                                                  int count) const {
  return EssentialsCountIn(grid) + count <= kMaxEssentials;
}

bool KoanPinnedTabController::CanAddToEssentials(const tabs::TabInterface* tab,
                                                 int count) const {
  const containers::EssentialsProfiles& profiles =
      GetEssentialsProfiles(browser_view_);
  const std::string profile =
      tab ? EssentialsProfileOf(tab->GetContents()) : std::string();
  return profiles.Shows(profile) &&
         HasRoomInEssentials(profiles.GridOf(profile), count);
}

bool KoanPinnedTabController::InitPinnedState(tabs::TabInterface* tab,
                                              KoanTabState& state) {
  if (state.pinned_url.is_valid()) {
    return false;
  }
  content::WebContents* contents = tab->GetContents();
  content::NavigationEntry* entry =
      contents->GetController().GetLastCommittedEntry();
  // A tab that hasn't shown its first page yet: the page it is opening.
  state.pinned_url = entry && !entry->IsInitialEntry()
                         ? entry->GetURL()
                         : contents->GetVisibleURL();
  state.pinned_icon = TabUIHelper::From(tab)->GetFavicon();
  return state.pinned_url.is_valid();
}

void KoanPinnedTabController::FetchPinnedIcon(content::WebContents* contents) {
  KoanTabState* state = GetTabState(contents);
  // The tab's own profile's: a real profile's Essential (#780) visited its
  // pinned URL there.
  favicon::FaviconService* favicons = FaviconServiceFactory::GetForProfile(
      Profile::FromBrowserContext(contents->GetBrowserContext()),
      ServiceAccessType::EXPLICIT_ACCESS);
  if (!state || !favicons) {
    return;
  }
  // Once per pinned URL: the database may not have an icon for it.
  state->pinned_icon_requested = state->pinned_url;
  favicons->GetFaviconImageForPageURL(
      state->pinned_url,
      base::BindOnce(
          [](base::WeakPtr<content::WebContents> contents, const GURL& url,
             const favicon_base::FaviconImageResult& result) {
            KoanTabState* state =
                contents ? GetTabState(contents.get()) : nullptr;
            if (!state || state->pinned_url != url || result.image.IsEmpty()) {
              return;
            }
            state->pinned_icon = ui::ImageModel::FromImage(result.image);
            UpdateTabRow(
                tabs::TabInterface::MaybeGetFromContents(contents.get()));
          },
          contents->GetWeakPtr(), state->pinned_url),
      &favicon_tracker_);
}

std::vector<tabs::TabInterface*> KoanPinnedTabController::WithSplit(
    tabs::TabInterface* tab) const {
  return WithSplitOf(tab_strip_model(), tab);
}

int KoanPinnedTabController::SectionStart(int index) const {
  TabStripModel* model = tab_strip_model();
  const std::optional<tab_groups::TabGroupId> group =
      model->GetTabGroupForTab(index);
  return group ? static_cast<int>(model->group_model()
                                      ->GetTabGroup(*group)
                                      ->ListTabs()
                                      .start())
               : model->IndexOfFirstNonPinnedTab();
}

int KoanPinnedTabController::LastPinnedInSection(
    int index,
    const std::vector<tabs::TabInterface*>& ignore) const {
  TabStripModel* model = tab_strip_model();
  const std::optional<tab_groups::TabGroupId> group =
      model->GetTabGroupForTab(index);
  int last = -1;
  for (int i = SectionStart(index); i < model->count(); ++i) {
    tabs::TabInterface* tab = model->GetTabAtIndex(i);
    if (std::ranges::contains(ignore, tab)) {
      continue;
    }
    if (tab->IsPinned() || model->GetTabGroupForTab(i) != group ||
        !IsPinnedInSpace(tab)) {
      break;
    }
    last = i;
  }
  // Never between the two tabs of a split view (upstream CHECKs a move
  // there): a split counts as pinned up to its last tab.
  if (last != -1) {
    for (tabs::TabInterface* each : WithSplit(model->GetTabAtIndex(last))) {
      last = std::max(last, model->GetIndexOfTab(each));
    }
  }
  return last;
}

bool KoanPinnedTabController::InPinnedRun(int index) const {
  TabStripModel* model = tab_strip_model();
  for (int i = SectionStart(index); i < index; ++i) {
    if (!IsPinnedInSpace(model->GetTabAtIndex(i))) {
      return false;
    }
  }
  return true;
}

bool KoanPinnedTabController::AbovePinnedTab(int index) const {
  TabStripModel* model = tab_strip_model();
  const std::optional<tab_groups::TabGroupId> group =
      model->GetTabGroupForTab(index);
  for (int i = index + 1; i < model->count(); ++i) {
    if (model->IsTabPinned(i) || model->GetTabGroupForTab(i) != group) {
      return false;
    }
    if (IsPinnedInSpace(model->GetTabAtIndex(i))) {
      return true;
    }
  }
  return false;
}

std::vector<tabs::TabInterface*> KoanPinnedTabController::SpaceTabsWithSplits(
    const std::vector<tabs::TabInterface*>& tabs) const {
  std::vector<tabs::TabInterface*> all;
  for (tabs::TabInterface* tab : tabs) {
    for (tabs::TabInterface* each : WithSplit(tab)) {
      if (!each->IsPinned() && !std::ranges::contains(all, each) &&
          tab_strip_model()->GetIndexOfTab(each) != TabStripModel::kNoTab) {
        all.push_back(each);
      }
    }
  }
  std::ranges::sort(all, {}, [this](const tabs::TabInterface* tab) {
    return tab_strip_model()->GetIndexOfTab(tab);
  });
  return all;
}

void KoanPinnedTabController::DropTabsInSpace(
    const std::vector<tabs::TabInterface*>& tabs,
    tabs::TabInterface* before,
    bool pinned) {
  const std::vector<tabs::TabInterface*> dropped = SpaceTabsWithSplits(tabs);
  if (dropped.empty()) {
    return;
  }
  // (Without Koan's pinned tabs a Space has one section.)
  pinned = pinned && features::IsPinnedTabsEnabled();
  // The section first, so that Normalize() keeps the place they go to.
  for (tabs::TabInterface* tab : dropped) {
    KoanTabState& state = GetOrCreateTabState(tab->GetContents());
    state.dragged = false;
    if (pinned == IsPinnedInSpace(tab) || !features::IsPinnedTabsEnabled()) {
      continue;
    }
    if (!pinned) {
      ClearPinnedState(tab);
      continue;
    }
    InitPinnedState(tab, state);
    state.pinned_in_space = true;
    UpdateFreezingExemption(tab);
    SaveTabState(tab->GetContents());
    UpdateTabView(tab);
  }
  TabStripModel* model = tab_strip_model();
  const std::optional<tab_groups::TabGroupId> space =
      dropped.front()->GetGroup();
  const TabGroup* group =
      space ? model->group_model()->GetTabGroup(*space) : nullptr;
  if (!group) {
    return;
  }
  // Before `before`, else at the end of the section: the pinned one ends at
  // the Space's first normal tab.
  tabs::TabInterface* anchor = before && before->GetGroup() == space &&
                                       !std::ranges::contains(dropped, before)
                                   ? before
                                   : nullptr;
  if (!anchor && pinned) {
    const gfx::Range range = group->ListTabs();
    for (size_t index = range.start(); index < range.end(); ++index) {
      tabs::TabInterface* other = model->GetTabAtIndex(static_cast<int>(index));
      if (!IsPinnedInSpace(other) && !std::ranges::contains(dropped, other)) {
        anchor = other;
        break;
      }
    }
  }
  MoveTabsBefore(dropped, anchor, static_cast<int>(group->ListTabs().end()),
                 /*essential=*/false, space);
}

void KoanPinnedTabController::MoveTabsBefore(
    const std::vector<tabs::TabInterface*>& tabs,
    tabs::TabInterface* anchor,
    int end,
    bool essential,
    std::optional<tab_groups::TabGroupId> group) {
  TabStripModel* model = tab_strip_model();
  std::vector<tabs::TabHandle> handles;
  for (tabs::TabInterface* tab : tabs) {
    handles.push_back(tab->GetHandle());
  }
  const int count_before_end = model->count();
  std::vector<split_tabs::SplitTabId> moved_splits;
  for (const tabs::TabHandle& handle : handles) {
    tabs::TabInterface* tab = handle.Get();
    const int from = tab ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
    if (from == TabStripModel::kNoTab) {
      continue;
    }
    const std::optional<split_tabs::SplitTabId> split = tab->GetSplit();
    if (split && std::ranges::contains(moved_splits, *split)) {
      continue;
    }
    const std::vector<tabs::TabInterface*> unit = WithSplit(tab);
    // Where the unit's first tab ends up: the anchor's place (or the end),
    // less the unit's tabs before it.
    int to = anchor ? model->GetIndexOfTab(anchor)
                    : end + model->count() - count_before_end;
    if (to == TabStripModel::kNoTab) {
      continue;
    }
    to -= static_cast<int>(
        std::ranges::count_if(unit, [&](const tabs::TabInterface* each) {
          return model->GetIndexOfTab(each) < to;
        }));
    if (split) {
      moved_splits.push_back(*split);
      if (model->GetIndexOfTab(unit.front()) != to) {
        model->MoveSplitTo(*split, to, essential, group);
      }
    } else if (from != to) {
      model->MoveWebContentsAt(from, to, /*select_after_move=*/false, group);
    }
  }
}

void KoanPinnedTabController::MoveAfterPinnedTabs(tabs::TabInterface* tab) {
  TabStripModel* model = tab_strip_model();
  const std::vector<tabs::TabInterface*> tabs = WithSplit(tab);
  const int index = model->GetIndexOfTab(tabs.front());
  if (index == TabStripModel::kNoTab || tab->IsPinned()) {
    return;
  }
  const int last = LastPinnedInSection(index, tabs);
  int target = last == -1 ? SectionStart(index) : last + 1;
  // Moving down: the tabs in between move up.
  if (target > index) {
    target -= static_cast<int>(tabs.size());
  }
  if (target == index) {
    return;
  }
  // A split view moves as one, or Chromium would take it apart.
  if (std::optional<split_tabs::SplitTabId> split = tab->GetSplit()) {
    model->MoveSplitTo(*split, target, /*pinned=*/false,
                       model->GetTabGroupForTab(index));
  } else {
    model->MoveWebContentsAt(index, target, /*select_after_move=*/false);
  }
}

void KoanPinnedTabController::MoveIntoPinnedTabs(tabs::TabInterface* tab) {
  const int first = tab_strip_model()->GetIndexOfTab(WithSplit(tab).front());
  // Among them already: stays where it is, as Zen pins in place.
  if (first == TabStripModel::kNoTab || InPinnedRun(first)) {
    return;
  }
  MoveAfterPinnedTabs(tab);
}

void KoanPinnedTabController::SetEssential(tabs::TabInterface* tab,
                                           bool essential) {
  TabStripModel* model = tab_strip_model();
  std::vector<tabs::TabInterface*> tabs = WithSplit(tab);
  std::optional<split_tabs::SplitTabVisualData> split_visuals;
  if (std::optional<split_tabs::SplitTabId> split = tab->GetSplit()) {
    split_visuals = *model->GetSplitData(*split)->visual_data();
  }
  base::AutoReset<bool> changing(&changing_pin_, true);
  // The active Space, read before unpinning: upstream leaves focus mode when
  // the active tab is unpinned out of it (MaybeUpdateFocusModeForMovedTab(),
  // kUnpinActiveTab), as a drag of the active Essential back to the Space
  // does.
  const std::optional<tab_groups::TabGroupId> space =
      essential ? std::nullopt : model->GetFocusedGroup();
  // Upstream's SetTabPinned() takes a split view apart (its split-aware
  // pinning is private), so the split is put back together below. Unpinned
  // tabs go first after the Essentials: the last one goes first, to keep
  // their order.
  if (!essential) {
    std::ranges::reverse(tabs);
  }
  for (tabs::TabInterface* each : tabs) {
    if (each->IsPinned() != essential) {
      model->SetTabPinned(model->GetIndexOfTab(each), essential);
    }
  }
  std::vector<int> indices;
  for (tabs::TabInterface* each : tabs) {
    indices.push_back(model->GetIndexOfTab(each));
  }
  std::ranges::sort(indices);
  if (split_visuals && indices.size() == 2 && !tabs.front()->IsSplit() &&
      indices[1] == indices[0] + 1) {
    model->RestoreSplit(split_tabs::SplitTabId::GenerateNew(), indices,
                        *split_visuals);
  }
  // Out of the Essentials: into the active Space, as in Zen, which stays
  // shown (on the same tab, now in it).
  if (space && model->group_model()->ContainsTabGroup(*space)) {
    model->AddToExistingGroup(indices, *space);
    if (model->GetFocusedGroup() != space) {
      model->EnterFocusMode(*space);
    }
  }
}

void KoanPinnedTabController::OnTabsAdded(std::vector<tabs::TabHandle> tabs) {
  TabStripModel* model = tab_strip_model();
  for (const tabs::TabHandle& handle : tabs) {
    tabs::TabInterface* tab = handle.Get();
    const int index = tab ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
    if (index == TabStripModel::kNoTab) {
      continue;
    }
    // After upstream marked the page as (not) pinned for the freezing policy.
    if (IsPinnedInSpace(tab)) {
      UpdateFreezingExemption(tab);
    }
    if (KoanTabState* state = GetTabState(tab);
        state && std::exchange(state->unsaved, false)) {
      // Now that the session knows the tab (an Essential that got its pinned
      // URL when it was added, e.g. a duplicate).
      SaveTabState(tab->GetContents());
    }
    if (IsPinnedForUser(tab) || tab->IsSplit()) {
      continue;
    }
    // A new tab opened among the pinned tabs goes below them.
    if (LastPinnedInSection(index, {tab}) > index) {
      MoveAfterPinnedTabs(tab);
    }
  }
}

void KoanPinnedTabController::ScheduleNormalize(tabs::TabInterface* tab) {
  to_normalize_.push_back(tab->GetHandle());
  normalize_timer_.Start(FROM_HERE, kNormalizeDelay, this,
                         &KoanPinnedTabController::Normalize);
}

bool KoanPinnedTabController::IsDraggingHere() const {
  // TabDragController is one per process: this window's strip is the one
  // being dragged in.
  return TabDragController::IsActive() && !browser_view_->IsTabStripEditable();
}

void KoanPinnedTabController::Normalize() {
  // Not during a tab drag (in any window: TabDragController is one per
  // process; the user may pause over a place as long as they like), nor while
  // a session restores the tabs: checked again until it is over.
  if (TabDragController::IsActive() ||
      SessionRestore::IsRestoring(browser_view_->GetProfile())) {
    normalize_timer_.Start(FROM_HERE, kNormalizeDelay, this,
                           &KoanPinnedTabController::Normalize);
    return;
  }
  TabStripModel* model = tab_strip_model();
  const std::vector<tabs::TabHandle> handles = std::move(to_normalize_);
  to_normalize_.clear();
  std::vector<tabs::TabInterface*> done;
  for (const tabs::TabHandle& handle : handles) {
    tabs::TabInterface* tab = handle.Get();
    const int index = tab ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
    if (index == TabStripModel::kNoTab || std::ranges::contains(done, tab)) {
      continue;
    }
    // A split view is decided as one, by its first tab, so its tabs never
    // differ.
    const std::vector<tabs::TabInterface*> unit = WithSplit(tab);
    done.insert(done.end(), unit.begin(), unit.end());
    tab = unit.front();
    const int first = model->GetIndexOfTab(tab);
    const int last = model->GetIndexOfTab(unit.back());
    KoanTabState& state = GetOrCreateTabState(tab->GetContents());
    bool was_essential = false;
    bool changed_group = false;
    bool dragged = false;
    for (tabs::TabInterface* each : unit) {
      KoanTabState& each_state = GetOrCreateTabState(each->GetContents());
      was_essential |= std::exchange(each_state.was_essential, false);
      changed_group |= std::exchange(each_state.changed_group, false);
      dragged |= std::exchange(each_state.dragged, false);
    }
    if (tab->IsPinned()) {
      // Dragged into the tiles, or duplicated from one, past Zen's limit:
      // back into the Space.
      if (!HasRoomInEssentials(GetEssentialsGrid(tab), 0)) {
        RemoveFromEssentials(tab);
      }
      continue;
    }
    if (was_essential) {
      // Zen: an Essential dropped among the pinned tabs becomes one of them,
      // keeping its pinned URL; dropped anywhere else, a normal tab.
      if (InPinnedRun(first) && state.pinned_url.is_valid()) {
        for (tabs::TabInterface* each : unit) {
          KoanTabState& each_state = GetOrCreateTabState(each->GetContents());
          InitPinnedState(each, each_state);
          each_state.pinned_in_space = true;
          UpdateFreezingExemption(each);
          SaveTabState(each->GetContents());
          UpdateTabView(each);
        }
      } else {
        for (tabs::TabInterface* each : unit) {
          ClearPinnedState(each);
        }
      }
      continue;
    }
    if (changed_group && !dragged && IsPinnedInSpace(tab)) {
      // Moved to another Space, put back into one, or restored: still pinned,
      // and at the end of that Space's pinned tabs if it isn't among them. (A
      // drag is decided by where it dropped.)
      MoveIntoPinnedTabs(tab);
      continue;
    }
    // Zen's drop rules for a drag within the Space, by where it is (a drop
    // on the Space's list is decided by DropTabsInSpace() first, also at the
    // separator, which the place alone can't tell). Any other move (the
    // keyboard, an extension's tabs.move) keeps the tab in its section, as
    // Zen's moveTabTo does: it is never pinned or unpinned by it.
    if (IsPinnedInSpace(tab) && !InPinnedRun(first)) {
      if (dragged) {
        for (tabs::TabInterface* each : unit) {
          ClearPinnedState(each);
        }
      } else {
        MoveIntoPinnedTabs(tab);
      }
    } else if (!IsPinnedForUser(tab) && AbovePinnedTab(last)) {
      if (dragged) {
        PinInSpace(tab);
      } else {
        MoveAfterPinnedTabs(tab);
      }
    }
  }
  // Folders' tabs stay together in the pinned section: the same pass, once
  // things have settled (koan_folder_controller.h).
  KoanBrowserViewController::From(browser_view_)->folders()->ArrangeFolders();
}

void KoanPinnedTabController::ClearPinnedState(tabs::TabInterface* tab) {
  KoanTabState& state = GetOrCreateTabState(tab->GetContents());
  state.pinned_in_space = false;
  state.reset_pending = false;
  state.pinned_url = GURL();
  state.pinned_icon = ui::ImageModel();
  UpdateFreezingExemption(tab);
  SaveTabState(tab->GetContents());
  UpdateTabView(tab);
}

void KoanPinnedTabController::TogglePin(tabs::TabInterface* tab) {
  if (tab->IsPinned()) {
    RemoveFromEssentials(tab);
  } else if (IsPinnedInSpace(tab)) {
    UnpinFromSpace(tab);
  } else {
    PinInSpace(tab);
  }
}

void KoanPinnedTabController::PinInSpace(tabs::TabInterface* tab) {
  if (tab->IsPinned()) {
    // An Essential moves to the pinned tabs of the active Space, keeping its
    // pinned URL (Zen's removeEssentials without unpinning).
    SetEssential(tab, false);
  }
  for (tabs::TabInterface* each : WithSplit(tab)) {
    KoanTabState& state = GetOrCreateTabState(each->GetContents());
    InitPinnedState(each, state);
    state.pinned_in_space = true;
  }
  MoveIntoPinnedTabs(tab);
  for (tabs::TabInterface* each : WithSplit(tab)) {
    UpdateFreezingExemption(each);
    SaveTabState(each->GetContents());
    UpdateTabView(each);
  }
}

void KoanPinnedTabController::UnpinFromSpace(tabs::TabInterface* tab) {
  if (!IsPinnedInSpace(tab)) {
    return;
  }
  for (tabs::TabInterface* each : WithSplit(tab)) {
    ClearPinnedState(each);
  }
  // Zen moves an unpinned tab to the top of the Space's other tabs.
  MoveAfterPinnedTabs(tab);
}

void KoanPinnedTabController::AddToEssentials(tabs::TabInterface* tab) {
  const std::vector<tabs::TabInterface*> tabs = WithSplit(tab);
  if (tab->IsPinned() ||
      !CanAddToEssentials(tab, static_cast<int>(tabs.size()))) {
    return;
  }
  for (tabs::TabInterface* each : tabs) {
    KoanTabState& state = GetOrCreateTabState(each->GetContents());
    // A pinned tab keeps its pinned URL; any other tab is pinned on its
    // current one.
    state.pinned_in_space = false;
    InitPinnedState(each, state);
  }
  SetEssential(tab, true);
  for (tabs::TabInterface* each : tabs) {
    UpdateFreezingExemption(each);
    SaveTabState(each->GetContents());
    UpdateTabRow(each);
  }
}

void KoanPinnedTabController::RemoveFromEssentials(tabs::TabInterface* tab) {
  if (!tab->IsPinned()) {
    return;
  }
  SetEssential(tab, false);
  for (tabs::TabInterface* each : WithSplit(tab)) {
    ClearPinnedState(each);
  }
  // A normal tab: below the Space's pinned tabs.
  MoveAfterPinnedTabs(tab);
}

void KoanPinnedTabController::DropInEssentials(
    const std::vector<tabs::TabInterface*>& tabs,
    tabs::TabInterface* before) {
  TabStripModel* model = tab_strip_model();
  // Essentials among them: a reorder of the grid, before `before`.
  std::vector<tabs::TabInterface*> essentials;
  for (tabs::TabInterface* tab : tabs) {
    if (tab->IsPinned()) {
      essentials.push_back(tab);
    }
  }
  if (!essentials.empty()) {
    MoveTabsBefore(essentials,
                   before && before->IsPinned() &&
                           !std::ranges::contains(essentials, before)
                       ? before
                       : nullptr,
                   model->IndexOfFirstNonPinnedTab(), /*essential=*/true,
                   std::nullopt);
  }
  for (tabs::TabInterface* tab : tabs) {
    // (The other tab of a split already went with the first.)
    if (tab->IsPinned()) {
      continue;
    }
    // Appends it, or leaves it where it is when it doesn't fit (Zen's
    // canEssentialBeAdded()).
    AddToEssentials(tab);
    if (!tab->IsPinned() || tab->IsSplit() || !before || !before->IsPinned()) {
      continue;
    }
    // From the end of the Essentials to just before `before`, after the ones
    // dropped before it.
    model->MoveWebContentsAt(model->GetIndexOfTab(tab),
                             model->GetIndexOfTab(before),
                             /*select_after_move=*/false);
  }
}

void KoanPinnedTabController::DropEssentialInSpace(tabs::TabInterface* tab,
                                                   tabs::TabInterface* before,
                                                   bool pinned) {
  if (!tab->IsPinned()) {
    return;
  }
  TabStripModel* model = tab_strip_model();
  // Into the active Space, keeping its pinned URL for now.
  SetEssential(tab, false);
  const std::optional<tab_groups::TabGroupId> space = tab->GetGroup();
  if (space && !tab->IsSplit() && (!before || before->GetGroup() == space)) {
    const int from = model->GetIndexOfTab(tab);
    int to =
        before
            ? model->GetIndexOfTab(before)
            : static_cast<int>(
                  model->group_model()->GetTabGroup(*space)->ListTabs().end());
    // Counted without the tab itself.
    if (from < to) {
      --to;
    }
    model->MoveWebContentsAt(from, to, /*select_after_move=*/false, space);
  }
  // Zen's removeEssentials(tab, unpin), by the section it was dropped in
  // (the place alone can't tell the end of the pinned tabs from the top of
  // the normal ones).
  pinned = pinned && features::IsPinnedTabsEnabled();
  for (tabs::TabInterface* each : WithSplit(tab)) {
    if (!pinned) {
      ClearPinnedState(each);
      continue;
    }
    KoanTabState& state = GetOrCreateTabState(each->GetContents());
    InitPinnedState(each, state);
    state.pinned_in_space = true;
    UpdateFreezingExemption(each);
    SaveTabState(each->GetContents());
    UpdateTabView(each);
  }
  // A split view stays where leaving the Essentials put it (moves never cut
  // one): into its section.
  if (pinned) {
    MoveIntoPinnedTabs(tab);
  } else if (AbovePinnedTab(model->GetIndexOfTab(WithSplit(tab).back()))) {
    MoveAfterPinnedTabs(tab);
  }
}

void KoanPinnedTabController::OnTabDuplicated(const tabs::TabInterface* source,
                                              tabs::TabInterface* duplicate) {
  if (!IsPinnedForUser(source) ||
      tab_strip_model()->GetIndexOfTab(duplicate) == TabStripModel::kNoTab) {
    return;
  }
  if (duplicate->IsPinned()) {
    RemoveFromEssentials(duplicate);
    return;
  }
  // (The clone has none of Koan's state: it is already a normal tab.)
  MoveAfterPinnedTabs(duplicate);
}

void KoanPinnedTabController::ResetToPinnedUrl(tabs::TabInterface* tab) {
  KoanTabState* state = GetTabState(tab);
  if (!IsPinnedForUser(tab) || !state || !state->pinned_url.is_valid()) {
    return;
  }
  content::WebContents* contents = tab->GetContents();
  if (IsPending(contents) && !tab->IsActivated()) {
    // Like Zen, an unloaded tab stays unloaded: it goes to the pinned URL
    // when it is shown.
    state->reset_pending = true;
    SaveTabState(contents);
    UpdateTabRow(tab);
    return;
  }
  if (std::exchange(state->reset_pending, false)) {
    // Done: the session mustn't reset it again on the next start.
    SaveTabState(contents);
  }
  content::NavigationController::LoadURLParams params(state->pinned_url);
  params.transition_type = ui::PAGE_TRANSITION_AUTO_BOOKMARK;
  // Zen keeps only the pinned entry in the tab's history.
  params.should_clear_history_list = true;
  contents->GetController().LoadURLWithParams(params);
}

void KoanPinnedTabController::OnResetButtonPressed(tabs::TabInterface* tab,
                                                   bool separate) {
  TabStripModel* model = tab_strip_model();
  if (separate) {
    chrome::DuplicateTabAt(browser_view_->browser(), model->GetIndexOfTab(tab));
  }
  model->ActivateTabAt(model->GetIndexOfTab(tab));
  ResetToPinnedUrl(tab);
}

void KoanPinnedTabController::ReplacePinnedUrlWithCurrent(
    tabs::TabInterface* tab) {
  KoanTabState* state = GetTabState(tab);
  if (!IsPinnedForUser(tab) || !state) {
    return;
  }
  state->pinned_url = CurrentUrl(tab->GetContents());
  state->reset_pending = false;
  state->pinned_icon = TabUIHelper::From(tab)->GetFavicon();
  SaveTabState(tab->GetContents());
  UpdateTabView(tab);
  ShowToast(browser_view_,
            u"Pinned tab URL has been replaced with the current URL!");
}

void KoanPinnedTabController::EditPinnedUrl(tabs::TabInterface* tab) {
  KoanTabState* state = GetTabState(tab);
  if (!IsPinnedForUser(tab) || !state) {
    return;
  }
  const GURL initial = state->pinned_url.is_valid()
                           ? state->pinned_url
                           : CurrentUrl(tab->GetContents());
  auto model_builder = std::make_unique<ui::DialogModel::Builder>();
  ui::DialogModel* model = model_builder->model();
  model_builder->SetTitle(u"Edit Pinned URL")
      .AddParagraph(ui::DialogModelLabel(
          u"Enter the URL this pinned tab should point to:"))
      .AddTextfield(kKoanEditPinnedUrlField, std::u16string(),
                    base::UTF8ToUTF16(initial.spec()))
      .SetInitiallyFocusedField(kKoanEditPinnedUrlField)
      .AddOkButton(base::BindOnce(
          [](base::WeakPtr<KoanPinnedTabController> controller,
             tabs::TabHandle handle, GURL initial, ui::DialogModel* model) {
            tabs::TabInterface* tab = handle.Get();
            if (!controller || !tab) {
              return;
            }
            std::u16string text;
            base::TrimWhitespace(
                model->GetTextfieldByUniqueId(kKoanEditPinnedUrlField)->text(),
                base::TRIM_ALL, &text);
            const GURL url =
                url_formatter::FixupURL(base::UTF16ToUTF8(text), std::string());
            if (!url.is_valid()) {
              ShowToast(controller->browser_view_,
                        u"That doesn't look like a valid URL.");
              return;
            }
            // Like Zen, an unchanged URL changes nothing.
            if (url != initial) {
              controller->SetPinnedUrl(tab, url);
              ShowToast(controller->browser_view_,
                        u"Pinned tab URL has been updated!");
            }
          },
          weak_factory_.GetWeakPtr(), tab->GetHandle(), initial,
          base::Unretained(model)))
      .AddCancelButton(base::DoNothing());
  chrome::ShowBrowserModal(browser_view_->browser(), model_builder->Build());
}

void KoanPinnedTabController::SetPinnedUrl(tabs::TabInterface* tab,
                                           const GURL& url) {
  KoanTabState* state = GetTabState(tab);
  if (!IsPinnedForUser(tab) || !state) {
    return;
  }
  state->pinned_url = url;
  state->pinned_icon = ui::ImageModel();
  FetchPinnedIcon(tab->GetContents());
  SaveTabState(tab->GetContents());
  ResetToPinnedUrl(tab);
}

void KoanPinnedTabController::SetSyncedPin(tabs::TabInterface* tab,
                                           bool essential,
                                           const GURL& pinned_url,
                                           const std::u16string& custom_title,
                                           const std::u16string& custom_icon) {
  TabStripModel* model = tab_strip_model();
  const int index = model->GetIndexOfTab(tab);
  if (index == TabStripModel::kNoTab) {
    return;
  }
  KoanTabState& state = GetOrCreateTabState(tab->GetContents());
  state.pinned_in_space = !essential;
  if (state.pinned_url != pinned_url) {
    state.pinned_url = pinned_url;
    state.pinned_icon = ui::ImageModel();
    FetchPinnedIcon(tab->GetContents());
  }
  state.custom_title = custom_title;
  state.custom_icon = custom_icon;
  if (tab->IsPinned() != essential) {
    base::AutoReset<bool> changing(&changing_pin_, true);
    model->SetTabPinned(index, essential);
  }
  UpdateFreezingExemption(tab);
  SaveTabState(tab->GetContents());
  UpdateTabView(tab);
}

void KoanPinnedTabController::StartRenaming(tabs::TabInterface* tab) {
  StartRenamingTabRow(tab);
}

void KoanPinnedTabController::SetCustomTitle(tabs::TabInterface* tab,
                                             std::u16string title) {
  // Zen collapses runs of whitespace in a new label.
  title = base::CollapseWhitespace(title, /*trim_sequences_with_line_breaks=*/
                                   false);
  base::TrimWhitespace(title, base::TRIM_ALL, &title);
  const bool renamed = !title.empty();
  GetOrCreateTabState(tab->GetContents()).custom_title = std::move(title);
  SaveTabState(tab->GetContents());
  UpdateTabView(tab);
  if (renamed) {
    ShowToast(browser_view_, u"Tab has been successfully renamed!");
  }
}

void KoanPinnedTabController::ShowIconPicker(tabs::TabInterface* tab) {
  views::View* anchor = GetTabRowView(tab);
  ShowTabIconPicker(anchor ? anchor : browser_view_->tab_strip_view(), tab);
}

void KoanPinnedTabController::SetCustomIcon(tabs::TabInterface* tab,
                                            std::u16string icon) {
  GetOrCreateTabState(tab->GetContents()).custom_icon = std::move(icon);
  SaveTabState(tab->GetContents());
  UpdateTabView(tab);
}

void KoanPinnedTabController::SelectAnotherTab(tabs::TabInterface* tab) {
  TabStripModel* model = tab_strip_model();
  const int index = model->GetIndexOfTab(tab);
  if (index == TabStripModel::kNoTab || index != model->active_index()) {
    return;
  }
  // The tabs on show: the Essentials and the active Space's tabs.
  const std::optional<tab_groups::TabGroupId> space = model->GetFocusedGroup();
  const auto shown = [&](int i) {
    return i != index && (model->IsTabPinned(i) || !space ||
                          model->GetTabGroupForTab(i) == space);
  };
  // Like closing a tab (Firefox's and Zen's rules): the tab that opened this
  // one, else the most recently used one (Tab Management setting), else the
  // next tab, else the previous one.
  if (tabs::TabInterface* opener = model->GetOpenerOfTabAt(index)) {
    const int opener_index = model->GetIndexOfTab(opener);
    if (opener_index != TabStripModel::kNoTab && shown(opener_index)) {
      model->ActivateTabAt(opener_index);
      return;
    }
  }
  if (std::optional<int> recent = PickRecentlyUsedTab(
          browser_view_->GetProfile(), model->count(),
          [&](int i) -> content::WebContents* {
            return shown(i) ? model->GetWebContentsAt(i) : nullptr;
          })) {
    model->ActivateTabAt(*recent);
    return;
  }
  for (int i = index + 1; i < model->count(); ++i) {
    if (shown(i)) {
      model->ActivateTabAt(i);
      return;
    }
  }
  for (int i = index - 1; i >= 0; --i) {
    if (shown(i)) {
      model->ActivateTabAt(i);
      return;
    }
  }
  EnsureEmptyTab(browser_view_->browser(), space, /*index=*/-1,
                 /*foreground=*/true);
}

void KoanPinnedTabController::Discard(content::WebContents* contents) {
  discard_after_reset_.erase(contents);
  TabStripModel* model = tab_strip_model();
  const int index = model->GetIndexOfWebContents(contents);
  // Not if it went away, isn't loaded anyway or was selected meanwhile.
  if (index == TabStripModel::kNoTab || index == model->active_index() ||
      IsPending(contents)) {
    return;
  }
  if (auto* lifecycle =
          resource_coordinator::TabLifecycleUnitExternal::FromWebContents(
              contents)) {
    lifecycle->DiscardTab(::mojom::LifecycleUnitDiscardReason::EXTERNAL);
  }
}

void KoanPinnedTabController::UnloadTabs(
    const std::vector<tabs::TabInterface*>& tabs) {
  TabStripModel* model = tab_strip_model();
  const std::vector<tabs::TabHandle> handles = HandlesOf(tabs);
  for (const tabs::TabHandle& handle : handles) {
    tabs::TabInterface* tab = handle.Get();
    if (tab && model->GetIndexOfTab(tab) == model->active_index()) {
      SelectAnotherTab(tab);
    }
  }
  for (const tabs::TabHandle& handle : handles) {
    if (tabs::TabInterface* tab = handle.Get()) {
      Discard(tab->GetContents());
    }
  }
}

void KoanPinnedTabController::RunCloseBehaviour(tabs::TabInterface* tab,
                                                std::string_view behavior) {
  TabStripModel* model = tab_strip_model();
  if (behavior == "close") {
    // Into the history, so Ctrl+Shift+T brings it back.
    model->CloseWebContentsAt(model->GetIndexOfTab(tab),
                              TabCloseTypes::CLOSE_USER_GESTURE |
                                  TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
    return;
  }
  // "reset", "switch", "reset-switch", "unload-switch" or
  // "reset-unload-switch".
  const bool reset = behavior.find("reset") != std::string_view::npos;
  const bool unload = behavior.find("unload") != std::string_view::npos;
  if (behavior.find("switch") != std::string_view::npos) {
    SelectAnotherTab(tab);
  }
  content::WebContents* contents = tab->GetContents();
  const KoanTabState* state = GetTabState(tab);
  // Like Zen, reset whatever the tab shows, a different fragment included.
  // Only a loaded tab exactly at its pinned URL that is about to be unloaded
  // is left as it is (resetting it would load the same page first).
  const bool at_pinned_url = state && CurrentUrl(contents) == state->pinned_url;
  if (reset && !(unload && at_pinned_url)) {
    const bool pending = IsPending(contents);
    ResetToPinnedUrl(tab);
    // Watch from here on, so a navigation the reset cancelled doesn't count.
    if (unload && !pending && !tab->IsActivated()) {
      discard_after_reset_[contents] =
          std::make_unique<DiscardAfterReset>(this, contents);
    }
    return;
  }
  if (unload) {
    Discard(contents);
  }
}

bool KoanPinnedTabController::HandleCloseShortcut(tabs::TabInterface* tab) {
  // Zen runs the behaviour for the selected pinned tabs, and closes nothing
  // if any is pinned.
  std::vector<tabs::TabInterface*> pinned;
  for (tabs::TabInterface* each : TabsForCommand(tab_strip_model(), tab)) {
    if (IsPinnedForUser(each)) {
      pinned.push_back(each);
    }
  }
  if (pinned.empty()) {
    return false;
  }
  const std::string_view behavior = CloseBehavior(browser_view_->GetProfile());
  // The active one last, so switching away doesn't skip the others.
  std::ranges::stable_partition(
      pinned, [](tabs::TabInterface* each) { return !each->IsActivated(); });
  for (const tabs::TabHandle& handle : HandlesOf(pinned)) {
    if (tabs::TabInterface* each = handle.Get()) {
      RunCloseBehaviour(each, behavior);
    }
  }
  return true;
}

bool KoanPinnedTabController::HandleCloseRequest(tabs::TabInterface* tab) {
  // Like Zen, a pinned tab (not an Essential) that isn't loaded closes.
  if (!IsPinnedForUser(tab) ||
      (!tab->IsPinned() && IsPending(tab->GetContents()))) {
    return false;
  }
  RunCloseBehaviour(tab, CloseBehavior(browser_view_->GetProfile()));
  return true;
}

void KoanPinnedTabController::SaveTabState(content::WebContents* contents) {
  const KoanTabState* state = GetTabState(contents);
  SetTabSessionData(contents, kPinnedTabSessionKey,
                    state ? state->Serialize() : std::string());
}

void KoanPinnedTabController::UpdateTabView(tabs::TabInterface* tab) {
  UpdateTabRow(tab);
  // The label and icon come from the tab's data (AdjustTabData()).
  tab->GetContents()->NotifyNavigationStateChanged(
      content::INVALIDATE_TYPE_TAB);
}

void KoanPinnedTabController::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  switch (change.type()) {
    case TabStripModelChange::kInserted: {
      std::vector<tabs::TabHandle> added;
      for (const auto& inserted : change.GetInsert()->contents) {
        tabs::TabInterface* tab = inserted.tab;
        // Dragged in from another window: decided where it drops. (Also
        // forgets a drag that left this window's check behind.)
        if (IsDraggingHere()) {
          GetOrCreateTabState(tab->GetContents()).dragged = true;
          ScheduleNormalize(tab);
        } else if (KoanTabState* state = GetTabState(tab)) {
          state->dragged = false;
        }
        if (tab->IsPinned()) {
          KoanTabState& state = GetOrCreateTabState(tab->GetContents());
          // Saved once the session knows the tab (OnTabsAdded()).
          state.unsaved |= InitPinnedState(tab, state);
          // A duplicated Essential may be one too many.
          if (!HasRoomInEssentials(GetEssentialsGrid(tab), 0)) {
            ScheduleNormalize(tab);
          }
        } else if (IsPinnedInSpace(tab) &&
                   SessionRestore::IsRestoring(browser_view_->GetProfile())) {
          // Re-checked once the session is restored: at the end of its
          // Space's pinned tabs if it isn't among them (e.g. quit right
          // after a drag, before Normalize() ran).
          GetOrCreateTabState(tab->GetContents()).changed_group = true;
          ScheduleNormalize(tab);
        }
        added.push_back(tab->GetHandle());
        UpdateTabRow(tab);
      }
      // The model can't be changed from its own notification. Posted after
      // KoanWorkspaceController's, which adds new tabs to the active Space.
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(&KoanPinnedTabController::OnTabsAdded,
                         weak_factory_.GetWeakPtr(), std::move(added)));
      break;
    }
    case TabStripModelChange::kMoved:
      if (IsDraggingHere()) {
        GetOrCreateTabState(change.GetMove()->tab->GetContents()).dragged =
            true;
      }
      ScheduleNormalize(change.GetMove()->tab);
      break;
    case TabStripModelChange::kReplaced: {
      // A discard swaps the WebContents: carry Koan's state over.
      const TabStripModelChange::Replace* replace = change.GetReplace();
      if (KoanTabState* state = GetTabState(replace->old_contents)) {
        GetOrCreateTabState(replace->new_contents) = *state;
        SaveTabState(replace->new_contents);
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(&KoanPinnedTabController::OnTabsAdded,
                                      weak_factory_.GetWeakPtr(),
                                      std::vector<tabs::TabHandle>{
                                          replace->tab->GetHandle()}));
      }
      discard_after_reset_.erase(replace->old_contents);
      break;
    }
    default:
      break;
  }
  if (selection.active_tab_changed() && selection.new_tab) {
    content::WebContents* contents = selection.new_tab->GetContents();
    // Selecting a tab cancels a pending unload...
    discard_after_reset_.erase(contents);
    // ...and does a reset asked for while it wasn't loaded, before the tab
    // loads what it showed (loading clears the tab's own reload).
    if (KoanTabState* state = GetTabState(contents);
        state && state->reset_pending) {
      ResetToPinnedUrl(selection.new_tab);
    }
  }
}

void KoanPinnedTabController::OnTabChangedAt(tabs::TabInterface* tab,
                                             TabChangeType change_type) {
  content::WebContents* contents = tab->GetContents();
  KoanTabState* state = GetTabState(contents);
  if (!state || !IsPinnedForUser(tab)) {
    return;
  }
  // Keep the pinned page's icon up to date while the tab shows it.
  if (!IsAwayFromPinnedUrl(tab) && !contents->IsLoading() &&
      !IsPending(contents)) {
    state->pinned_icon = TabUIHelper::From(tab)->GetFavicon();
  } else if (state->pinned_icon.IsEmpty() &&
             state->pinned_icon_requested != state->pinned_url) {
    FetchPinnedIcon(contents);
  }
  UpdateTabRow(tab);
}

void KoanPinnedTabController::OnTabPinnedStateChanged(tabs::TabInterface* tab,
                                                      int index) {
  if (changing_pin_) {
    return;
  }
  // Dragged into or out of the tiles.
  KoanTabState& state = GetOrCreateTabState(tab->GetContents());
  if (tab->IsPinned()) {
    // A new Essential: keeps the pinned URL it had as a pinned tab.
    state.pinned_in_space = false;
    InitPinnedState(tab, state);
    SaveTabState(tab->GetContents());
    UpdateTabRow(tab);
  } else {
    // Out of the Essentials: decided where it is dropped.
    state.was_essential = true;
    // Not dragged: no drop decides it. (The model can't be changed from its
    // own notification.)
    if (!TabDragController::IsActive()) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(&KoanPinnedTabController::PlaceUnpinnedEssential,
                         weak_factory_.GetWeakPtr(), tab->GetHandle()));
    }
  }
  ScheduleNormalize(tab);
}

void KoanPinnedTabController::PlaceUnpinnedEssential(tabs::TabHandle handle) {
  tabs::TabInterface* tab = handle.Get();
  TabStripModel* model = tab_strip_model();
  const int index = tab ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
  // A split view, or a tab that has moved on since: Normalize() decides.
  if (index == TabStripModel::kNoTab || tab->IsPinned() || tab->IsSplit() ||
      TabDragController::IsActive()) {
    return;
  }
  const std::optional<tab_groups::TabGroupId> space = model->GetFocusedGroup();
  KoanTabState* state = GetTabState(tab);
  // (Spaces may have put it back at the Space's end already, in a task that
  // ran first: KoanWorkspaceController::EnsureOneSpaceShown().)
  if (!space || !model->group_model()->ContainsTabGroup(*space) || !state ||
      !state->was_essential || (tab->GetGroup() && tab->GetGroup() != space)) {
    return;
  }
  state->was_essential = false;
  // To the Space's start: the top of its pinned tabs.
  if (!tab->GetGroup()) {
    model->AddToExistingGroup({index}, *space, /*add_to_end=*/false);
  }
  // Keeps its pinned URL, as one of the Space's pinned tabs; without one (an
  // Essential that never had one) a normal tab, below them.
  if (state->pinned_url.is_valid()) {
    InitPinnedState(tab, *state);
    state->pinned_in_space = true;
    UpdateFreezingExemption(tab);
    SaveTabState(tab->GetContents());
    UpdateTabView(tab);
    const int at = model->GetIndexOfTab(tab);
    if (const int start = SectionStart(at); at != start) {
      model->MoveWebContentsAt(at, start, /*select_after_move=*/false);
    }
  } else {
    ClearPinnedState(tab);
    MoveAfterPinnedTabs(tab);
  }
}

void KoanPinnedTabController::OnSplitTabChanged(const SplitTabChange& change) {
  if (change.type != SplitTabChange::Type::kAdded &&
      change.type != SplitTabChange::Type::kContentsChanged) {
    return;
  }
  // The model can't be changed from its own notification.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&KoanPinnedTabController::MatchSplitPinnedState,
                                weak_factory_.GetWeakPtr(), change.split_id));
}

void KoanPinnedTabController::MatchSplitPinnedState(
    split_tabs::SplitTabId split) {
  // Gone since (GetSplitData() CHECKs it exists).
  if (!tab_strip_model()->ContainsSplit(split)) {
    return;
  }
  const std::vector<tabs::TabInterface*> tabs =
      tab_strip_model()->GetSplitData(split)->ListTabs();
  // An empty split's pane (koan_split_view.h) is the Space's empty tab for
  // as long as the URL bar is open over it: never pinned. What replaces it
  // is matched then (kContentsChanged).
  if (std::ranges::any_of(tabs, &IsEmptyTab)) {
    return;
  }
  // A split view made of a pinned tab and a normal one (e.g. Ctrl+Alt+V on
  // the last pinned tab): pinned as one, like a split view Zen pins.
  const bool any = std::ranges::any_of(tabs, &IsPinnedInSpace);
  const bool all = std::ranges::all_of(tabs, &IsPinnedInSpace);
  if (any && !all && !tabs.front()->IsPinned()) {
    PinInSpace(tabs.front());
  }
}

void KoanPinnedTabController::TabGroupedStateChanged(
    TabStripModel* tab_strip_model,
    std::optional<tab_groups::TabGroupId> old_group,
    std::optional<tab_groups::TabGroupId> new_group,
    tabs::TabInterface* tab,
    int index) {
  // Also a tab put back into a Space (Spaces regroup a tab that upstream or
  // an extension ungrouped for a moment): still pinned, among the pinned
  // tabs.
  if (new_group && IsPinnedInSpace(tab)) {
    // A drag that takes the tab out of its Space and back on the way (past
    // the Space's end, over the Essentials) is decided where it drops.
    KoanTabState& state = GetOrCreateTabState(tab->GetContents());
    if (IsDraggingHere()) {
      state.dragged = true;
    } else {
      state.changed_group = true;
    }
    ScheduleNormalize(tab);
  }
}

// --- Tab context menu ---

void AddPinnedTabMenuItems(TabMenuContext& context) {
  ui::SimpleMenuModel* model = &*context.menu;
  TabStripModel* tab_strip = &*context.tab_strip;
  const int index = context.index;
  tabs::TabInterface* tab = tab_strip->GetTabAtIndex(index);
  KoanPinnedTabController* controller = KoanPinnedTabController::ForTab(tab);
  if (!controller) {
    return;
  }
  const bool essential = tab->IsPinned();
  const bool pinned = IsPinnedForUser(tab);

  // Before upstream's Pin item, as Zen does before Firefox's: the
  // Essentials, then the label and icon.
  std::optional<size_t> pin_index =
      model->GetIndexOfCommandId(TabStripModel::CommandTogglePinned);
  if (pin_index) {
    size_t at = *pin_index;
    if (essential) {
      at = InsertItem(model, at, kRemoveFromEssentials,
                      u"Remove from Essentials",
                      kKoanRemoveFromEssentialsMenuItem);
    } else {
      at = InsertItem(model, at, kAddToEssentials, u"Add to Essentials",
                      kKoanAddToEssentialsMenuItem);
      // Zen's badge: how many of the 12 Essentials are used.
      model->SetMinorText(
          at - 1,
          base::StrCat({base::NumberToString16(controller->EssentialsCountIn(
                            GetEssentialsGrid(tab))),
                        u" / ",
                        base::NumberToString16(
                            KoanPinnedTabController::kMaxEssentials)}));
    }
    model->InsertSeparatorAt(at++, ui::NORMAL_SEPARATOR);
    // Essentials show no label.
    if (!essential && CanRenameTabRow(tab)) {
      at = InsertItem(model, at, kChangeLabel, u"Change Label…",
                      kKoanChangeLabelMenuItem);
    }
    at = InsertItem(model, at, kChangeIcon, u"Change Icon…",
                    kKoanChangeIconMenuItem);
    model->InsertSeparatorAt(at++, ui::NORMAL_SEPARATOR);

    // Pin / Unpin: Zen's pinned tabs stay in their Space; an Essential leaves
    // through "Remove from Essentials".
    pin_index = model->GetIndexOfCommandId(TabStripModel::CommandTogglePinned);
    if (essential) {
      model->SetVisibleAt(*pin_index, false);
    } else {
      model->SetLabel(*pin_index, l10n_util::GetStringUTF16(
                                      pinned ? IDS_TAB_CXMENU_UNPIN_TAB
                                             : IDS_TAB_CXMENU_PIN_TAB));
    }
    // Firefox's "Unload" follows Pin.
    InsertItem(model, *pin_index + 1, kUnload, u"Unload", kKoanUnloadMenuItem);
  }

  // Zen hides "Close Tab" for Essentials.
  if (essential) {
    if (std::optional<size_t> close_index =
            model->GetIndexOfCommandId(TabStripModel::CommandCloseTab)) {
      model->SetVisibleAt(*close_index, false);
    }
  }
  // Upstream's, tagged for tests (Close Other Tabs and Close Tabs Below
  // leave pinned tabs open, see IsPinnedForUser()).
  if (std::optional<size_t> duplicate =
          model->GetIndexOfCommandId(TabStripModel::CommandDuplicate)) {
    model->SetElementIdentifierAt(*duplicate, kKoanDuplicateMenuItem);
  }
  if (std::optional<size_t> close_others =
          model->GetIndexOfCommandId(TabStripModel::CommandCloseOtherTabs)) {
    model->SetElementIdentifierAt(*close_others, kKoanCloseOtherTabsMenuItem);
  }
  if (std::optional<size_t> close_below =
          model->GetIndexOfCommandId(TabStripModel::CommandCloseTabsToRight)) {
    model->SetElementIdentifierAt(*close_below, kKoanCloseTabsBelowMenuItem);
  }

  // At the end, for one pinned tab: Zen's "Edit Pinned URL" submenu and
  // "Reset Pinned Tab".
  // (A split view's tabs are selected together.)
  const std::vector<tabs::TabInterface*> unit = WithSplitOf(tab_strip, tab);
  if (pinned && std::ranges::all_of(TabsForCommand(tab_strip, tab),
                                    [&](tabs::TabInterface* t) {
                                      return std::ranges::contains(unit, t);
                                    })) {
    model->AddSeparator(ui::NORMAL_SEPARATOR);
    ui::SimpleMenuModel* edit = context.AddSubmenu();
    InsertItem(edit, 0, kReplaceWithCurrentUrl, u"Replace with Current URL",
               kKoanReplaceWithCurrentUrlMenuItem);
    InsertItem(edit, 1, kEditPinnedUrl, u"Edit…", kKoanEditPinnedUrlMenuItem);
    model->AddSubMenu(kEditPinnedUrlSubmenu,
                      essential ? u"Edit Essential URL" : u"Edit Pinned URL",
                      edit);
    model->SetElementIdentifierAt(model->GetItemCount() - 1,
                                  kKoanEditPinnedUrlSubmenu);
    InsertItem(model, model->GetItemCount(), kResetPinnedTab,
               essential ? u"Reset Essential Tab" : u"Reset Pinned Tab",
               kKoanResetPinnedTabMenuItem);
  }
}

bool IsPinnedTabMenuCommandEnabled(const TabStripModel* tab_strip,
                                   int index,
                                   int command_id) {
  tabs::TabInterface* tab = tab_strip->GetTabAtIndex(index);
  KoanPinnedTabController* controller = KoanPinnedTabController::ForTab(tab);
  if (!controller) {
    return false;
  }
  switch (command_id) {
    case kAddToEssentials:
      return controller->CanAddToEssentials(
          tab, static_cast<int>(
                   WithSplitOf(controller->tab_strip_model(), tab).size()));
    case kUnload:
      return !IsPending(tab->GetContents());
    default:
      return true;
  }
}

bool ExecutePinnedTabMenuCommand(TabStripModel* tab_strip,
                                 int index,
                                 int command_id) {
  const bool ours =
      command_id >= kFirstKoanCommand && command_id <= kLastKoanCommand;
  if (!ours && command_id != TabStripModel::CommandTogglePinned) {
    return false;
  }
  tabs::TabInterface* tab = tab_strip->GetTabAtIndex(index);
  KoanPinnedTabController* controller = KoanPinnedTabController::ForTab(tab);
  if (!controller) {
    return false;
  }
  const std::vector<tabs::TabInterface*> tabs =
      TabsForCommand(controller->tab_strip_model(), tab);
  std::vector<tabs::TabHandle> handles;
  for (tabs::TabInterface* each : tabs) {
    handles.push_back(each->GetHandle());
  }
  // Runs `action` on every tab the command applies to that still exists.
  const auto for_each = [&handles](auto action) {
    for (const tabs::TabHandle& handle : handles) {
      if (tabs::TabInterface* each = handle.Get()) {
        action(each);
      }
    }
  };
  switch (command_id) {
    case TabStripModel::CommandTogglePinned: {
      // Pin or unpin them all the way the clicked tab goes, like upstream.
      const bool pin = !IsPinnedForUser(tab);
      for_each([&](tabs::TabInterface* each) {
        if (pin != IsPinnedForUser(each)) {
          controller->TogglePin(each);
        }
      });
      break;
    }
    case kAddToEssentials:
      for_each(
          [&](tabs::TabInterface* each) { controller->AddToEssentials(each); });
      break;
    case kRemoveFromEssentials:
      for_each([&](tabs::TabInterface* each) {
        controller->RemoveFromEssentials(each);
      });
      break;
    case kChangeLabel:
      controller->StartRenaming(tab);
      break;
    case kChangeIcon:
      controller->ShowIconPicker(tab);
      break;
    case kUnload:
      controller->UnloadTabs(tabs);
      break;
    case kReplaceWithCurrentUrl:
      controller->ReplacePinnedUrlWithCurrent(tab);
      break;
    case kEditPinnedUrl:
      controller->EditPinnedUrl(tab);
      break;
    case kResetPinnedTab:
      controller->ResetToPinnedUrl(tab);
      break;
  }
  return true;
}

// --- Tab views and data ---

bool HandleCloseTabCommand(tabs::TabInterface* tab) {
  // Zen (zen.tabs.close-window-with-empty, on): Cmd+W on the empty tab closes
  // the window. (Nothing in a split view, which Koan's split view isn't.)
  if (IsEmptyTab(tab)) {
    VLOG(1) << "Koan close tab: the empty tab, the window closes";
    tab->GetBrowserWindowInterface()->GetWindow()->Close();
    return true;
  }
  if (!IsPinnedForUser(tab) && KeepAsEmptyTabInsteadOfClosing(tab)) {
    VLOG(1) << "Koan close tab: the Space's only blank tab stays, as its "
               "empty tab";
    return true;
  }
  KoanPinnedTabController* controller = KoanPinnedTabController::ForTab(tab);
  const bool handled = controller && controller->HandleCloseShortcut(tab);
  VLOG(1) << "Koan close tab: "
          << (handled ? "Zen's close behaviour of a pinned tab"
                      : "closes as upstream's");
  return handled;
}

bool OnTabDuplicated(content::WebContents* source,
                     content::WebContents* duplicate) {
  tabs::TabInterface* duplicate_tab =
      tabs::TabInterface::MaybeGetFromContents(duplicate);
  if (!duplicate_tab) {
    return false;
  }
  if (KoanPinnedTabController* controller =
          KoanPinnedTabController::ForTab(duplicate_tab)) {
    controller->OnTabDuplicated(
        tabs::TabInterface::MaybeGetFromContents(source), duplicate_tab);
  }
  return duplicate_tab->IsPinned();
}

bool HandleTabCloseRequest(const tabs::TabInterface* tab) {
  // The Space's only tab, a blank page: it hides as the empty tab rather
  // than closing and having a tab added back.
  if (!IsPinnedForUser(tab) &&
      KeepAsEmptyTabInsteadOfClosing(const_cast<tabs::TabInterface*>(tab))) {
    return true;
  }
  KoanPinnedTabController* controller = KoanPinnedTabController::ForTab(tab);
  return controller &&
         controller->HandleCloseRequest(const_cast<tabs::TabInterface*>(tab));
}

void AdjustTabData(const tabs::TabInterface* tab, tabs::TabData& data) {
  // Zen's zen.theme.hide-tab-throbber (ShowsTabThrobber()): the favicon
  // stays while the page loads, without Chromium's spinner or its 250 ms
  // shrinking of the favicon; the page-load bar shows the load instead. A
  // network error keeps its state (the tab's accessible name says so).
  if (!ShowsTabThrobber(tab->GetContents()
                            ? tab->GetContents()->GetBrowserContext()
                            : nullptr)) {
    data.should_hide_throbber = true;
    if (data.network_state != tabs::TabNetworkState::kError) {
      data.network_state = tabs::TabNetworkState::kNone;
    }
  }
  // A synced tab whose page is in another window shows that page's title
  // and favicon (window sync, Zen's label and icon sync); its own label and
  // icon go on top.
  AdjustPlaceholderTabData(tab, data);
  const KoanTabState* state =
      features::IsPinnedTabsEnabled() ? GetTabState(tab) : nullptr;
  if (!state) {
    return;
  }
  if (!state->custom_title.empty()) {
    data.title = state->custom_title;
  }
  if (!state->custom_icon.empty()) {
    data.favicon = EmojiIcon(state->custom_icon);
    data.should_display_favicon = true;
    data.should_themify_favicon = false;
    data.is_monochrome_favicon = false;
  }
}

// --- Session ---

void OnRestoringPinnedTab(
    content::WebContents* contents,
    const std::string& data,
    bool from_session_restore,
    std::vector<std::unique_ptr<content::NavigationEntry>>& entries,
    int& selected_navigation) {
  if (!features::IsPinnedTabsEnabled()) {
    return;
  }
  KoanTabState state = KoanTabState::Deserialize(data);
  if (state.empty()) {
    return;
  }
  // Back at its pinned URL, with only that entry, after a reset it didn't
  // load for (it was unloaded), and on startup with Zen's
  // zen.pinned-tab-manager.restore-pinned-tabs-to-pinned-url.
  const bool at_pinned_url =
      selected_navigation >= 0 &&
      static_cast<size_t>(selected_navigation) < entries.size() &&
      entries[selected_navigation]->GetURL() == state.pinned_url;
  Profile* profile = Profile::FromBrowserContext(contents->GetBrowserContext());
  const bool restore_to_pinned_url =
      from_session_restore &&
      profile->GetPrefs()->GetBoolean(prefs::kPinnedTabRestoreToPinnedUrl);
  // (At the pinned URL already: still only that entry, as after Zen's reset.)
  if (state.pinned_url.is_valid() && (!at_pinned_url || entries.size() > 1) &&
      (state.reset_pending || restore_to_pinned_url)) {
    entries = PinnedUrlEntries(state.pinned_url, profile);
    selected_navigation = 0;
  }
  state.reset_pending = false;
  SetTabSessionData(contents, kPinnedTabSessionKey, state.Serialize());
  GetOrCreateTabState(contents) = std::move(state);
}

}  // namespace koan
