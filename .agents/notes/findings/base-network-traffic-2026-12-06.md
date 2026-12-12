---
name: base-network-traffic-2026-12-06
description: What the M159 Koan build sends with a fresh profile, what each request is, and which config or picked patch turns it off; before, after Koan's privacy defaults, and after the owner's 2026-12-06 answers (disable-gaia, Brave, no new tab page, components cut)
---

# Network traffic of the base, fresh profile (2026-12-06)

Roadmap item 2, "measure before picking" ([roadmap](../product/roadmap.md),
[decision](../decisions/2026-12-05-chromium-base-picked-patches.md)). Build: `out/Koan` on Linux, Chromium
159.0.8154.59 + Koan's patches at `rethink/v1`, unbranded, no Google API keys, not `is_official_build`,
`disable_fieldtrial_testing_config=true`, **no `enable_widevine`** (the dev `args.gn`; `build/koan-release.gn` has it).

Method: `chrome --user-data-dir=<new dir> --no-first-run --log-net-log=... --net-log-capture-mode=Default`, idle 120 s,
then over CDP: type `example.com` in the URL bar one key at a time, Enter, wait, type `weather in paris`, Escape,
`Browser.close`. Each request's traffic annotation hash mapped to its id with
`tools/traffic_annotation/summary/annotations.xml` (hash: `ComputeAnnotationHash`, `x*31+c mod 138003713`). Scripts,
logs and profiles were in `.tmp/base/` (not committed).

## Before: what was sent

| Host | Annotation | What | When | Off by |
| --- | --- | --- | --- | --- |
| `update.googleapis.com`, `edgedl.me.gvt1.com` | `update_client` | Component updater: 21 update checks, 21 downloads, 20 components installed | start, then 60-90 s | keep: carries Widevine, CRLSet, PKI metadata. Trimming components: owner (below) |
| `clients2.google.com/time` | `network_time_component` | Network time check (feeds the "clock is wrong" interstitial) | start, every few min | feature `network_time::kNetworkTimeServiceQuerying` off. **Applied** |
| `safebrowsing.googleapis.com` | `safe_browsing_v4_update` | Safe Browsing list updates | 85 s | pref `safebrowsing.enabled` default false (decided). **Applied** |
| `www.google.com/async/folae` | `aim_eligibility_fetch` | AI Mode eligibility | start, and on every Google cookie change | feature `omnibox::kAimEnabled` off. `kAimServerRequestOnStartupEnabled` off alone is not enough: the cookie-change request still went out after ListAccounts. **Applied** |
| `www.google.com/async/newtab_ogb`, `www.gstatic.com/og/...`, `ogads-pa.clients6.google.com`, `play.google.com/log` | `one_google_bar_service`, `blink_resource_loader` | New tab page's OneGoogleBar: remote Google script that logs to `play.google.com` | first new tab | feature `ntp_features::kNtpOneGoogleBar` off. **Applied** |
| `www.google.com/async/ddljson` | `logo_service` | New tab page doodle | every new tab page | **no config**: `kNtpLogo` off only hides the logo, `ntp-logo` still calls `getDoodle()` (measured). Gone when the first tab isn't chrome://newtab. Needs Koan's own new tab page or a patch |
| `accounts.google.com/ListAccounts` | `gaia_auth_list_accounts` | Which Google accounts have cookies | start | **no config**: still sent with `signin.allowed=false` and with no new tab page (measured). ungoogled `disable-gaia.patch` (47 lines, applies) stops it and every other Gaia fetch |
| `redirector.gvt1.com`, `rr*.gvt1.com` | `spellcheck_hunspell_dictionary` | en-US spellcheck dictionary download | start | pref `browser.enable_spellchecking` / `spellcheck.dictionaries`. Owner: spellcheck needs it |
| `www.google.com/complete/s` | `omnibox_suggest` | Search suggestions, one request per key | typing | pref `search.suggest_enabled`. User action; owner |
| `www.google.com/search?...pf=cs` | `search_prefetch_service` | Prefetches the results page for the top suggestion (with cookies) | typing | pref `net.network_prediction_options` (Preload pages) or feature. Owner |
| `encrypted-tbn0.gstatic.com` | `omnibox_result_change`, `sanitized_image_source` | Images for entity suggestions | typing | follows suggestions |

Not seen: variations, UMA, crash upload, domain reliability, GCM (`mtalk.google.com`), optimization guide hint
fetches, autofill server, translate. Unbranded and keyless builds already don't send them; recheck if Koan gets API
keys or an official build.

Components installed on a fresh profile (`chrome://components`): Actor Safety Lists, Amount Extraction Heuristic
Regexes, Captcha Providers, Certificate Error Assistant, CRLSet, Crowd Deny, File Type Policies, Hyphenation, MEI
Preload, OnDeviceHeadSuggest, Optimization Guide Geolocation Permission Predictions, Optimization Guide On Device
Models Manifest, Optimization Hints, Origin Trials, PKI Metadata, Safety Tips, Subresource Filter Rules, Trust Token
Key Commitments, WASM TTS Engine, Zxcvbn Data Dictionaries.

## After: Koan's defaults applied

`koan_privacy_defaults.cc` (pref defaults) and `koan_feature_overrides.cc` (features), same method: hosts went from
`clients2.google.com, redirector.gvt1.com, update.googleapis.com, www.google.com, accounts.google.com,
edgedl.me.gvt1.com, www.gstatic.com, rr*.gvt1.com, ogads-pa.clients6.google.com, play.google.com,
safebrowsing.googleapis.com, encrypted-tbn0.gstatic.com` to `redirector.gvt1.com, update.googleapis.com,
accounts.google.com, www.google.com (ddljson + typing only), rr*.gvt1.com, edgedl.me.gvt1.com,
encrypted-tbn0.gstatic.com (typing)`. Component updater unchanged (21 checks, 20 components installed), so Widevine's
download path is untouched; Widevine itself not checked (dev build has no `enable_widevine`).

chrome://settings on the fresh profile: Safe Browsing "No protection", "Offer to save passwords and passkeys" off,
addresses and payment methods off; all user-changeable (no enforcement).

## After the owner's answers (2026-12-06)

What changed ([owner](../decisions/2026-12-06-owner-answers-shell-base.md), rows in
[docs/REBASE.md](../../../docs/REBASE.md)): ungoogled's `disable-gaia` and `extensions-manifestv2` picked unchanged;
Brave Search as the default search engine and `about:blank` for chrome://newtab, both profile pref defaults
(`koan_privacy_defaults.cc`); the cut components stopped by feature overrides (Optimization Hints, permission
prediction models, OnDeviceHeadSuggest) and, where no feature gates them, by a filter on the component updater
(`koan_component_filter.cc`: On Device Models Manifest, Actor Safety Lists, Amount Extraction, Zxcvbn, WASM TTS).

Same method, same build otherwise. Hosts:

| | Before (Koan's first defaults, above) | After |
| --- | --- | --- |
| Idle, nothing typed (120 s before, 480 s after) | `update.googleapis.com`, `edgedl.me.gvt1.com`, `redirector.gvt1.com`, `rr*.gvt1.com`, `accounts.google.com`, `www.google.com` (`ddljson`) | `update.googleapis.com`, `edgedl.me.gvt1.com`, `redirector.gvt1.com`, `rr*.gvt1.com` |
| Typing, Enter | `www.google.com/complete/s` per key, `www.google.com/search?...pf=cs` prefetch, `encrypted-tbn0.gstatic.com` | `search.brave.com/api/suggest` per key (`omnibox_suggest`), nothing else from the browser; Enter loads `search.brave.com/search?q=...&source=csChrome` |
| Component updater | 21 update checks, 21 downloads, 20 components, first check at 0 s (the models manifest's foreground check) | 12 checks, 13 downloads, 12 components, first check at 60 s (the updater's normal delay), all done by 78 s |

- **Gone:** `accounts.google.com/ListAccounts` (disable-gaia), `www.google.com` entirely (the doodle went with the
  new tab page; suggestions and prefetch went with Google), the cut components' checks and downloads.
- **chrome://newtab** (start, a new window, `Target.createTarget`): the tab's document is `about:blank` (0 requests);
  the tab keeps `chrome://newtab` as its virtual URL, so the shell's tab row read "chrome://newtab" (since
  2026-12-06 it reads "New Tab", [sidebar-tabs](../features/sidebar-tabs.md)).
- **Search prefetch** is gone too: Brave's prepopulated entry doesn't ask for it. The owner had kept it for Google.
- **Components left** (chrome://components after 480 s, all "Updated"): Captcha Providers, Certificate Error
  Assistant, CRLSet, Crowd Deny, File Type Policies, Hyphenation, MEI Preload, Origin Trials, PKI Metadata, Safety
  Tips, Subresource Filter Rules, Trust Token Key Commitments. Widevine not checked: the dev build has no
  `enable_widevine` (the release args have it, and the filter doesn't list its id).
- Page traffic after Enter (`search.brave.com/api/feedback`, `/go/v1`, `cdn.`/`imgs.search.brave.com`) is Brave's
  results page itself (`blink_resource_loader`), not the browser.
- No crash: chrome://settings/people ("You and Google" with "Your Koan", Google services, import), the profile
  button, chrome://settings/search (Brave), with `--search-engine-choice-country=DE` (EEA: no choice screen, Brave)
  and `BB` (a country whose list has no Brave: still Brave). On the first start TemplateURLService writes the default
  into the profile as the user's value, so the default is what fresh profiles start with, not a value that follows
  later Koan changes.
- MV2: uBlock Origin 1.77.4's MV2 release, loaded unpacked, is enabled with `unsupportedManifestVersion: false` and no
  deprecation warning; it runs its background page, shows its "page blocked" document for
  `pagead2.googlesyndication.com/...` and fails a page's `fetch` of `www.google-analytics.com/collect`. An unpacked
  extension also needs developer mode on (`unsupportedDeveloperExtension`), an upstream rule unrelated to MV2.

## The extension update check for the built-in uBlock Origin (2026-12-10, #843)

The host table above can't show it: the extension updater posts to the same `update.googleapis.com/service/update2/json`
as the component updater. Measured on the base's Linux build (65dbe56e7), headless, a throwaway profile,
`--net-log-capture-mode=Everything --disable-quic` so the TLS bytes are in the log: the first start sends no extension
check (the updater's start-up check runs before uBlock is installed); every later start sends one, about 3 s after
start, with only `{"appid":"koancjiblbkecmacjenahiifpijdapjl","installedby":"internal","version":"1.77.4",...}` plus OS,
CPU flags, RAM and versions, and Google answers `error-unknownApplication`; then every ~5 h. Since #843 the updater
skips that ID (`extension_updater.cc.patch`); `scripts/e2e/ublock_no_update_check.py` checks a build. What a fresh
profile still sends to Google by itself after that: the component updater (by design), the spellcheck dictionary
download (`redirector.gvt1.com`, kept by the owner) and Widevine's download on builds with `enable_widevine`.

The args files pin `use_official_google_api_keys = false` and empty keys (#843). An unbranded build still reads keys
from the environment (`GOOGLE_API_KEY`, `GOOGLE_DEFAULT_CLIENT_ID`/`_SECRET`), `--gaia-config`, the
`--oauth2-client-id`/`-secret` switches, the `OverrideAPIKey` feature and, on macOS, the app's Info.plist
(`google_apis/api_key_cache.cc`); a user who sets one opts in. Re-measure if any of them is ever set by Koan.

## Left for the owner

All answered on 2026-12-06 ([owner](../decisions/2026-12-06-owner-answers-shell-base.md)); results in the section
above. Spellcheck dictionary download kept. Still open:

- Brave's search URL carries `source=csChrome` (Chromium's data for engines picked on its choice screen), so Brave
  counts Koan's searches as Chrome choice-screen ones.
