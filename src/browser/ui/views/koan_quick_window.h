// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_QUICK_WINDOW_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_QUICK_WINDOW_H_

#include <vector>

class BrowserWindowInterface;
class Profile;
struct NavigateParams;
struct StartupTab;

namespace base {
class CommandLine;
}

namespace koan {

// Hook at the start of StartupBrowserCreatorImpl::OpenTabsInBrowser(), the
// one place links from other apps pass through on every platform: macOS's
// application:openURLs: (and Handoff, and the links held until startup ends)
// through OpenStartupTabsInBrowserWithProfile(), Linux's process singleton
// (a second `koan <url>`, xdg-open) through
// StartupBrowserCreator::ProcessCommandLineAlreadyRunning() ->
// StartupBrowserCreatorImpl::Launch() -> RestoreOrCreateBrowser(). Both mark
// them with ScopedExternalLinks (koan_spaces.h).
//
// With "Links from other apps open in: a quick window"
// (prefs::kExternalLinksOpenIn), each of `tabs` that no Space route takes
// opens in a quick window of its own (Arc's Little Arc, #472;
// koan_quick_window_controller.h) and the others are left in `rest`, for the
// caller to open in `browser` as usual. If `browser` is itself a quick
// window (Linux hands the most recently active window), it becomes the most
// recent normal window, so routed links don't open a new one. Returns false,
// leaving `rest` and `browser` alone, when it changes nothing: then the
// caller goes on as upstream. `command_line` is the launch's (Linux: its XDG
// activation token goes to the quick window).
bool TakeQuickWindowLinks(const std::vector<StartupTab>& tabs,
                          const base::CommandLine& command_line,
                          Profile* profile,
                          BrowserWindowInterface*& browser,
                          std::vector<StartupTab>& rest);

// Hook in Navigate() (browser_navigator.cc), once `params`' window and
// window_action are settled. A background tab that a quick window's page
// opens (Cmd-click, a middle-click) lands in the most recent normal window,
// which upstream shows, and so brings to the front, for a user's click
// (kShowWindow from BrowserWebContentsDelegate::OpenURLFromTab()), covering
// the page being read. When `source` is a quick window, that window is left
// where it is, or shown inactive if Navigate() has just made it. A foreground
// tab still shows its window, as upstream: the user asked to see it.
void MaybeKeepQuickWindowInFront(BrowserWindowInterface* source,
                                 NavigateParams& params);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_QUICK_WINDOW_H_
