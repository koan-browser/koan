// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_WEBUI_KOAN_WELCOME_HOST_H_
#define KOAN_BROWSER_UI_WEBUI_KOAN_WELCOME_HOST_H_

#include "base/functional/callback.h"
#include "content/public/browser/web_contents_user_data.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"

namespace koan {

// What the welcome is shown for.
enum class KoanWelcomeMode {
  // Chromium's first run: every step.
  kFirstRun,
  // Settings' "Run setup again" (#655): every step, again.
  kSetupAgain,
  // Settings' "Replace with <browser>'s data" or the one-time card (#655):
  // the confirmation for the remembered browser (koan.import.source), then
  // the replace, which restarts Koan.
  kReplace,
  // Settings' "Choose another browser…" (#655): the browsers found, then
  // the confirmation for the one picked.
  kReplaceChoose,
  // After a replace's restart (koan.import.replace_pending): the import from
  // the remembered browser, by itself, then its summary.
  kReplaceImport,
};

// What chrome://koan-welcome asks of the window it is shown over: the
// welcome screen (KoanWelcome) attaches this to the page's WebContents. A
// page opened any other way (typed into a tab) has none: it shows nothing and
// changes nothing (KoanWelcomeHandler).
class KoanWelcomeHost : public content::WebContentsUserData<KoanWelcomeHost> {
 public:
  struct Callbacks {
    Callbacks();
    Callbacks(Callbacks&&);
    Callbacks& operator=(Callbacks&&);
    ~Callbacks();

    // The import step's choice: Chromium's import dialog after the screen
    // (a bookmarks file, or no browser found: it opens once the screen has
    // closed; over it, it would be hidden), or not (a browser imported on
    // the step itself, #648; "Start fresh"), whatever was picked before.
    base::RepeatingCallback<void(bool import)> import;
    // The colours step (Zen's "colors" page): the theme picker's size, empty
    // where it can't open (the shadcn look, Space themes off), and the step
    // is left out; opening it over the page's `anchor` (in the page's
    // coordinates, which are the page's view's), or moving it there; closing
    // it with Zen's fade, which saves the theme to the Space.
    base::RepeatingCallback<gfx::Size()> theme_picker_size;
    base::RepeatingCallback<void(const gfx::Rect& anchor)> show_theme_picker;
    base::RepeatingClosure close_theme_picker;
    // "Start browsing": close the screen.
    base::RepeatingClosure finish;
    // The page has loaded and asked for its data (KoanWelcome gives up on a
    // page that never does).
    base::RepeatingClosure page_ready;
    // A press on the empty space around the card: the window follows the
    // pointer while the button is down. Then, at the first move without it,
    // `window_drag_end` (macOS: AppKit's drag swallowed the page's release).
    base::RepeatingClosure window_drag;
    base::RepeatingClosure window_drag_end;
    // Skip setup, Esc: close the screen, applying nothing more.
    base::RepeatingClosure skip;
    // What the screen is shown for.
    KoanWelcomeMode mode = KoanWelcomeMode::kFirstRun;
  };

  KoanWelcomeHost(const KoanWelcomeHost&) = delete;
  KoanWelcomeHost& operator=(const KoanWelcomeHost&) = delete;
  ~KoanWelcomeHost() override;

  const Callbacks& callbacks() const { return callbacks_; }

 private:
  friend class content::WebContentsUserData<KoanWelcomeHost>;
  KoanWelcomeHost(content::WebContents* contents, Callbacks callbacks);

  Callbacks callbacks_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace koan

#endif  // KOAN_BROWSER_UI_WEBUI_KOAN_WELCOME_HOST_H_
