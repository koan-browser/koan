// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_SETTINGS_WRITER_H_
#define KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_SETTINGS_WRITER_H_

class Profile;

namespace koan::importer {

struct BrowserSettings;

// Starts loading what WriteBrowserSettings() needs that may not be loaded
// yet (the search engines), as the import starts.
void PrepareSettingsImport(Profile* profile);

// On the UI thread: brings another browser's settings (#647,
// koan_chromium_settings_reader.h) into `profile`, through the services its
// own settings pages use:
// - the default search engine: Koan's own of the same prepopulated id or
//   keyword, else a new one, made the user's choice (TemplateURLService);
// - the site exceptions of the types Koan has, as the source's patterns
//   (HostContentSettingsMap); not over one Koan already has for the same
//   patterns;
// - the default zoom, and the zoom of each host Koan has none for (the
//   profile's own storage; HostZoomMap);
// - the downloads folder and "Ask where to save", startup, languages and
//   translate (prefs; not those a policy sets);
// - the addresses, cards and IBANs Koan doesn't have yet
//   (PersonalDataManager).
// Card numbers and IBANs are never logged.
void WriteBrowserSettings(Profile* profile, const BrowserSettings& settings);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_SETTINGS_WRITER_H_
