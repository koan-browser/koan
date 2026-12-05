// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/webui/koan_settings_rows.h"

#include <string_view>

#include "build/build_config.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::settings {
namespace {

// Words that only make sense on a Mac: its name, its keys and its apps.
constexpr std::string_view kMacWords[] = {
    "Mac", "macOS", "⌘", "⌥", "Command", "Option", "Finder", "Dock",
};

void ExpectNoMacWords(const char* text, std::string_view where) {
  if (!text) {
    return;
  }
  const std::string_view view(text);
  for (std::string_view word : kMacWords) {
    EXPECT_EQ(view.find(word), std::string_view::npos)
        << where << " says \"" << word << "\": " << view;
  }
}

// Off macOS (#504) no pane, group, row, option or note names the Mac, its
// keys or its settings, whether or not the row is shown on this machine.
TEST(KoanSettingsRowsTest, NoMacWordsOffMac) {
#if BUILDFLAG(IS_MAC)
  GTEST_SKIP() << "The Mac's text may name the Mac";
#else
  for (const Pane& pane : Panes()) {
    ExpectNoMacWords(pane.title, pane.id);
  }
  for (const Group& group : Groups()) {
    ExpectNoMacWords(group.section, group.id);
    ExpectNoMacWords(group.header, group.id);
    ExpectNoMacWords(group.description, group.id);
  }
  for (const Row& row : Rows()) {
    const std::string_view where = row.pref ? row.pref : row.label;
    ExpectNoMacWords(row.label, where);
    ExpectNoMacWords(row.note, where);
    for (const Option& option : row.options) {
      ExpectNoMacWords(option.label, where);
      if (row.option_note) {
        const OptionNote note = row.option_note(option.value);
        ExpectNoMacWords(note.text.c_str(), where);
        ExpectNoMacWords(note.command.c_str(), where);
      }
    }
  }
#endif
}

// A button runs a command and has no pref; every other row has a pref and
// no command. FindRow() never returns a button, and FindButtonRow() finds
// each one (the handler runs only a command some button has).
TEST(KoanSettingsRowsTest, ButtonsHaveACommandAndNoPref) {
  for (const Row& row : Rows()) {
    if (row.control == Control::kButton) {
      EXPECT_EQ(row.pref, nullptr) << row.label;
      EXPECT_NE(row.command, 0) << row.label;
      EXPECT_EQ(FindButtonRow(row.command), &row) << row.label;
    } else {
      ASSERT_NE(row.pref, nullptr) << row.label;
      EXPECT_EQ(row.command, 0) << row.pref;
      EXPECT_NE(FindRow(row.pref), nullptr) << row.pref;
    }
  }
  EXPECT_EQ(FindButtonRow(0), nullptr);
}

}  // namespace
}  // namespace koan::settings
