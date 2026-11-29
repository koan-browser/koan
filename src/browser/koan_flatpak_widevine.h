// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_FLATPAK_WIDEVINE_H_
#define KOAN_BROWSER_KOAN_FLATPAK_WIDEVINE_H_

namespace koan {

// Linux Flatpak (#617): the sandboxed processes see only the folders zypak
// exposes to them, and Flatpak's launcher (cobalt, flatpak/cobalt.ini)
// exposes the default profile's Widevine CDM folder,
// `ZYPAK_EXPOSE_WIDEVINE_PATH`, whatever `--user-data-dir` says. Points it at
// the CDM folder of the profile Koan runs with, the one the zygote loads the
// CDM from before it locks down. Does nothing outside zypak (the variable
// unset). Called by the hook in
// ChromeContentBrowserClient::AppendExtraCommandLineSwitches() for a zygote,
// right before the browser starts it.
void ExposeWidevineCdmToZygote();

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_FLATPAK_WIDEVINE_H_
