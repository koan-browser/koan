# Safe Browsing off; password and autofill saving off by default

> Date: 2026-12-05 · Status: accepted · Decided by: owner

In the remade Koan, Safe Browsing is off, and saving passwords and autofill data is off by default, as in
ungoogled-chromium and Helium.

Why: privacy defaults for the new base. Safe Browsing checks talk to Google; saved passwords and form data are data
the browser keeps about the user.

Consequence: set by configuration (pref defaults, feature overrides, GN args), not patches, per
[the base decision](2026-12-05-chromium-base-picked-patches.md). The current build's agent autofill fills from saved
passwords and cards, so it has nothing to fill unless the user turns saving on; agent autofill is rethought with
the rest ([roadmap](../product/roadmap.md)). Related: [agent-control](../features/agent-control.md).

Done 2026-12-06: `src/browser/koan_privacy_defaults.cc` sets the defaults of `safebrowsing.enabled`,
`credentials_enable_service`, `autofill.profile_enabled` and `autofill.credit_card_enabled` to false. No upstream
extension point sets a profile pref's default, so it is called from a two-line hook at the end of chrome's
`RegisterProfilePrefs()` (the current build's `OverrideUpstreamProfilePrefDefaults` sat in the same place). A user's
own choice and enterprise policy still win. Verified in chrome://settings and a net log
([finding](../findings/base-network-traffic-2026-12-06.md)).
