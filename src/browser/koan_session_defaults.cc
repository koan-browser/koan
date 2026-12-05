// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_session_defaults.h"

namespace koan {

bool ContinueSessionByDefault() {
  return true;
}

bool RestoreAfterCrashWithoutAsking() {
  return true;
}

}  // namespace koan
