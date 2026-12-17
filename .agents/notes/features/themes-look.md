# Themes and Look

> Status: partly on the new base: semantic Chrome Material 3 surface/state tokens and unified active states (`shell/src/motion.css` + shell CSS) yes; shadcn/Zen looks, Space themes, picker, accent, Geist no, old build only · Platforms: macOS, Linux · Updated: 2026-12-16
> Code: `shell/src/motion.css`, `shell/src/*.css`, `src/browser/ui/color/`, `src/browser/ui/fonts/`, `src/browser/ui/vector_icons/`, `src/browser/ui/views/koan_{theme_controller,theme_picker,theme_platform,space_theme,space_background,look_controller,look_hooks,system_accent*,color_scheme_sync,system_theme_lock_linux,widget_color_key,window_background}.*`
> Related: [spaces](spaces.md), [settings](settings.md), [welcome](welcome.md), [window-chrome](window-chrome.md), [url-bar](url-bar.md), [upstream audit](../upstream/themes-glass-ntp.md), [shadcn plan](../design/shadcn-look-plan.md), [glass](../design/zen-glass.md), [icons](../design/koan-icons.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

How Koan looks: two browser-wide looks (shadcn/ui, the default, and Zen's), Zen's per-Space gradient themes and
picker (Zen look only), the system accent, Geist, and Zen's icon vocabulary drawn in Lucide. Exists so that every
surface, Chromium's own included, reads as one product instead of "typical Chrome" (#48).

**New shell (2026-12-16):** the Lit Webium shell derives one semantic surface, foreground, elevation and active-state
token table in `shell/src/motion.css` from Chrome's live Material 3 `--color-sys-*` / `--color-toolbar` variables
(neutral `#f2f1f1` light / `#1b1c1c` dark frame, `#ffffff` / `#2d2d2d` active tab chip with leading accent pip,
`#ffffff` / `#292929` popovers, `1px` dark-safe borders and top specular rims, accent-tinted toggled buttons and
omnibox selection; [decision](../decisions/2026-12-16-shell-semantic-tokens-active-states.md), building on
[Aside direction](../decisions/2026-12-06-shell-look-after-aside.md)).

## Product

- **Two looks, one behaviour.** Look changes colours, radii and font only; layout, behaviour and shortcuts stay Zen's
  in both. Applies at once to every window of every profile.
- **shadcn/ui (default since 2026-11-11, deliberate Zen difference).** Dark near-black by default; Mode Dark / Light /
  Automatic; base colour Black (Koan's near-black Zinc) / Neutral / Zinc / Slate / Stone / Gray; accent none or one
  of seven; paste a theme from ui.shadcn.com/themes or tweakcn.com. Font Geist. Flat: no Space gradients.
- **Zen look.** Zen 1.24b's colours, follows the system light/dark, desktop font, Space gradients, macOS glass tint.
- A profile that never chose a look follows the default; one that picked a look keeps it.
- **Space themes (Zen look).** Each Space has its own gradient (up to 3 colours, opacity, grain), as Zen. The theme
  sets the window's light/dark and accent; websites keep the appearance setting (a Space theme never changes what
  websites get, as Zen). Switching Spaces cross-fades. Theme survives restart with the Space; synced across windows
  ([window-sync](window-sync.md)).
- **Dark theme styles (Zen look)**: Default / Night (black) / Colorful (accent-tinted). Koan's own; Zen ships only
  the setting's name.
- **Chrome Web Store themes** stay installed but browser windows ignore them (Zen disables lightweight themes); web
  apps keep theirs.
- **Linux**: window colours are always Koan's, never the GTK/Qt theme's (#486).
- **Icons**: Zen's vocabulary, sizes, weight and round caps, monochrome in text colour, from Lucide (Zen's Nucleo
  icons can't be redistributed). Chromium WebUI pages keep their own icons.
- Zen Mods (CSS) impossible: native Views UI.

## Flow

| Surface | What |
| --- | --- |
| Settings > Look and Feel > Appearance | Look, Mode, Base colour, Accent colour, Paste a theme (last four greyed in Zen look) |
| Settings > Look and Feel | "Dark theme style" (Zen look, needs Space themes on) |
| Settings > Tab Management | "Show the active Space's theme" (Zen look) |
| Theme… | Space header / bottom-bar Space menu (active Space only), sidebar context menu, Library Space card ("Change theme" button and menu), Create-a-Space form (previews until Create/Cancel) |
| Command palette | Open Theme Picker (active Space, only when Space themes on); Switch to Dark/Light/Auto Mode |
| Welcome | Colours step opens the picker over the page (Zen look only; skipped in shadcn) |
| macOS View > Appearance, chrome://settings Mode | In shadcn look kept in step with Mode |

Picker (Zen's panel): colour field (click add, drag, right-click remove, max 3), + / − / harmony cycle
(Complementary, Split, Analogous, Triadic, Floating), 5 preset pages, wave opacity slider, grain dial, Automatic /
Light / Dark scheme buttons (= website appearance). Fully keyboard-operable (Koan addition). Live preview; saved on
close. Custom colour list hidden unless pref `koan.theme.gradient.show_custom_colors`.

Platform differences:
- macOS: picker is a popover beside the tab list with popover material; opacity slider over glass controls blur
  (goes to 1 = opaque, Koan addition); haptic ticks; inactive translucent window goes flat.
- Linux: picker at the tab list's top-right; opaque-window Zen maths; light/dark follows the desktop via portal.
- Geist on both (Linux in and out of Flatpak); macOS probably still shows the system font (#523, unverified).

## Tech

Upstream sits on: `ui::ColorProvider` mixers + `ColorProviderKey`, `ThemeService` (scheme, user colour, extension
themes), `ChromeLayoutProvider` radii, `gfx` vector icons, Chromium 158's `GlassFrameService` (glass: see
[window-chrome](window-chrome.md), [zen-glass](../design/zen-glass.md)). Overrides and three-writer analysis:
[themes-glass-ntp](../upstream/themes-glass-ntp.md).

**Look (browser-wide)**
- `koan::look` (`color/koan_look.{h,cc}`): `CurrentLook()`, `SetLook()`, `SetZenAccent()`, `IsShadcnStyle()`,
  radius helpers (`Radius`, `StyleRadius`, `ScaleRadius`; no literal radii). Observer list.
- `color/koan_tokens.{h,cc}`: `Look` (style, mode, base, accent, custom, zen_accent), `TokenSet` (26 tokens +
  `--radius`), `ResolveTokens()`, `ParseThemeCss()`, `TokensToCss()` (WebUI). `koan_oklch.*` OKLCH→sRGB;
  `koan_shadcn_palettes.inc` generated by `scripts/gen_shadcn_palettes.py`.
- Local-state prefs (`koan_prefs.h`): `koan.look.style` (`shadcn` default), `.mode` (`dark`), `.base` (`black`),
  `.accent` (`none`), `.custom_css`. Browser-wide because mixers are per colour-provider key, which has no profile.
- `views/koan_look_controller.cc`: loads prefs into `koan::look`, observes system accent, on change notifies
  NativeTheme and re-applies each profile's `SetBrowserColorScheme`. `ApplyDefaultFont()` sets Geist 13px at start
  (shadcn only; Linux order `ReloadFonts()` then `SetDefaultFontDescription`, Mac order reversed and suspect, #523).
- `views/koan_color_scheme_sync.*`: per window, shadcn only, two-way sync `koan.look.mode` ↔ profile browser colour
  scheme; not at start (scheme is also web `prefers-color-scheme`).
- Mixers: `AddKoanCoreColorMixer` (early: `kColorSys*` + core colours from tokens, so Chromium surfaces and WebUI
  `colors.css` follow), `AddKoanColorMixer` (late: `kColorKoan*` ids in `koan_color_id.h`, Zen tab and suggestion
  colours, `AddShadcnChromiumColors` / `AddShadcnKoanColors` in `koan_shadcn_color_mixer.cc`). Colours that follow
  other ids are computed values: cross-referencing recipes loop (a Mac launch crash, per shadcn-look-plan).
- System accent: `koan_system_accent_mac.mm` (`NSColor.controlAccentColor`), else `ui::OsSettingsProvider`;
  change observer only on macOS (`NSSystemColorsDidChangeNotification`).
- Linux: `prefs::OverrideSystemThemeDefault()` starts profiles on classic theme; `KoanSystemThemeLock` moves a
  profile off GTK/Qt.

**Space themes (per window)**
- `koan::theme` (`views/koan_space_theme.*`): port of `ZenGradientGenerator.mjs` (dots, harmonies, presets,
  `WindowTokens`, dark-mode and accent maths). `koan_space_background.*` paints layers, base, grain.
- `KoanThemeController` (`views/koan_theme_controller.*`): `IsEnabled()` = Zen look && window has Spaces &&
  `koan.workspaces.tint`. Paints gradient, 250 ms cross-fade, grain fade; sole writer of window colour mode and
  accent via colour key (`AdjustWindowColorKey`); `LocksExtensionTheme()`; `PrefersDarkWebColorScheme()`.
  Theme stored in the Space's theme field (`KoanWorkspaceController::SpaceTheme`, session data).
- `KoanThemePicker` (`views/koan_theme_picker.*`), `koan_theme_platform{,_mac}.*` (InactiveCaption, popover material).
- `koan_widget_color_key.h`: child widgets keep the window's scheme unless they are window chrome.
- Profile prefs: `koan.workspaces.tint`, `koan.theme.dark_style` (0/1/2), `koan.theme.gradient.show_custom_colors`.

**Fonts**: `fonts/koan_fonts*`, Geist Sans/Mono (SIL OFL) embedded by `embed_binary.py`; macOS CoreText from bytes,
Linux fontconfig from `koan_fonts/` next to the binary; WebUI gets WOFF2.

**Icons**: `vector_icons/` (164 `.icon` files, `koan_icons.{h,cc}` table Chromium icon → Koan icon,
`koan_icon_sizes.h`); `InstallVectorIconOverride()` from `RegisterFeatureOverrides()`; `--koan-icon-trace=<file>`
(DCHECK builds). Scripts: `gen_koan_icons.py`, `svg_to_icon.py`, `check_icon_table.py`, `icon_check.py`.

Hook patches:

| Patch | Hooks |
| --- | --- |
| `patches/ui/color/color_mixers.{h,cc}.patch` | `SetCoreColorMixerOverride()`: early mixer after native core |
| `patches/chrome/browser/ui/color/chrome_color_mixers.cc.patch` | calls `AddKoanColorMixer` after Chrome's mixers |
| `patches/chrome/browser/themes/theme_service.cc.patch` | `AdjustColorProviderKey()`: loads look, shadcn mode into key |
| `patches/chrome/browser/ui/views/chrome_layout_provider.cc.patch` | `GetLookCornerRadius()`: shadcn radii |
| `patches/chrome/browser/ui/views/frame/browser_widget.cc.patch` | `LocksExtensionTheme()`, `AdjustWindowColorKey()` |
| `patches/chrome/browser/ui/views/frame/themed_background.cc.patch` | paints the Space gradient |
| `patches/chrome/browser/ui/views/frame/multi_contents_background_view.cc.patch` | translucent gutter over glass |
| `patches/chrome/browser/chrome_content_browser_client.cc.patch` | web colour scheme / scrollbars ignore Space mode (shared) |
| `patches/ui/views/widget/widget.cc.patch` | `SetChildColorProviderKeyAdjuster()` |
| `patches/ui/gfx/paint_vector_icon.cc.patch` | `SetVectorIconOverrideForKoan()`: icon swap before paint |

Plus BUILD.gn deps patches for icons (omnibox, autofill, permissions, `components/omnibox/browser`).

Tests: `koan_look_unittests` (`koan_tokens_unittest.cc`, `koan_look_providers_unittest.cc`), `koan_icons_unittests`,
`koan_glass_tint_unittest.cc`, `koan_fonts_linux_unittest.cc` (guards Linux font order),
`KoanPrefsTest.LinuxStartsOnTheClassicThemeNotTheToolkitOne`, `KoanThemeRepaintBrowserTest.*` (#564). Mac steps:
`scripts/mac/steps/theme_picker.md`, `glass_urlbar.md`. No unit tests for `koan::theme` maths.

## Decisions

- 2026-11-02: Customisation through tokens and themes, not CSS; native Views stays (architecture review, #48).
- 2026-11-03: Token layer with two seams (early core mixer + late Koan mixer); Zen look as default token set, shadcn
  optional. https://github.com/koan-browser/koan/pull/97
- 2026-11-10: Lucide in Zen's vocabulary, one gfx hook swaps Chromium's Material icons.
  https://github.com/koan-browser/koan/issues/106, https://github.com/koan-browser/koan/pull/110
- 2026-11-10: Zen's theme picker in Views with Zen's formulas; Space gradients are Zen look only; Night / Colorful
  added. https://github.com/koan-browser/koan/pull/62
- 2026-11-10: Browser windows lock out Chrome Web Store themes, as Zen. https://github.com/koan-browser/koan/pull/62
- 2026-11-11: shadcn is the default look; default not written to prefs so untouched profiles follow it (user
  decision). https://github.com/koan-browser/koan/pull/296
- 2026-11-12: shadcn Mode kept in step with Chromium's colour scheme and macOS View > Appearance; Chromium's Theme
  rows hidden. https://github.com/koan-browser/koan/pull/313, https://github.com/koan-browser/koan/issues/300
- 2026-11-27: Linux profiles locked to classic theme, never GTK/Qt. https://github.com/koan-browser/koan/pull/526
- 2026-11-27: Geist as native UI font on Linux in shadcn look. https://github.com/koan-browser/koan/pull/519
- 2026-11-29: Welcome colours step reuses the Space theme picker. https://github.com/koan-browser/koan/pull/592

## Open questions

- macOS likely shows the system font, not Geist: font reload undoes it. https://github.com/koan-browser/koan/issues/523
- Light Space theme on dark Mac: low-contrast sidebar text over glass. https://github.com/koan-browser/koan/issues/291
- In shadcn look the Library's "Change theme" / "Theme…" and the Create-a-Space "Theme…" stay visible but do nothing
  (`ShowThemePicker*` no-op when `!IsEnabled()`); the Space menu disables its item. No issue yet.
- System accent changes on Linux need a restart (observer is macOS-only); unverified on a Linux desktop. No issue.
