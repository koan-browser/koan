// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SEARCHBOX_HANDLER_H_
#define KOAN_BROWSER_KOAN_SEARCHBOX_HANDLER_H_

#include <memory>

#include "chrome/browser/ui/webui/searchbox/realbox_handler.h"

namespace koan {

// The URL bar's handler in the shell: Chromium's RealboxHandler (the New Tab
// Page's), with keyword mode on, so results carry their keyword ("Tab to
// search YouTube") and Tab enters it, as in Chrome's own omnibox. The shell
// keeps keyword mode itself and sends the keyword with every query, so the
// handler has nothing to do when a keyword is activated.
std::unique_ptr<RealboxHandler> CreateSearchboxHandler(
    mojo::PendingReceiver<searchbox::mojom::PageHandler> pending_page_handler,
    mojo::PendingRemote<searchbox::mojom::Page> pending_page,
    Profile* profile,
    content::WebContents* web_contents,
    GetSessionHandleCallback get_session_callback);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SEARCHBOX_HANDLER_H_
