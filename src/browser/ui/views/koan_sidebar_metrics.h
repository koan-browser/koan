// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// Contains material ported from Zen Browser, Copyright the Zen Browser
// contributors (https://github.com/zen-browser/desktop), MPL-2.0:
//   Zen's sidebar, toolbar and URL bar stylesheets (sizes and shadows)
//   zen-workspaces.css (the Space header, bottom bar and Create form sizes)
// Koan's changes, Copyright 2026 The Koan Authors, are under the same
// licence.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_SIDEBAR_METRICS_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_SIDEBAR_METRICS_H_

#include "build/build_config.h"
#include "chrome/browser/ui/layout_constants.h"
#include "koan/browser/ui/color/koan_look.h"

// Sizes of Koan's sidebar tab list, URL bar, toasts, media cards, download
// animation and welcome screen, in one place (Zen's today:
// zen-tabs/vertical-tabs.css, zen-omnibox.css, zen-popup.css,
// zen-media-controls.css, zen-download-*-animation.css, zen-welcome.css).
// Colours are in koan/browser/ui/color/koan_color_id.h.
namespace koan {

// Shared with Chromium's tab rows and tiles (Koan sets them in the
// layout_constants.cc hook): the corner radius of rows and tiles, a row's
// height and the inset of everything in the strip from its edges.
inline int SidebarRowCornerRadius() {
  return GetLayoutConstant(LayoutConstant::kVerticalTabCornerRadius);
}
inline int SidebarRowHeight() {
  return GetLayoutConstant(LayoutConstant::kVerticalTabHeight);
}
inline int SidebarStripInset() {
  return GetLayoutConstant(LayoutConstant::kVerticalTabStripHorizontalPadding);
}

// The expanded sidebar's width limits (Zen's --zen-toolbox-min-width and
// zen.view.sidebar-expanded.max-width).
inline constexpr int kSidebarMinWidth = 163;
inline constexpr int kSidebarMaxWidth = 500;

// The gap between a tab's favicon and its title (Zen's
// --tab-icon-end-margin).
inline constexpr int kSidebarTabIconGap = 10;

// A pinned tab away from its pinned URL (zen-tabs/vertical-tabs.css): the
// reset button over its favicon (from the row's edge to past the icon, inset
// from the top and bottom), the slash at the button's end, 8px before the
// label, and the sublabel ("Back to pinned url", Zen's x-small) under the
// label, which moves up to make room.
inline constexpr int kPinnedResetButtonHalfWidth = 14;
inline constexpr int kPinnedResetButtonInset = 4;
inline constexpr int kPinnedResetLabelGap = 8;
inline constexpr float kPinnedSlashWidth = 2.5f;
inline constexpr float kPinnedSlashHeight = 16.f;
inline constexpr float kPinnedSlashRadius = 2.f;
inline constexpr float kPinnedSlashAngle = 15.f;
inline constexpr int kPinnedIconSize = 16;
inline constexpr int kPinnedSublabelFontSize = 10;
inline constexpr int kPinnedSublabelHeight = 12;
inline constexpr int kPinnedSublabelRise = 5;
// A tab's own icon (Change Icon…): an emoji drawn at this size in a favicon.
inline constexpr int kCustomIconFontSize = 13;
// The icon picker: rows of emoji buttons below a field.
inline constexpr int kIconPickerColumns = 8;
inline constexpr int kIconPickerButtonSize = 32;
inline constexpr int kIconPickerSpacing = 8;

// Narrower than this a row is in the collapsed sidebar: icons only.
inline constexpr int kMinExpandedRowWidth = 100;

// The New Tab row: its icon where the tabs have their favicon, the label a
// little left of their titles.
inline constexpr int kNewTabIconSize = 16;
inline constexpr int kNewTabIconX = 8;
inline constexpr int kNewTabLabelX = 28;

// The separator above the tabs: a 1px line inset from both ends, and the
// Clear button at its end (icon, gap, label, padding before it). On macOS
// Zen pads the whole row by 5px on both sides.
inline constexpr int kSeparatorRowHeight = 22;
inline constexpr int kSeparatorInset = 4;
#if BUILDFLAG(IS_MAC)
inline constexpr int kSeparatorRowPadding = 5;
#else
inline constexpr int kSeparatorRowPadding = 0;
#endif
inline constexpr int kClearFontSize = 10;
inline constexpr int kClearIconSize = 10;
inline constexpr int kClearIconGap = 2;
inline constexpr int kClearPadding = 8;
// How far the icon moves down while the button is pressed.
inline constexpr int kClearPressedOffset = 2;

// The sidebar's URL pill (and the URL bar while it edits over the pill): the
// sidebar's --border-radius-medium (14px), like the tab rows and Essentials;
// and the floating URL bar (#urlbar[breakout-extend]).
inline float UrlPillCornerRadius() {
  return static_cast<float>(look::StyleRadius(14, look::Step::kMd));
}
inline float FloatingUrlBarCornerRadius() {
  return static_cast<float>(look::ScaleRadius(15));
}

// The pill (zen-mac-spec.md 2A, 4.1): 36 high and the sidebar's width less 8
// on either side; the site identity button first (Zen's 26px #identity-box,
// a 16px favicon starting 9 into the pill), the host 6 after it in 13.75pt
// (14) medium, then the copy-URL button (on hover) before the end.
inline constexpr int kUrlPillHeight = 36;
inline constexpr int kUrlPillMargin = 8;
inline constexpr int kUrlPillLeadingInset = 4;
inline constexpr int kUrlPillTrailingInset = 5;
inline constexpr int kUrlPillSpacing = 6;
inline constexpr int kUrlPillButtonSize = 26;
inline constexpr int kUrlPillIconSize = 16;
inline constexpr int kUrlPillFontSize = 14;

// Zen's floating URL bar (ZenUIManager.mjs, zen-omnibox.css): min(window
// width / 1.5, 750) wide, centred vertically as if it were at least 333 tall
// (with its results), text 1.15em (1.5em on macOS) and a box-shadow of
// 0 30px 140px -15px.
inline constexpr int kFloatingUrlBarMaxWidth = 750;
inline constexpr int kFloatingUrlBarMinHeight = 333;
// The text beyond macOS is 1.15em: two more than the omnibox's.
inline constexpr int kFloatingUrlBarFontDelta = 2;
inline constexpr int kFloatingUrlBarShadowY = 30;
inline constexpr int kFloatingUrlBarShadowBlur = 140;
inline constexpr int kFloatingUrlBarShadowSpread = -15;
// shadcn's card has the shadow of Chromium's suggestions frame
// (KoanUrlBarController::IsSuggestionsFrameCard()) and text-base (16px).
// The floating bar's magnifier and the pill's on an empty tab: Firefox's
// search-glass.svg as Zen draws it in the identity box, a 16px box with a
// 14px glyph at half opacity (kKoanUrlbarSearchGlassIcon).
inline constexpr int kFloatingUrlBarMagnifierSize = 16;
// Zen's input row on macOS (measured on Zen 1.24b, .agents/notes/
// compare-2026-11-06.md section 4): the magnifier's glyph starts 19pt from the
// card's left edge and the text 52pt from it (19.5pt after the glyph).
inline constexpr int kFloatingUrlBarGlyphInset = 19;
inline constexpr int kFloatingUrlBarTextInset = 52;
// Where kKoanUrlbarSearchGlassIcon's glyph starts in its 16-unit canvas.
inline constexpr float kSearchGlassGlyphStart = 1.f / 16.f;
// The divider under the input stops short of the card's edges (Zen's input row
// padding).
inline constexpr int kFloatingUrlBarDividerInset = 20;
// The glass card's background blur (zen-omnibox.css: blur(40px)) and Zen's
// outline's width (0.5px).
inline constexpr float kFloatingUrlBarBlurRadius = 40;
inline constexpr float kFloatingUrlBarBorderWidth = 0.5f;
// Zen's suggestion rows (zen-omnibox.css, measured on Zen 1.24b): 49pt high,
// the selected one rounded by 8, the text 14pt.
inline constexpr int kOmniboxRowHeight = 49;
inline constexpr float kOmniboxRowCornerRadius = 8;
inline constexpr int kOmniboxRowFontSize = 14;
// The arrow keycap after an open tab's "Switch to Tab" (Zen's
// urlbar-arrow.svg, measured at ~12pt): kKoanUrlbarSwitchTabIcon's 16-unit
// canvas holds a 12-unit keycap.
inline constexpr int kOmniboxActionKeycapSize = 16;
// Zen's input row (--urlbar-container-height) is 62pt.
inline constexpr int kFloatingUrlBarInputHeight = 62;
// The floating bar's text size given the omnibox's own: shadcn's 16, Zen's
// 1.5em of 11pt (16.5pt, so 17) on macOS, two more elsewhere.
inline int FloatingUrlBarFontSize(int base_size) {
#if BUILDFLAG(IS_MAC)
  return look::IsShadcnStyle() ? 16 : 17;
#else
  return look::IsShadcnStyle() ? 16 : base_size + kFloatingUrlBarFontDelta;
#endif
}

// With "normal", the bar edits in place and widens over the page once the
// user types (Zen's #urlbar[open] in the single toolbar: min(90%, 40rem)).
inline constexpr int kUrlBarOpenMaxWidth = 640;

// Folders (zen-folders.css): Zen's 28px folder icon near the row's start,
// the name after it, 14px of indent per level (--zen-folder-indent), and
// the folder search popup: 250px wide, 40px rows (6px radius) in at most
// 263px.
inline constexpr int kFolderIconSize = 28;
inline constexpr int kFolderIconX = 4;
inline constexpr int kFolderLabelX = 36;
inline constexpr int kFolderTrailingPadding = 10;
inline constexpr int kFolderCountGap = 8;
inline constexpr int kFolderIndent = 14;
inline constexpr int kFolderSearchWidth = 250;
inline constexpr int kFolderSearchItemHeight = 40;
inline constexpr int kFolderSearchItemCornerRadius = 6;
inline constexpr int kFolderSearchListMaxHeight = 263;
inline constexpr int kFolderSearchIconSize = 16;
inline constexpr int kFolderSearchIconGap = 8;

// Toasts, at the top right of the window: Zen's 42px with 6px padding
// (48px and 8px on macOS), plus 4px around the text.
#if BUILDFLAG(IS_MAC)
inline constexpr int kToastHeight = 48;
inline constexpr int kToastPadding = 12;
#else
inline constexpr int kToastHeight = 42;
inline constexpr int kToastPadding = 10;
#endif
inline constexpr int kToastGap = 4;
inline int ToastCornerRadius() {
  return look::ScaleRadius(14);
}
inline constexpr int kToastMargin = 8;
inline constexpr int kToastFontSize = 14;
inline constexpr int kToastKeyFontSize = 12;
inline int ToastKeyCornerRadius() {
  return look::ScaleRadius(4);
}
inline constexpr int kToastKeyPaddingVertical = 5;
inline constexpr int kToastKeyPaddingHorizontal = 7;
// The toast's icon button: 28px high with 10px corners, a 14px icon and 8px
// on either side of it.
inline constexpr int kToastButtonHeight = 28;
inline int ToastButtonCornerRadius() {
  return look::ScaleRadius(10);
}
inline constexpr int kToastButtonIconSize = 14;
inline constexpr int kToastButtonPadding = 8;

// Media cards at the bottom of the sidebar (zen-media-controls.css): 14px
// corners (--border-radius-medium in the sidebar; 2px less on macOS) with
// 4px 6px padding and room for a 6px shadow, 26px buttons with 16px icons
// and 5px corners; the playback buttons spread over at most 10em; rows for
// the title (20px) and artist (16px) and for the progress (a 4px bar
// between the times). Behind the front card, two more peek out 8px each.
#if BUILDFLAG(IS_MAC)
inline int MediaCardCornerRadius() {
  return look::ScaleRadius(12);
}
#else
inline int MediaCardCornerRadius() {
  return look::ScaleRadius(14);
}
#endif
inline constexpr int kMediaCardShadowMargin = 3;
inline constexpr int kMediaCardShadowBlur = 6;
inline constexpr int kMediaCardPaddingVertical = 4;
inline constexpr int kMediaCardPaddingHorizontal = 6;
inline constexpr int kMediaButtonSize = 26;
inline constexpr int kMediaIconSize = 16;
inline int MediaButtonCornerRadius() {
  return look::ScaleRadius(5);
}
inline constexpr int kMediaControlsGap = 11;
inline constexpr int kMediaPlaybackMaxWidth = 160;
inline constexpr int kMediaTitleHeight = 20;
inline constexpr int kMediaArtistHeight = 16;
inline constexpr int kMediaInfoGap = 4;
inline constexpr int kMediaProgressRowHeight = 28;
inline constexpr int kMediaProgressBarHeight = 4;
inline constexpr int kMediaProgressMargin = 8;
inline constexpr int kMediaStackPeek = 8;
// Narrower than this the sidebar shows icons only: no media cards.
inline constexpr int kMediaMinSidebarWidth = 150;

// The download animation: a 30px circle with a 2px ring and Zen's big
// shadow (0 3px 8px), the arrow at 70% of the inner circle; the downloads
// tile is 42px with 12px corners and a 24px icon, 24px from the window's
// bottom and sidebar edges (34px at the end of its slide in, 50px outside
// the window before).
inline constexpr int kDownloadArcSize = 30;
inline constexpr int kDownloadArcRing = 2;
inline constexpr int kDownloadArcShadowY = 3;
inline constexpr int kDownloadArcShadowBlur = 8;
inline constexpr int kDownloadTileSize = 42;
inline int DownloadTileCornerRadius() {
  return look::ScaleRadius(12);
}
inline constexpr int kDownloadTileIconSize = 18;
inline constexpr int kDownloadTileShadowBlur = 6;
inline constexpr int kDownloadTileEdge = 24;
inline constexpr int kDownloadTileOvershoot = 34;
inline constexpr int kDownloadTileOutside = -50;
// Room around both for their shadows.
inline constexpr int kDownloadShadowMargin = 10;

// Spaces (zen-workspaces.css). The header above a Space's tabs: Zen's 44px
// indicator with a 16px icon lined up with the favicons, 7px before the
// name, the 26px "..." button, and the hover background inset 4px.
inline constexpr int kSpaceHeaderHeight = 44;
inline constexpr int kSpaceIconSize = 16;
inline constexpr int kSpaceIconGap = 7;
inline constexpr int kSpaceActionsSize = 26;
inline constexpr int kSpaceHeaderBackgroundInset = 4;
// The bottom bar (#zen-sidebar-foot-buttons, zen-mac-spec.md 2A): 32px
// buttons (30px off macOS) with 6px padding around the row and 4px between
// the Library button, the Space switcher and "+". The switcher's buttons
// (#zen-workspaces-button) are 6px rounded, with a 12px emoji (15px on
// macOS) or an 8px dot for a Space with no icon. In the sidebar Zen always
// shows them shrunk to fit (icons-overflow, ZenSpaceManager.mjs
// onWindowResize()): half of 34px (32px off macOS) wide, side by side and
// centred, the current Space's icon and a 4px dot for the others until
// hovered; narrower (at least 10px) when even those don't fit. In a sidebar
// too narrow for a row they are full size, stacked, 3px apart.
#if BUILDFLAG(IS_MAC)
inline constexpr int kSpaceButtonSize = 32;
inline constexpr int kSpaceButtonEmojiSize = 15;
inline constexpr int kSpaceButtonCompactWidth = 17;
#else
inline constexpr int kSpaceButtonSize = 30;
inline constexpr int kSpaceButtonEmojiSize = 12;
inline constexpr int kSpaceButtonCompactWidth = 16;
#endif
inline constexpr int kSpaceButtonGap = 3;
inline int SpaceButtonCornerRadius() {
  return look::ScaleRadius(6);
}
inline constexpr int kSpaceButtonMinWidth = 10;
inline constexpr int kSpaceDotSize = 8;
inline constexpr int kSpaceCollapsedDotSize = 4;
inline constexpr int kSpaceBarPadding = 6;
inline constexpr int kSpaceBarGap = 4;
// The Create-a-Space form: 10px padding, 8px rounded fields 10px apart,
// the 24x22 icon box with 6px corners, buttons 8px apart.
inline constexpr int kSpaceFormPadding = 10;
inline int SpaceFormFieldCornerRadius() {
  return look::StyleRadius(8, look::Step::kMd);
}
inline constexpr int kSpaceFormFieldGap = 10;
inline constexpr int kSpaceFormSectionGap = 32;
inline constexpr int kSpaceFormButtonGap = 8;
inline constexpr int kSpaceFormIconWidth = 24;
inline constexpr int kSpaceFormIconHeight = 22;
inline int SpaceFormIconCornerRadius() {
  return look::ScaleRadius(6);
}
// The emoji picker (#PanelUI-zen-emojis-picker): 250px wide, at most 190px
// of emoji, 22px cells in 28px+ columns 5px apart, 14px emoji, 4px hover
// corners.
inline constexpr int kEmojiPickerWidth = 250;
inline constexpr int kEmojiPickerMaxHeight = 190;
inline constexpr int kEmojiPickerPadding = 10;
inline constexpr int kEmojiPickerGap = 5;
inline constexpr int kEmojiPickerMinColumnWidth = 28;
inline constexpr int kEmojiCellSize = 22;
inline constexpr int kEmojiSize = 14;
inline int EmojiCellCornerRadius() {
  return look::ScaleRadius(4);
}

#if BUILDFLAG(IS_MAC)
// The sidebar's top row on macOS (the traffic lights, the sidebar toggle and
// the navigation buttons) in single toolbar mode: Zen's
// #zen-sidebar-top-buttons is 38 high (--zen-toolbar-height with a single
// toolbar, zen-tabs/vertical-tabs.css) with a 3 margin above and below it,
// and the traffic lights, which AppKit centres in the title bar, are 22 from
// the top (measured, zen-mac-spec.md 2.3): a title bar of 44.
inline constexpr int kMacSidebarTopRowHeight = 44;
#endif

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_SIDEBAR_METRICS_H_
