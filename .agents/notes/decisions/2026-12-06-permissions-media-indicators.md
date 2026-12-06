# Site permissions are Chrome's bubbles under the site-info button; tab rows show sound and capture

> Date: 2026-12-06 · Status: agent decision, owner to review · Decided by: agent, on roadmap stage 4 ("Media
> controls, toasts, notifications")

- **Permission prompts are Chrome's own bubbles, anchored to the shell's site-info button.** In the Webium window
  every user-initiated request (notifications, geolocation, camera/mic, clipboard, multiple downloads) waited
  unseen: Chrome picked its location-bar chip because Webium's stub location bar says it is drawn, and nothing draws
  that chip (`WebUIPermissionDashboard` publishes its state through `LocationBar::OnChanged()`, a no-op in the stub).
  The stub now says it isn't drawn (one line in the existing `webui_stub_location_bar.cc` patch), so Chrome falls
  back to `PermissionPromptBubble`, which already anchors to the shell's `kLocationIconElementId`. Smallest fix, all
  of Chrome's prompt logic (one-time grants, embargo, quiet UI rules, clickjacking guard) stays upstream's. Rejected
  for now: drawing Chrome's chip in the shell's URL pill (upstream's WebUI toolbar has the mojom and C++ for it,
  `toolbar_ui_service.cc`, but wiring it into Webium is a project, and the bubble already works); page-modal prompts
  (would replace Chrome's prompt views, i.e. own upstream logic).
- **Answers are kept and changed in Chrome's page info.** The site-info button opens Chrome's page info bubble,
  which lists every permission set for the site with toggles and "Reset permissions"; changing one there works.
  Nothing Koan-specific.
- **Tab rows show sound and capture from Chrome's tab alert states.** The tab strip API already sends
  `alert_states` (TabAlertController) with each tab. A row shows a speaker while the page plays or is muted; clicking
  it mutes or unmutes the tab (`koanSetTabMuted` → Chrome's `SetTabAudioMuted`, reason `kAudioIndicator`, as Chrome's
  tab audio button). The icon flips in the click's frame; the core's update confirms. A row shows camera,
  microphone and screen icons in the theme's error colour while the site uses them. Indicators aren't buttons: page
  info changes the permission. Keyboard: the URL bar's "mute site" command (Chrome's `IDC_WINDOW_MUTE_SITE`).
- **The old build's media card, toasts, download animation and sidebar notification are not ported.** Chrome's
  global media controls, media keys/MPRIS and OS notifications already work without them; each is a feature to
  argue for again, later, on its own.
- **Gaps left, written down rather than built** (see the feature note): no "pop-up blocked" or "downloads blocked"
  indicator (the blocking works; the user can allow in page info / site settings); no geolocation in-use icon (not a
  tab alert state in M159); tiles (Essentials) show no sound icon; Chrome's "reload to apply" infobar after a page
  info change isn't shown; geolocation itself fails on builds without a Google API key ("Failed to query location
  from network service").
