// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_AI_STARTER_PACK_FILTER_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_AI_STARTER_PACK_FILTER_H_

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "components/search_engines/template_url_service.h"
#include "components/search_engines/template_url_service_observer.h"

namespace koan {

// Zen has no Google AI: Chromium's @gemini and @aimode search shortcuts (the
// starter pack) are kept switched off, once the search engines have loaded
// and whenever they change, so Settings > Search engine can't switch them back
// on. (Audit O6, .agent/notes/upstream/omnibox-lockdown.md.) One per window
// for its profile's search engines, and one for each Space's real profile
// its URL bar shows (koan_omnibox_profile.h, #755).
class AiStarterPackFilter : public TemplateURLServiceObserver {
 public:
  explicit AiStarterPackFilter(TemplateURLService* service);
  AiStarterPackFilter(const AiStarterPackFilter&) = delete;
  AiStarterPackFilter& operator=(const AiStarterPackFilter&) = delete;
  ~AiStarterPackFilter() override;

  // TemplateURLServiceObserver (also called once the service has loaded):
  void OnTemplateURLServiceChanged() override;

 private:
  // Not from the notification itself: deactivating a search engine runs the
  // service's own Update(), which notifies and touches other observer lists
  // that forbid re-entrancy (a CHECK failure at startup when done inside the
  // "loaded" notification).
  void ScheduleApply();
  void Apply();

  const raw_ptr<TemplateURLService> service_;
  bool apply_scheduled_ = false;
  base::ScopedObservation<TemplateURLService, TemplateURLServiceObserver>
      observation_{this};
  base::WeakPtrFactory<AiStarterPackFilter> weak_factory_{this};
};

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_AI_STARTER_PACK_FILTER_H_
