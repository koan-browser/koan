// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_component_filter.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "base/logging.h"
#include "build/branding_buildflags.h"
#include "components/component_updater/component_updater_service.h"
#include "components/update_client/crx_update_item.h"

namespace koan {

namespace {

// CRX ids, from each installer's public key hash (its comment names the id).
constexpr std::string_view kCutComponents[] = {
    // Optimization Guide On Device Models Manifest
    // (chrome/browser/component_updater/
    // optimization_guide_on_device_model_installer.cc). Registered with no
    // feature or pref check.
    "ceofaddefefcbblgcgnibnonglccbfja",
    // Actor Safety Lists (components/component_updater/installer_policies/
    // actor_safety_lists_component_installer.cc), for Chromium's own actor.
    "ninodabcejpeglfjbkhdplaoglpcbffj",
    // Amount Extraction Heuristic Regexes (installer_policies/
    // amount_extraction_heuristic_regexes_component_installer.cc), for
    // Google Pay's buy now pay later.
    "hajigopbbjhghbfimgkfmpenfkclmohk",
    // Zxcvbn Data Dictionaries (zxcvbn_data_component_installer.cc), password
    // strength in the password manager, whose saving is off by default.
    "ojhpjlocmbogdgmfpkhlaaeamibhnphh",
    // WASM TTS Engine (wasm_tts_engine_component_installer.cc), Google voices
    // for reading mode's read aloud.
    "bjbcblmdcnggnibecjikpoljcgkbgphl",
};

class FilteredComponentUpdateService
    : public component_updater::ComponentUpdateService {
 public:
  explicit FilteredComponentUpdateService(
      std::unique_ptr<component_updater::ComponentUpdateService> updater)
      : updater_(std::move(updater)) {}

  void AddObserver(Observer* observer) override {
    updater_->AddObserver(observer);
  }
  void RemoveObserver(Observer* observer) override {
    updater_->RemoveObserver(observer);
  }
  base::Version GetRegisteredVersion(const std::string& app_id) override {
    return updater_->GetRegisteredVersion(app_id);
  }
  base::Version GetMaxPreviousProductVersion(
      const std::string& app_id) override {
    return updater_->GetMaxPreviousProductVersion(app_id);
  }
  bool RegisterComponent(
      const component_updater::ComponentRegistration& component) override {
    if (IsComponentCut(component.app_id)) {
      VLOG(1) << "Koan: not registering component " << component.name;
      return false;
    }
    return updater_->RegisterComponent(component);
  }
  bool UnregisterComponent(const std::string& id) override {
    return updater_->UnregisterComponent(id);
  }
  std::vector<std::string> GetComponentIDs() const override {
    return updater_->GetComponentIDs();
  }
  std::vector<component_updater::ComponentInfo> GetComponents() const override {
    return updater_->GetComponents();
  }
  component_updater::OnDemandUpdater& GetOnDemandUpdater() override {
    return updater_->GetOnDemandUpdater();
  }
  void MaybeThrottle(const std::string& id,
                     base::OnceClosure callback) override {
    updater_->MaybeThrottle(id, std::move(callback));
  }
  bool GetComponentDetails(
      const std::string& id,
      component_updater::CrxUpdateItem* item) const override {
    return updater_->GetComponentDetails(id, item);
  }
  bool Cancel(const std::string& id) override { return updater_->Cancel(id); }
#if BUILDFLAG(CHROME_FOR_TESTING)
  void EnsureRequiredComponentsReady(base::TimeDelta timeout) override {
    updater_->EnsureRequiredComponentsReady(timeout);
  }
#endif
  void Stop() override { updater_->Stop(); }

 private:
  const std::unique_ptr<component_updater::ComponentUpdateService> updater_;
};

}  // namespace

bool IsComponentCut(std::string_view app_id) {
  return std::ranges::contains(kCutComponents, app_id);
}

std::unique_ptr<component_updater::ComponentUpdateService>
FilterComponentUpdates(
    std::unique_ptr<component_updater::ComponentUpdateService> updater) {
  return std::make_unique<FilteredComponentUpdateService>(std::move(updater));
}

}  // namespace koan
