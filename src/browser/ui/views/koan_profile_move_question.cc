// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_profile_move_question.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "components/constrained_window/constrained_window_views.h"
#include "components/prefs/pref_service.h"
#include "koan/browser/koan_prefs.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/models/dialog_model_field.h"
#include "ui/views/widget/widget.h"

namespace koan {

DEFINE_ELEMENT_IDENTIFIER_VALUE(kProfileMoveDontAskId);
DEFINE_ELEMENT_IDENTIFIER_VALUE(kProfileMoveOkId);
DEFINE_ELEMENT_IDENTIFIER_VALUE(kProfileMoveCancelId);

namespace {

base::WeakPtr<views::Widget>& OpenQuestion() {
  static base::NoDestructor<base::WeakPtr<views::Widget>> widget;
  return *widget;
}

// OK: "Don't ask again" first, then the answer. The pref service is the
// window's profile's, which outlives the window and so the dialog.
void OnMove(ui::DialogModel* model,
            PrefService* prefs,
            base::OnceCallback<void(bool)> answer) {
  if (model->GetCheckboxByUniqueId(kProfileMoveDontAskId)->is_checked()) {
    prefs->SetBoolean(prefs::kAskBeforeProfileMove, false);
  }
  std::move(answer).Run(true);
}

}  // namespace

void ShowProfileMoveQuestion(gfx::NativeWindow window,
                             PrefService* prefs,
                             const ProfileMoveQuestion& question,
                             base::OnceCallback<void(bool)> answer) {
  // One answer: OK, Cancel or a close.
  auto [move, rest] = base::SplitOnceCallback(std::move(answer));
  auto [cancel, close] = base::SplitOnceCallback(std::move(rest));
  ui::DialogModel::Builder builder;
  ui::DialogModel* model = builder.model();
  builder.SetInternalName(kProfileMoveQuestionName)
      .SetTitle(question.title)
      .AddParagraph(ui::DialogModelLabel(question.text))
      .AddCheckbox(kProfileMoveDontAskId,
                   ui::DialogModelLabel(u"Don’t ask again"))
      .AddOkButton(base::BindOnce(&OnMove, base::Unretained(model),
                                  base::Unretained(prefs), std::move(move)),
                   ui::DialogModel::Button::Params()
                       .SetLabel(question.ok)
                       .SetId(kProfileMoveOkId))
      .AddCancelButton(
          base::BindOnce(std::move(cancel), false),
          ui::DialogModel::Button::Params().SetId(kProfileMoveCancelId))
      .SetCloseActionCallback(base::BindOnce(std::move(close), false));
  views::Widget* widget =
      constrained_window::ShowBrowserModal(builder.Build(), window);
  OpenQuestion() =
      widget ? widget->GetWeakPtr() : base::WeakPtr<views::Widget>();
}

views::Widget* GetProfileMoveQuestion() {
  views::Widget* widget = OpenQuestion().get();
  return widget && !widget->IsClosed() ? widget : nullptr;
}

}  // namespace koan
