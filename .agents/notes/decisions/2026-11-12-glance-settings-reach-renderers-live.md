# Glance settings reach blink on the command line, then are pushed live

> Date: 2026-11-12 · Status: accepted · Decided by: agent (reviewed)

Glance's on/off and activation method are profile prefs (`koan.glance.enabled`, `koan.glance.activation_method`). Blink decides the click's disposition, so each renderer gets the method as a switch when it starts, and on a change the browser pushes it to every renderer over Koan's channel-associated `koan.mojom.RendererSettings`, so open pages follow at once. The value lives in its own component so blink and chrome/renderer share one copy. The browser re-reads the prefs live: a click Glance declines is reopened with what its modifier means without Glance, so a stale renderer never yields a bare popup.

Why: not `blink::RendererPreferences`: a new field there is a mojom, traits and struct patch, it is per WebContents (every tab, Glance page and extension page would need a sync), and the navigation-policy hook has no frame to read it from. The value is per process anyway. The first version, a feature parameter, couldn't be a setting.

Consequence / code: `src/common/koan_glance_trigger.cc`, `src/common/koan_renderer_settings.mojom`, `src/browser/koan_renderer_switches.cc`, `patches/chrome/browser/chrome_content_browser_client.cc.patch`. Builds on [Glance opens on Alt+click](2026-10-19-glance-alt-click-via-blink.md). Related: https://github.com/koan-browser/koan/issues/37, https://github.com/koan-browser/koan/issues/326, https://github.com/koan-browser/koan/pull/367, [glance](../features/glance.md), [settings](../features/settings.md).
