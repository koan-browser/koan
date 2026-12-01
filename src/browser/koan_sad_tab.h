// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SAD_TAB_H_
#define KOAN_BROWSER_KOAN_SAD_TAB_H_

namespace content {
class WebContents;
}

// The crashed-tab page ("Aw, Snap!", chrome/browser/ui/sad_tab.cc) in Koan's
// words. Its product name comes from Koan's branding (scripts/branding.py
// STRING_FILES); its private-window tip (koan_sad_tab_tip.h) from here.
namespace koan {

// Sets the text of the sad tab's private-window tip
// (IDS_SAD_TAB_RELOAD_INCOGNITO) to PrivateWindowTip() with the key in
// effect for `contents`' profile. Called by SadTabController right before it
// builds the page, which reads the string from the resource bundle.
void PrepareSadTabStrings(content::WebContents* contents);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SAD_TAB_H_
