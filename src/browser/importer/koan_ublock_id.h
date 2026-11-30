// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_UBLOCK_ID_H_
#define KOAN_BROWSER_IMPORTER_KOAN_UBLOCK_ID_H_

namespace koan {

// The extension id of Koan's built-in uBlock Origin (#643). A placeholder
// until #643 lands: empty means Koan has none yet, so an import keeps the
// source's uBlock Origin settings for later (koan_extension_import.h). #643
// defines the real constant and removes this file.
inline constexpr char kUBlockOriginId[] = "";

}  // namespace koan

#endif  // KOAN_BROWSER_IMPORTER_KOAN_UBLOCK_ID_H_
