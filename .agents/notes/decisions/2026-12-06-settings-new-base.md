# Settings on the new base: Chrome's page, dead rows hidden, no Koan settings

> Date: 2026-12-06 · Status: agent decision, owner to review · Decided by: agent, on roadmap stage 4 ("Settings")

Checked first, on screen in the Webium shell with a fresh profile: every chrome://settings section, and what each
doubtful row does when flipped (screenshots `.tmp/s4-settings/shots/`, not committed). Show home button on and
Bookmarks bar "Always show" changed nothing in the window; side panel position "Left" left the shell's panel on the
right (`app.css` places it); Customize your toolbar opened Chrome's toolbar-pinning panel for a toolbar the shell
doesn't have. Theme and Mode do work: "Use Classic" offers Mode (Light / Dark / Device), and the shell, its page card
and chrome://settings follow it; the profile's theme colour tints the shell.

- **Settings stay Chrome's chrome://settings, with the rows Koan's shell doesn't back hidden.** Why: everything left
  there works through Chromium's own prefs and services; a second page or a re-skin is permanent cost the old build
  already paid (`develop`'s Koan panes, row table and restyle). Hidden: the AI innovations page (Google's AI Mode
  and Workspace link); in Appearance: Customize your toolbar, Show home button, Bookmarks bar, Show tab search
  button, the two tab-groups-in-bookmarks-bar rows, Tab strip position, side panel position, tab hover preview
  card, split view drag-and-drop to window edges (Views-only); in Performance: performance issue alerts (a toolbar
  chip), inactive tabs appearance (a ring the shell doesn't draw), the hover-card link.
- **How: upstream's `pageVisibility` where it covers a row, a `hidden` attribute where it doesn't.** No prefs or
  policies help: a policy greys a row out under "managed by your organization", and a pref default doesn't remove
  a row. Koan has no `settings_ui.cc` hook on the new base, and adding one would only feed load-time flags the
  templates don't read, so it would not save the template patches. Three WebUI patches, data only (REBASE row).
- **Kept, though Google- or Chrome-shaped:** "You and Google" (holds profile name, avatar and colour, which work, and
  Import); Google services (its "Improve search suggestions" drives Brave suggestions; "Make searches and browsing
  better" is off); Safety Check (it flags Safe Browsing off, which is true and the user's to change; it also checks
  extensions, unused permissions and the version); Security's Safe Browsing radios (off by
  [decision](2026-12-05-safe-browsing-passwords-off.md), still the user's choice); Search engine (Brave by default,
  works); Memory Saver (discarding works in the core); On startup; Ctrl+Tab MRU (upstream's `SelectNextTab`; not
  confirmed on screen); Languages and Translate (Translate's bubble is not checked in the shell).
- **No Koan settings, and no Koan section.** Compact mode is a key and a button; agents' access is granted and
  revoked where agents act ([agent trust controls](2026-12-06-agent-trust-controls.md)); uBlock Origin has its own
  options page. A Koan section would need a settings patch plus a handler; it waits for a setting that clearly needs
  one.
- **Known wrong text, left:** Safety Check's passwords card says "Your organization turned off saving passwords"
  whenever saving is off (upstream ties the wording to the pref, not to policy; Koan's default makes everyone see
  it); "No search results found" links to "Google Chrome help". Both need string overrides Koan doesn't have yet.

Consequence: [settings](../features/settings.md) describes the new page.
