// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_COMPONENT_FILTER_H_
#define KOAN_BROWSER_KOAN_COMPONENT_FILTER_H_

#include <memory>
#include <string_view>

namespace component_updater {
class ComponentUpdateService;
}

namespace koan {

// True for a component Koan never downloads: Google's on-device AI model
// manifest, Actor Safety Lists, Amount Extraction regexes, Zxcvbn
// dictionaries, the WASM TTS engine. They feed features Koan doesn't use, and
// each is a download from Google at first start. The rest of the components
// Koan doesn't want are stopped by feature overrides
// (koan_feature_overrides.cc). Decision:
// .agents/notes/decisions/2026-12-06-owner-answers-shell-base.md
bool IsComponentCut(std::string_view app_id);

// Wraps the browser's component updater so that registering a cut component
// fails, as if its installer were never called; everything else goes through
// unchanged. Every registration path (registration.cc, the on-device model
// manifest, lazy model components) goes through g_browser_process's updater,
// which BrowserProcessImpl::component_updater() wraps once.
std::unique_ptr<component_updater::ComponentUpdateService>
FilterComponentUpdates(
    std::unique_ptr<component_updater::ComponentUpdateService> updater);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_COMPONENT_FILTER_H_
