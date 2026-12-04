# Glance opens on Alt+click, decided in blink

> Date: 2026-10-19 · Status: accepted · Decided by: agent (reviewed)

With Glance on, an Alt-only link click becomes `kNavigationPolicyNewPopup` in blink, a policy link clicks never produce otherwise, and the browser opens it as Glance. Synthesized Alt+clicks and `window.open()` keep upstream behaviour. This replaced the first cut's Shift+click trigger.

Why: Zen's trigger is Alt+click, and only blink knows the click's modifiers at the point the disposition is decided.

Constraint: blink core links its own copy of `//koan/browser:features` in component builds, so a Koan feature may be read in one process type only (browser or renderer) unless its target is an exported component.

Consequence / code: `patches/third_party/blink/renderer/core/loader/navigation_policy.cc.patch`. Related: https://github.com/koan-browser/koan/pull/17, [glance](../features/glance.md).
