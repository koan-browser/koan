// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_MODAL_DIALOGS_H_
#define KOAN_BROWSER_KOAN_MODAL_DIALOGS_H_

#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"

namespace koan {

// Where a tab-modal dialog of `size` (print preview, a site's permission or
// auth prompt) goes, in the window's coordinates, given the page card's
// bounds `contents` in the same coordinates: centred on the card, its top on
// the card's top edge. Upstream Webium lifts it 10 px above the contents, as
// Chrome hangs it off the toolbar; Koan has no toolbar over the page, so that
// put the dialog's top at the window's edge.
gfx::Point TabModalDialogPosition(const gfx::Rect& contents,
                                  const gfx::Size& size);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_MODAL_DIALOGS_H_
