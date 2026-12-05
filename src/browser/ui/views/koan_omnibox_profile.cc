// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_omnibox_profile.h"

#include <map>
#include <memory>
#include <utility>

#include "base/memory/raw_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/ui/omnibox/chrome_omnibox_client.h"
#include "chrome/browser/ui/omnibox/omnibox_controller.h"
#include "chrome/browser/ui/omnibox/omnibox_edit_model.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "components/omnibox/browser/autocomplete_classifier.h"
#include "components/omnibox/browser/autocomplete_controller.h"
#include "components/omnibox/browser/autocomplete_controller_config.h"
#include "components/omnibox/browser/autocomplete_controller_emitter.h"
#include "components/omnibox/browser/omnibox_client.h"
#include "koan/browser/ui/views/koan_active_profile.h"
#include "koan/browser/ui/views/koan_ai_starter_pack_filter.h"
#include "ui/base/class_property.h"

namespace koan {

namespace {

// The profile `controller`'s client was made for.
Profile* ClientProfile(OmniboxController* controller) {
  OmniboxClient* client = controller ? controller->client() : nullptr;
  return client && client->IsChromeOmniboxClient()
             ? static_cast<ChromeOmniboxClient*>(client)->profile()
             : nullptr;
}

}  // namespace

// The omnibox clients and autocomplete controllers `bar` made for the other
// profiles it has shown (its own included, while it shows a Space's), kept
// for the next switch: their providers' state stays warm, and a match the
// edit model still holds keeps its provider. Dropped as their profile goes.
class KoanOmniboxProfiles : public ProfileObserver {
 public:
  explicit KoanOmniboxProfiles(LocationBarView* bar) : bar_(bar) {}
  KoanOmniboxProfiles(const KoanOmniboxProfiles&) = delete;
  KoanOmniboxProfiles& operator=(const KoanOmniboxProfiles&) = delete;
  ~KoanOmniboxProfiles() override = default;

  void SetProfile(Profile* profile) {
    OmniboxController* controller = bar_->GetOmniboxController();
    Profile* shown = ClientProfile(controller);
    if (!shown || !profile || profile == shown) {
      return;
    }
    Entry entry;
    if (auto it = kept_.find(profile); it != kept_.end()) {
      entry = std::move(it->second);
      kept_.erase(it);
    } else {
      entry = MakeEntry(profile);
    }
    // What the popup shows is the leaving profile's.
    controller->StopAutocomplete(/*clear_result=*/true);
    controller->SwapClientForKoan(entry.client, entry.autocomplete);
    kept_[shown] = std::move(entry);
  }

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override {
    observations_.RemoveObservation(profile);
    OmniboxController* controller = bar_->GetOmniboxController();
    const bool was_shown = ClientProfile(controller) == profile;
    if (was_shown) {
      SetProfile(bar_->GetProfile());
    }
    // The edit model's match may still be one of the leaving providers'.
    if (controller &&
        (was_shown || !controller->edit_model()->user_input_in_progress())) {
      controller->edit_model()->Revert();
    }
    kept_.erase(profile);
  }

 private:
  struct Entry {
    std::unique_ptr<OmniboxClient> client;
    std::unique_ptr<AutocompleteController> autocomplete;
    std::unique_ptr<AiStarterPackFilter> ai_starter_pack_filter;
  };

  Entry MakeEntry(Profile* profile) {
    Entry entry;
    auto client =
        std::make_unique<ChromeOmniboxClient>(bar_, bar_->browser(), profile);
    // As OmniboxController's own, without the IPH rows: their link opens with
    // NavigateParams(profile) (ChromeOmniboxClient::OpenIphLink()), which
    // would make a window of the Space's profile (#751).
    AutocompleteControllerConfig config{
        .provider_types = AutocompleteClassifier::DefaultOmniboxProviders(),
        .show_iph_matches = false};
    entry.autocomplete = std::make_unique<AutocompleteController>(
        client->CreateAutocompleteProviderClient(), config);
    if (auto* emitter = client->GetAutocompleteControllerEmitter()) {
      entry.autocomplete->AddObserver(emitter);
    }
    if (TemplateURLService* service =
            TemplateURLServiceFactory::GetForProfile(profile);
        service && profile != bar_->GetProfile()) {
      entry.ai_starter_pack_filter =
          std::make_unique<AiStarterPackFilter>(service);
    }
    entry.client = std::move(client);
    if (profile != bar_->GetProfile()) {
      observations_.AddObservation(profile);
    }
    return entry;
  }

  const raw_ptr<LocationBarView> bar_;
  std::map<Profile*, Entry> kept_;
  base::ScopedMultiSourceObservation<Profile, ProfileObserver> observations_{
      this};
};

}  // namespace koan

DEFINE_UI_CLASS_PROPERTY_TYPE(koan::KoanOmniboxProfiles*)

namespace koan {

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(KoanOmniboxProfiles, kKoanOmniboxProfilesKey)

}  // namespace

void SetOmniboxProfile(LocationBarView* bar, Profile* profile) {
  if (!bar || !bar->GetOmniboxController()) {
    return;
  }
  KoanOmniboxProfiles* profiles = bar->GetProperty(kKoanOmniboxProfilesKey);
  if (!profiles) {
    if (profile == ClientProfile(bar->GetOmniboxController())) {
      return;
    }
    profiles = bar->SetProperty(kKoanOmniboxProfilesKey,
                                std::make_unique<KoanOmniboxProfiles>(bar));
  }
  profiles->SetProfile(profile);
}

Profile* OmniboxProfileOf(const OmniboxController* controller,
                          Profile* profile) {
  // The client is the controller's own (OmniboxClient has no const profile).
  Profile* omnibox = ClientProfile(const_cast<OmniboxController*>(controller));
  return omnibox ? omnibox : profile;
}

}  // namespace koan
