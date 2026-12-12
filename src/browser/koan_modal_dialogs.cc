// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_modal_dialogs.h"

namespace koan {

gfx::Point TabModalDialogPosition(const gfx::Rect& contents,
                                  const gfx::Size& size) {
  return gfx::Point(contents.x() + (contents.width() - size.width()) / 2,
                    contents.y());
}

}  // namespace koan
