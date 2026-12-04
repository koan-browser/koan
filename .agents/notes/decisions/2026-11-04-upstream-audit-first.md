# Audit the upstream feature before building on it

> Date: 2026-11-04 · Status: accepted · Decided by: owner

Before building or changing a Koan feature that sits on an upstream Chromium feature (vertical tabs, tab groups, omnibox/NTP, fullscreen, side panel, menus, settings, session restore, profiles/Incognito, bookmarks bar), map the upstream feature from pristine source: every state, pref, command, accelerator, menu item, settings row, saved state, extension API and macOS path. For each, decide lock, override, redirect or reuse, write it down in `upstream/<area>.md`, and make sure no user, old profile or extension can reach a state that breaks Koan's behaviour, with a test for each. On 2026-11-05 the owner added: check what Zen suppresses in Firefox for the same feature, since each has a likely Chromium equivalent.

Why: upstream states Koan didn't know about kept leaking through (old profiles, menu items, extension APIs).

Consequence / code: `../upstream/`, `../upstream/zen-firefox-overrides.md`. Carried into `AGENTS.md` ("Chromium is the foundation"). The Zen-suppression step lost weight once Koan stopped tracking Zen parity on 2026-11-21.
