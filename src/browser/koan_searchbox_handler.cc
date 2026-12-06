// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_searchbox_handler.h"

#include <memory>
#include <utility>

#include "base/feature_list.h"
#include "chrome/browser/ui/omnibox/omnibox_next_features.h"
#include "components/omnibox/browser/autocomplete_classifier.h"
#include "components/omnibox/browser/autocomplete_controller.h"
#include "components/omnibox/browser/autocomplete_controller_config.h"
#include "components/omnibox/browser/autocomplete_controller_emitter.h"
#include "components/omnibox/browser/omnibox_client.h"
#include "components/omnibox/common/omnibox_features.h"

namespace koan {

namespace {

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
