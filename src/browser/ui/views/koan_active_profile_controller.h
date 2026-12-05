// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_ACTIVE_PROFILE_CONTROLLER_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_ACTIVE_PROFILE_CONTROLLER_H_

#include <memory>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_manager_observer.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"

class BrowserView;
class BrowserWindowInterface;
class Profile;

namespace koan {

class KoanProfileWindow;

// Per window, with real profiles on (#755, koan_active_profile.h): keeps the
// window's own UI that shows a profile's data on the profile of its active
// Space (ActiveProfileOf()): the URL bar (koan_omnibox_profile.h), the
// downloads bubble and Zen's download animation, the window's extension
// side-panel entries, the bookmarks bar, the Reading List, bookmarks and
// history side panels (#784), and (through AddProfileChangedCallback()) the
// Library's downloads and history and the bookmarks per Space. It follows a
// tab switch at once, in the same task as
// upstream's own (so nothing is drawn in between), a Space's profile being
// set or loading, and a shown profile going away (back to the window's
// first). The URL bar is checked on every update, also when the profile is
// the same (a location bar made again starts on the window's). Off, or in an
// Incognito window, it is always the window's profile and nothing is touched.
class KoanActiveProfileController : public TabStripModelObserver,
                                    public ProfileObserver,
                                    public ProfileManagerObserver {
 public:
  explicit KoanActiveProfileController(BrowserView* browser_view);
  KoanActiveProfileController(const KoanActiveProfileController&) = delete;
  KoanActiveProfileController& operator=(const KoanActiveProfileController&) =
      delete;
  ~KoanActiveProfileController() override;

  // Called by KoanBrowserViewController.
  void OnAddedToWidget();
  void OnBrowserViewDestroying();

  // The profile the window's UI shows (the window's until it is added to its
  // widget).
  Profile* profile() const { return profile_; }

  // Runs `callback` with the profile once the window's UI shows another.
  base::CallbackListSubscription AddProfileChangedCallback(
      base::RepeatingCallback<void(Profile*)> callback);

  // Follows ActiveProfileOf() now, if it changed.
  void Update();

  // The window as `profile` sees it (koan::ActiveProfileWindowOf()): the
  // window itself for its own profile, else a KoanProfileWindow kept until
  // `profile` is destroyed (so a bookmarks bar or menu made over it never
  // outlives it).
  BrowserWindowInterface* ProfileWindow(Profile* profile);

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override;

  // ProfileManagerObserver (a Space's profile made just now has loaded):
  void OnProfileAdded(Profile* profile) override;

 private:
  void Apply(Profile* profile);
  // The window's Reading List, bookmarks and history (by date, and Journeys,
  // which the app menu's History opens) side panels are made
  // anew for the profile shown: their pages are made in a profile
  // (ActiveProfileOf() in their coordinators), so one that is open is shown
  // again, and the others' cached pages go.
  void ReloadProfileSidePanels();

  const raw_ptr<BrowserView> browser_view_;
  raw_ptr<Profile> profile_;
  bool active_ = false;
  base::CallbackListSubscription spaces_changed_;
  // The profiles shown (and their windows) other than the window's own.
  base::ScopedMultiSourceObservation<Profile, ProfileObserver>
      profile_observations_{this};
  std::vector<std::unique_ptr<KoanProfileWindow>> profile_windows_;
  base::ScopedObservation<ProfileManager, ProfileManagerObserver>
      profile_manager_observation_{this};
  base::RepeatingCallbackList<void(Profile*)> profile_changed_;
  base::WeakPtrFactory<KoanActiveProfileController> weak_factory_{this};
};

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_ACTIVE_PROFILE_CONTROLLER_H_
