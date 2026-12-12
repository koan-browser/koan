// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_downloads.h"

#include <optional>
#include <utility>
#include <vector>

#include "base/containers/fixed_flat_map.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "chrome/browser/download/bubble/download_bubble_update_service.h"
#include "chrome/browser/download/bubble/download_bubble_update_service_factory.h"
#include "chrome/browser/download/download_commands.h"
#include "chrome/browser/download/download_item_model.h"
#include "chrome/browser/download/download_ui_model.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/download/download_bubble_info_utils.h"
#include "chrome/browser/ui/download/download_bubble_row_view_info.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/download/download_in_progress_dialog_view.h"  // nogncheck
#include "chrome/grit/generated_resources.h"
#include "components/download/content/public/all_download_item_notifier.h"
#include "components/download/public/common/download_item.h"
#include "components/download/public/common/download_url_parameters.h"
#include "content/public/browser/download_manager.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "ui/base/l10n/l10n_util.h"

namespace koan {

namespace {

using Command = DownloadCommands::Command;

// The commands the shell may ask for, by the names it uses
// (shell/src/downloads/downloads_button.ts). "open" is the row's own click.
constexpr auto kCommands = base::MakeFixedFlatMap<std::string_view, Command>({
    {"cancel", Command::CANCEL},
    {"discard", Command::DISCARD},
    {"keep", Command::KEEP},
    {"open", Command::OPEN_WHEN_COMPLETE},
    {"pause", Command::PAUSE},
    {"resume", Command::RESUME},
    {"retry", Command::RETRY},
    {"show", Command::SHOW_IN_FOLDER},
});

std::optional<std::string_view> CommandName(Command command) {
  for (const auto& [name, value] : kCommands) {
    if (value == command) {
      return name;
    }
  }
  return std::nullopt;
}

// The label of a row's main button, as Chrome's bubble words it
// (DownloadBubbleRowView::AddMainPageButton).
std::u16string MainButtonLabel(Command command) {
  switch (command) {
    case Command::CANCEL:
      return l10n_util::GetStringUTF16(IDS_DOWNLOAD_LINK_CANCEL);
    case Command::DISCARD:
      return l10n_util::GetStringUTF16(IDS_DOWNLOAD_BUBBLE_DELETE);
    case Command::KEEP:
      return l10n_util::GetStringUTF16(IDS_CONFIRM_DOWNLOAD);
    case Command::RESUME:
      return l10n_util::GetStringUTF16(IDS_DOWNLOAD_BUBBLE_RESUME);
    case Command::RETRY:
      return l10n_util::GetStringUTF16(IDS_DOWNLOAD_BUBBLE_RETRY);
    default:
      return std::u16string();
  }
}

const char* StateName(download::DownloadItem::DownloadState state) {
  switch (state) {
    case download::DownloadItem::IN_PROGRESS:
      return "progress";
    case download::DownloadItem::COMPLETE:
      return "complete";
    case download::DownloadItem::CANCELLED:
      return "cancelled";
    case download::DownloadItem::INTERRUPTED:
    case download::DownloadItem::MAX_DOWNLOAD_STATE:
      return "failed";
  }
  return "failed";
}

// Whether the row the bubble would draw for `info` offers `command`. A row's
// click opens a finished download that needs no decision; a download still
// running is never set to open by itself when done (a late Safe Browsing
// verdict would then open a file nobody looked at).
bool Offers(const DownloadBubbleRowViewInfo& info, Command command) {
  DownloadUIModel* model = info.model();
  if (command == Command::OPEN_WHEN_COMPLETE) {
    return model->GetState() == download::DownloadItem::COMPLETE &&
           !info.has_subpage() && info.main_button_enabled() &&
           !model->IsDangerous();
  }
  if (info.primary_button_command() == command) {
    return true;
  }
  for (const DownloadBubbleQuickAction& action : info.quick_actions()) {
    if (action.command == command) {
      return true;
    }
  }
  return false;
}

base::DictValue Row(DownloadBubbleRowViewInfo& info) {
  DownloadUIModel* model = info.model();
  base::ListValue actions;
  for (const DownloadBubbleQuickAction& action : info.quick_actions()) {
    std::optional<std::string_view> name = CommandName(action.command);
    if (!name ||
        (action.command == Command::OPEN_WHEN_COMPLETE &&
         !Offers(info, action.command)) ||
        !DownloadCommands(model->GetWeakPtr())
             .IsCommandEnabled(action.command)) {
      continue;
    }
    actions.Append(base::DictValue()
                       .Set("command", *name)
                       .Set("label", action.hover_text));
  }
  base::Value primary;
  if (std::optional<Command> command = info.primary_button_command()) {
    std::optional<std::string_view> name = CommandName(*command);
    std::u16string label = MainButtonLabel(*command);
    if (name && !label.empty()) {
      primary = base::Value(
          base::DictValue().Set("command", *name).Set("label", label));
    }
  }
  const bool warning =
      info.has_subpage() || model->IsDangerous() || model->IsInsecure();
  return base::DictValue()
      .Set("id", model->GetDownloadItem()->GetGuid())
      .Set("name", model->GetFileNameToReportUser().LossyDisplayName())
      .Set("status", model->GetStatusText())
      .Set("state", StateName(model->GetState()))
      .Set("percent", info.has_progress_bar() && !info.is_progress_bar_looping()
                          ? model->PercentComplete()
                          : -1)
      .Set("progress", info.has_progress_bar())
      .Set("paused", model->IsPaused())
      .Set("warning", warning)
      .Set("review", info.has_subpage())
      .Set("open", Offers(info, Command::OPEN_WHEN_COMPLETE))
      .Set("actions", std::move(actions))
      .Set("primary", std::move(primary));
}

class DownloadsWatcherImpl
    : public DownloadsWatcher,
      public download::AllDownloadItemNotifier::Observer {
 public:
  DownloadsWatcherImpl(Profile* profile,
                       base::RepeatingCallback<void(base::Value)> send)
      : profile_(profile), send_(std::move(send)) {
    if (content::DownloadManager* manager = profile->GetDownloadManager()) {
      notifier_.emplace(manager, this);
    }
    // An Incognito window's list also shows the regular profile's downloads
    // (DownloadBubbleUpdateService::InitializeOriginalNotifier).
    if (profile->IsOffTheRecord()) {
      if (content::DownloadManager* manager =
              profile->GetOriginalProfile()->GetDownloadManager()) {
        original_notifier_.emplace(manager, this);
      }
    }
    Send(/*backfill=*/true);
  }

  // DownloadsWatcher:
  bool RunCommand(std::string_view id, std::string_view name) override {
    auto command = kCommands.find(name);
    download::DownloadItem* item = Find(id);
    if (command == kCommands.end() || !item) {
      return false;
    }
    DownloadBubbleRowViewInfo info(DownloadItemModel::Wrap(item));
    DownloadUIModel* model = info.model();
    if (!Offers(info, command->second)) {
      return false;
    }
    DownloadCommands commands(model->GetWeakPtr());
    switch (command->second) {
      case Command::OPEN_WHEN_COMPLETE:
        model->OpenDownload();
        return true;
      case Command::RETRY:
        Retry(item);
        return true;
      case Command::CANCEL:
        // As the bubble does: a cancelled row has been dealt with.
        model->SetActionedOn(true);
        break;
      default:
        break;
    }
    if (!commands.IsCommandEnabled(command->second)) {
      return false;
    }
    commands.ExecuteCommand(command->second);
    return true;
  }

  // download::AllDownloadItemNotifier::Observer:
  void OnDownloadCreated(content::DownloadManager*,
                         download::DownloadItem*) override {
    Schedule();
  }
  void OnDownloadUpdated(content::DownloadManager*,
                         download::DownloadItem*) override {
    Schedule();
  }
  void OnDownloadRemoved(content::DownloadManager*,
                         download::DownloadItem*) override {
    Schedule();
  }
  void OnManagerGoingDown(content::DownloadManager* manager) override {
    if (notifier_ && notifier_->GetManager() == manager) {
      notifier_.reset();
    }
    if (original_notifier_ && original_notifier_->GetManager() == manager) {
      original_notifier_.reset();
    }
  }

 private:
  download::DownloadItem* Find(std::string_view id) {
    for (auto* notifier :
         {notifier_ ? &*notifier_ : nullptr,
          original_notifier_ ? &*original_notifier_ : nullptr}) {
      if (!notifier || !notifier->GetManager()) {
        continue;
      }
      if (download::DownloadItem* item =
              notifier->GetManager()->GetDownloadByGuid(std::string(id))) {
        return item;
      }
    }
    return nullptr;
  }

  // As the bubble's retry (DownloadBubbleUIController::RetryDownload): the
  // same URL again, as a new download the user asked for.
  void Retry(download::DownloadItem* item) {
    content::DownloadManager* manager = profile_->GetDownloadManager();
    if (!manager) {
      return;
    }
    net::NetworkTrafficAnnotationTag traffic_annotation =
        net::DefineNetworkTrafficAnnotation("koan_download_retry", R"(
          semantics {
            sender: "Koan downloads list"
            description: "Retries a download that failed."
            trigger: "The user presses Retry on a failed download in the "
                     "sidebar's downloads list."
            data: "None"
            destination: WEBSITE
          }
          policy {
            cookies_allowed: YES
            cookies_store: "user"
            setting: "Only triggered by the user."
            policy_exception_justification: "Not implemented."
          })");
    auto params = std::make_unique<download::DownloadUrlParameters>(
        item->GetURL(), traffic_annotation);
    params->set_content_initiated(false);
    params->set_download_source(download::DownloadSource::RETRY_FROM_BUBBLE);
    manager->DownloadUrl(std::move(params));
  }

  // Every observer of the change (the update service among them) has run by
  // the time the posted task does, so the model is current.
  void Schedule() {
    if (scheduled_) {
      return;
    }
    scheduled_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&DownloadsWatcherImpl::Send, weak_factory_.GetWeakPtr(),
                       /*backfill=*/false));
  }

  void Send(bool backfill) {
    scheduled_ = false;
    DownloadBubbleUpdateService* service =
        DownloadBubbleUpdateServiceFactory::GetForProfile(profile_);
    base::ListValue items;
    DownloadDisplay::ProgressInfo progress;
    bool any_warning = false;
    if (service && service->IsInitialized()) {
      std::vector<DownloadUIModel::DownloadUIModelPtr> models;
      service->GetAllModelsToDisplay(models, /*web_app_id=*/nullptr, backfill);
      for (auto& model : models) {
        // Offline items (Android's, not a desktop's) have no DownloadItem.
        if (!model->GetDownloadItem()) {
          continue;
        }
        DownloadBubbleRowViewInfo info(std::move(model));
        base::DictValue row = Row(info);
        // A held-back download waits for the user: the button says so.
        any_warning |=
            *row.FindBool("warning") &&
            info.model()->GetState() == download::DownloadItem::IN_PROGRESS;
        items.Append(std::move(row));
      }
      progress = service->GetProgressInfo(/*web_app_id=*/nullptr);
    }
    base::Value value(base::DictValue()
                          .Set("count", progress.download_count)
                          .Set("percent", progress.progress_percentage)
                          .Set("certain", progress.progress_certain)
                          .Set("warning", any_warning)
                          .Set("items", std::move(items)));
    if (value == last_) {
      return;
    }
    last_ = value.Clone();
    send_.Run(std::move(value));
  }

  const raw_ptr<Profile> profile_;
  base::RepeatingCallback<void(base::Value)> send_;
  std::optional<download::AllDownloadItemNotifier> notifier_;
  std::optional<download::AllDownloadItemNotifier> original_notifier_;
  base::Value last_;
  bool scheduled_ = false;
  base::WeakPtrFactory<DownloadsWatcherImpl> weak_factory_{this};
};

}  // namespace

std::unique_ptr<DownloadsWatcher> WatchDownloads(
    Profile* profile,
    base::RepeatingCallback<void(base::Value)> send) {
  return std::make_unique<DownloadsWatcherImpl>(profile, std::move(send));
}

void ConfirmCloseWithDownloads(BrowserWindowInterface* browser,
                               gfx::NativeWindow parent,
                               int download_count,
                               UnloadController::DownloadCloseType dialog_type,
                               base::OnceCallback<void(bool)> callback) {
  DownloadInProgressDialogView::Show(
      parent, download_count, dialog_type,
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> browser,
             base::OnceCallback<void(bool)> callback, bool exit) {
            std::move(callback).Run(exit);
            if (!exit) {
              return;
            }
            // Once this answer has unwound, nothing holds UnloadController's
            // weak pointers; finish the close the way its own task would.
            base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                FROM_HERE,
                base::BindOnce(
                    [](base::WeakPtr<BrowserWindowInterface> browser) {
                      if (!browser || !browser->GetTabStripModel()->empty()) {
                        return;
                      }
                      UnloadController* unload =
                          UnloadController::From(browser.get());
                      if (unload && !unload->is_delete_scheduled() &&
                          unload->is_attempting_to_close_browser()) {
                        unload->OnWindowClosing();
                      }
                    },
                    browser));
          },
          browser->GetWeakPtr(), std::move(callback)));
}

}  // namespace koan
