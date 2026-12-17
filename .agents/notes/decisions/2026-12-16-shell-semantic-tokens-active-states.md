# Semantic Chrome Material 3 surface tokens and unified active states in the Webium shell

> Date: 2026-12-16 · Status: agent decision, owner to review · Decided by: agent

The Lit Webium shell derives all chrome surfaces, foreground contrast levels, borders, elevation shadows, and active/hover/toggled states from one semantic token table on `html` in `shell/src/motion.css`, computed strictly from Chromium's live Material 3 `--color-sys-*` and `--color-toolbar` variables (`chrome://theme/colors.css?sets=ui,chrome`). Zero hardcoded theme colours and zero `prefers-color-scheme` switches.

## Why

Live captures of the M159 Webium shell in light and dark mode exposed four visual flaws caused by binding directly to Chrome's raw `--color-frame-active` (`kColorSysHeader`) and `--color-toolbar` (`kColorSysBase`):

1. **Baby-blue light frame.** In Chrome Classic Light, `--color-frame-active` resolves to `kColorRefPrimary90` (`#d3e3fd`), tinting the entire sidebar pastel blue, and `--color-sys-divider` resolves to `#d3e3fd`.
2. **Heavy dark active surfaces.** In Chrome Dark, `--color-toolbar` resolves to `kColorRefNeutral25` (`#3c3c3c`), a harsh luminance jump over `#1f2020` for active tabs, floating omnibox, and popovers.
3. **Vanishing dark page card.** A black-only drop shadow (`0 2px 10px rgb(0 0 0 / 8%)`) disappeared on `#1f2020`, leaving dark web pages (`#202124`) indistinguishable from the sidebar.
4. **Weak active/idle hierarchy.** Inactive and active tabs shared `font-weight: 400` and near-identical foreground luminance; toggled footer controls (`#bookmarksButton[aria-pressed='true']`, `#downloadsButton`, `#remoteDot`) looked like hover fills; omnibox selection used muddy grey fill with clipped `cr-searchbox-action` outer rings; caption buttons hovered with Chrome's blue `--color-tab-background-highlighted`.

## What changed

- **Surfaces (`shell/src/motion.css`):**
  - `--koan-surface-frame`: `color-mix(in srgb, var(--color-sys-surface-container) 78%, var(--color-sys-surface-container-lowest))` -> `#f2f1f1` light, `#1b1c1c` dark.
  - `--koan-surface-frame-inactive`: `var(--color-sys-surface-container-low)` -> `#f4f3f2` light, `#1f1f1f` dark.
  - `--koan-surface-active`: `color-mix(in srgb, var(--color-toolbar) 48%, var(--color-sys-surface))` -> `#ffffff` light, `#2d2d2d` dark.
  - `--koan-surface-popover`: `color-mix(in srgb, var(--color-toolbar) 34%, var(--color-sys-surface))` -> `#ffffff` light, `#292929` dark.
  - `--koan-surface-card`: `var(--color-sys-surface)` -> `#ffffff` light, `#1f1f1f` dark.
  - `--koan-surface-well` / `--koan-surface-well-hover`: 5.5% / 9% `--color-sys-on-surface` tints with `--koan-border-subtle` inset rims.
- **Foreground ladder:** `--koan-fg` (`--color-sys-on-surface`), `--koan-fg-muted` (70% on frame, >= 5.9:1 light / 7.2:1 dark), `--koan-fg-subtle` (52%), `--koan-fg-hover` (90%), `--koan-fg-inactive-window` (56%).
- **Elevation:** `--koan-raised`, `--koan-card-shadow`, and `--koan-popover-shadow` add a `1px` theme-text border ring plus a dark-safe `inset 0 1px 0 rgb(255 255 255 / 7-8%)` top specular highlight (invisible on white, crisp bevel on dark).
- **Active states:**
  - Active tab (`tab.css`): `#chip` elevated on `--koan-surface-active` + `--koan-raised` with a leading `2.5px x 14px` `#chip::before` accent pill (`var(--tab-group-color, var(--color-sys-primary))`), `font-weight: 500`, muted close icon lifting on hover, softened when `[inactive-frame]`. Active Essentials tiles use an accent ring (hiding `#chip::before` to avoid `#awayDot`).
  - Toggled footer buttons (`#bookmarksButton[aria-pressed='true']`, `#downloadsButton`, `#remoteDot`): `--koan-state-toggled-bg`, `--koan-state-toggled-fg`, and `--koan-state-selected-border`.
  - Floating omnibox (`app.css`, `webui_browser_searchbox.css`, `searchbox_match.ts`): `--koan-surface-popover` card, accent-tinted selected row (`--koan-state-selected` + `--koan-state-selected-border`), inset-bordered `cr-searchbox-action` pills, `--koan-hairline` divider.
  - Focused split pane (`content_region.css`): `1.5px` 62% `--color-sys-primary` ring; Linux `#closeButton:hover` uses an error-tinted destructive hover.

## Consequence / code

- `shell/src/motion.css`, `shell/src/app.css`, `shell/src/content_region.css`, `shell/src/webui_browser_searchbox.css`, `shell/src/searchbox_match.ts`, `shell/src/side_panel.css`, `shell/src/extension.css`, `shell/src/extensions_bar.css`
- `shell/src/tab_strip/{tab,tab_strip,tab_group}.css`
- `shell/src/bookmarks/{bookmarks_panel,bookmark_editor}.css`, `shell/src/downloads/downloads_button.css`, `shell/src/updates/update_banner.css`, `shell/src/remote/{remote_dot,ssh_dialog_shared}.css`
- Feature note: [themes-look](../features/themes-look.md).
