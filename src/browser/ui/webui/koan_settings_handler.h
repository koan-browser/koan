// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_WEBUI_KOAN_SETTINGS_HANDLER_H_
#define KOAN_BROWSER_UI_WEBUI_KOAN_SETTINGS_HANDLER_H_

#include <string>
#include <string_view>

#include "base/memory/raw_ref.h"
#include "base/scoped_observation.h"
#include "base/values.h"
#include "components/prefs/pref_change_registrar.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

class PrefService;

namespace koan {

// Backs Koan's panes in chrome://settings (koan_settings_ui.h). Messages from
// the page, prefixed because the page shares one WebUI with Chromium's
// settings handlers (a second handler for a name would be ignored):
//   koanGetSettings()         -> everything the page shows (see Settings())
//   koanSetPref(pref, value)  sets a pref that has a row in koan_settings_rows
//   koanSetShortcut(id, key)  key: {key, modifiers}, or null for "not set"
//   koanResetShortcuts()      back to the defaults
//   koanSetEditing(editing)   suspends the window's shortcuts while a key is
//                             being recorded, so the page sees every key
// and events to it: "koan-pref-changed" (pref, value) and
// "koan-shortcuts-changed" (shortcuts), so the page follows changes made
// elsewhere (e.g. Ctrl+S).
class KoanSettingsHandler : public content::WebUIMessageHandler,
                            public views::WidgetObserver {
 public:
  // `prefs`: the profile's; `local_state`: the browser's, for rows with
  // Row::local_state.
  KoanSettingsHandler(PrefService& prefs, PrefService& local_state);
  KoanSettingsHandler(const KoanSettingsHandler&) = delete;
  KoanSettingsHandler& operator=(const KoanSettingsHandler&) = delete;
  ~KoanSettingsHandler() override;

  // content::WebUIMessageHandler:
  void RegisterMessages() override;
  void OnJavascriptAllowed() override;
  void OnJavascriptDisallowed() override;

  // views::WidgetObserver:
  void OnWidgetDestroying(views::Widget* widget) override;

 private:
  void HandleGetSettings(const base::ListValue& args);
  void HandleSetPref(const base::ListValue& args);
  void HandleRunCommand(const base::ListValue& args);
  void HandleSetShortcut(const base::ListValue& args);
  void HandleResetShortcuts(const base::ListValue& args);
  void HandleSetEditing(const base::ListValue& args);

  // Suspends or resumes the shortcuts of the window showing the page.
  void SuspendShortcuts(bool suspend);

  void OnPrefChanged(const std::string& pref);

  // The pref service that holds `pref`.
  PrefService& PrefsFor(std::string_view pref) const;

  base::DictValue Settings() const;
  base::DictValue Shortcuts() const;

  const raw_ref<PrefService> prefs_;
  const raw_ref<PrefService> local_state_;
  PrefChangeRegistrar pref_change_registrar_;
  PrefChangeRegistrar local_state_change_registrar_;
  // The window whose shortcuts are suspended, if any.
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      suspended_widget_{this};
};

}  // namespace koan

#endif  // KOAN_BROWSER_UI_WEBUI_KOAN_SETTINGS_HANDLER_H_
