// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_import_summary.h"

#include <string>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "koan/browser/importer/koan_extension_import.h"
#include "koan/browser/importer/koan_imported_extensions.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_toast.h"

namespace koan {

namespace {

// A sentence or three: longer than Zen's 2 s.
constexpr base::TimeDelta kSummaryTimeout = base::Seconds(10);

}  // namespace

void ShowExtensionImportSummary(Profile* profile,
                                const importer::ExtensionImportResult& result) {
  const std::u16string text = importer::ExtensionImportSummary(
      result.brought, result.pending, result.not_in_store, result.not_brought);
  if (!profile || text.empty()) {
    return;
  }
  LOG(INFO) << "Koan import: " << text;
  KoanToast* toast = nullptr;
  ProfileBrowserCollection::GetForProfile(profile)->ForEach(
      [&](BrowserWindowInterface* browser) {
        BrowserView* browser_view =
            BrowserView::GetBrowserViewForBrowser(browser);
        KoanBrowserViewController* controller =
            browser_view ? KoanBrowserViewController::From(browser_view)
                         : nullptr;
        if (browser->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
            !controller || !controller->toast()) {
          return true;
        }
        toast = controller->toast();
        return false;
      },
      BrowserCollection::Order::kActivation);
  if (toast) {
    toast->Show(text, std::u16string(), std::u16string(), std::u16string(),
                kSummaryTimeout);
  }
}

void ResumePendingExtensionImport(Profile* profile) {
  importer::ResumeExtensionImport(
      profile, base::BindOnce(
                   [](base::WeakPtr<Profile> profile,
                      importer::ExtensionImportResult result) {
                     // Not at every start while they still can't come.
                     if (result.brought || !result.not_in_store.empty() ||
                         !result.not_brought.empty()) {
                       ShowExtensionImportSummary(profile.get(), result);
                     }
                   },
                   profile->GetWeakPtr()));
}

}  // namespace koan
