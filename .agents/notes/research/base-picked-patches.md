---
name: base-picked-patches
description: Shortlist of ungoogled-chromium and Helium patches for Koan's M159 base, each with size, whether it applies, the config that could replace it, and Widevine risk; a recommendation, not a decision
---

# Picked patches for the M159 base: shortlist

> Date: 2026-12-06 · Status: research; owner picked `extensions-manifestv2` and `disable-gaia` the same day ([answers](../decisions/2026-12-06-owner-answers-shell-base.md)), both now in `patches/` unchanged

Input to the roadmap's "choose the patches to pick" ([roadmap](../product/roadmap.md),
[decision](../decisions/2026-12-05-chromium-base-picked-patches.md), earlier
[Helium research](helium-base.md)). Measured traffic it answers to:
[base-network-traffic](../findings/base-network-traffic-2026-12-06.md).

Sources: ungoogled-chromium has no 159 tag yet; draft PR
[#4083](https://github.com/ungoogled-software/ungoogled-chromium/pull/4083), head `66abce4` "Update to Chromium
159.0.8154.58" (109 patches). Helium has no M159 release; `main` `9182fe6` (0.22.7, on 158.0.8127.107). "Applies" =
`git apply --check` against Koan's `chromium/src` (159.0.8154.59 with Koan's patches). Clones and the per-patch table
were in `.tmp/base/patchpick/` (not committed).

## Plain Chromium 159 facts

- **Manifest V2 needs a patch.** `ShouldDisableLegacyExtensions()` (`extensions/browser/manifest_v2_handler.cc`)
  returns true unless a test-only enabler is set; the `ExtensionManifestV2Availability` policy and the MV2 features are
  gone. Checked in source.
- **uBlock Origin (MV2) can't come from the Web Store**: Google removed MV2 items (UNVERIFIED date 2026-08-31). Full uBO
  = MV2 patch + the GitHub release, as the current build does ([ublock](../features/ublock.md),
  [audit](../upstream/manifest-v2-ublock.md)). uBO Lite (MV3) installs from the Web Store with no patch.
- Variations, UMA, crash upload, domain reliability, RLZ are already off in an unbranded non-official build, so
  ungoogled's patches for them change nothing.

## Candidates

| Patch (source, licence) | Does | Size | Applies | Config instead | Widevine / extensions |
| --- | --- | --- | --- | --- | --- |
| `extensions-manifestv2` (ungoogled, BSD) | Lets MV2 extensions install and run | +1/-21, 4 files | yes, no deps | none | none |
| `disable-gaia` (ungoogled) | Empties `GaiaAuthFetcher::CreateAndStartGaiaFetch`: no ListAccounts or any Gaia fetch | +0/-47, 1 | yes | none: `signin.allowed=false` still sends ListAccounts (measured) | none for the Web Store (anonymous); Google sign-in gone |
| `remove-navigation-source-param` (ungoogled) | Drops `source=chrome.ob/rb` from search URLs | +0/-17, 1 | yes | none | none |
| `add-flag-to-convert-popups-to-tabs` (ungoogled) | `window.open` popups open as tabs | +6, 2 | only without its chrome://flags hunk | none | none |
| `add-flag-for-search-engine-collection` (ungoogled) | Stops sites auto-adding search engines (OpenSearch) | +32/-10, 5 | only without its chrome://flags hunk | none found | none |
| `disable-ai-search-shortcuts` (ungoogled) | Removes @gemini/@aimode/@page starter packs | +4/-26, 2 | yes | mostly `kAimEnabled` off (applied) + Gemini off | none |
| `add-flags-for-referrer-customization` (ungoogled) | Referrer trimming switches | +128/-19, 11 | without flag hunk | only `enable_referrers` (all or nothing) | low: some sites check referrer |
| `fingerprinting-flags-client-rects-and-measuretext` (Bromite via ungoogled) | Noise on getClientRects/measureText | +101/-2, 19 | needs ungoogled flag scaffolding | none | none; Bromite licence provenance unclear |
| Helium `noise/*` (GPL-3.0) | Per-site canvas/audio/hardware noise | +542/-54, ~75 | no: Helium feature chain, M158 | none | none |
| Helium `spoof-chrome-ua-brand` (GPL-3.0) | UA-CH brand "Google Chrome" | +1/-5, 1 | yes | none | none; site-compat call |
| Helium `ublock-*` (6) | uBO as a component extension | +404/-50, 46 + imputnet uBO fork | no | Koan's bundled release | needs imput's servers |

ungoogled's `add-flag-*` patches chain through `chrome/browser/ungoogled_flag_entries.h` and need
`add-ungoogled-flag-headers` and `add-components-ungoogled`. Picking one alone means dropping its flag hunk, which
breaks "kept unchanged"; Koan would set the switch itself instead.

## Skip

- Break Widevine or extension install: domain substitution, `disable-webstore-urls`, `0005-disable-default-extensions`
  (removes `WebstoreInstaller` download), `block-trk-and-subdomains`, Helium `proxy-extension-downloads`,
  `component-updates`.
- `block-requests`: also kills the spellcheck dictionary download.
- `disable-gcm`: breaks Web Push; GCM not in the measured traffic.
- `fix-building-without-safebrowsing` (+50/-1805, 125 files), `remove-unused-preferences-fields` (-3384, 228 files):
  huge; the Safe Browsing pref default does the job.
- Helium `disable-ai.patch` (-657, 59 files): build-level removal; features and policy cover it.
- No-ops for an unbranded build: `disable-autofill-download-manager`, `disable-update-pings`, `disable-rlz`,
  `disable-crash-reporter`, `disable-domain-reliability`, `disable-fetching-field-trials`, `disable-mei-preload`.
- Not wanted: `doh-changes`, `Remove-EV-certificates`, `disable-download-quarantine`; all UI and branding patches.

## Config instead of patches (candidates, not applied)

Helium's `disable-google-features` and ungoogled's `0006-modify-default-prefs` are mostly default flips Koan can do in
`koan_feature_overrides.cc` / `koan_privacy_defaults.cc`: `kGlic`, `kLensOverlay`, `kEnableCompose`,
`kOptimizationHints`, `kBrowsingTopics`, `kConversionMeasurement`, `kPreconnectToSearch`; prefs for hyperlink auditing,
background mode, third-party cookies, `can_make_payment`, translate offer, WebRTC IP handling; FedCM / WebOTP features;
`network::features::kReduceAcceptLanguage`; Global Privacy Control (`universal_optout` features + pref). Each needs a
net-log or behaviour check before it goes in.

## Recommendation (owner decides)

1. `extensions-manifestv2`, unchanged: the only way to run uBO; or keep the current build's one-line hook. One of them.
2. `disable-gaia`: the only measured way to stop ListAccounts at start; costs Google sign-in (which needs API keys
   Koan doesn't have anyway).
3. `remove-navigation-source-param`: tiny, no config.
4. Popups to tabs and search-engine collection: product calls; hand-port without the flag hunk or a Koan hook.
5. Fingerprinting noise: later, once Helium is on M159, if wanted; costs flag scaffolding.
