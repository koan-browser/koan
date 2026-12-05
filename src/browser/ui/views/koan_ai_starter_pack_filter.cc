// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_ai_starter_pack_filter.h"

#include <vector>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_data.h"
#include "components/search_engines/template_url_starter_pack_data.h"

namespace koan {

AiStarterPackFilter::AiStarterPackFilter(TemplateURLService* service)
    : service_(service) {
  observation_.Observe(service);
  if (service->loaded()) {
    ScheduleApply();
  }
}

AiStarterPackFilter::~AiStarterPackFilter() = default;

void AiStarterPackFilter::OnTemplateURLServiceChanged() {
  ScheduleApply();
}

void AiStarterPackFilter::ScheduleApply() {
  if (apply_scheduled_) {
    return;
  }
  apply_scheduled_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&AiStarterPackFilter::Apply, weak_factory_.GetWeakPtr()));
}

void AiStarterPackFilter::Apply() {
  apply_scheduled_ = false;
  using template_url_starter_pack_data::StarterPackId;
  // Deactivating one notifies the observers again, which schedules another
  // pass; that pass finds nothing left to do.
  std::vector<raw_ptr<TemplateURL>> to_deactivate;
  for (TemplateURL* url : service_->GetTemplateURLs()) {
    const StarterPackId id = url->starter_pack_id();
    if ((id == StarterPackId::kGemini || id == StarterPackId::kAiMode) &&
        url->is_active() != TemplateURLData::ActiveStatus::kFalse) {
      to_deactivate.emplace_back(url);
    }
  }
  for (TemplateURL* url : to_deactivate) {
    service_->SetIsActiveTemplateURL(url, /*is_active=*/false);
  }
}

}  // namespace koan
