// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_WINDOW_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_WINDOW_H_

#include <vector>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/types/pass_key.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"

namespace koan {

// A Koan window as seen from one of the real profiles whose tabs it holds
// (#753, tracker #742, .agent/notes/upstream/real-profiles.md): every call
// goes to `window`, except GetProfile(), which is `profile`. Upstream's
// extensions UI (the toolbar's extensions container, its view models, the
// extensions menu, popups) takes the profile from the window it is given, so
// given this it is the profile's: its ToolbarActionsModel (pins), extensions,
// actions, site access and popups. The window's own state (its tabs, user
// data, features, widget) stays the window's, so ExtensionsContainer::From()
// of the window finds the container made for this.
//
// Only the extensions container (koan_profile_extensions.h) is given one, and
// it owns it. Navigate() takes the window back (UnwrapProfileWindow()), so a
// tab opened from that UI goes where any tab does (#750).
class KoanProfileWindow : public BrowserWindowInterface {
 public:
  KoanProfileWindow(BrowserWindowInterface* window, Profile* profile);
  KoanProfileWindow(const KoanProfileWindow&) = delete;
  KoanProfileWindow& operator=(const KoanProfileWindow&) = delete;
  ~KoanProfileWindow() override;

  // The window `window` stands for: itself, unless it is one of these.
  static BrowserWindowInterface* Unwrap(BrowserWindowInterface* window);

  BrowserWindowInterface* window() const { return window_; }

  // content::PageNavigator:
  content::WebContents* OpenURL(
      const content::OpenURLParams& params,
      base::OnceCallback<void(content::NavigationHandle&)>
          navigation_handle_callback) override;

  // BrowserWindowInterface:
  ui::UnownedUserDataHost& GetUnownedUserDataHost() override;
  const ui::UnownedUserDataHost& GetUnownedUserDataHost() const override;
  ui::BaseWindow* GetWindow() override;
  const ui::BaseWindow* GetWindow() const override;
  Profile* GetProfile() override;
  const Profile* GetProfile() const override;
  const SessionID& GetSessionID() const override;
  bool IsDeleteScheduled() const override;
  base::CallbackListSubscription RegisterBrowserDidClose(
      BrowserDidCloseCallback callback) override;
  Type GetType() const override;
  base::WeakPtr<BrowserWindowInterface> GetWeakPtr() override;
  void OpenGURL(const GURL& gurl, WindowOpenDisposition disposition) override;
  TabStripModel* GetTabStripModel() override;
  const TabStripModel* GetTabStripModel() const override;
  bool IsTabStripVisible() override;
  base::CallbackListSubscription RegisterBrowserCloseCancelled(
      BrowserCloseCancelledCallback callback) override;
  base::CallbackListSubscription RegisterActiveTabDidChange(
      ActiveTabChangeCallback callback) override;
  tabs::TabInterface* GetActiveTabInterface() override;
  BrowserWindowFeatures& GetFeatures() override;
  const BrowserWindowFeatures& GetFeatures() const override;
  web_modal::WebContentsModalDialogHost*
  GetWebContentsModalDialogHostForWindow() override;
  web_modal::WebContentsModalDialogHost* GetWebContentsModalDialogHostForTab(
      tabs::TabInterface* tab_interface) override;
  bool IsActive() const override;
  base::CallbackListSubscription RegisterDidBecomeActive(
      DidBecomeActiveCallback callback) override;
  base::CallbackListSubscription RegisterDidBecomeInactive(
      DidBecomeInactiveCallback callback) override;
  std::vector<tabs::TabInterface*> GetAllTabInterfaces() override;
  bool IsTabModalPopup() const override;
  void SetIsTabModalPopup(
      bool is_tab_modal_popup,
      base::PassKey<::internal::ScopedBrowserShower> pass_key) override;
  bool CreatedBySessionRestore() const override;
  DesktopBrowserWindowCapabilities* capabilities() override;
  const DesktopBrowserWindowCapabilities* capabilities() const override;

 private:
  const raw_ptr<BrowserWindowInterface> window_;
  const raw_ptr<Profile> profile_;
  base::WeakPtrFactory<BrowserWindowInterface> weak_factory_{this};
};

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_WINDOW_H_
