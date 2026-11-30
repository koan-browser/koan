// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// koan_unittests' main: //base/test:run_all_unittests's, plus the shared
// ui::ResourceBundle that upstream code under test asks for (#672: e.g.
// sessions::RestoreSessionFromCommands() names tab group colours through
// l10n_util), as Chromium's own suites set one up (components_test_suite.cc).

#include "base/check.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/path_service.h"
#include "base/test/launcher/unit_test_launcher.h"
#include "base/test/test_suite.h"
#include "ui/base/resource/resource_bundle.h"

namespace {

class KoanUnitTestSuite : public base::TestSuite {
 public:
  KoanUnitTestSuite(int argc, char** argv) : base::TestSuite(argc, argv) {}

 protected:
  void Initialize() override {
    base::TestSuite::Initialize();
    // The en-US strings of //components (koan_unittests_pak in BUILD.gn),
    // next to the test binary.
    base::FilePath dir;
    CHECK(base::PathService::Get(base::DIR_ASSETS, &dir));
    ui::ResourceBundle::InitSharedInstanceWithPakPath(
        dir.AppendASCII("koan_unittests_resources.pak"));
  }

  void Shutdown() override {
    ui::ResourceBundle::CleanupSharedInstance();
    base::TestSuite::Shutdown();
  }
};

}  // namespace

int main(int argc, char** argv) {
  KoanUnitTestSuite test_suite(argc, argv);
  return base::LaunchUnitTests(
      argc, argv,
      base::BindOnce(&KoanUnitTestSuite::Run, base::Unretained(&test_suite)));
}
