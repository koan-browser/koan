// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/koan_sad_tab.h"

#include <optional>
#include <string>

#include "build/build_config.h"
#include "components/prefs/pref_service.h"
#include "components/strings/grit/components_strings.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/web_contents.h"
#include "koan/browser/koan_host_prefs.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/koan_sad_tab_tip.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/resource/resource_bundle.h"

namespace koan {

void PrepareSadTabStrings(content::WebContents* contents) {
  // Koan's shortcuts, the host's for a tab of one of Koan's profiles (#759).
  const PrefService& pref_service = KoanPrefsOf(contents->GetBrowserContext());
  const std::optional<ui::Accelerator> key =
      PrivateWindowKey(pref_service.GetDict(prefs::kShortcuts));
  // The bundle has no per-profile strings: set it for this page each time,
  // before SadTabView reads it (all on the UI thread).
  ui::ResourceBundle::GetSharedInstance().OverrideLocaleStringResource(
      IDS_SAD_TAB_RELOAD_INCOGNITO,
      PrivateWindowTip(key ? key->GetShortcutText() : std::u16string(),
                       BUILDFLAG(IS_MAC)));
}

}  // namespace koan
