# Roadmap

> Updated: 2026-12-06 · Decision: [rethink every feature from scratch](../decisions/2026-12-05-rethink-features-from-scratch.md)

Koan is being rethought from the ground up, in this order. Nothing from the current build is ported by default: each
feature gets designed again from what it is for, and the current build is only evidence of what was tried.

1. **How agents work in the repo**: `AGENTS.md` as values, notes laid out by feature
   ([session](../sessions/2026-12-05-agent-setup-revamp.md)). In progress.
2. **The base**: plain Chromium following Stable, plus picked patches from ungoogled-chromium and Helium
   ([decision](../decisions/2026-12-05-chromium-base-picked-patches.md), [research](../research/helium-base.md)).
   Helium as a whole base was decided and then dropped the same day once the shell went Webium.
   - [x] Choose the patches to pick ([research](../research/base-picked-patches.md),
     [owner](../decisions/2026-12-06-owner-answers-shell-base.md)): ungoogled's `extensions-manifestv2` and
     `disable-gaia`, picked unchanged. Later candidates in the research (navigation source param, popups to tabs,
     search engine collection, fingerprinting noise) not taken
   - [x] Measure what the build at the pin sends (net log, fresh profile) before picking; config before patches
     ([finding](../findings/base-network-traffic-2026-12-06.md)); network time, AI Mode eligibility and the new tab
     page's Google bar off by feature override. Then: no ListAccounts (disable-gaia), Brave Search by default, no new
     tab page (`about:blank`), unneeded components cut; nothing goes to `www.google.com` on a fresh profile
   - [x] uBlock Origin bundled into each profile on the new base, Linux verified, Mac unbuilt ([ublock](../features/ublock.md),
     [decision](../decisions/2026-12-06-ublock-new-base.md), agent decision, owner to review; open: the extension
     updater asks Google about Koan's uBO ID)
   - [x] Shell: URL bar placeholder names the search engine, a blank tab reads "New Tab" ([url-bar](../features/url-bar.md))
   - [x] Safe Browsing off; password and autofill saving off by default ([decision](../decisions/2026-12-05-safe-browsing-passwords-off.md))
   - [x] Widevine on the new base, Linux: `enable_widevine` in the dev and release args, CDM from the component
     updater, plays after one restart ([drm-video](../features/drm-video.md))
   - [ ] Widevine on the Mac build of the new base (host verification has no signer yet), with a VMP signature so
     Netflix plays ([#483](https://github.com/koan-browser/koan/issues/483))
3. **The shell** (the browser's "chrome" around web content), split into layers so it is fast to iterate on, without
   rebuilding Chromium for UI work: a Lit WebUI shell on a thin C++ core, after Chromium's Webium. Decided, spike
   first ([decision](../decisions/2026-12-05-shell-lit-webui-webium.md),
   [research](../research/shell-architecture.md)).
   - [x] Clean M159 base, Linux in a container, Webium on, `--koan-shell-source` working
     ([finding](../findings/shell-dev-loop-2026-12-05.md))
   - [x] Shell survives a reload or crash ([finding](../findings/shell-reload-crash-2026-12-05.md))
   - [x] Zen/Arc layout, compact mode, frameless window on Linux, URL bar with Ctrl+L
   - [x] Vertical tab drag, tab close animation, Chrome tab groups (collapse), pinned tiles (now rows, [pinned-tabs](../features/pinned-tabs.md))
   - [x] ~~Spaces as profiles~~: spiked, then dropped ([decision](../decisions/2026-12-05-no-spaces.md))
   - [ ] A best-in-class omnibox ([research](../research/omnibox.md),
     [decision](../decisions/2026-12-05-omnibox-floating-instant.md)): floating bar, Ctrl+T without a tab, Enter
     switches to open tabs, theme colours ([finding](../findings/shell-colours-2026-12-05.md)), commands (">", Tab,
     mixed in) and Tab to search with a keyword chip done; latency at large history cut (key to paint 71 to 56 ms
     seeded, [#740](https://github.com/koan-browser/koan/issues/740), [measured](../findings/omnibox-latency-2026-12-05.md));
     click selects the address, Esc reverts; learns which commands get used
     ([url-bar](../features/url-bar.md), "Command ranking", agent decisions, owner to review); next: row actions (c3)
   - [x] Shell compiled into the binary (`//koan/shell`, `shell/src/BUILD.gn`, in place of upstream Webium's
     frontend); `--koan-shell-source` stays for development
   - [x] Zen/Arc pinned tabs and tiles, per profile ([note](../features/pinned-tabs.md), [model](../decisions/2026-12-06-pinned-set-per-profile.md), agent decision, owner to review)
   - [ ] Agents: start from OpenCode Browse ([research](../research/opencode-browse.md)). First slice on Linux: browse's
     CLI and extension unchanged drive Koan tabs, a dot on agent tabs, screenshots with the window minimized
     ([note](../features/agents.md), [decision](../decisions/2026-12-06-agents-on-opencode-browse.md), agent decision,
     owner to review). Second slice: browser-enforced scope (opened or lent tabs), stop, lend, agent tabs not
     restored ([decision](../decisions/2026-12-06-agent-trust-controls.md), agent decision, owner to review); next:
     how the extension ships (owner), passwords in Blink, per-agent approval
   - [ ] Installable Linux alpha (Flatpak) of the new base: CI and packaging switched on `rethink/v1`; cut as the
     `alpha-linux` pre-release ([linux-ci](../architecture/linux-ci.md), "New base alpha";
     [decision](../decisions/2026-12-06-linux-alpha-new-base.md), agent decision, owner to review)
   - [ ] Mac build of the clean base: CI set up, first run blocked (the fork's Actions are disabled; owner to
     unblock, [decision](../decisions/2026-12-06-mac-new-base-ci.md))
   - [x] Feel pass with recordings: pending tab selection, compact slide, tabs/bookmarks swap, URL bar click and Esc
     ([finding](../findings/shell-feel-pass-2026-12-06.md))
   - [x] Look after Aside's browser: soft rows, raised selection, recessed wells, hairline card
     ([decision](../decisions/2026-12-06-shell-look-after-aside.md)); font not chosen yet
4. **Every feature, from scratch**, on the new base and shell (list below).

## Features to rethink

Each one starts from the question "what is it for, and is it worth its permanent cost?", not from the current code.
Links go to notes on the current build (what it does today, what went wrong), for reference only.

- [ ] Agent control: agents in the user's browser, approval, take-over ([current](../features/agent-control.md))
- [ ] `koan` CLI and agent skill ([current](../features/koan-cli.md))
- [x] Sidebar and tabs, scale and the rows' feel: the tab list is virtual (5000 tabs: a switch 3 s -> 52 ms to the
  frame, shell renderer 858 -> 126 MB, flat from 1000 to 5000), keyboard list, active tab kept in view
  ([note](../features/sidebar-tabs.md), [decision](../decisions/2026-12-06-virtual-tab-list.md),
  [finding](../findings/tab-list-scale-2026-12-06.md)); width, Ctrl+Tab order, close selection and Clear not yet
  rethought, and per-interaction main-thread time is still ~100-200 ms shell-wide
- [ ] Layout modes and compact mode ([current](../features/compact-mode.md))
- [ ] Window frame: traffic lights, corners, glass, gestures ([current](../features/window-chrome.md))
- [ ] URL bar and new tab page ([current](../features/url-bar.md))
- [ ] Bookmarks: sidebar panel, star and Ctrl+D card, first cut in the new shell, needs owner sign-off ([note](../features/bookmarks.md))
- [ ] Command palette ([current](../features/command-palette.md))
- [ ] Keyboard shortcuts ([current](../features/shortcuts.md))
- [ ] Spaces ([current](../features/spaces.md))
- [ ] Profiles and containers per Space, extensions/history/bookmarks per Space ([audits](../upstream/space-containers.md))
- [ ] Remote Spaces: SSH tunnel and proxy per Space ([audit](../upstream/remote-spaces.md))
- [ ] Pinned tabs and Essentials ([current](../features/pinned-essentials.md); new shell: [pinned-tabs](../features/pinned-tabs.md))
- [ ] Folders ([current](../features/folders.md))
- [x] Glance: deferred, M159 has no link preview and Webium can't host a non-tab page without a new core API; owner
  decides build or drop ([note](../features/glance.md),
  [decision](../decisions/2026-12-06-split-view-upstream-glance-deferred.md))
- [x] Split view: Chromium's split tabs drawn by the shell (two cards, divider, focus by click), Zen's keys, restore
  for free ([note](../features/split-view.md),
  [decision](../decisions/2026-12-06-split-view-upstream-glance-deferred.md))
- [ ] Themes and look ([current](../features/themes-look.md))
- [x] Settings: Chrome's page with the AI page and the Appearance and Performance rows the shell doesn't back
  hidden; no Koan settings for now ([note](../features/settings.md),
  [decision](../decisions/2026-12-06-settings-new-base.md))
- [x] Welcome and onboarding: no Koan welcome, Chromium's quiet first run, no default-browser prompt
  ([note](../features/welcome.md), [decision](../decisions/2026-12-06-import-and-first-run.md))
- [x] Library: history, downloads: Chrome's pages and keys for history, downloads and clearing data; a footer
  downloads button and list from Chrome's bubble model; closing with downloads asks ([note](../features/library.md),
  [decision](../decisions/2026-12-06-library-downloads-history.md))
- [x] Media controls, toasts, notifications: site permission prompts show as Chrome's bubbles under the site-info
  button and page info changes them; tab rows show sound (click to mute) and camera/mic/screen in use; the old media
  card, toasts and download animation are not ported; pop-up blocked indicator, geolocation key and tile icons open
  ([note](../features/media-notifications.md), [decision](../decisions/2026-12-06-permissions-media-indicators.md))
- [x] Session restore, tab auto-close, unload: upstream restore and loading policy, the shell no longer loads every
  restored tab or shows discarded tabs dead, auto-close dropped for now ([note](../features/session-restore.md),
  [decision](../decisions/2026-12-06-session-restore-unload.md), [finding](../findings/session-restore-2026-12-06.md));
  the sidebar's slowness at 1000+ tabs is fixed by the virtual tab list (below)
- [ ] Quick window for links from other apps ([current](../features/quick-window.md))
- [ ] Window sync ([current](../features/window-sync.md))
- [x] Import from other browsers: Chrome's dialog (Firefox, bookmarks file), an "Import browser data" URL bar
  command, and Chromium-based browsers (Chrome, Chromium, Brave, Helium, Vivaldi, Edge) as sources in it for
  bookmarks and history; passwords, Arc and a first-run hint for the owner ([note](../features/importer.md),
  [decision](../decisions/2026-12-06-import-and-first-run.md),
  [decision](../decisions/2026-12-06-chromium-import.md))
- [x] Updates: 6-hour check of signed `koan-update.json`, Lit shell update banner ("Update & Restart", inline agent confirmation, release-page fallback), macOS signed `.dmg` swap helper and Linux Flatpak portal self-update, About Koan + `chrome://version` + `--version` showing both Koan and Chromium versions ([note](../features/updates.md), [decision](../decisions/2026-12-16-auto-updates-new-base.md))
- [ ] Ad blocking, uBlock Origin ([current](../features/ublock.md))
- [ ] DRM video, Widevine ([current](../features/drm-video.md))
- [ ] Packaging and release: macOS `.dmg`, Linux Flatpak ([architecture](../architecture/overview.md))

## Current build until it is replaced

The open issues in [koan-browser/koan](https://github.com/koan-browser/koan/issues) describe the current build. The
ones that teach something for the rethink: Chromium rebase cost
([#374](https://github.com/koan-browser/koan/issues/374), [#731](https://github.com/koan-browser/koan/issues/731)),
session data loss ([#676](https://github.com/koan-browser/koan/issues/676),
[#681](https://github.com/koan-browser/koan/issues/681)), scale at 1000+ tabs
([#674](https://github.com/koan-browser/koan/issues/674), [#670](https://github.com/koan-browser/koan/issues/670)),
untested C++ ([#719](https://github.com/koan-browser/koan/issues/719),
[#659](https://github.com/koan-browser/koan/issues/659)).
