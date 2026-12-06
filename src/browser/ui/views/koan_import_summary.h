// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_IMPORT_SUMMARY_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_IMPORT_SUMMARY_H_

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/functional/callback_forward.h"

class Profile;

namespace koan {

namespace importer {
struct ExtensionImportResult;
}  // namespace importer

// How an import of extensions went (#645, koan_extension_import.h): how many
// came, which are still to come and which can't
// (importer::ExtensionImportSummary()), as Zen's toast in `profile`'s most
// recently active normal window, long enough to read. Nothing without a
// window, or when nothing was to bring.
void ShowExtensionImportSummary(Profile* profile,
                                const importer::ExtensionImportResult& result);

// While it lives, closes the tabs that extensions an import is installing
// open through their API (tabs.create, windows.create, openOptionsPage...,
// the API call running when the tab is added: CallingExtensionId(),
// koan_container_extensions.h): the welcome, onboarding or "please pay"
// pages an extension opens on a fresh install (#697). The user had set them
// up in the other browser. Not a page an extension opens otherwise
// (window.open), nor any other extension's.
class ExtensionTabCloser {
 public:
  virtual ~ExtensionTabCloser() = default;
  // The names of the extensions whose tabs it closed, each once, in order.
  virtual std::vector<std::string> closed() const = 0;
  // Runs `on_closed` each time it closes one, on a posted task, and only
  // while the closer lives: never once it is destroyed.
  virtual void SetOnClosed(base::RepeatingClosure on_closed) = 0;
};

// One for the extensions `names` (ids, and names for the summary) of
// `profile`: its tabs (and its off-the-record profile's) in any window, the
// ones open and those opened while it lives. A tab of one of Koan's real
// profiles is in a window of the host's (#758, #799).
std::unique_ptr<ExtensionTabCloser> CloseTabsOpenedOnInstall(
    Profile* profile,
    std::map<std::string, std::string> names);
// The same for extensions being installed in several profiles at once (an
// import into Koan's real profiles, #758).
std::unique_ptr<ExtensionTabCloser> CloseTabsOpenedOnInstall(
    base::span<Profile* const> profiles,
    std::map<std::string, std::string> names);

// The summary of an import whose extensions `closer` watched: shown now
// (unless `show_now` is false), naming the tabs it closed; `closer` keeps
// working a while longer, since an extension opens its page once its service
// worker has run, a moment after its install, and the summary is shown again
// when it closes one then.
void ShowExtensionImportSummary(Profile* profile,
                                importer::ExtensionImportResult result,
                                std::unique_ptr<ExtensionTabCloser> closer,
                                bool show_now = true);

// Tests: the text of the last summary shown, or empty.
std::u16string LastExtensionImportSummaryForTesting();

// At a window's start (KoanBrowserViewController::CreateFor()): installs the
// extensions an earlier import of `profile`'s left pending (once per run,
// importer::ResumeExtensionImport()), then shows how that went, if any came
// or were given up.
void ResumePendingExtensionImport(Profile* profile);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_IMPORT_SUMMARY_H_
