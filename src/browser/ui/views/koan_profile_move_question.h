// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_MOVE_QUESTION_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_MOVE_QUESTION_H_

#include <string>

#include "base/functional/callback_forward.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/gfx/native_ui_types.h"

class PrefService;

namespace views {
class Widget;
}  // namespace views

namespace koan {

// Arc's ConfirmInterProfileMoveDialog (#756, .agent/notes/upstream/
// profiles-arc.md §1.5): a tab moved into a Space of another profile reopens
// there, so Koan asks first ("… uses a different profile, so you might get
// logged out or lose your progress …"), with Arc's bypass as a "Don't ask
// again" checkbox (prefs::kAskBeforeProfileMove, also in Settings > Tab
// Management > Profiles). KoanWorkspaceController decides when to ask
// (ConfirmMoveToSpace(), ChangeSpaceProfile()).

// The question's widget name, its checkbox and its buttons (for tests and
// UI DevTools).
inline constexpr char kProfileMoveQuestionName[] = "KoanProfileMoveQuestion";
DECLARE_ELEMENT_IDENTIFIER_VALUE(kProfileMoveDontAskId);
DECLARE_ELEMENT_IDENTIFIER_VALUE(kProfileMoveOkId);
DECLARE_ELEMENT_IDENTIFIER_VALUE(kProfileMoveCancelId);

struct ProfileMoveQuestion {
  std::u16string title;
  std::u16string text;
  // The OK button's label ("Move", "Change Profile").
  std::u16string ok;
};

// Shows `question` modal to `window`. `answer` runs once, with true for OK
// and false for Cancel or a close (Esc), and not at all if the window goes
// first. An OK with "Don't ask again" ticked turns prefs::kAskBeforeProfileMove
// off in `prefs` before `answer` runs.
void ShowProfileMoveQuestion(gfx::NativeWindow window,
                             PrefService* prefs,
                             const ProfileMoveQuestion& question,
                             base::OnceCallback<void(bool)> answer);

// The question shown last, while it is open; null otherwise.
views::Widget* GetProfileMoveQuestion();

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_PROFILE_MOVE_QUESTION_H_
