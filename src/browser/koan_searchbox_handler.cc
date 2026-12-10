// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_searchbox_handler.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/feature_list.h"
#include "base/types/expected.h"
#include "chrome/browser/ui/omnibox/omnibox_next_features.h"
#include "components/contextual_search/contextual_search_types.h"
#include "components/omnibox/browser/autocomplete_classifier.h"
#include "components/omnibox/browser/autocomplete_controller.h"
#include "components/omnibox/browser/autocomplete_controller_config.h"
#include "components/omnibox/browser/autocomplete_controller_emitter.h"
#include "components/omnibox/browser/omnibox_client.h"
#include "components/omnibox/browser/searchbox.mojom.h"
#include "components/omnibox/common/omnibox_features.h"
#include "ui/gfx/geometry/rect.h"

namespace koan {

namespace {

// Selection states only WebUI handles; upstream's ConvertSelection() is
// NOTREACHED() for them ("renderers don't send these").
bool IsWebUIOnlySelection(
    const searchbox::mojom::OmniboxPopupSelection& selection) {
  switch (selection.state) {
    case searchbox::mojom::SelectionLineState::kFocusedButtonContextEntrypoint:
    case searchbox::mojom::SelectionLineState::kFocusedButtonVoiceSearch:
    case searchbox::mojom::SelectionLineState::kFocusedButtonLensSearch:
    case searchbox::mojom::SelectionLineState::kFocusedButtonContextualChip:
    case searchbox::mojom::SelectionLineState::kFocusedButtonProfile:
      return true;
    default:
      return false;
  }
}

class SearchboxHandler : public RealboxHandler {
 public:
  SearchboxHandler(
      mojo::PendingReceiver<searchbox::mojom::PageHandler> pending_page_handler,
      mojo::PendingRemote<searchbox::mojom::Page> pending_page,
      Profile* profile,
      content::WebContents* web_contents,
      GetSessionHandleCallback get_session_callback)
      : RealboxHandler(std::move(pending_page_handler),
                       std::move(pending_page),
                       profile,
                       web_contents,
                       std::move(get_session_callback)) {
    UseKoanAutocompleteController();
  }

  // searchbox::mojom::PageHandler:
  // Upstream's is NOTREACHED() outside Chrome's omnibox; the shell has already
  // entered keyword mode by the time it calls this.
  void ActivateKeyword(
      uint8_t line,
      const GURL& url,
      base::TimeTicks match_selection_timestamp,
      searchbox::mojom::KeywordActivationMethod activation_method) override {}

  // The shell's URL bar uses the autocomplete calls only (query, stop, open,
  // delete, actions, keyword, focus, navigation hints). The overrides below
  // refuse the New Tab Page's entry points that reach Lens, AI Mode, Drive,
  // screen capture and tab context for Google's contextual search (some of
  // them NOTREACHED(), which is fatal; the tab ones take a process-wide tab
  // id rather than one of this window's tabs). The shell never calls them;
  // they are refused so a broken or compromised shell can't reach them
  // either. ContextualSearchboxHandler's other calls (session, context and
  // file bookkeeping, input state, smart compose and tab sharing state, the
  // Drive disclaimer, page classification) are left upstream's.
  void NotifySessionStarted() override {}
  void AddFileContext(searchbox::mojom::SelectedFileInfoPtr file_info,
                      mojo_base::BigBuffer file_bytes,
                      AddFileContextCallback callback) override {
    std::move(callback).Run(base::unexpected(
        contextual_search::ContextUploadErrorType::kBrowserProcessingError));
  }
  void AddTabContext(int32_t tab_id,
                     bool delay_upload,
                     searchbox::mojom::TabAttachmentSource source,
                     AddTabContextCallback callback) override {
    std::move(callback).Run(base::unexpected(
        contextual_search::ContextUploadErrorType::kBrowserProcessingError));
  }
  void OnDriveUploadClicked(OnDriveUploadClickedCallback callback) override {
    std::move(callback).Run(searchbox::mojom::DriveUploadResponse::New());
  }
  void SubmitQuery(const std::string& query_text,
                   uint8_t mouse_button,
                   bool alt_key,
                   bool ctrl_key,
                   bool meta_key,
                   bool shift_key,
                   bool is_voice_search) override {}
  void GetRecentTabs(GetRecentTabsCallback callback) override {
    std::move(callback).Run({});
  }
  void GetTabPreview(int32_t tab_id, GetTabPreviewCallback callback) override {
    std::move(callback).Run(std::nullopt);
  }
  void WaitForTabFaviconLoad(int32_t tab_id,
                             WaitForTabFaviconLoadCallback callback) override {
    std::move(callback).Run(std::nullopt);
  }
  void StartScreenshare(bool prefer_entire_screen,
                        StartScreenshareCallback callback) override {
    std::move(callback).Run(std::nullopt);
  }
  void CaptureRegionScreenshot(
      CaptureRegionScreenshotCallback callback) override {
    std::move(callback).Run(std::nullopt);
  }
  void ShowScreenshotMenu(const gfx::Rect& anchor_rect) override {}
  void ShowHotkeyDropdown(const gfx::Rect& anchor_bounds,
                          ShowHotkeyDropdownCallback callback) override {
    std::move(callback).Run();
  }
  void SetPopupSelection(
      searchbox::mojom::OmniboxPopupSelectionPtr selection) override {
    if (!IsWebUIOnlySelection(*selection)) {
      RealboxHandler::SetPopupSelection(std::move(selection));
    }
  }
  // OpenPopupSelection() ends here too.
  void OpenPopupSelectionWithDisposition(
      uint32_t result_sequence_id,
      searchbox::mojom::OmniboxPopupSelectionPtr selection,
      ui::mojom::WindowOpenDisposition disposition) override {
    if (!IsWebUIOnlySelection(*selection)) {
      RealboxHandler::OpenPopupSelectionWithDisposition(
          result_sequence_id, std::move(selection), disposition);
    }
  }

 protected:
  // ::SearchboxHandler:
  bool SupportsKeywordMode() const override { return true; }

 private:
  // With kWebUISearchboxWithoutModelController (koan_feature_overrides.cc) the
  // handler builds its own AutocompleteController, from upstream's default
  // config. Koan's differs in one place: open tabs match as "Switch to tab"
  // without typing @tabs, as the omnibox_controller.cc patch sets for the
  // edit model's controller. Rebuilt here, before any query, the way
  // SearchboxHandler's constructor builds it.
  void UseKoanAutocompleteController() {
    if (!base::FeatureList::IsEnabled(
            omnibox::kWebUISearchboxWithoutModelController) ||
        !client_ || !autocomplete_controller_) {
      return;
    }
    AutocompleteControllerConfig config{
        .provider_types = AutocompleteClassifier::DefaultOmniboxProviders(),
        .unscoped_open_tab_suggestions = true};
    if (omnibox::IsWebUIOmniboxPopupEnabled()) {
      config.show_iph_matches = false;
    }
    autocomplete_controller_observation_.Reset();
    autocomplete_controller_ = std::make_unique<AutocompleteController>(
        client_->CreateAutocompleteProviderClient(), config);
    if (auto* emitter = client_->GetAutocompleteControllerEmitter()) {
      autocomplete_controller_->AddObserver(emitter);
    }
    autocomplete_controller_observation_.Observe(
        autocomplete_controller_.get());
  }
};

}  // namespace

std::unique_ptr<RealboxHandler> CreateSearchboxHandler(
    mojo::PendingReceiver<searchbox::mojom::PageHandler> pending_page_handler,
    mojo::PendingRemote<searchbox::mojom::Page> pending_page,
    Profile* profile,
    content::WebContents* web_contents,
    GetSessionHandleCallback get_session_callback) {
  return std::make_unique<SearchboxHandler>(
      std::move(pending_page_handler), std::move(pending_page), profile,
      web_contents, std::move(get_session_callback));
}

}  // namespace koan
