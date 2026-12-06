// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_INSTALL_TABS_H_
#define KOAN_BROWSER_IMPORTER_KOAN_INSTALL_TABS_H_

#include <map>
#include <string>

#include "base/functional/callback_forward.h"

class Profile;

// The pages an extension opens as Koan installs it for the user (a welcome,
// onboarding or "please pay" page, #697): an install the user didn't ask for
// in Koan (an import's, #758; the migration of containers to real profiles,
// #757 and #799) closes them, as the import's summary does
// (koan/browser/ui/views/koan_import_summary.h, ExtensionTabCloser).
//
// Declared here, below the views layer, for //koan/browser/profiles; defined
// in koan/browser/ui/views/koan_import_summary.cc and linked through
// //koan/browser/ui/views:impl, as koan_real_profiles_main_parts.h's
// definition is.
namespace koan::importer {

// Closes the tabs that the extensions `names` (ids, and names for the log)
// open through their API in `profile`'s tabs, in any window (a real
// profile's tabs are in the host's windows), from now until a while after
// the returned closure runs: the caller runs it once they are installed (an
// extension opens its page once its service worker has run, a moment
// later). Dropping the closure unrun stops at once.
[[nodiscard]] base::OnceClosure CloseTabsOpenedOnInstallSoon(
    Profile* profile,
    std::map<std::string, std::string> names);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_INSTALL_TABS_H_
