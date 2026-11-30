// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_import_items.h"

#include "koan/browser/importer/koan_import_sources.h"

namespace koan::importer {

std::vector<OneClickItem> OneClickItems() {
  // What the user cares about first: bookmarks, sign-ins, tabs; the
  // browser's own setup last.
  return {
      {user_data_importer::FAVORITES, u"Bookmarks"},
      {user_data_importer::HISTORY, u"History"},
      {user_data_importer::PASSWORDS, u"Saved passwords"},
      {user_data_importer::COOKIES, u"Sign-ins and site data"},
      {kOpenTabsImportItem, u"Open tabs"},
      {kSpacesImportItem, u"Spaces and pinned tabs"},
      {kExtensionsImportItem, u"Extensions and their settings"},
      {kSettingsImportItem, u"Settings and site permissions"},
      {user_data_importer::SEARCH_ENGINES, u"Search engines"},
      {user_data_importer::AUTOFILL_FORM_DATA, u"Form entries"},
  };
}

uint16_t OneClickItemsOf(const user_data_importer::SourceProfile& source) {
  return static_cast<uint16_t>(source.services_supported & ~kSpaceProfilesNote);
}

std::vector<OneClickItem> ListItems(uint16_t items) {
  std::vector<OneClickItem> listed;
  for (const OneClickItem& item : OneClickItems()) {
    if (items & item.bit) {
      listed.push_back(item);
    }
  }
  return listed;
}

bool NeedsSafeStorageKey(const user_data_importer::SourceProfile& source,
                         uint16_t items) {
  return IsChromiumProfileSource(source) &&
         (items & (user_data_importer::PASSWORDS | user_data_importer::COOKIES |
                   kSettingsImportItem));
}

}  // namespace koan::importer
