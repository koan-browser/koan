// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_IMPORT_SUMMARY_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_IMPORT_SUMMARY_H_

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

// At a window's start (KoanBrowserViewController::CreateFor()): installs the
// extensions an earlier import of `profile`'s left pending (once per run,
// importer::ResumeExtensionImport()), then shows how that went, if any came
// or were given up.
void ResumePendingExtensionImport(Profile* profile);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_IMPORT_SUMMARY_H_
