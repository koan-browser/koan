// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/webui/koan_switch_handler.h"

#include <optional>
#include <utility>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/json/values_util.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_ui.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_welcome.h"

namespace koan {

KoanSwitchHandler::KoanSwitchHandler(Profile& profile) : profile_(profile) {}

KoanSwitchHandler::~KoanSwitchHandler() = default;

void KoanSwitchHandler::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "koanGetImportSource",
      base::BindRepeating(&KoanSwitchHandler::HandleGetImportSource,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "koanReplaceData",
      base::BindRepeating(&KoanSwitchHandler::ShowWelcome,
                          base::Unretained(this), KoanWelcomeMode::kReplace));
  web_ui()->RegisterMessageCallback(
      "koanChooseBrowser",
      base::BindRepeating(&KoanSwitchHandler::ShowWelcome,
                          base::Unretained(this),
                          KoanWelcomeMode::kReplaceChoose));
  web_ui()->RegisterMessageCallback(
      "koanRunSetupAgain", base::BindRepeating(&KoanSwitchHandler::ShowWelcome,
                                               base::Unretained(this),
                                               KoanWelcomeMode::kSetupAgain));
}

void KoanSwitchHandler::HandleGetImportSource(const base::ListValue& args) {
  if (args.empty()) {
    return;
  }
  AllowJavascript();
  base::DictValue source =
      profile_->GetPrefs()->GetDict(prefs::kImportSource).Clone();
  const std::optional<base::FilePath> path =
      base::ValueToFilePath(source.Find("path"));
  if (!path || path->empty()) {
    ResolveJavascriptCallback(args[0], base::Value());
    return;
  }
  // Whether its folder is still there, off the UI thread.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&base::PathExists, *path),
      base::BindOnce(&KoanSwitchHandler::ResolveImportSource,
                     weak_factory_.GetWeakPtr(), args[0].Clone(),
                     std::move(source)));
}

void KoanSwitchHandler::ResolveImportSource(base::Value callback_id,
                                            base::DictValue source,
                                            bool found) {
  const std::string* name = source.FindString("name");
  const std::string* profile = source.FindString("profile");
  ResolveJavascriptCallback(
      callback_id,
      base::Value(base::DictValue()
                      .Set("name", name ? *name : std::string())
                      .Set("profile", profile ? *profile : std::string())
                      .Set("found", found)));
}

void KoanSwitchHandler::ShowWelcome(KoanWelcomeMode mode,
                                    const base::ListValue& args) {
  BrowserWindowInterface* browser =
      GlobalBrowserCollection::GetInstance()->FindBrowserWithTab(
          web_ui()->GetWebContents());
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  if (controller && controller->welcome()) {
    controller->welcome()->ShowNow(mode);
  }
}

}  // namespace koan
