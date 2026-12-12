// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_COMMAND_RANKING_LOGIC_H_
#define KOAN_BROWSER_KOAN_COMMAND_RANKING_LOGIC_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/values.h"

// How the URL bar learns which commands get used: one score per command,
// -5..+5 (Zen's ZenUBResultsLearner), changed once per bar engagement. Pure
// logic over the profile pref's dictionary {command id: score}; the shell
// orders rows by it (shell/src/omnibox_commands.ts).
// Note: .agents/notes/features/url-bar.md ("Command ranking")
namespace koan::command_ranking {

inline constexpr int kMaxScore = 5;
inline constexpr int kMinScore = -5;
// More entries than commands exist, so only stale ids fall out.
inline constexpr size_t kMaxEntries = 64;
// The most passed-over ids one engagement may name.
inline constexpr size_t kMaxPassedOver = 64;

// A command name as the shell sends it: 1-64 of [a-z0-9-].
bool IsValidId(std::string_view id);

// One engagement with the bar: `used` (the command run, if one was) +1, up
// to kMaxScore; each of `passed_over` (shown and not used) -1, down to
// kMinScore. Scores back at 0 are removed. Past kMaxEntries the lowest
// scores go first. Invalid ids and a `used` also in `passed_over` are
// ignored. Returns whether `ranking` changed.
bool ApplyEngagement(base::DictValue& ranking,
                     std::optional<std::string_view> used,
                     const std::vector<std::string>& passed_over);

}  // namespace koan::command_ranking

#endif  // KOAN_BROWSER_KOAN_COMMAND_RANKING_LOGIC_H_
