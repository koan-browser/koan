// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "build/build_config.h"
#include "chrome/browser/ui/webui/help/version_updater.h"
#include "koan/browser/updates/koan_about_status.h"
#include "koan/browser/updates/koan_update_service.h"

// Settings > About Koan (chrome://settings/help) on the Mac and Linux: a
// front end for Koan's updater (koan_update_service.h). It takes the place
// of Chromium's version_updater_mac.mm, which asks Chromium's updater (not
// in Koan's builds: it always answered "error code 0"), and of
// version_updater_basic.cc (help/BUILD.gn.patch).

namespace koan::updates {
namespace {

class KoanVersionUpdater : public VersionUpdater {
 public:
  KoanVersionUpdater() = default;
  KoanVersionUpdater(const KoanVersionUpdater&) = delete;
  KoanVersionUpdater& operator=(const KoanVersionUpdater&) = delete;
  ~KoanVersionUpdater() override = default;

  // VersionUpdater:
  // The page asks when it opens and when UpgradeDetector says an update is
  // ready. Each time it hears the state now, then every change.
  void CheckForUpdate(StatusCallback status_callback,
                      PromoteCallback promote_callback) override {
    status_callback_ = std::move(status_callback);
    reported_.reset();
    if (!subscription_) {
      subscription_ = AddAboutObserver(base::BindRepeating(
          &KoanVersionUpdater::Report, base::Unretained(this)));
    }
    CheckForAbout();
    Report();
  }
#if BUILDFLAG(IS_MAC)
  // Chromium's system-wide updater: Koan has none (the page shows no
  // promotion: PromoteCallback never runs).
  void PromoteUpdater() override {}
#endif

 private:
  void Report() {
    AboutStatus status = GetAboutStatus(GetAboutState());
    if (!status_callback_ || status == reported_) {
      return;
    }
    reported_ = status;
    status_callback_.Run(status.status, status.progress, /*rollback=*/false,
                         /*powerwash=*/false, status.version,
                         /*update_size=*/0, status.message);
  }

  StatusCallback status_callback_;
  // What the page was last told, so that a progress tick that doesn't move
  // the percentage tells it nothing.
  std::optional<AboutStatus> reported_;
  base::CallbackListSubscription subscription_;
};

}  // namespace

}  // namespace koan::updates

std::unique_ptr<VersionUpdater> VersionUpdater::Create(
    content::WebContents* web_contents) {
  return std::make_unique<koan::updates::KoanVersionUpdater>();
}
