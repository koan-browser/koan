// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_WEBUI_KOAN_SWITCH_HANDLER_H_
#define KOAN_BROWSER_UI_WEBUI_KOAN_SWITCH_HANDLER_H_

#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "koan/browser/ui/webui/koan_welcome_host.h"

class Profile;

namespace koan {

// Settings' "Switch to Koan" block (#655): the browser Koan remembers
// (koan.import.source) and its "Replace with <browser>'s data", "Choose
// another browser…" and "Run setup again", each of which opens the welcome
// over this window (KoanWelcome::ShowNow(), KoanWelcomeMode):
// - koanGetImportSource: {name, profile, found} of the remembered browser,
//   null if none; `found` false once its folder is gone (the block then
//   offers only "Choose another browser…").
// - koanReplaceData, koanChooseBrowser, koanRunSetupAgain.
class KoanSwitchHandler : public content::WebUIMessageHandler {
 public:
  explicit KoanSwitchHandler(Profile& profile);
  KoanSwitchHandler(const KoanSwitchHandler&) = delete;
  KoanSwitchHandler& operator=(const KoanSwitchHandler&) = delete;
  ~KoanSwitchHandler() override;

  // content::WebUIMessageHandler:
  void RegisterMessages() override;

 private:
  void HandleGetImportSource(const base::ListValue& args);
  void ResolveImportSource(base::Value callback_id,
                           base::DictValue source,
                           bool found);
  // Opens the welcome over the window this page is in.
  void ShowWelcome(KoanWelcomeMode mode, const base::ListValue& args);

  const raw_ref<Profile> profile_;
  base::WeakPtrFactory<KoanSwitchHandler> weak_factory_{this};
};

}  // namespace koan

#endif  // KOAN_BROWSER_UI_WEBUI_KOAN_SWITCH_HANDLER_H_
