---
name: shell-colours-2026-12-05
description: Where the Lit shell's colours come from, and three ways they went wrong in the first build (NTP searchbox colours, hardcoded group palette, translucent card)
---

# Shell colours (2026-12-05)

The shell's colours come from Chrome's colour pipeline: `chrome://theme/colors.css?sets=ui,chrome` (loaded by
`webui_browser.html`, kept live by `ColorChangeUpdater`) defines a `--color-*` variable for every Chrome `ColorId`,
resolved for the browser's theme. Chrome's theme can differ from the OS (Settings > Appearance, custom themes,
`browser.theme.color_scheme2`), so `prefers-color-scheme` and hardcoded values in the shell are wrong whenever the two
disagree. Checked in light and dark on Linux, with `cdp-eval` reading computed values and pixels sampled from
screenshots.

## What was wrong, and the fix

- **URL bar black on dark.** The searchbox is the New Tab Page's component; its `--color-searchbox-*` variables are
  NTP colours, fixed light here (`#fff` background, `#000` text), so in dark mode the URL was black on grey and the
  location chip a white square. Fix: `#addressBox` maps every `--color-searchbox-*` to the omnibox's
  `--color-omnibox-*` / theme colours, the mapping Chromium's own WebUI omnibox popup uses
  (`chrome/browser/resources/omnibox_popup/shared/omnibox_popup_shared_style.css`). `shell/src/app.css`.
- **Tab group colours hardcoded twice** (Webium's `tab_group.css` and Koan's `motion.css`), switched on
  `prefers-color-scheme`. Fix: `--koan-group-<name>` aliases `--color-tab-group-tab-strip-frame-active-<name>`,
  Chrome's own tab strip colours, so groups match Chrome's context menu and dialogs in every theme.
- **Hover read stronger than selection** in the floating results. The selection fill was opaque
  (`--color-omnibox-results-background-selected`) on a card 88% opaque over the page; over a white page the card
  turned lighter than the selection. Fix: row fills tint (`color-mix` of `--color-omnibox-text`, 6% hover, 13%
  selected) and the card is opaque.
- **Card shadow cut off** about 37px outside the card with hard edges: an element with `backdrop-filter` is drawn
  into its own surface and Chromium clips its `box-shadow` there (verified by turning the filter off live). The blur
  barely showed on a near-opaque card and costs GPU every frame the page moves, so it was dropped.

## Also learnt

- The result rows' shape (flag-shaped, 16px short of the right edge, a selection bar) is in `cr-searchbox-match`'s
  shadow CSS with no variables. Koan's rows are now a fork (`shell/src/searchbox_match.ts`, 2026-12-06, for
  [typing latency](omnibox-latency-2026-12-05.md)) whose styles add a small sheet after upstream's. The bar's
  upstream selector beats a plain `#focusIndicator`, hence `!important` there.
- Linux native menus (tab context menu) follow the GTK theme, not Chrome's: with GTK dark and Koan forced light the
  menu is dark. Same as Chrome; not fixed.
- Light mode frame is Chrome's default blue-tinted `--color-frame-active`; a neutral or shadcn look is a theme
  decision for later ([themes-look](../features/themes-look.md) is the old build's).
