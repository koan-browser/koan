# Koan stays on plain Chromium and picks patches from ungoogled-chromium and Helium

> Date: 2026-12-05 · Status: accepted · Decided by: owner (conditional: "if Helium is a bigger problem, not have it; pull the patches that make sense"), agent's assessment

Koan builds on plain Chromium, following Stable, and carries a picked set of patches from ungoogled-chromium and
Helium where each earns its place. Supersedes [Helium as the base](2026-12-05-helium-base.md), decided the same day.

Why: the shell became a Lit WebUI after Chromium's Webium ([decision](2026-12-05-shell-lit-webui-webium.md)). Most of
what Helium adds over ungoogled-chromium is its own Views UI (vertical tabs, compact mode, split view, pins,
onboarding), which the new shell replaces, and which patches the same Chromium UI files Webium lives in. What is left
of Helium's value (privacy defaults, Manifest V2, uBlock Origin, fast releases) is available as individual patches,
without a weekly full rebuild per Helium revision, a dependency on imput's servers (Widevine, filter lists), or
Helium's UI patches to switch off.

Consequence:
- The picked patches live in Koan's patch layer like Koan's own, each with a row saying where it came from and why.
- Configuration first: most privacy defaults are a GN arg, a pref default or a feature override, not a patch, and
  several ungoogled patches change nothing in an unbranded build. Measure what plain Chromium at the pin actually
  sends (a net log of a fresh profile) before picking anything.
- Candidates ([research](../research/helium-base.md)): ungoogled-chromium's privacy patches where config can't do it
  (BSD-3), and its Manifest V2 patch as the fallback to a one-line hook. uBlock Origin: install the official release
  as an ordinary extension, as the current build does; Helium's bundling is about 1.2k lines, a forked uBO and filter
  lists from imput's servers, so it is not a small piece. Skip patches that break what Koan needs: ungoogled's domain
  substitution, Web Store and component-updater changes break Widevine and extension install.
- Picked patches are kept unchanged, with source tag, licence and reason, so a break is fixed by taking the source's
  refreshed copy.
- Safe Browsing off, password and autofill saving off by default
  ([decision](2026-12-05-safe-browsing-passwords-off.md)).
- Widevine is required (owner, 2026-12-05): DRM video must play, Netflix included. Widevine comes through Chromium's
  component updater, so no picked patch may break the component updater or Widevine's download, and release builds
  need a VMP signature for Netflix on the Mac ([#483](https://github.com/koan-browser/koan/issues/483),
  [drm-video](../features/drm-video.md)).
- Koan must take Chrome Stable point releases within days itself; it has taken none since 2026-11-11.
