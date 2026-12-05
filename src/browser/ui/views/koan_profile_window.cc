// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_profile_window.h"

#include <utility>

#include "base/check.h"
#include "base/containers/flat_set.h"
#include "base/no_destructor.h"

namespace koan {

namespace {

// The live ones, for Unwrap() (UI thread only). Kept as the interface, so
// a lookup never casts a window that isn't one (CFI's derived-cast check).
base::flat_set<const BrowserWindowInterface*>& LiveWindows() {
  static base::NoDestructor<base::flat_set<const BrowserWindowInterface*>>
      windows;
  return *windows;
}

}  // namespace

KoanProfileWindow::KoanProfileWindow(BrowserWindowInterface* window,
                                     Profile* profile)
    : window_(window), profile_(profile) {
  CHECK(window_);
  CHECK(profile_);
  LiveWindows().insert(this);
}

KoanProfileWindow::~KoanProfileWindow() {
  LiveWindows().erase(this);
}

// static
BrowserWindowInterface* KoanProfileWindow::Unwrap(
    BrowserWindowInterface* window) {
  // Only ever made over a real window, so one step.
  if (window && LiveWindows().contains(window)) {
    return static_cast<KoanProfileWindow*>(window)->window();
  }
  return window;
}

content::WebContents* KoanProfileWindow::OpenURL(
    const content::OpenURLParams& params,
    base::OnceCallback<void(content::NavigationHandle&)>
        navigation_handle_callback) {
  return window_->OpenURL(params, std::move(navigation_handle_callback));
}

ui::UnownedUserDataHost& KoanProfileWindow::GetUnownedUserDataHost() {
  return window_->GetUnownedUserDataHost();
}

const ui::UnownedUserDataHost& KoanProfileWindow::GetUnownedUserDataHost()
    const {
  return window_->GetUnownedUserDataHost();
}

ui::BaseWindow* KoanProfileWindow::GetWindow() {
  return window_->GetWindow();
}

const ui::BaseWindow* KoanProfileWindow::GetWindow() const {
  return window_->GetWindow();
}

Profile* KoanProfileWindow::GetProfile() {
  return profile_;
}

const Profile* KoanProfileWindow::GetProfile() const {
  return profile_;
}

const SessionID& KoanProfileWindow::GetSessionID() const {
  return window_->GetSessionID();
}

bool KoanProfileWindow::IsDeleteScheduled() const {
  return window_->IsDeleteScheduled();
}

base::CallbackListSubscription KoanProfileWindow::RegisterBrowserDidClose(
    BrowserDidCloseCallback callback) {
  return window_->RegisterBrowserDidClose(std::move(callback));
}

BrowserWindowInterface::Type KoanProfileWindow::GetType() const {
  return window_->GetType();
}

base::WeakPtr<BrowserWindowInterface> KoanProfileWindow::GetWeakPtr() {
  return weak_factory_.GetWeakPtr();
}

void KoanProfileWindow::OpenGURL(const GURL& gurl,
                                 WindowOpenDisposition disposition) {
  window_->OpenGURL(gurl, disposition);
}

TabStripModel* KoanProfileWindow::GetTabStripModel() {
  return window_->GetTabStripModel();
}

const TabStripModel* KoanProfileWindow::GetTabStripModel() const {
  return window_->GetTabStripModel();
}

bool KoanProfileWindow::IsTabStripVisible() {
  return window_->IsTabStripVisible();
}

base::CallbackListSubscription KoanProfileWindow::RegisterBrowserCloseCancelled(
    BrowserCloseCancelledCallback callback) {
  return window_->RegisterBrowserCloseCancelled(std::move(callback));
}

base::CallbackListSubscription KoanProfileWindow::RegisterActiveTabDidChange(
    ActiveTabChangeCallback callback) {
  return window_->RegisterActiveTabDidChange(std::move(callback));
}

tabs::TabInterface* KoanProfileWindow::GetActiveTabInterface() {
  return window_->GetActiveTabInterface();
}

BrowserWindowFeatures& KoanProfileWindow::GetFeatures() {
  return window_->GetFeatures();
}

const BrowserWindowFeatures& KoanProfileWindow::GetFeatures() const {
  return window_->GetFeatures();
}

web_modal::WebContentsModalDialogHost*
KoanProfileWindow::GetWebContentsModalDialogHostForWindow() {
  return window_->GetWebContentsModalDialogHostForWindow();
}

web_modal::WebContentsModalDialogHost*
KoanProfileWindow::GetWebContentsModalDialogHostForTab(
    tabs::TabInterface* tab_interface) {
  return window_->GetWebContentsModalDialogHostForTab(tab_interface);
}

bool KoanProfileWindow::IsActive() const {
  return window_->IsActive();
}

base::CallbackListSubscription KoanProfileWindow::RegisterDidBecomeActive(
    DidBecomeActiveCallback callback) {
  return window_->RegisterDidBecomeActive(std::move(callback));
}

base::CallbackListSubscription KoanProfileWindow::RegisterDidBecomeInactive(
    DidBecomeInactiveCallback callback) {
  return window_->RegisterDidBecomeInactive(std::move(callback));
}

std::vector<tabs::TabInterface*> KoanProfileWindow::GetAllTabInterfaces() {
  return window_->GetAllTabInterfaces();
}

bool KoanProfileWindow::IsTabModalPopup() const {
  return window_->IsTabModalPopup();
}

void KoanProfileWindow::SetIsTabModalPopup(
    bool is_tab_modal_popup,
    base::PassKey<::internal::ScopedBrowserShower> pass_key) {
  window_->SetIsTabModalPopup(is_tab_modal_popup, pass_key);
}

bool KoanProfileWindow::CreatedBySessionRestore() const {
  return window_->CreatedBySessionRestore();
}

DesktopBrowserWindowCapabilities* KoanProfileWindow::capabilities() {
  return window_->capabilities();
}

const DesktopBrowserWindowCapabilities* KoanProfileWindow::capabilities()
    const {
  return window_->capabilities();
}

}  // namespace koan
