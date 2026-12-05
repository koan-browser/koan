---
name: omnibox-latency-2026-12-05
description: Where URL-bar typing time goes on the M159 Webium base, clean vs 20k-URL history (#740); the shell's dropdown redraw dominates, Classify doubles history work
---

# Omnibox latency at large history (2026-12-05)

[#740](https://github.com/koan-browser/koan/issues/740). Native Linux, DCHECK component build (`dcheck_always_on`,
`is_debug=false`): compare columns, not absolute values. Seeded profile: 20k URLs, 45k visits, about 2k hosts. 51
keystrokes over 8 queries per shell row; browser rows from a trace of typing "wikipedia". Scripts, profiles and traces
were in `.tmp/omni740/` (not committed).

| per key | clean | seeded | seeded, `WebUISearchboxWithoutModelController` |
|---|---|---|---|
| key to first dropdown update, mean / p95 | 39.9 / 69.8 ms | 57.9 / 84.4 | 49.2 / 75.5 |
| key to paint, mean / p95 | 61.1 / 108 | 79.5 / 111 | 70.5 / 109 |
| browser UI thread task time | ~24 ms | ~52 | ~32 |
| `SearchboxHandler::QueryAutocomplete` | 10 | 33 | 16 |
| `HistoryQuickProvider::Start` | ~0 | 21 (2 runs) | 8.6 (1 run) |

- The shell renderer costs most, history or not: every result update rebuilds the rows of upstream's
  `cr-searchbox-dropdown`/`cr-searchbox-match` (`sanitizeInnerHtml` from `computePrimaryTextHtml_` 115 ms over 176
  calls, forced style and layout 219 ms), and each key brings 2+ `autocompleteResultChanged`.
- The only browser cost that grows with history: `SearchboxHandler::QueryAutocomplete` → `OmniboxEditModel::SetUserText`
  → `GetInfoForCurrentText` → `AutocompleteClassifier::Classify` runs a second synchronous autocomplete, so
  `HistoryQuickProvider` runs twice per key. Upstream's feature `WebUISearchboxWithoutModelController` (off by default)
  skips the edit model; about 15 paths in `searchbox_handler.cc` branch on it (open match, keyword mode), so it needs
  checking against Koan's keyword mode before turning it on.
- History matching runs on the UI thread (11.7 ms per pass at 20k URLs); at 100k+ it breaks the shell rule that scoring
  stays off the UI thread.
- Next: re-measure on a non-DCHECK build; make the dropdown cheap (one update per frame, rows reused by key, text by Lit
  binding, no layout reads while typing), likely by forking `cr-searchbox-match` into the shell.
