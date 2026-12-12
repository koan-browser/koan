---
name: omnibox-latency-2026-12-05
description: Where URL-bar typing time goes on the M159 Webium base, clean vs 20k-URL history (#740), and what the 2026-12-06 fixes (no edit model, forked rows, one result per frame) won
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
- Next (done 2026-12-06, below): make the dropdown cheap; turn the flag on.

## After (2026-12-06)

Same build type (DCHECK, not re-measured on a release build: a separate out dir is a full ~2 h build), same scripts
(`measure.mjs`: 8 queries, 52 keys; key timestamp in the shell's keydown, first mutation in the dropdown, the next
`requestAnimationFrame` after it), each run on a fresh copy of the profile, 3 runs per cell, means of the runs. "Old"
is the previous commit's shell (served from its own `--koan-shell-source`) with the flag off; "new" is this change.
Brave's suggest endpoint started answering 429 after many runs, so both sides ran with it unresolvable
(`--host-resolver-rules`): local results only, one fewer async update per key than a user sees.

| per key, ms | seeded old | seeded new | clean old | clean new |
|---|---|---|---|---|
| key to first dropdown update, mean / p95 | 51.3 / 79.3 | 36.7 / 56.9 | 23.9 / 40.4 | 20.5 / 35.8 |
| key to paint, mean / p95 | 71.0 / 105.1 | 55.6 / 84.0 | 40.3 / 65.7 | 39.3 / 57.1 |
| key to last update, mean / p95 | 63.6 / 140 | 51.0 / 113 | 24.3 / 40.6 | 20.8 / 36.2 |
| shell script time over the run (52 keys) | 792 | 557 | 219 | 179 |
| shell style recalc over the run | 420 | 360 | 209 | 154 |
| shell long tasks (> 50 ms) per run | 0.3 | 0 | 0 | 0 |

An earlier batch with suggestions live (and the held-back result drawn inside `requestAnimationFrame`, since changed)
moved the same way, smaller: seeded key to first update 46.2 → 38.9 ms mean, 80.3 → 58.7 p95; shell script time
751 → 567 ms.

Browser side (trace of typing "wikipedia", seeded): `SearchboxHandler::QueryAutocomplete` 20.2 → 17.8 ms per key;
`AutocompleteClassifier::Classify` ran once in that burst (not every key) with the edit model, so the second
`HistoryQuickProvider` pass was rarer than the first trace suggested. `HistoryQuickProvider::Start` is still
11.6 ms per pass on the UI thread at 20k URLs.

- What moved: the sanitizer is gone from the shell's profile (was the top JS cost: 115 ms per 9 keys); shell script
  time fell 18-30 %; with history, key to paint fell 15 ms mean and 21 ms p95.
- Keying search rows by address made it worse: every key built every search row again (`connectedCallback`, about
  3 ms per row on this build), more than the sanitizer cost. Searches are keyed by order now; pages by address.
- Drawing a held-back result inside `requestAnimationFrame` merged it with the frame's style, layout and paint into
  2-4 long tasks per run; drawing it in its own task after the frame removed them.
- Still there, not fixed: (1) building rows when the dropdown opens from empty (first key after clearing) is about
  25-30 ms for 8 rows; keeping rows alive across a hidden dropdown would remove it. (2) Each frame while typing costs
  10-20 ms of style, layout and paint across the whole shell document (DCHECK build); the dropdown isn't contained.
  (3) Blink's own editing forces style and layout of the document on each typed character (`TypingCommand`,
  `FrameSelection::SetSelection`, about 5-8 ms here), larger when Lit renders in the `input` event's microtasks; no
  shell code reads layout while typing. (4) `HistoryQuickProvider` on the UI thread, which grows with history.
