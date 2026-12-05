// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_searchbox_handler.h"

#include <utility>

namespace koan {

namespace {

class SearchboxHandler : public RealboxHandler {
 public:
  using RealboxHandler::RealboxHandler;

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
