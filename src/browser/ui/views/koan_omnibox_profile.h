// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_OMNIBOX_PROFILE_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_OMNIBOX_PROFILE_H_

class LocationBarView;
class Profile;

namespace koan {

// Real profiles (#755): makes the URL bar of `bar` (a host window's) the
// URL bar of `profile`, a Space's real profile or the window's own. Its
// omnibox client and autocomplete controller are swapped for ones made for
// `profile` (OmniboxController::SwapClientForKoan()), so its suggestions
// (history, shortcuts, bookmarks, top sites, open tabs), search engines and
// keyword mode, and what it records (shortcuts, predictors) are `profile`'s.
// The ones it leaves are kept with `bar` for the next switch, until their
// profile goes. The popup's result is cleared; the text in the box, typed or
// not, stays. Nothing when `bar` already shows `profile`.
void SetOmniboxProfile(LocationBarView* bar, Profile* profile);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_OMNIBOX_PROFILE_H_
