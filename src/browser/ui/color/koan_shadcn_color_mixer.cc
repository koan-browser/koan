// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// Contains material ported from Zen Browser, Copyright the Zen Browser
// contributors (https://github.com/zen-browser/desktop), MPL-2.0:
//   Zen's floating URL bar card and suggestion colours (zen-omnibox.css,
//   zen-popup.css) and tab colours (zen-theme.css)
// Koan's changes, Copyright 2026 The Koan Authors, are under the same
// licence.

#include "koan/browser/ui/color/koan_color_mixer.h"

#include <initializer_list>

#include "chrome/browser/ui/color/chrome_color_id.h"
#include "koan/browser/ui/color/koan_color_id.h"
#include "koan/browser/ui/color/koan_look.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/color/color_id.h"
#include "ui/color/color_mixer.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_provider_key.h"
#include "ui/color/color_recipe.h"
#include "ui/color/color_transform.h"
#include "ui/gfx/color_utils.h"

namespace koan {

namespace {

using look::Token;

// The look's tokens for `key`'s mode. In Zen's look, a window whose key
// carries an accent (a Space theme's primary colour, which
// KoanThemeController gives the window; or the user's own Chrome colour)
// takes it as `primary`, as Zen's --zen-primary-color follows the Space.
look::TokenSet TokensFor(const ui::ColorProviderKey& key) {
  look::TokenSet tokens = look::CurrentTokens(
      key.color_mode == ui::ColorProviderKey::ColorMode::kDark);
  if (look::IsShadcnStyle() || !key.user_color ||
      key.user_color_source != ui::ColorProviderKey::UserColorSource::kAccent) {
    return tokens;
  }
  // Zen derives its accent colours from the primary colour (zen-buttons.css).
  const look::ZenAccent zen = look::ComputeZenAccent(
      *key.user_color,
      key.color_mode == ui::ColorProviderKey::ColorMode::kDark);
  for (const Token token : {Token::kPrimary, Token::kSidebarPrimary}) {
    tokens.colors[static_cast<int>(token)] = zen.button_background;
  }
  for (const Token token : {Token::kRing, Token::kSidebarRing}) {
    tokens.colors[static_cast<int>(token)] = zen.text;
  }
  return tokens;
}

// The tokens of one mode, with the few operations the mapping needs. A
// colour here is a token, or a token laid over another (shadcn writes those
// as `bg-accent/50`), so every surface traces back to a design token.
class Tokens {
 public:
  explicit Tokens(const ui::ColorProviderKey& key)
      : tokens_(TokensFor(key)),
        dark_(key.color_mode == ui::ColorProviderKey::ColorMode::kDark) {}

  bool dark() const { return dark_; }
  SkColor operator[](Token token) const { return tokens_[token]; }

  // `token` at `opacity` (0..1), left translucent.
  SkColor Alpha(Token token, float opacity) const {
    return SkColorSetA(tokens_[token], ToAlpha(opacity));
  }
  // `foreground` at `opacity` over `background`, opaque.
  SkColor Over(Token foreground, Token background, float opacity) const {
    return Over(tokens_[foreground], tokens_[background], opacity);
  }
  static SkColor Over(SkColor foreground, SkColor background, float opacity) {
    const float alpha = opacity * SkColorGetA(foreground) / 255.0f;
    return color_utils::AlphaBlend(SkColorSetA(foreground, SK_AlphaOPAQUE),
                                   SkColorSetA(background, SK_AlphaOPAQUE),
                                   alpha);
  }
  // A token that is translucent by design (`border` is white at 10% in dark
  // mode) laid over `background`.
  SkColor Opaque(Token token, Token background) const {
    return Over(tokens_[token], tokens_[background], 1.0f);
  }
  // Text on a destructive fill: shadcn's `text-white`, which in light mode is
  // `primary-foreground` and in dark mode `foreground`.
  SkColor OnDestructive() const {
    return tokens_[dark_ ? Token::kForeground : Token::kPrimaryForeground];
  }
  // shadcn's `bg-input/30` in dark mode and a plain `background` in light
  // mode, the fill of inputs.
  SkColor InputFill(Token background) const {
    // Zen's URL bar colour is a token of its own.
    if (look::CurrentLook().style == look::Style::kZen) {
      return tokens_[Token::kInput];
    }
    return dark_ ? Over(Token::kInput, background, 0.3f)
                 : tokens_[Token::kBackground];
  }

 private:
  static SkAlpha ToAlpha(float opacity) {
    return static_cast<SkAlpha>(opacity * SK_AlphaOPAQUE + 0.5f);
  }

  // A copy: it is small, and the look may change while providers are built.
  const look::TokenSet tokens_;
  bool dark_;
};

}  // namespace

// Chromium's system and core colours from shadcn's tokens, before anything is
// derived from them. See koan_color_mixer.h.
void AddKoanCoreColorMixer(ui::ColorProvider* provider,
                           const ui::ColorProviderKey& key) {
  const Tokens t(key);
  ui::ColorMixer& mixer = provider->AddMixer();

  // --- Core colours (core_default_color_mixer.cc) ---
  // Menus, bubbles and dialogs are popovers.
  mixer[ui::kColorPrimaryBackground] = {t[Token::kPopover]};
  mixer[ui::kColorPrimaryForeground] = {t[Token::kPopoverForeground]};
  mixer[ui::kColorSecondaryForeground] = {t[Token::kMutedForeground]};
  mixer[ui::kColorAccent] = {t[Token::kPrimary]};
  mixer[ui::kColorAccentWithGuaranteedContrastAtopPrimaryBackground] = {
      t[Token::kPrimary]};
  mixer[ui::kColorAlertHighSeverity] = {t[Token::kDestructive]};
  mixer[ui::kColorDisabledForeground] = {
      t.Over(Token::kMutedForeground, Token::kPopover, 0.6f)};
  mixer[ui::kColorEndpointForeground] = {t[Token::kForeground]};
  mixer[ui::kColorEndpointBackground] = {t[Token::kBackground]};
  mixer[ui::kColorItemHighlight] = {t[Token::kRing]};
  mixer[ui::kColorItemSelectionBackground] = {t[Token::kAccent]};
  mixer[ui::kColorMenuSelectionBackground] = {t[Token::kAccent]};
  mixer[ui::kColorMidground] = {t.Opaque(Token::kBorder, Token::kPopover)};
  mixer[ui::kColorSubtleAccent] = {t[Token::kSecondary]};
  mixer[ui::kColorSubtleEmphasisBackground] = {t[Token::kMuted]};
  mixer[ui::kColorTextSelectionBackground] = {t[Token::kPrimary]};
  mixer[ui::kColorTextSelectionForeground] = {t[Token::kPrimaryForeground]};

  // --- Sys tokens (sys_color_mixer.cc) ---
  // Primary: shadcn's `primary`, which is near-white in dark mode.
  mixer[ui::kColorSysPrimary] = {t[Token::kPrimary]};
  mixer[ui::kColorSysOnPrimary] = {t[Token::kPrimaryForeground]};
  mixer[ui::kColorSysPrimaryContainer] = {t[Token::kSecondary]};
  mixer[ui::kColorSysOnPrimaryContainer] = {t[Token::kSecondaryForeground]};
  // shadcn has one neutral accent: secondary and tertiary follow it.
  mixer[ui::kColorSysSecondary] = {t[Token::kMutedForeground]};
  mixer[ui::kColorSysOnSecondary] = {t[Token::kBackground]};
  mixer[ui::kColorSysSecondaryContainer] = {t[Token::kSecondary]};
  mixer[ui::kColorSysOnSecondaryContainer] = {t[Token::kSecondaryForeground]};
  mixer[ui::kColorSysTertiary] = {t[Token::kMutedForeground]};
  mixer[ui::kColorSysOnTertiary] = {t[Token::kBackground]};
  mixer[ui::kColorSysTertiaryContainer] = {t[Token::kSecondary]};
  mixer[ui::kColorSysOnTertiaryContainer] = {t[Token::kSecondaryForeground]};
  mixer[ui::kColorSysError] = {t[Token::kDestructive]};
  mixer[ui::kColorSysOnError] = {t.OnDestructive()};
  mixer[ui::kColorSysErrorContainer] = {
      t.Over(Token::kDestructive, Token::kPopover, 0.2f)};
  mixer[ui::kColorSysOnErrorContainer] = {t[Token::kDestructive]};

  mixer[ui::kColorSysOnSurface] = {t[Token::kForeground]};
  mixer[ui::kColorSysOnSurfaceVariant] = {t[Token::kMutedForeground]};
  mixer[ui::kColorSysOutline] = {t.Opaque(Token::kInput, Token::kBackground)};
  mixer[ui::kColorSysSurfaceVariant] = {t[Token::kMuted]};

  mixer[ui::kColorSysInversePrimary] = {t[Token::kPrimaryForeground]};
  mixer[ui::kColorSysInverseOnSurface] = {t[Token::kBackground]};
  mixer[ui::kColorSysInverseSurface] = {t[Token::kForeground]};
  mixer[ui::kColorSysInverseSurfacePrimary] = {t[Token::kForeground]};

  // Surfaces: the page is `background`, a raised surface `card`, and the
  // steps in between lighten towards `secondary` (shadcn's hover surface).
  mixer[ui::kColorSysSurface] = {t[Token::kBackground]};
  mixer[ui::kColorSysSurface1] = {t[Token::kCard]};
  mixer[ui::kColorSysSurface2] = {
      t.Over(Token::kSecondary, Token::kCard, 0.5f)};
  mixer[ui::kColorSysSurface3] = {t[Token::kSecondary]};
  mixer[ui::kColorSysSurface4] = {
      t.Over(Token::kForeground, Token::kSecondary, 0.04f)};
  mixer[ui::kColorSysSurface5] = {
      t.Over(Token::kForeground, Token::kSecondary, 0.08f)};
  mixer[ui::kColorSysSurfaceContainerLowest] = {t[Token::kBackground]};
  mixer[ui::kColorSysSurfaceContainerLow] = {t[Token::kBackground]};
  mixer[ui::kColorSysSurfaceContainer] = {t[Token::kCard]};
  mixer[ui::kColorSysSurfaceContainerHigh] = {t[Token::kSecondary]};
  mixer[ui::kColorSysSurfaceContainerHighest] = {
      t.Over(Token::kForeground, Token::kSecondary, 0.06f)};

  // Text and icons. Toolbar icons use "secondary" on-surface: a step below
  // `foreground`.
  mixer[ui::kColorSysOnSurfaceSecondary] = {
      t.Over(Token::kForeground, Token::kMutedForeground, 0.65f)};
  mixer[ui::kColorSysOnSurfaceSubtle] = {t[Token::kMutedForeground]};
  mixer[ui::kColorSysOnSurfacePrimary] = {t[Token::kForeground]};
  mixer[ui::kColorSysOnSurfacePrimaryInactive] = {t[Token::kMutedForeground]};

  mixer[ui::kColorSysTonalContainer] = {t[Token::kSecondary]};
  mixer[ui::kColorSysOnTonalContainer] = {t[Token::kSecondaryForeground]};
  mixer[ui::kColorSysBaseTonalContainer] = {t[Token::kMuted]};
  mixer[ui::kColorSysOnBaseTonalContainer] = {t[Token::kForeground]};
  mixer[ui::kColorSysTonalOutline] = {
      t.Opaque(Token::kBorder, Token::kBackground)};
  mixer[ui::kColorSysNeutralOutline] = {
      t.Opaque(Token::kBorder, Token::kBackground)};
  mixer[ui::kColorSysNeutralContainer] = {t[Token::kMuted]};
  mixer[ui::kColorSysDivider] = {
      t.Opaque(Token::kSidebarBorder, Token::kSidebar)};

  // Chrome's surfaces. The frame, toolbar, tab strip and sidebar are one
  // surface, shadcn's `sidebar`; the page floats on it as a `background`
  // card, like the Sidebar component's "inset" variant.
  mixer[ui::kColorSysBase] = {t[Token::kSidebar]};
  mixer[ui::kColorSysBaseContainer] = {t[Token::kCard]};
  mixer[ui::kColorSysBaseContainerElevated] = {t[Token::kPopover]};
  mixer[ui::kColorSysBaseContainerOnSurface] = {t[Token::kCard]};
  mixer[ui::kColorSysSurfaceSection] = {t[Token::kCard]};
  mixer[ui::kColorSysHeader] = {t[Token::kSidebar]};
  mixer[ui::kColorSysHeaderInactive] = {t[Token::kSidebar]};
  mixer[ui::kColorSysHeaderContainer] = {t[Token::kSidebarAccent]};
  mixer[ui::kColorSysHeaderContainerInactive] = {t[Token::kSidebar]};
  mixer[ui::kColorSysOnHeaderDivider] = {
      t.Opaque(Token::kSidebarBorder, Token::kSidebar)};
  mixer[ui::kColorSysOnHeaderDividerInactive] = {
      t.Opaque(Token::kSidebarBorder, Token::kSidebar)};
  mixer[ui::kColorSysOnHeaderPrimary] = {t[Token::kSidebarForeground]};
  mixer[ui::kColorSysOnHeaderPrimaryInactive] = {t[Token::kMutedForeground]};
  // The URL pill and omnibox: shadcn's Input.
  mixer[ui::kColorSysOmniboxContainer] = {t.InputFill(Token::kSidebar)};

  // States are overlays: shadcn hovers with `accent`, a few percent of
  // `foreground`.
  const float hover = t.dark() ? 0.08f : 0.05f;
  mixer[ui::kColorSysStateHoverOnProminent] = {
      t.Alpha(Token::kPrimaryForeground, 0.1f)};
  mixer[ui::kColorSysStateHoverOnSubtle] = {t.Alpha(Token::kForeground, hover)};
  mixer[ui::kColorSysStateRippleNeutralOnProminent] = {
      t.Alpha(Token::kPrimaryForeground, 0.16f)};
  mixer[ui::kColorSysStateRippleNeutralOnSubtle] = {
      t.Alpha(Token::kForeground, 0.12f)};
  mixer[ui::kColorSysStateRipplePrimary] = {t.Alpha(Token::kPrimary, 0.3f)};
  mixer[ui::kColorSysStateFocusRing] = {t[Token::kRing]};
  mixer[ui::kColorSysStateFocusRingInverse] = {t[Token::kRing]};
  mixer[ui::kColorSysStateTextHighlight] = {t[Token::kPrimary]};
  mixer[ui::kColorSysStateOnTextHighlight] = {t[Token::kPrimaryForeground]};
  mixer[ui::kColorSysStateFocusHighlight] = {
      t.Alpha(Token::kForeground, hover)};
  // shadcn disables with `opacity-50`.
  mixer[ui::kColorSysStateDisabled] = {t.Alpha(Token::kForeground, 0.5f)};
  mixer[ui::kColorSysStateDisabledContainer] = {
      t.Alpha(Token::kForeground, 0.1f)};
  mixer[ui::kColorSysStateHoverDimBlendProtection] = {
      t.Alpha(Token::kForeground, 0.1f)};
  mixer[ui::kColorSysStateHoverBrightBlendProtection] = {
      t.Alpha(Token::kForeground, 0.12f)};
  mixer[ui::kColorSysStateInactiveRing] = {t.Alpha(Token::kRing, 0.55f)};
  mixer[ui::kColorSysStateOnHeaderHover] = {t[Token::kSidebarAccentForeground]};
  mixer[ui::kColorSysStateHeaderHover] = {t[Token::kSidebarAccent]};
  mixer[ui::kColorSysStateHeaderHoverInactive] = {
      t.Alpha(Token::kForeground, hover)};
  mixer[ui::kColorSysStateHeaderSelect] = {
      t.Alpha(Token::kSidebarAccent, 0.6f)};
  mixer[ui::kColorSysStateHover] = {t.Alpha(Token::kForeground, hover)};
  mixer[ui::kColorSysStateFocus] = {t.Alpha(Token::kForeground, 0.12f)};
  mixer[ui::kColorSysStatePressed] = {t.Alpha(Token::kForeground, 0.12f)};
}

SkColor FloatingUrlBarCardColor(const ui::ColorProviderKey& key) {
  if (look::IsShadcnStyle()) {
    return Tokens(key)[Token::kPopover];
  }
  // zen-omnibox.css: rgb(24, 24, 24), or white.
  return key.color_mode == ui::ColorProviderKey::ColorMode::kDark
             ? SkColorSetRGB(24, 24, 24)
             : SK_ColorWHITE;
}

SkColor ZenPrimaryColor(const ui::ColorProviderKey& key) {
  // The window's primary colour: its Space theme's, else the default theme's.
  return key.user_color && key.user_color_source ==
                               ui::ColorProviderKey::UserColorSource::kAccent
             ? *key.user_color
             : look::ZenDefaultPrimary(
                   look::CurrentLook().zen_accent,
                   key.color_mode == ui::ColorProviderKey::ColorMode::kDark);
}

void AddZenTabColors(ui::ColorMixer& mixer, const ui::ColorProviderKey& key) {
  const bool dark = key.color_mode == ui::ColorProviderKey::ColorMode::kDark;
  const look::ZenTabColors tabs =
      look::ComputeZenTabColors(ZenPrimaryColor(key), dark);
  mixer[kColorKoanToolboxText] = {tabs.text};
  mixer[kColorToolbarText] = {tabs.text};
  mixer[kColorKoanSidebarTabSelected] = {tabs.selected};
  mixer[kColorKoanSidebarTabHovered] = {tabs.hovered};
  mixer[kColorKoanSidebarRowHovered] = {tabs.hovered};
  mixer[kColorKoanSidebarRowPressed] = {tabs.pressed};
}

void AddZenSuggestionColors(ui::ColorMixer& mixer,
                            const ui::ColorProviderKey& key) {
  const Tokens t(key);
  // The selected (and hovered) suggestion is the accent at 60% over the card,
  // its text white, and a title is white at 70%.
  const SkColor selected =
      Tokens::Over(t[Token::kPrimary], FloatingUrlBarCardColor(key), 0.6f);
  mixer[kColorOmniboxResultsBackgroundSelected] = {selected};
  mixer[kColorOmniboxResultsBackgroundHovered] = {selected};
  mixer[kColorOmniboxResultsTextSelected] = {SK_ColorWHITE};
  mixer[kColorKoanOmniboxRowTitle] = {t.Alpha(Token::kForeground, 0.7f)};
}

// The leaves macOS's native mixers (which run after the early mixer) take
// from the system, and the shadcn-specific shapes of a few Chromium
// surfaces.
void AddShadcnChromiumColors(ui::ColorMixer& mixer,
                             const ui::ColorProviderKey& key) {
  const Tokens t(key);

  // Selection and focus: shadcn's (`selection:bg-primary`), not the system
  // accent colour.
  mixer[ui::kColorTextSelectionBackground] = {t[Token::kPrimary]};
  mixer[ui::kColorTextSelectionForeground] = {t[Token::kPrimaryForeground]};
  // The Material mixer derives these from its own tonal selection colour.
  for (ui::ColorId id : std::initializer_list<ui::ColorId>{
           ui::kColorTextfieldSelectionBackground,
           ui::kColorLabelSelectionBackground,
           kColorOmniboxSelectionBackground}) {
    mixer[id] = {t[Token::kPrimary]};
  }
  for (ui::ColorId id : std::initializer_list<ui::ColorId>{
           ui::kColorTextfieldSelectionForeground,
           ui::kColorLabelSelectionForeground,
           kColorOmniboxSelectionForeground}) {
    mixer[id] = {t[Token::kPrimaryForeground]};
  }
  mixer[ui::kColorSysStateFocusRing] = {t[Token::kRing]};
  mixer[ui::kColorSysStateTextHighlight] = {t[Token::kPrimary]};
  mixer[ui::kColorSysStateOnTextHighlight] = {t[Token::kPrimaryForeground]};

  // Dialogs are `bg-background` with a border (menus and dropdowns, which
  // the early mixer already made popovers, are `bg-popover`).
  mixer[ui::kColorDialogBackground] = {t[Token::kBackground]};

  // Menus: a popover with a `border` outline.
  mixer[ui::kColorMenuBorder] = {t.Opaque(Token::kBorder, Token::kPopover)};
  mixer[ui::kColorMenuItemForeground] = {t[Token::kPopoverForeground]};
  mixer[ui::kColorMenuItemForegroundDisabled] = {
      t.Over(Token::kPopoverForeground, Token::kPopover, 0.5f)};
  mixer[ui::kColorMenuSeparator] = {t.Opaque(Token::kBorder, Token::kPopover)};
  mixer[ui::kColorBubbleBorder] = {t.Opaque(Token::kBorder, Token::kPopover)};

  // Tooltips are shadcn's: `bg-primary text-primary-foreground` (Zen's are
  // panels).
  const bool zen = look::CurrentLook().style == look::Style::kZen;
  mixer[ui::kColorTooltipBackground] = {
      t[zen ? Token::kPopover : Token::kPrimary]};
  mixer[ui::kColorTooltipForeground] = {
      t[zen ? Token::kPopoverForeground : Token::kPrimaryForeground]};

  // The omnibox suggestions and the find bar float: popovers (not the
  // sidebar's colour, which differs from `popover` in light mode), with
  // shadcn's `accent` for the hovered or selected row.
  // The suggestions are part of the floating card.
  const SkColor card = FloatingUrlBarCardColor(key);
  mixer[kColorOmniboxResultsBackground] = {card};
  mixer[kColorOmniboxResultsBackgroundHovered] = {t[Token::kAccent]};
  mixer[kColorOmniboxResultsBackgroundSelected] = {t[Token::kAccent]};
  // A suggestion reads "title — url": the url is the muted colour, not the
  // accent Chromium makes links.
  mixer[kColorOmniboxResultsUrl] = {t[Token::kMutedForeground]};
  mixer[kColorOmniboxResultsUrlSelected] = {t[Token::kMutedForeground]};
  mixer[kColorOmniboxResultsTextSelected] = {t[Token::kForeground]};
  mixer[kColorFindBarBackground] = {t[Token::kPopover]};
  // The new tab page (the empty tab's page) is a `card` on the window's
  // `sidebar`, as Zen's empty tab is its content card (zen-browser-
  // container.css: light-dark(white, rgb(32 32 32)) over the window): in the
  // dark looks `background` is the sidebar's colour, and the empty tab read
  // as a black void with nothing in it.
  mixer[kColorNewTabPageBackground] = {t[Token::kCard]};
  // The URL bar's card: Koan's floating-card colour, hovered or not.
  mixer[kColorLocationBarBackground] = {card};
  mixer[kColorLocationBarBackgroundHovered] = {card};
  // The URL pill and omnibox have Input's `border-input`.
  mixer[kColorLocationBarBorder] = {t.Opaque(Token::kInput, Token::kSidebar)};

  // Focus borders use the ring.
  mixer[ui::kColorFocusableBorderFocused] = {t[Token::kRing]};
}

// Koan's own views (koan_color_id.h) from the tokens.
void AddShadcnKoanColors(ui::ColorMixer& mixer,
                         const ui::ColorProviderKey& key) {
  const Tokens t(key);

  // The sidebar is shadcn's Sidebar: tab rows are `sidebar-accent` items.
  mixer[kColorKoanToolboxText] = {t[Token::kSidebarForeground]};
  mixer[kColorKoanSidebarTabSelected] = {t[Token::kSidebarAccent]};
  mixer[kColorKoanSidebarTabHovered] = {
      t.Over(Token::kSidebarAccent, Token::kSidebar, 0.6f)};
  mixer[kColorKoanSidebarRowHovered] = {t[Token::kSidebarAccent]};
  mixer[kColorKoanSidebarRowPressed] = {
      t.Over(Token::kSidebarForeground, Token::kSidebarAccent, 0.1f)};
  mixer[kColorKoanSidebarNewTabForeground] = {t[Token::kSidebarForeground]};
  mixer[kColorKoanSidebarSeparator] = {t[Token::kSidebarBorder]};
  mixer[kColorKoanSidebarClearForeground] = {t[Token::kMutedForeground]};
  mixer[kColorKoanSidebarClearForegroundHovered] = {
      t[Token::kSidebarForeground]};

  mixer[kColorKoanPinnedTabSlash] = {t[Token::kMutedForeground]};
  mixer[kColorKoanPinnedTabResetHovered] = {t[Token::kSidebarAccent]};
  mixer[kColorKoanPinnedTabResetPressed] = {
      t.Over(Token::kSidebarForeground, Token::kSidebarAccent, 0.1f)};
  mixer[kColorKoanPinnedTabSublabel] = {t[Token::kMutedForeground]};

  // Essentials tiles: cards on the sidebar.
  mixer[kColorKoanEssentialsTile] = {t[Token::kSidebarAccent]};
  mixer[kColorKoanEssentialsTileHovered] = {
      t.Over(Token::kSidebarForeground, Token::kSidebarAccent, 0.08f)};
  mixer[kColorKoanEssentialsTileSelected] = {
      t.Over(Token::kSidebarForeground, Token::kSidebarAccent, 0.16f)};
  // The audio badge on a tile: a round `sidebar` chip ringed with
  // `sidebar-border`, the selected tile's colour on the selected tile, and
  // like the tiles a shade of `sidebar-foreground` while hovered or pressed.
  mixer[kColorKoanEssentialsAudioBadge] = {t[Token::kSidebar]};
  mixer[kColorKoanEssentialsAudioBadgeSelected] = {
      kColorKoanEssentialsTileSelected};
  mixer[kColorKoanEssentialsAudioBadgeHovered] = {
      t.Alpha(Token::kSidebarForeground, 0.08f)};
  mixer[kColorKoanEssentialsAudioBadgePressed] = {
      t.Alpha(Token::kSidebarForeground, 0.16f)};
  mixer[kColorKoanEssentialsAudioBadgeForeground] = {
      t[Token::kSidebarForeground]};
  mixer[kColorKoanEssentialsAudioBadgeBorder] = {t[Token::kSidebarBorder]};

  // The Essentials promo: a sidebar accent drop zone with a primary ring.
  mixer[kColorKoanEssentialsPromo] = {t[Token::kSidebarAccent]};
  mixer[kColorKoanEssentialsPromoDragOver] = {t[Token::kSidebarAccent]};
  mixer[kColorKoanEssentialsPromoBorder] = {t[Token::kPrimary]};
  mixer[kColorKoanEssentialsPromoForeground] = {t[Token::kSidebarForeground]};
  mixer[kColorKoanEssentialsPromoShadow] = {SK_ColorTRANSPARENT};
  // A drop indicator is the ring colour.
  mixer[kColorKoanTabDropIndicator] = {t[Token::kRing]};
  // A tab drag: the row a drop goes into lights as a hovered row; the drag
  // image is the selected row, opaque on the sidebar; its count a
  // destructive badge.
  mixer[kColorKoanTabDragOverBackground] = {t[Token::kSidebarAccent]};
  mixer[kColorKoanTabDragImage] = {
      t.Opaque(Token::kSidebarAccent, Token::kSidebar)};
  mixer[kColorKoanTabDragImageForeground] = {t[Token::kSidebarForeground]};
  mixer[kColorKoanTabDragCount] = {t[Token::kDestructive]};
  mixer[kColorKoanTabDragCountForeground] = {t.OnDestructive()};
  // Split by drag: the fake tab and pane in the sidebar's primary colour, the
  // card a popover.
  mixer[kColorKoanSplitFakeTab] = {t.Alpha(Token::kSidebarPrimary, 0.6f)};
  mixer[kColorKoanTabDragCard] = {t[Token::kPopover]};
  mixer[kColorKoanTabDragCardForeground] = {t[Token::kPopoverForeground]};
  mixer[kColorKoanSplitFakePane] = {t.Alpha(Token::kSidebarPrimary, 0.1f)};
  mixer[kColorKoanSplitFakePaneBorder] = {t[Token::kSidebarPrimary]};

  // The URL pill is an Input; the floating bar a popover, with or without
  // suggestions shaped and shadowed as Chromium's suggestions frame
  // (KoanUrlBarController::IsSuggestionsFrameCard()), and no focus ring.
  mixer[kColorKoanUrlPill] = {t.InputFill(Token::kSidebar)};
  mixer[kColorKoanUrlPillHovered] = {t[Token::kSidebarAccent]};
  mixer[kColorKoanUrlPillForeground] = {t[Token::kSidebarForeground]};
  mixer[kColorKoanFloatingUrlBarBackground] = {FloatingUrlBarCardColor(key)};
  mixer[kColorKoanOmniboxRowTitle] = {t[Token::kForeground]};
  mixer[kColorKoanFloatingUrlBarFocusRing] = {SK_ColorTRANSPARENT};
  mixer[kColorKoanFloatingUrlBarPlaceholder] = {t[Token::kMutedForeground]};
  mixer[kColorKoanFloatingUrlBarGlass] = {t.Alpha(Token::kPopover, 0.9f)};

  // Toasts are Sonner's: a popover with a border.
  mixer[kColorKoanToastBackgroundTop] = {t[Token::kPopover]};
  mixer[kColorKoanToastBackgroundBottom] = {t[Token::kPopover]};
  mixer[kColorKoanToastForeground] = {t[Token::kPopoverForeground]};
  mixer[kColorKoanToastKeyBackground] = {t[Token::kMuted]};
  mixer[kColorKoanToastButton] = {t[Token::kSecondary]};
  mixer[kColorKoanToastButtonIcon] = {t[Token::kSecondaryForeground]};
  // The status bubble is a popover pill with a border, like a toast.
  for (ui::ColorId id : std::initializer_list<ui::ColorId>{
           kColorStatusBubbleBackgroundFrameActive,
           kColorStatusBubbleBackgroundFrameInactive}) {
    mixer[id] = {t[Token::kPopover]};
  }
  for (ui::ColorId id : std::initializer_list<ui::ColorId>{
           kColorStatusBubbleForegroundFrameActive,
           kColorStatusBubbleForegroundFrameInactive}) {
    mixer[id] = {t[Token::kPopoverForeground]};
  }
  mixer[kColorStatusBubbleShadow] = {t.Opaque(Token::kBorder, Token::kPopover)};

  // Glance: shadcn's dialog overlay is `bg-black/50`.
  mixer[kColorKoanGlanceBackdrop] =
      ui::SetAlpha(ui::kColorShadowBase, static_cast<SkAlpha>(0x80));
  mixer[kColorKoanGlanceCardShadow] = {
      ui::kColorShadowValueAmbientShadowElevationFour};
  mixer[kColorKoanGlanceButton] = {t[Token::kSecondary]};
  // shadcn's secondary button: `hover:bg-secondary/80`.
  mixer[kColorKoanGlanceButtonHover] = {color_utils::AlphaBlend(
      t[Token::kSecondary], t[Token::kBackground], 0.8f)};
  mixer[kColorKoanGlanceButtonIcon] = {t[Token::kSecondaryForeground]};
  mixer[kColorKoanGlanceButtonConfirm] = {t[Token::kDestructive]};
  mixer[kColorKoanGlanceButtonConfirmIcon] = {t.OnDestructive()};

  // Spaces.
  mixer[kColorKoanSpaceForeground] = {t[Token::kSidebarForeground]};
  mixer[kColorKoanSpaceHeaderHovered] = {t[Token::kSidebarAccent]};
  mixer[kColorKoanSpaceButtonHovered] = {t[Token::kSidebarAccent]};
  mixer[kColorKoanSpaceDot] = {t[Token::kMutedForeground]};
  mixer[kColorKoanSpaceFormField] = {t.InputFill(Token::kSidebar)};
  mixer[kColorKoanSpaceFormFieldHovered] = {t[Token::kSidebarAccent]};
  mixer[kColorKoanSpaceFormDescription] = {t[Token::kMutedForeground]};
  mixer[kColorKoanSpaceIconBorder] = {t.Opaque(Token::kInput, Token::kSidebar)};
  mixer[kColorKoanEmojiHovered] = {t[Token::kAccent]};
  // The add-Space swipe: a `sidebar-accent` badge whose `sidebar-primary`
  // ring fills it once ready, the plus turning `sidebar-primary-foreground`;
  // the glow `sidebar-primary` at 30%.
  mixer[kColorKoanSpaceAddSwipeBadge] = {t[Token::kSidebarAccent]};
  mixer[kColorKoanSpaceAddSwipeRing] = {t[Token::kSidebarPrimary]};
  mixer[kColorKoanSpaceAddSwipeIcon] = {t[Token::kSidebarForeground]};
  mixer[kColorKoanSpaceAddSwipeIconReady] = {
      t[Token::kSidebarPrimaryForeground]};
  mixer[kColorKoanSpaceAddSwipeShadow] = {SkColorSetA(SK_ColorBLACK, 0x33)};
  mixer[kColorKoanSpaceAddSwipeGlow] = {t.Alpha(Token::kSidebarPrimary, 0.3f)};

  // The Library is a Sheet: `background`, with `accent` hovers.
  mixer[kColorKoanLibraryBackground] = {t[Token::kBackground]};
  mixer[kColorKoanLibrarySideHighlight] = {t[Token::kSidebar]};
  mixer[kColorKoanLibraryForeground] = {t[Token::kForeground]};
  mixer[kColorKoanLibraryForegroundSecondary] = {t[Token::kMutedForeground]};
  mixer[kColorKoanLibraryForegroundDim] = {
      t.Over(Token::kMutedForeground, Token::kBackground, 0.7f)};
  mixer[kColorKoanLibraryPill] = {t[Token::kSecondary]};
  mixer[kColorKoanLibraryPillHovered] = {t[Token::kAccent]};
  mixer[kColorKoanLibraryChipActive] = {
      t.Over(Token::kForeground, Token::kAccent, 0.12f)};
  mixer[kColorKoanLibraryRowHovered] = {t[Token::kAccent]};
  mixer[kColorKoanLibraryTabHovered] = {
      t.Over(Token::kAccent, Token::kBackground, 0.5f)};
  mixer[kColorKoanLibraryTabSelected] = {t[Token::kAccent]};
  mixer[kColorKoanLibraryIcon] = {t[Token::kPrimary]};
  mixer[kColorKoanLibraryIconFill] = {
      t.Over(Token::kPrimary, Token::kBackground, 0.15f)};
  mixer[kColorKoanLibraryProgressTrack] = {t[Token::kSecondary]};
  mixer[kColorKoanLibrarySpaceCard] = {t[Token::kCard]};
  mixer[kColorKoanLibrarySpaceCardBorder] = {
      t.Opaque(Token::kBorder, Token::kCard)};
  mixer[kColorKoanLibrarySpaceIconEmpty] = {t[Token::kMuted]};
  mixer[kColorKoanLibraryAddSpace] = {t[Token::kMuted]};
  mixer[kColorKoanLibraryAddSpaceHovered] = {t[Token::kAccent]};
  mixer[kColorKoanLibraryAddSpaceForeground] = {t[Token::kMutedForeground]};

  // Media cards.
  mixer[kColorKoanMediaCard] = {t[Token::kCard]};
  mixer[kColorKoanMediaCardShadow] = ui::SetAlpha(
      ui::kColorShadowBase, static_cast<SkAlpha>(t.dark() ? 0x66 : 0x1a));
  mixer[kColorKoanMediaCardOutline] = {t.Opaque(Token::kBorder, Token::kCard)};
  mixer[kColorKoanMediaProgressTrack] = {t[Token::kSecondary]};
  mixer[kColorKoanMediaProgress] = {t[Token::kPrimary]};

  // The download animation.
  mixer[kColorKoanDownloadArcRing] = {
      t.Opaque(Token::kBorder, Token::kPopover)};
  mixer[kColorKoanDownloadArcCircle] = {t[Token::kPrimary]};
  mixer[kColorKoanDownloadArcIcon] = {t[Token::kPrimaryForeground]};
  mixer[kColorKoanDownloadArcShadow] = ui::SetAlpha(
      ui::kColorShadowBase, static_cast<SkAlpha>(t.dark() ? 0x80 : 0x40));
  mixer[kColorKoanDownloadTile] = {t[Token::kPrimary]};
  mixer[kColorKoanDownloadTileIcon] = {t[Token::kPrimaryForeground]};
  mixer[kColorKoanDownloadTileShadow] = ui::SetAlpha(
      ui::kColorShadowBase, static_cast<SkAlpha>(t.dark() ? 0x66 : 0x1a));

  // The page-load progress bar: primary on secondary, like a shadcn
  // Progress.
  mixer[kColorKoanLoadingBar] = {t[Token::kPrimary]};
  mixer[kColorKoanLoadingBarTrack] = {t[Token::kSecondary]};

  // Split view: the pane header in the active pane's outline colour with
  // contrasting glyphs and shadcn's `shadow-sm`; rearranging dims the panes
  // over the window, the drop zone is `secondary` at 30% (Zen's), the drag
  // image backed by the card.
  mixer[kColorKoanSplitHeader] = {kColorMultiContentsViewActiveContentOutline};
  mixer[kColorKoanSplitHeaderIcon] =
      ui::SetAlpha(ui::GetColorWithMaxContrast(kColorKoanSplitHeader),
                   static_cast<SkAlpha>(0xcc));
  mixer[kColorKoanSplitHeaderShadow] =
      ui::SetAlpha(ui::kColorShadowBase, static_cast<SkAlpha>(0x1a));
  mixer[kColorKoanSplitRearrangeDim] = {kColorToolbar};
  mixer[kColorKoanSplitDropZone] = {t.Alpha(Token::kSecondary, 0.3f)};
  mixer[kColorKoanSplitDragImage] = {t[Token::kCard]};

  // Agent control: the dot and the page's border in `primary` (the border at
  // 60%, with a `primary-foreground` line inside it: dark mode's primary is
  // near white, and alone it would not show on a white page), the sidebar
  // chip a `sidebar-accent` badge.
  mixer[kColorKoanAgentAccent] = {t[Token::kPrimary]};
  mixer[kColorKoanAgentBorder] = {t.Alpha(Token::kPrimary, 0.6f)};
  mixer[kColorKoanAgentBorderContrast] = {
      t.Alpha(Token::kPrimaryForeground, 0.6f)};
  mixer[kColorKoanAgentChip] = {t[Token::kSidebarAccent]};
  mixer[kColorKoanAgentChipForeground] = {t[Token::kSidebarAccentForeground]};

  // Folders: the folder glyph in `primary` over the sidebar, with
  // `muted-foreground` counts and an `accent` selected search row.
  mixer[kColorKoanFolderIconBack] = {
      t.Over(Token::kPrimary, Token::kSidebar, 0.6f)};
  mixer[kColorKoanFolderIconFront] = {
      t.Over(Token::kPrimary, Token::kSidebar, 0.3f)};
  mixer[kColorKoanFolderIconStroke] = {
      t.Opaque(Token::kSidebarBorder, Token::kSidebar)};
  mixer[kColorKoanFolderCount] = {t[Token::kMutedForeground]};
  mixer[kColorKoanFolderSearchItemSelected] = {t[Token::kAccent]};

  // Space themes. shadcn has no theme picker, but the window and picker
  // colours must still resolve: `background` surfaces, `popover` dialogs.
  mixer[kColorKoanThemeWindow] = {t[Token::kBackground]};
  mixer[kColorKoanThemeDefaultBackground] = {t[Token::kBackground]};
  mixer[kColorKoanThemeTintBase] = {t[Token::kBackground]};
  mixer[kColorKoanThemeInactiveWindow] = {t[Token::kMuted]};
  mixer[kColorKoanThemePickerBackground] = {t[Token::kPopover]};
  mixer[kColorKoanThemePickerForeground] = {t[Token::kPopoverForeground]};
  mixer[kColorKoanThemePickerField] = {t[Token::kMuted]};
  mixer[kColorKoanThemePickerFieldGrid] = {
      t.Opaque(Token::kBorder, Token::kMuted)};
  mixer[kColorKoanThemePickerIcon] = {t[Token::kMutedForeground]};
  mixer[kColorKoanThemePickerButtonHovered] = {t[Token::kAccent]};
  mixer[kColorKoanThemePickerDotBorder] = {t[Token::kPrimaryForeground]};
  mixer[kColorKoanThemePickerWave] = {t[Token::kMutedForeground]};
  mixer[kColorKoanThemePickerWaveDim] = {
      t.Alpha(Token::kMutedForeground, 0.5f)};
  mixer[kColorKoanThemePickerTrack] = {t[Token::kSecondary]};
  mixer[kColorKoanThemePickerThumb] = {t[Token::kPrimary]};
  mixer[kColorKoanThemePickerDialDot] = {
      t.Alpha(Token::kMutedForeground, 0.3f)};
  mixer[kColorKoanThemePickerDialHandle] = {t[Token::kMutedForeground]};
  mixer[kColorKoanThemePickerDialBorder] = {
      t.Opaque(Token::kBorder, Token::kPopover)};
  mixer[kColorKoanThemePickerDialShine] = {t[Token::kAccent]};
  mixer[kColorKoanThemePickerSwatchShadow] = ui::SetAlpha(
      ui::kColorShadowBase, static_cast<SkAlpha>(t.dark() ? 0x66 : 0x1a));
}

}  // namespace koan
