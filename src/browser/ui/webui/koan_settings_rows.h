// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_WEBUI_KOAN_SETTINGS_ROWS_H_
#define KOAN_BROWSER_UI_WEBUI_KOAN_SETTINGS_ROWS_H_

#include <string>
#include <string_view>

#include "base/containers/span.h"
#include "base/memory/raw_ptr_exclusion.h"

// What Koan's settings show, as data. The page lays out Zen's
// preferences: panes in the sidebar, each with sections (big headings), each
// with groups (a header, a description and the settings). Every setting is a
// row bound to a pref, a Koan profile pref or one of Chromium's local-state
// prefs; the page applies a change by setting the pref, and features pick it
// up live by observing their prefs.
//
// To add a setting for a feature, add a Row to kRows in
// koan_settings_rows.cc, in its group (add the group if Zen has one that
// isn't here yet). Groups without rows aren't shown. The page can only
// change prefs listed here.
namespace koan::settings {

struct Pane {
  const char* id;
  const char* title;
};

struct Group {
  const char* id;
  // Pane::id.
  const char* pane;
  // The section heading. Consecutive groups with the same section share it.
  const char* section;
  const char* header;
  const char* description;
};

enum class Control {
  // A boolean pref.
  kCheckbox,
  // A labelled drop-down of `options`; boolean, integer or string pref.
  kMenu,
  // A text area with Apply and Remove buttons; a string pref the browser
  // validates (a pasted theme).
  kTextArea,
  // Zen's browser layout cards: one card per option, with a preview.
  kLayoutPicker,
  // A button that runs `command` in the settings page's window; no pref.
  kButton,
};

struct Option {
  // The pref value as text: "true"/"false", a number or the string itself.
  const char* value;
  const char* label;
  // For kLayoutPicker: which preview to draw (see koan_settings.css).
  const char* preview = nullptr;
};

// A note under a kMenu row that depends on the option chosen (Row::
// option_note), e.g. the update channel's.
struct OptionNote {
  std::string text;
  // A command to run in a terminal, shown with a Copy button; may be empty.
  std::string command;
};

struct Row {
  // Group::id.
  const char* group;
  Control control;
  // Null for kButton only.
  const char* pref;
  const char* label;
  // RAW_PTR_EXCLUSION: #global-scope (rows live in a constexpr table).
  RAW_PTR_EXCLUSION base::span<const Option> options = {};
  // A boolean pref (in this table, a profile or a local-state one) that
  // greys this row out while false, like Zen's dependent checkboxes.
  const char* depends_on = nullptr;
  // The look (a koan.look.style value, prefs::kLookStyle) the setting
  // applies to, e.g. Zen's Space themes; greyed out in the other look, and
  // `note` (if any) shows only then. Null: both looks.
  const char* look = nullptr;
  // Whether the setting applies at all, e.g. its feature is on in
  // chrome://flags. Rows that don't apply are hidden. Null: always.
  bool (*is_available)() = nullptr;
  // Indented under the row above, like Zen's sub-options.
  bool indent = false;
  // `pref` is a local-state pref (browser-wide, e.g. one of Chromium's
  // performance settings) rather than a profile pref. `note_pref` is always
  // a profile pref.
  bool local_state = false;
  // A note shown under the row, like Zen's warnings. With `note_pref` (a
  // boolean pref, e.g. one of Chromium's), only while the row's pref and
  // `note_pref` are both true; without, always.
  const char* note = nullptr;
  const char* note_pref = nullptr;
  // For kButton: the IDC_ command it runs (chrome/app/chrome_command_ids.h).
  int command = 0;
  // For kMenu with string options: the note shown under the row while the
  // option of `value` is chosen (none if its text is empty). Null: none.
  OptionNote (*option_note)(std::string_view value) = nullptr;
};

// The shortcut editor's pane; the page fills it from the shortcut table.
inline constexpr char kShortcutsPane[] = "shortcuts";

base::span<const Pane> Panes();
base::span<const Group> Groups();
base::span<const Row> Rows();

// Returns null if `pref` has no row.
const Row* FindRow(std::string_view pref);

// The kButton row that runs `command`, or null.
const Row* FindButtonRow(int command);

}  // namespace koan::settings

#endif  // KOAN_BROWSER_UI_WEBUI_KOAN_SETTINGS_ROWS_H_
