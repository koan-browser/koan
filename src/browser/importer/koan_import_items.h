// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_IMPORT_ITEMS_H_
#define KOAN_BROWSER_IMPORTER_KOAN_IMPORT_ITEMS_H_

#include <stdint.h>

#include <string_view>
#include <vector>

#include "components/user_data_importer/common/importer_data_types.h"

// The items of the one-click import (#648; koan_one_click_import.h): what
// it asks for and what it calls them. Pure, unit-tested in
// //koan/test:koan_unittests.
namespace koan::importer {

// An item of an import, as the one-click import lists it.
struct OneClickItem {
  // The item's bit: an upstream ImportItem, or one of Koan's
  // (koan_import_sources.h).
  uint16_t bit;
  // What the progress and the summary call it.
  std::u16string_view label;
};

// Every item the one-click import knows, in the order it lists them. An item
// a source offers that isn't listed here is still imported (the import asks
// for all of `services_supported`, OneClickItemsOf()); it just isn't named
// in the progress and summary. Rows for the bits #642 reserved are here
// already, so its parts show up as soon as a source offers them.
std::vector<OneClickItem> OneClickItems();

// What a one-click import from `source` asks for: every item it offers,
// without the bits that only describe it (kSpaceProfilesNote).
uint16_t OneClickItemsOf(const user_data_importer::SourceProfile& source);

// The labels of `items`' known bits, in OneClickItems()' order.
std::vector<OneClickItem> ListItems(uint16_t items);

// Whether an import of `items` from `source` reads the browser's Safe
// Storage key: macOS then asks once, for the browser's keychain item
// (passwords, cookies, cards).
bool NeedsSafeStorageKey(const user_data_importer::SourceProfile& source,
                         uint16_t items);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_IMPORT_ITEMS_H_
