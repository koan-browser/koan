// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_COMMAND_RANKING_H_
#define KOAN_BROWSER_KOAN_COMMAND_RANKING_H_

class PrefRegistrySimple;

// The URL bar's learned command ranking (koan_command_ranking_logic.h): a
// profile pref the core owns and the shell reads. Off-the-record profiles
// read the regular profile's through their pref overlay and never write it
// (koan_shell_events.cc).
// Note: .agents/notes/features/url-bar.md ("Command ranking")
namespace koan {

// {command id: score}, -5..+5, no zeros.
inline constexpr char kCommandRankingPref[] = "koan.urlbar.command_ranking";

// Called from the profile's RegisterProfilePrefs(). The header alone is what
// that hook includes; the definition links through
// //chrome/browser/ui/webui_browser:impl.
void RegisterCommandRankingPrefs(PrefRegistrySimple* registry);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_COMMAND_RANKING_H_
