// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_command_ranking_logic.h"

#include <algorithm>

#include "base/strings/string_util.h"

namespace koan::command_ranking {

namespace {

void SetScore(base::DictValue& ranking, std::string_view id, int score) {
  if (score == 0) {
    ranking.Remove(id);
  } else {
    ranking.Set(id, score);
  }
}

int GetScore(const base::DictValue& ranking, std::string_view id) {
  return std::clamp(ranking.FindInt(id).value_or(0), kMinScore, kMaxScore);
}

}  // namespace

bool IsValidId(std::string_view id) {
  return !id.empty() && id.size() <= 64 && std::ranges::all_of(id, [](char c) {
    return base::IsAsciiLower(c) || base::IsAsciiDigit(c) || c == '-';
  });
}

bool ApplyEngagement(base::DictValue& ranking,
                     std::optional<std::string_view> used,
                     const std::vector<std::string>& passed_over) {
  const base::DictValue before = ranking.Clone();
  if (used && !IsValidId(*used)) {
    used.reset();
  }
  if (used) {
    SetScore(ranking, *used, std::min(GetScore(ranking, *used) + 1, kMaxScore));
  }
  std::vector<std::string_view> seen;
  for (const std::string& id : passed_over) {
    if (seen.size() >= kMaxPassedOver) {
      break;
    }
    if (!IsValidId(id) || (used && id == *used) ||
        std::ranges::contains(seen, std::string_view(id))) {
      continue;
    }
    seen.push_back(id);
    SetScore(ranking, id, std::max(GetScore(ranking, id) - 1, kMinScore));
  }
  while (ranking.size() > kMaxEntries) {
    // Lowest score first; ties by id, so the outcome doesn't depend on order.
    auto lowest =
        std::ranges::min_element(ranking, [](const auto& a, const auto& b) {
          const int sa = a.second.GetIfInt().value_or(0);
          const int sb = b.second.GetIfInt().value_or(0);
          return sa != sb ? sa < sb : a.first < b.first;
        });
    ranking.Remove(std::string((*lowest).first));
  }
  return ranking != before;
}

}  // namespace koan::command_ranking
