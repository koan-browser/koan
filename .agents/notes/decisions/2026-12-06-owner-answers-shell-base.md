# Owner's answers on shortcuts, bookmarks, pinned tabs and the base (2026-12-06)

> Date: 2026-12-06 · Status: accepted · Decided by: owner

Answers to the questions the four agents of 2026-12-06 left open.

- **Shortcuts: Zen's.** Koan uses Zen's default shortcuts where Koan has the feature (compact mode included), taken
  from Zen's source, not from memory. Supersedes the agent's Ctrl+Shift+L for compact mode
  ([compact-mode](../features/compact-mode.md), [shortcuts](../features/shortcuts.md)).
- **Bookmarks: one list** in the sidebar panel; "Bookmarks bar" and "Other bookmarks" merged
  ([bookmarks](../features/bookmarks.md)).
- **Pinned tabs** ([model](2026-12-06-pinned-tabs-model.md), accepted with these changes):
  - Tiles too: a few favourites as tiles above the pinned rows (Zen's Essentials, Arc's favourites).
  - Pins and tiles are per profile: the same in every window of the profile, not per window.
  - "Close" in the tab menu really closes a pinned tab; Ctrl+W, the close button and middle click still send it home.
  - A pinned tab that is not loaded is shown greyed out.
- **Base patches:** take ungoogled-chromium's `extensions-manifestv2` (uBlock Origin) and `disable-gaia` (stops the
  startup account check; Google sign-in goes with it). Owner's words: "yes" and "rm it" (read as: remove Google
  sign-in).
- **Search: Brave Search by default**, with its suggestions, instead of Google.
- **Kept as is:** prefetch of the top suggestion, the spellcheck dictionary download.
- **No new tab page:** Koan has none (Ctrl+T opens the floating URL bar); wherever a blank page is needed it is
  `about:blank`, so nothing fetches the Google new tab page or its doodle.
- **Components cut** for fresh profiles: Optimization Guide (models and hints), OnDeviceHeadSuggest, Actor Safety
  Lists, Amount Extraction, Zxcvbn, WASM TTS. **Kept:** Crowd Deny, File Type Policies, MEI Preload, and everything
  Widevine needs (the component updater itself, CRLSet, PKI Metadata, Origin Trials, Hyphenation, Subresource Filter,
  Safety Tips, Certificate Error Assistant, Captcha Providers, Trust Token Key Commitments).

Done 2026-12-06 (measured in the [finding](../findings/base-network-traffic-2026-12-06.md); patch rows in
[docs/REBASE.md](../../../docs/REBASE.md)): both ungoogled patches picked unchanged; Brave and `about:blank` as
profile pref defaults; the cut components by feature overrides where one exists, otherwise by a filter on the
component updater (`src/browser/koan_component_filter.cc`).

Shortcuts done 2026-12-06 (Linux; macOS unbuilt): Zen's keys over Chromium's table in `src/browser/koan_accelerators.cc`,
final table and the agent's calls on cases the answer left open in [shortcuts](../features/shortcuts.md).
