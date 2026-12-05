---
name: base-network-traffic-2026-12-06
description: What the M159 Koan build sends with a fresh profile, what each request is, and which config turns it off; before and after Koan's privacy defaults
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

## Left for the owner

- **ListAccounts**: take ungoogled's `disable-gaia.patch` (kills Google sign-in too), or find and stop its caller.
- **Doodle**: Koan's own new tab page (the shell may not want chrome://newtab at all) or a patch.
- **Search suggestions and search prefetch** while typing: user action, but each key goes to Google, and prefetch
  loads the results page with cookies before Enter. ungoogled turns suggestions off by default.
- **Spellcheck dictionary** download at start: off means no spellcheck until the user picks a language.
- **Components** Koan may not need (each is a feature override or a patch to `RegisterComponentsForUpdate`):
  Optimization Guide models and hints, OnDeviceHeadSuggest, Actor Safety Lists, Amount Extraction, Crowd Deny and File
  Type Policies (Safe Browsing helpers), MEI Preload, WASM TTS, Zxcvbn. Keep CRLSet, PKI Metadata, Origin Trials,
  Hyphenation, Subresource Filter, Widevine.
