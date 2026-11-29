// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/koan_flatpak_widevine.h"

#include <memory>
#include <optional>
#include <string>

#include "base/environment.h"
#include "base/files/file_path.h"
#include "base/path_service.h"
#include "chrome/common/chrome_paths.h"
#include "third_party/widevine/cdm/buildflags.h"

namespace koan {

void ExposeWidevineCdmToZygote() {
#if BUILDFLAG(ENABLE_WIDEVINE)
  // zypak's setting (src/base/env.h): it exposes this folder, read-only, to
  // the processes it starts in the sandbox, if the folder exists.
  static constexpr char kZypakExposeWidevinePath[] =
      "ZYPAK_EXPOSE_WIDEVINE_PATH";
  std::unique_ptr<base::Environment> env = base::Environment::Create();
  const std::optional<std::string> exposed =
      env->GetVar(kZypakExposeWidevinePath);
  if (!exposed) {
    return;
  }
  // <user data dir>/WidevineCdm, where the component updater installs the
  // CDM and the zygote looks for its hint file (cdm_registration.cc).
  base::FilePath cdm_dir;
  if (!base::PathService::Get(chrome::DIR_COMPONENT_UPDATED_WIDEVINE_CDM,
                              &cdm_dir) ||
      cdm_dir.value() == *exposed) {
    return;
  }
  env->SetVar(kZypakExposeWidevinePath, cdm_dir.value());
#endif
}

}  // namespace koan
