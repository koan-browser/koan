// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_EXTENSIONS_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_EXTENSIONS_H_

#include <memory>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"

class BrowserView;
class BrowserWindowInterface;
class ExtensionKeybindingRegistryViews;
class Profile;

namespace koan {

// A window's extensions follow its active tab's profile (#753, tracker #742,
// .agent/notes/upstream/real-profiles.md). With features::kKoanRealProfiles
// on, a Space's tabs are WebContents of its real profile in the host's
// (Default's) window, and each profile has its own extensions. Upstream's
// extensions UI is the window's profile's, so this, one per window:
//
// - Makes the toolbar's extensions container anew (ToolbarView::
//   ResetExtensionsContainer()) when the active tab's profile changes, over a
//   KoanProfileWindow of that profile (koan_profile_window.h) that the
//   container owns. Its icons, badges, pins (ToolbarActionsModel), the
//   extensions menu (site access) and popups (made in the profile, anchored
//   in this window) are then the profile's, and the URL pill's buttons
//   (KoanSidebarExtensionsView) follow it. A posted task: never inside a
//   popup's own call stack (a link in it may switch the tab).
// - Gives the window a keyboard-shortcut registry of that profile (upstream
//   makes the window's profile's only, BrowserWindowFeatures), while one of
//   its tabs is active; the window's own registry passes the keys on then
//   (IsCommandOffInWindow()). The actions' shortcuts are the container's.
//
// Off, or in an off-the-record window, it does nothing.
class KoanProfileExtensions : public TabStripModelObserver,
                              public ProfileObserver {
 public:
  explicit KoanProfileExtensions(BrowserView* browser_view);
  KoanProfileExtensions(const KoanProfileExtensions&) = delete;
  KoanProfileExtensions& operator=(const KoanProfileExtensions&) = delete;
  ~KoanProfileExtensions() override;

  // The window shows: follows the active tab from now on.
  void OnAddedToWidget();
  void OnBrowserViewDestroying();

  // The profile whose extensions the window shows (its own unless a tab of
  // a real profile is active), and the window the extensions UI is given for
  // it (a KoanProfileWindow, or the window itself).
  Profile* profile() const;
  BrowserWindowInterface* window() const;

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;

  // ProfileObserver (the profile shown):
  void OnProfileWillBeDestroyed(Profile* profile) override;

 private:
  // The profile the active tab is of, if the window can show its
  // extensions; else the window's.
  Profile* ActiveProfile() const;

  void ScheduleUpdate();
  void Update();
  // Shows `profile`'s extensions (the window's own for its profile).
  void ShowProfile(Profile* profile);
  void UpdateCommandsActivation();

  const raw_ptr<BrowserView> browser_view_;
  // The profile shown, and the KoanProfileWindow the container owns for it
  // (null for the window's own profile).
  raw_ptr<Profile> profile_;
  // (The container owns it, and goes in ResetExtensionsContainer() and with
  // the toolbar, before this is set again or read.)
  raw_ptr<BrowserWindowInterface, DisableDanglingPtrDetection> profile_window_;
  // The shortcuts of `profile_`'s extensions, while it isn't the window's.
  std::unique_ptr<ExtensionKeybindingRegistryViews> commands_;
  base::CallbackListSubscription did_become_active_;
  base::CallbackListSubscription did_become_inactive_;
  bool following_ = false;
  bool update_pending_ = false;
  base::ScopedObservation<Profile, ProfileObserver> profile_observation_{this};
  base::WeakPtrFactory<KoanProfileExtensions> weak_factory_{this};
};

// Whether the extensions UI given `window` (a KoanProfileWindow, or a window)
// is another real profile's than `window`'s active tab: for the moment
// between a tab switch and the container following it, its buttons hide
// (HidesExtensionAction() in koan_extensions_hooks.h).
bool ShowsOtherProfile(BrowserWindowInterface* window);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_EXTENSIONS_H_
