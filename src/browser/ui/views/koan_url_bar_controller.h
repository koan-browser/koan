// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_URL_BAR_CONTROLLER_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_URL_BAR_CONTROLLER_H_

#include <memory>
#include <optional>
#include <string>

#include "base/callback_list.h"
#include "base/containers/flat_map.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/web_modal/web_contents_modal_dialog_manager.h"
#include "ui/events/event_handler.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/native_theme/native_theme.h"
#include "ui/native_theme/native_theme_observer.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_tracker.h"
#include "ui/views/widget/widget_observer.h"

class BrowserView;
class GURL;
class LocationBarView;
enum class OmniboxPopupState;

namespace ui {
class Layer;
}

namespace views {
class View;
}  // namespace views

namespace koan {

class KoanCompactModeController;
class KoanUrlBarBackdrop;
class KoanUrlBarCardDecoration;
class KoanUrlBarCardFill;

// Zen's URL bar for one window. In single toolbar / compact mode the
// omnibox (the real one, lifted out of the hidden toolbar) opens in one of
// two places while it has focus:
//
// - in the pill: over the sidebar's URL pill, as if the pill were edited;
// - floating: Zen's card, centred over the window (min(2/3 of its width,
//   750 DIP) wide, larger font, round corners, Zen's long soft shadow over
//   the page). Clicking outside closes it.
//
// Where it opens follows koan.urlbar.behavior (Zen's zen.urlbar.behavior):
// "normal" edits in the pill; "floating-on-type" (the default) floats when
// the bar is opened with the keyboard (Cmd+L, Cmd+T) and edits in the pill
// after a click on it; "float" floats right away
// (UrlbarInputBase-mjs.patch, #openPopover). Without a pill to edit in
// (compact mode with the sidebar hidden) it floats.
//
// With koan.urlbar.replace_newtab (Zen's zen.urlbar.replace-newtab), Ctrl+T
// and the sidebar's new-tab button open the bar empty instead of a tab;
// opening something from it opens it in a new tab, closing it (Esc, a click
// outside, Ctrl+T again) creates nothing, and an unfinished search comes
// back if the bar opens for a new tab again within Zen's 45 seconds.
//
// In the multiple-toolbars layout the omnibox stays in the toolbar; only the
// new-tab behaviour applies.
class KoanUrlBarController
    : public views::ViewObserver,
      public ui::EventHandler,
      public ui::NativeThemeObserver,
      public web_modal::WebContentsModalDialogManager::Observer,
      public views::WidgetObserver {
 public:
  enum class Placement { kNone, kInPill, kFloating };

  KoanUrlBarController(BrowserView* browser_view,
                       KoanCompactModeController* compact_mode);
  KoanUrlBarController(const KoanUrlBarController&) = delete;
  KoanUrlBarController& operator=(const KoanUrlBarController&) = delete;
  ~KoanUrlBarController() override;

  Placement placement() const { return placement_; }
  // Whether the omnibox is lifted out of the toolbar (in the pill or
  // floating).
  bool is_open() const { return placement_ != Placement::kNone; }
  // Whether the omnibox is open in place of a new tab.
  bool is_new_tab() const { return new_tab_; }

  // Opens the omnibox in place of a new tab (Ctrl+T, the new-tab button);
  // closes it if it is already open for one, like Zen. Returns false if the
  // window should open a tab as usual (replace-newtab off, ...).
  bool OpenForNewTab();
  // Zen's one-tab split (koan_split_view.h): the bar opens as for a new tab
  // (OpenForNewTab()), over the split's empty pane. When that session ends,
  // `on_closed` runs, posted (after what was opened is in the tab strip),
  // with whether a row was taken. Returns false, and drops `on_closed`, if
  // the bar can't open.
  bool OpenForEmptySplit(base::OnceCallback<void(bool picked)> on_closed);
  // New Quick Window (koan_quick_window_controller.h, Arc's empty Little
  // Arc): the bar opens as for a new tab (OpenForNewTab(), whatever
  // replace-newtab says), and what the user opens from it opens in a quick
  // window (TakeQuickWindowPick()); closing it opens nothing. Again while
  // open: closes it. False if the bar can't open here.
  bool OpenForQuickWindow();
  // Whether what the user opens now should open in a quick window; ends that
  // session if so.
  bool TakeQuickWindowPick();
  // Zen's "search tabs" (Shift+Cmd+A): the bar opens with the open tabs as its
  // scope (Chromium's "@tabs"). False if the bar can't open now (the caller
  // falls back to focusing the omnibox).
  bool OpenForTabSearch();
  // ⌘L over a Glance card: opens the omnibox with the Glance page's `url`,
  // selected, to edit in place (Zen: the Glance is the selected tab). What
  // the user opens from it loads in the Glance page
  // (MaybeOpenOmniboxMatchInGlance()). Returns false if the omnibox can't
  // open here (content fullscreen, no location bar).
  bool OpenForGlance(const GURL& url);
  // Whether the omnibox is open over a Glance (OpenForGlance()).
  bool is_glance_edit() const { return glance_edit_; }
  // Whether what the user opens now should load in the Glance page; ends the
  // Glance session if so.
  bool TakeGlanceEdit();

  // Called by KoanBrowserViewController once the window is in its widget.
  // Zen's zen.urlbar.open-on-startup (true): a window that starts on the
  // empty tab (a new window, the first launch; not a session restore) opens
  // the New Tab bar at once. If the window isn't active yet, that is tried
  // again when it first is: on Wayland the bar can't take the focus before
  // (#779).
  void OnAddedToWidget();
  // Closes the omnibox without opening anything: the page (or the Glance
  // page it was opened over) gets focus back.
  void Close();
  // The user is about to edit by clicking the sidebar's URL pill: it edits in
  // the pill, not floating (Zen: a mouse press never floats the bar at once).
  // Any other way in (Cmd+L, Cmd+T) opens the floating card.
  void NoteEditInPill();
  // NoteEditInPill() and focus the omnibox, undone if the focus fails.
  void FocusLocationInPill();
  // Cmd+L (chrome::FocusLocationBar()), before the focus moves: it floats.
  void OnFocusLocationCommand();

  // Called by KoanCompactModeController.
  void OnBrowserViewLayout();
  // The layout mode or the behaviour pref changed.
  void OnModeChanged();
  // Focus moved to `focused_now` (null if focus left the window).
  void OnFocusChanged(views::View* focused_now);
  // Puts the omnibox back into the toolbar (before the top container is
  // re-parented, or the window goes).
  void EndEditing();

  // koan_url_bar.h hooks.
  void OnOmniboxChanged(bool user_input_in_progress);

  // Whether the floating bar is the command-dialog card (in either look): it
  // has a magnifier, a "Search..." placeholder and a divider.
  bool IsCommandCard() const;
  // Whether it is Zen's (not shadcn's) card: 62pt tall.
  bool IsFloatingZenCard() const;
  // Whether it is shadcn's card: Chromium's suggestions frame while it has
  // suggestions, which the card looks like without them.
  bool IsSuggestionsFrameCard() const;
  // Whether the open card is a glass pane (Zen's acrylic-urlbar, see
  // UpdateGlassCard()).
  bool IsGlassCard() const { return glass_card_; }
  // The card's layer while it is open, null otherwise: the one a glass card
  // blurs behind (Layer::SetBackgroundBlur), over a fill of
  // kColorKoanFloatingUrlBarGlass (the layer itself stays at full opacity). It
  // is clipped to the card's rounded corners.
  ui::Layer* card_layer() const;
  // Whether what the user opens now should go to a new tab; ends the new-tab
  // session if so.
  bool TakeNewTabDisposition();

  // The omnibox popup in Zen's card (koan_url_bar.h): whether the popup frame
  // being built leaves its surface to the card (remembered until the popup
  // closes), and the popup's bounds under the card's input row.
  bool OnOmniboxPopupFrameCreated();
  void AdjustOmniboxPopupBounds(int results_height, gfx::Rect& bounds);

  // views::ViewObserver:
  void OnViewVisibilityChanged(views::View* observed_view,
                               views::View* starting_view,
                               bool visible) override;
  void OnViewBoundsChanged(views::View* observed_view) override;
  void OnViewIsDeleting(views::View* observed_view) override;

  // ui::EventHandler (the omnibox's keys while the bar is open):
  void OnKeyEvent(ui::KeyEvent* event) override;

  // ui::NativeThemeObserver (Reduce Transparency changes with the system's
  // settings):
  void OnNativeThemeUpdated(ui::NativeTheme* observed_theme) override;

  // web_modal::WebContentsModalDialogManager::Observer (the active tab's,
  // while the bar is open): a tab-modal dialog (alert(), a sign-in prompt)
  // hides the open bar until it closes, as Zen's popover blocker does
  // (UrlbarInputBase-mjs.patch).
  void OnWillShow() override;

 private:
  // Whether the floating bar can open now: the feature, a normal window with
  // tabs and an omnibox, not in a fullscreen that hides the toolbar's view.
  bool CanOpenBar() const;
  Placement DesiredPlacement() const;
  void SetPlacement(Placement placement);
  bool IsPillAvailable() const;
  std::string Behavior() const;
  LocationBarView* location_bar() const;

  void ApplyCardStyle();
  // The open card's (or the bar's over the pill) corner radius.
  float CardCornerRadius() const;
  // Makes the open card a glass pane or not, live: Zen's acrylic-urlbar (a
  // pref), not with macOS's Reduce Transparency on, in an active window
  // (zen-omnibox.css: `prefers-reduced-transparency`, `:-moz-window-inactive`).
  // It is the window's own state: a translucent fill, the blur behind it, and
  // the views over the fill clear (the location bar, the toolbar and the top
  // container), with no colour provider rebuilt and no other window touched.
  void UpdateGlassCard();
  // Hides the location bar's own icon (its chip, its ink drop) in the floating
  // card, where Koan draws its magnifier instead, or shows it again.
  void SetLocationIconHidden(bool hidden);
  void Layout();
  gfx::Rect CardBounds() const;
  void HideToolbarSiblings();
  // Shows or hides the location bar's page actions for the placement (Zen's
  // URL bar has none).
  void RefreshPageActions();
  // Handles the omnibox's keys (Esc) while the bar is open or open for a new
  // tab.
  void UpdateKeyHandler();
  void UpdatePlacementOnInput();
  // Posted after the omnibox got focus: an invisible focus closes the bar
  // again.
  void CloseIfFocusInvisible();
  // Close(), after a press elsewhere in the window that left the focus in the
  // bar (KoanUrlBarBackdrop).
  void CloseIfStillEditing();
  // Z23: posted when the focus came back with the window, or the popup was
  // rebuilt for the card. Restores on-focus, empty or typed suggestions;
  // `came_back`: with the window, when the page's address, untouched, gets
  // Cmd+L's whole, selected address back too.
  void ReopenSuggestions(bool came_back);
  // Z43: whether the active tab shows a tab-modal dialog; hiding the open bar
  // for it, and showing it again.
  bool IsTabModalDialogActive() const;
  void SetYieldedToDialog(bool yielded);
  void CheckDialogGone();
  // Asks for the open tabs and top sites again, up to `retries_left` times,
  // while the first request found no list (upstream drops it while the page
  // has no entry or the popup is closing); after a new-tab session opened
  // empty, and when the text goes back to empty (OnOmniboxChanged()).
  void ScheduleEmptyListRetry(int retries_left);
  void RetryEmptyList(int retries_left);
  // What OpenOnStartup() did: kCouldNotOpen is tried again on the window's
  // first activation.
  enum class StartupOpen { kNotWanted, kOpened, kCouldNotOpen };
  // `retry`: the first activation's try, after one that couldn't open.
  StartupOpen OpenOnStartup(bool retry);
  // views::WidgetObserver, only until the window's first activation.
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override;
  void OnWidgetDestroying(views::Widget* widget) override;
  void FloatIfOpenInPill();
  // After a pill click: select the whole address (Zen's clickSelectsAll).
  void SelectAllIfUntouched();
  // A popup opened in the pill keeps Chromium's frame: once the bar is Zen's
  // card, closes it and asks for its suggestions again, in the card.
  void RebuildPopupForCard();
  void OnPopupStateChanged(OmniboxPopupState old_state,
                           OmniboxPopupState new_state);
  void EndNewTabSession(bool committed);
  // Zen draws the "+ New Tab" row as selected during a new-tab session.
  void SetNewTabRowSelected(bool selected);
  // OpenForNewTab() past its replace-newtab check.
  bool StartNewTabSession();

  const raw_ptr<BrowserView> browser_view_;
  const raw_ptr<KoanCompactModeController> compact_mode_;
  Placement placement_ = Placement::kNone;
  // Once floating, the bar stays floating until it closes, like Zen's.
  bool floated_ = false;
  bool user_input_in_progress_ = false;
  // The editing started with a click on the pill.
  bool edit_in_pill_ = false;

  bool new_tab_ = false;
  // The new-tab session is New Quick Window's (OpenForQuickWindow()). It
  // outlasts a pick's end of the session (TakeNewTabDisposition()) until
  // TakeQuickWindowPick(), right after it.
  bool quick_window_ = false;
  // Runs when the new-tab session ends, for an empty split's
  // (OpenForEmptySplit()).
  base::OnceCallback<void(bool picked)> new_tab_closed_;
  // Whether the omnibox text was empty at the last change: the empty list is
  // asked for on the change from text to none only.
  bool text_was_empty_ = false;
  bool empty_list_retry_running_ = false;
  // Open over a Glance card (OpenForGlance()).
  bool glance_edit_ = false;
  // Zen's zen.urlbar.wait-to-clear: what was typed into a new-tab bar that
  // closed without opening anything, offered again for a while.
  std::u16string last_search_;
  base::TimeTicks last_search_time_;

  // While open: the toolbar's other views, hidden, and whether each is to be
  // visible afterwards. Entries go when a view is deleted.
  base::flat_map<views::View*, bool> restore_;
  base::ScopedMultiSourceObservation<views::View, views::ViewObserver>
      sibling_observation_{this};
  bool changing_toolbar_visibility_ = false;
  bool laying_out_ = false;
  // See IsGlassCard(); kept in step by UpdateGlassCard(), per window.
  bool glass_card_ = false;
  PrefChangeRegistrar prefs_registrar_;
  base::CallbackListSubscription paint_as_active_subscription_;
  base::ScopedObservation<ui::NativeTheme, ui::NativeThemeObserver>
      theme_observation_{this};
  base::ScopedObservation<views::View, views::ViewObserver>
      top_container_observation_{this};
  base::ScopedObservation<views::View, views::ViewObserver>
      toolbar_observation_{this};

  // The floating card's larger font: the omnibox font from before.
  std::optional<gfx::FontList> omnibox_font_;
  // Behind the floating card: catches clicks outside it and paints Zen's
  // shadow. A child of the top container's parent (the overlay).
  raw_ptr<KoanUrlBarBackdrop> backdrop_ = nullptr;
  // The shadcn card's magnifier and divider, over the toolbar.
  raw_ptr<KoanUrlBarCardDecoration> decoration_ = nullptr;
  // The card colour behind the location bar, in the toolbar.
  raw_ptr<KoanUrlBarCardFill> fill_ = nullptr;
  // The card's size at the last layout (empty while closed).
  gfx::Size card_size_;
  // Zen's card: its input row's height at the last layout, and whether the
  // open omnibox popup is in the card (OnOmniboxPopupFrameCreated()) and how
  // tall its suggestions are; the card is that much taller.
  int input_row_height_ = 0;
  bool popup_in_card_ = false;
  int popup_results_height_ = 0;
  base::CallbackListSubscription popup_state_subscription_;
  // The omnibox, while this handles its keys (Esc).
  views::ViewTracker key_target_;

  // Z43: whether the open bar is hidden for a tab-modal dialog, and the check
  // that shows it again once the dialog is gone (the manager says when one
  // shows, not when it closes).
  bool yielded_to_dialog_ = false;
  base::RepeatingTimer dialog_gone_timer_;
  base::ScopedObservation<web_modal::WebContentsModalDialogManager,
                          web_modal::WebContentsModalDialogManager::Observer>
      dialog_observation_{this};
  // The tab whose dialog manager `dialog_observation_` watches: the manager
  // goes with its WebContents and says nothing, so the observation is dropped
  // when the tab is destroyed (closed while the bar is open, or the window's
  // tabs closing before Koan's teardown).
  class DialogContentsWatch;
  std::unique_ptr<DialogContentsWatch> dialog_watch_;
  // Z23: the focus left with the window while the bar was open (Zen's
  // browser.urlbar.closeOnWindowBlur=false keeps its suggestions too).
  bool left_with_window_ = false;
  // The window wasn't active when it was added to its widget: the startup bar
  // is tried again on its first activation (OnAddedToWidget()).
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      first_activation_observation_{this};

  base::WeakPtrFactory<KoanUrlBarController> weak_factory_{this};
};

// Copies the active tab's URL (or a Markdown link to it) and confirms with
// Zen's toast. Ctrl+Shift+C, Ctrl+Shift+Alt+C and the pill's copy button.
void CopyCurrentUrl(BrowserView* browser_view, bool markdown);

// Copy current URL for the tabs selected in the sidebar: with several
// selected, every selected tab's URL (or Markdown link), one per line in the
// sidebar's order, with a plural toast; otherwise CopyCurrentUrl(). The
// shortcuts and the command palette's "Copy Current URL".
void CopySelectedTabUrls(BrowserView* browser_view, bool markdown);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_URL_BAR_CONTROLLER_H_
