// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_PROFILES_KOAN_REAL_PROFILES_MAIN_PARTS_H_
#define KOAN_BROWSER_PROFILES_KOAN_REAL_PROFILES_MAIN_PARTS_H_

#include <memory>

class ChromeBrowserMainExtraParts;

namespace koan::real_profiles {

// Koan's real profiles' part of startup (#749, koan_real_profiles.h): omits
// the listed profiles from Chromium's lists before the launch picker is
// decided on (PreProfileInit()), and loads them all once the initial profile
// is (PostProfileInit()), before the windows are restored
// (PreBrowserStart()). Added in ChromeBrowserMainParts::Create(); defined in
// koan_real_profiles.cc, which //koan/browser/ui/views:impl links.
std::unique_ptr<ChromeBrowserMainExtraParts> CreateMainParts();

}  // namespace koan::real_profiles

#endif  // KOAN_BROWSER_PROFILES_KOAN_REAL_PROFILES_MAIN_PARTS_H_
