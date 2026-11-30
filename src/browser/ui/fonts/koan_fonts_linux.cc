// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/fonts/koan_fonts.h"

#include <fontconfig/fontconfig.h>

#include <string>
#include <string_view>

#include "base/base_paths.h"
#include "base/files/file_path.h"
#include "base/path_service.h"
#include "base/strings/string_util.h"
#include "ui/gfx/linux/fontconfig_util.h"

namespace koan::fonts {

namespace {

// Where the build puts the faces as TrueType files (//koan/browser/ui/fonts:
// font_files): next to the binary, as in the Flatpak (/app/koan).
constexpr char kFontDir[] = "koan_fonts";

}  // namespace

bool RegisterBundledFonts() {
  static const bool registered = [] {
    base::FilePath assets;
    if (!base::PathService::Get(base::DIR_ASSETS, &assets)) {
      return false;
    }
    FcConfig* config = gfx::GetGlobalFontConfig();
    std::string dir = assets.Append(kFontDir).value();
    // fontconfig looks for every folder under its sysroot. The browser has
    // none; Chromium's test suites set FONTCONFIG_SYSROOT to the binary's
    // folder (test_fonts::SetUpFontconfig()), which holds koan_fonts/ too.
    if (const FcChar8* sysroot = FcConfigGetSysRoot(config)) {
      const std::string_view root(reinterpret_cast<const char*>(sysroot));
      if (root != "/" && base::StartsWith(dir, root)) {
        dir.erase(0, root.size());
      }
    }
    // Adds the faces to Chromium's fontconfig configuration as application
    // fonts, for this process only: Skia looks families up in it, so Views
    // finds "Geist" by name. Nothing is installed.
    if (!FcConfigAppFontAddDir(config,
                               reinterpret_cast<const FcChar8*>(dir.c_str()))) {
      return false;
    }
    // A missing or empty folder isn't an error to fontconfig: check that
    // the family is there.
    FcPattern* pattern = FcPatternCreate();
    FcPatternAddString(pattern, FC_FAMILY,
                       reinterpret_cast<const FcChar8*>(kSansFamily));
    FcObjectSet* objects = FcObjectSetBuild(FC_FAMILY, nullptr);
    FcFontSet* found = FcFontList(config, pattern, objects);
    const bool any = found && found->nfont > 0;
    if (found) {
      FcFontSetDestroy(found);
    }
    FcObjectSetDestroy(objects);
    FcPatternDestroy(pattern);
    return any;
  }();
  return registered;
}

}  // namespace koan::fonts
