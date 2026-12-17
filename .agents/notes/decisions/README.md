# Decisions

One file per decision, newest last. Never rewrite an accepted decision; supersede it with a new file and mark the old one superseded.

File: `YYYY-MM-DD-slug.md`, with the decision as its title, then `> Date: · Status: · Decided by:`, what was decided, `Why:`, and `Consequence / code:` with paths, issue and PR links and the feature note. When a decision is superseded, only its Status line changes.

Statuses:

- **accepted**: in force.
- **superseded by `[x](x.md)`**: replaced; the linked file says what holds now.
- **proposed**: written down, not yet decided.
- **deferred**: decided to do later; the file says when or what triggers it.

Decided by: **owner** (the product owner), **maintainer**, or **agent (reviewed)** (an agent's design, accepted in review).

| Date | Decision | Status |
| --- | --- | --- |
| 2026-10-18 | [Build on Chromium's own vertical tabs and split view](2026-10-18-build-on-upstream-vertical-tabs-and-split-view.md) | accepted |
| 2026-10-18 | [Koan is a Chromium fork with a native C++ Views UI](2026-10-18-chromium-fork-native-views-ui.md) | accepted |
| 2026-10-18 | [Compact mode uses Koan's own controller, not ImmersiveModeController](2026-10-18-compact-mode-own-controller.md) | accepted |
| 2026-10-18 | [Change upstream through small hook patches, not chromium_src shadowing](2026-10-18-hook-patches-not-chromium-src.md) | accepted |
| 2026-10-18 | [The product is named Koan](2026-10-18-name-koan.md) | accepted |
| 2026-10-18 | [Track Chromium main](2026-10-18-track-chromium-main.md) | superseded by [Follow Chromium release branches](2026-11-02-follow-chromium-release-branches.md) |
| 2026-10-19 | [Koan feature names are globally unique and kKoan-prefixed](2026-10-19-feature-names-kkoan-prefixed.md) | accepted |
| 2026-10-19 | [Flag metadata for koan-* flags is deferred](2026-10-19-flag-metadata-deferred.md) | deferred |
| 2026-10-19 | [The floating URL bar is the real toolbar, narrowed](2026-10-19-floating-url-bar-is-real-toolbar.md) | accepted |
| 2026-10-19 | [Glance opens on Alt+click, decided in blink](2026-10-19-glance-alt-click-via-blink.md) | accepted |
| 2026-10-19 | [Restore the last session by default](2026-10-19-restore-last-session-by-default.md) | accepted |
| 2026-10-19 | [Single toolbar is the default layout](2026-10-19-single-toolbar-default-layout.md) | accepted |
| 2026-10-19 | [Zen's shortcuts win where they collide with Chrome's](2026-10-19-zen-shortcuts-win-collisions.md) | accepted |
| 2026-10-19 | [Zen's surfaces come from colours and the MultiContentsView card, not new views](2026-10-19-zen-surfaces-via-colours-and-card.md) | accepted |
| 2026-10-20 | [Koan's settings are a separate chrome://koan-settings page driven by a C++ table](2026-10-20-settings-page-koan-settings-webui.md) | superseded by [Koan's settings live inside chrome://settings](2026-11-11-settings-inside-chrome-settings.md) |
| 2026-10-20 | [shadcn/ui is Koan's default look, Zen's look an option](2026-10-20-shadcn-default-look.md) | superseded by [Zen's look is the default](2026-11-03-zen-look-is-default.md) |
| 2026-10-21 | [Ctrl+T opens the URL bar without creating a tab](2026-10-21-ctrl-t-opens-url-bar-without-tab.md) | accepted |
| 2026-10-21 | [macOS is the main platform; Linux is only the agents' build and test bench](2026-10-21-macos-primary-linux-test-bench.md) | superseded by [One product on macOS and Linux](2026-11-27-one-product-macos-and-linux.md) |
| 2026-11-02 | [Follow Chromium release branches](2026-11-02-follow-chromium-release-branches.md) | accepted |
| 2026-11-02 | [Keep the native Views architecture](2026-11-02-keep-native-views-architecture.md) | accepted |
| 2026-11-02 | [The Library is a child widget that slides over the page](2026-11-02-library-panel-child-widget.md) | accepted |
| 2026-11-02 | [macOS only, for the owner's own use, with no official releases](2026-11-02-macos-only-no-official-releases.md) | superseded by [Tagged alpha releases](2026-11-20-tagged-alpha-releases.md) and [Linux ships as a Flatpak nightly](2026-11-26-linux-flatpak-nightly.md) |
| 2026-11-02 | [Koan's own logic gets unit and browser tests, not only e2e scripts](2026-11-02-unit-and-browser-tests.md) | accepted |
| 2026-11-02 | [Window dragging from the page watches the page's mouse events, not a hit test](2026-11-02-window-drag-from-page-mouse-events.md) | accepted |
| 2026-11-03 | [Every build and test runs on the owner's Mac through the Mac build loop](2026-11-03-mac-only-builds.md) | superseded by [Builds run only in GitHub Actions](2026-11-26-builds-only-in-ci.md) |
| 2026-11-03 | [Zen's look is the default, shadcn an optional look](2026-11-03-zen-look-is-default.md) | superseded by [shadcn is the default look](2026-11-11-shadcn-default-zen-optional.md) |
| 2026-11-03 | [Port Zen from its source and match it exactly, built better](2026-11-03-zen-parity-rule.md) | superseded by [Koan no longer tracks Zen parity](2026-11-21-no-zen-parity.md) |
| 2026-11-04 | [Subagents run on Opus at medium effort](2026-11-04-subagents-opus-medium.md) | superseded by [Subagents run on Sonnet or Haiku](2026-11-06-subagents-sonnet-haiku.md) |
| 2026-11-04 | [Audit the upstream feature before building on it](2026-11-04-upstream-audit-first.md) | accepted |
| 2026-11-06 | [Subagents run on Sonnet or Haiku, chosen by how hard the task is](2026-11-06-subagents-sonnet-haiku.md) | superseded by [Agent instructions are values and principles](2026-12-05-agent-instructions-are-values.md) |
| 2026-11-06 | [Write every change so the next Chromium rebase is mechanical and breaks loudly](2026-11-06-upgrade-safe-code.md) | accepted |
| 2026-11-07 | [An agent is approved per client, by key, until revoked or 30 days pass](2026-11-07-agent-approval-per-client.md) | accepted |
| 2026-11-07 | [Agent control's limits are user settings with safe defaults](2026-11-07-agent-limits-are-user-settings.md) | accepted |
| 2026-11-07 | [Agent control is on by default ("Agent ready"), and free when idle](2026-11-07-agent-ready-on-by-default.md) | accepted |
| 2026-11-07 | [The agent Space is a tab group in the user's profile, sharing its logins](2026-11-07-agent-space-shares-logins.md) | superseded by [Agent Spaces are containers](2026-11-10-agent-spaces-are-containers.md) |
| 2026-11-07 | [The koan CLI does lifecycle and the relay; agent-browser does page actions](2026-11-07-cli-lifecycle-agent-browser-actions.md) | superseded by [Speed comes from fewer, cheaper agent turns](2026-11-19-speed-from-fewer-agent-turns.md) |
| 2026-11-07 | [Agents never reach Incognito](2026-11-07-no-incognito-for-agents.md) | accepted |
| 2026-11-07 | [Koan refuses remote debugging on the default profile, as Chrome 136+ does](2026-11-07-refuse-remote-debugging-on-default-profile.md) | accepted |
| 2026-11-10 | [Agent Spaces are containers inside the user's profile](2026-11-10-agent-spaces-are-containers.md) | superseded by [Agents use the browser as the user does](2026-11-11-agents-use-browser-as-user-does.md) |
| 2026-11-10 | [Folders are Koan's own model, drawn by upstream's tab strip](2026-11-10-folders-own-model.md) | accepted |
| 2026-11-10 | [Research upstream first, check statically, then push](2026-11-10-research-before-coding.md) | accepted |
| 2026-11-11 | [Agents use the browser as the user does](2026-11-11-agents-use-browser-as-user-does.md) | accepted |
| 2026-11-11 | [A pill click never floats the URL bar](2026-11-11-pill-click-never-floats-url-bar.md) | accepted |
| 2026-11-11 | [Koan's settings live inside chrome://settings; chrome://koan-settings only redirects](2026-11-11-settings-inside-chrome-settings.md) | accepted |
| 2026-11-11 | [shadcn is the default look; Zen's look is an option](2026-11-11-shadcn-default-zen-optional.md) | accepted |
| 2026-11-12 | [Glance settings reach blink on the command line, then are pushed live](2026-11-12-glance-settings-reach-renderers-live.md) | accepted |
| 2026-11-19 | [The agent pill shows only on the tab an agent controls](2026-11-19-agent-indicator-on-controlled-tab.md) | accepted |
| 2026-11-19 | [Agents find Koan through an opt-in setup, never silent writes](2026-11-19-agents-find-koan-opt-in.md) | accepted |
| 2026-11-19 | [`koan` is the only way agents get into the browser](2026-11-19-koan-cli-only-way-in.md) | accepted |
| 2026-11-19 | [koan pair asks for every capability by default](2026-11-19-koan-pair-asks-every-capability.md) | accepted |
| 2026-11-19 | [Navigating to a page that returns an HTTP error succeeds](2026-11-19-navigate-succeeds-on-http-errors.md) | accepted |
| 2026-11-19 | [Compact mode drops the floating sidebar's corner views](2026-11-19-no-floating-sidebar-corners-in-compact.md) | accepted |
| 2026-11-19 | [Agent speed comes from fewer, cheaper turns, done natively](2026-11-19-speed-from-fewer-agent-turns.md) | accepted |
| 2026-11-19 | [Controls in the sidebar's top row are client area](2026-11-19-top-row-controls-are-client-area.md) | accepted |
| 2026-11-19 | [The URL pill carries Zen's extension actions, Copy link and Extensions button](2026-11-19-url-pill-is-zens.md) | accepted |
| 2026-11-20 | [A paused agent resumes by itself once the user stops using its tab](2026-11-20-agent-auto-resume.md) | accepted |
| 2026-11-20 | [Agents use the user's autofill, and never read the secrets](2026-11-20-agents-use-autofill-never-read-secrets.md) | accepted |
| 2026-11-20 | [Agent screenshots are small by default, without costing accuracy](2026-11-20-cheap-agent-screenshots.md) | accepted |
| 2026-11-20 | [An official ThinLTO+PGO build, offered as a stable update only](2026-11-20-official-build-thinlto-pgo.md) | accepted |
| 2026-11-20 | [One capture path for every tab: copy the drawn frame, scaled on the GPU](2026-11-20-one-capture-path.md) | accepted |
| 2026-11-20 | [Koan publishes tagged alpha releases](2026-11-20-tagged-alpha-releases.md) | accepted |
| 2026-11-21 | [The final payment click is the user's](2026-11-21-final-payment-click-is-users.md) | accepted |
| 2026-11-21 | [Koan no longer tracks Zen parity](2026-11-21-no-zen-parity.md) | accepted |
| 2026-11-26 | [Builds run only in GitHub Actions](2026-11-26-builds-only-in-ci.md) | accepted |
| 2026-11-26 | [Linux x86_64 ships as a Flatpak nightly built by CI](2026-11-26-linux-flatpak-nightly.md) | accepted |
| 2026-11-27 | [Koan is one product on macOS and Linux](2026-11-27-one-product-macos-and-linux.md) | accepted |
| 2026-12-05 | [Agent instructions are values and principles, not rules](2026-12-05-agent-instructions-are-values.md) | accepted |
| 2026-12-05 | [Rethink every feature from scratch; port nothing by default](2026-12-05-rethink-features-from-scratch.md) | accepted |
| 2026-12-05 | [Koan builds on Helium, not plain Chromium](2026-12-05-helium-base.md) | superseded by [plain Chromium plus picked patches](2026-12-05-chromium-base-picked-patches.md) |
| 2026-12-05 | [The shell is a Lit WebUI over a thin C++ core, modelled on Chromium's Webium](2026-12-05-shell-lit-webui-webium.md) | accepted direction, spike first |
| 2026-12-05 | [Koan stays on plain Chromium and picks patches from ungoogled-chromium and Helium](2026-12-05-chromium-base-picked-patches.md) | accepted |
| 2026-12-05 | [Safe Browsing off; password and autofill saving off by default](2026-12-05-safe-browsing-passwords-off.md) | accepted |
| 2026-12-05 | [The dev switch that loads the shell from outside the binary ships in every build](2026-12-05-shell-dev-switch-every-build.md) | accepted |
| 2026-12-05 | [Start the new Koan clean on Chrome Stable M159, Linux first, built locally in a container](2026-12-05-clean-base-m159-linux-first.md) | accepted |
| 2026-12-05 | [Spaces are native Chrome profiles; swipe between them; a Space can have its own window](2026-12-05-spaces-are-profiles.md) | superseded by [no Spaces](2026-12-05-no-spaces.md) |
| 2026-12-05 | [No Spaces: the sidebar is tab groups, vertical tabs and pinned tabs; the omnibox comes first](2026-12-05-no-spaces.md) | accepted |
| 2026-12-05 | [The omnibox floats from the keyboard, opens instantly, and owns tab switching](2026-12-05-omnibox-floating-instant.md) | accepted (built in part) |
| 2026-12-05 | [Koan always reopens the user's tabs, on restart and after a crash](2026-12-05-always-restore-tabs.md) | accepted |
| 2026-12-06 | [Pinned tabs are Chrome's pinned tabs plus a pinned URL, shown as rows; closing one sends it home](2026-12-06-pinned-tabs-model.md) | accepted with changes ([owner answers](2026-12-06-owner-answers-shell-base.md)) |
| 2026-12-06 | [Owner's answers: Zen shortcuts, one bookmarks list, pinned tiles per profile, MV2 and disable-gaia, Brave Search, no new tab page, components cut](2026-12-06-owner-answers-shell-base.md) | accepted |
| 2026-12-06 | [Owner's answers: hide tab-position and reading-list leftovers, pinned close loads in background, Ctrl+Shift+B, work order](2026-12-06-owner-answers-leftovers-order.md) | accepted |
| 2026-12-06 | [Pins and tiles are one list per profile; every window has an unloaded tab for each](2026-12-06-pinned-set-per-profile.md) | agent decision, owner to review |
| 2026-12-06 | [The new base's first Linux alpha is a separate pre-release, not a tagged release; Widevine in every Linux build](2026-12-06-linux-alpha-new-base.md) | agent decision, owner to review |
| 2026-12-06 | [Agents drive Koan through OpenCode Browse unchanged; Koan adds only what a browser can](2026-12-06-agents-on-opencode-browse.md) | proposed (agent decision, owner to review) |
| 2026-12-06 | [Koan enforces agent scope, stop and restore in the browser; passwords wait for a renderer fix](2026-12-06-agent-trust-controls.md) | proposed (agent decision, owner to review) |
| 2026-12-06 | [The Mac CI builds the new base on rethink/v1; Widevine without host verification](2026-12-06-mac-new-base-ci.md) | agent decision, owner to review |
| 2026-12-06 | [Shell look after Aside: shape and depth from aside.com, not its features](2026-12-06-shell-look-after-aside.md) | accepted |
| 2026-12-06 | [uBlock Origin on the new base: Koan's installer from existing hooks, upstream's Safety Check acknowledgement](2026-12-06-ublock-new-base.md) | agent decision, owner to review |
| 2026-12-06 | [Session restore, unloading and closing unused tabs: upstream's policies, no Koan features on top](2026-12-06-session-restore-unload.md) | agent decision, owner to review |
| 2026-12-06 | [The sidebar's tab list is virtual: only rows near the viewport are in the DOM](2026-12-06-virtual-tab-list.md) | agent decision, owner to review |
| 2026-12-06 | [History and downloads: Chrome's pages, plus a footer downloads button from Chrome's bubble model](2026-12-06-library-downloads-history.md) | agent decision, owner to review |
| 2026-12-06 | [Split view is Chromium's split tabs drawn by the shell; Glance is deferred](2026-12-06-split-view-upstream-glance-deferred.md) | agent decision, owner to review |
| 2026-12-06 | [Site permissions are Chrome's bubbles under the site-info button; tab rows show sound and capture](2026-12-06-permissions-media-indicators.md) | agent decision, owner to review |
| 2026-12-06 | [Settings: Chrome's page with the rows Koan's shell doesn't back hidden; no Koan settings](2026-12-06-settings-new-base.md) | agent decision, owner to review |
| 2026-12-06 | [Import and first run: Chrome's importer and a calm first window; a Chromium-profile importer is next](2026-12-06-import-and-first-run.md) | agent decision, owner to review |
| 2026-12-06 | [Import from Chromium-based browsers: bookmarks and history as sources in Chrome's import dialog](2026-12-06-chromium-import.md) | agent decision, owner to review |
| 2026-12-06 | [The local official Mac build (ThinLTO + PGO) is not on the new base](2026-12-06-no-local-official-build.md) | agent decision, owner to review |
| 2026-12-06 | [CI checks only what the new base has; no release workflow until old-build users are moved](2026-12-06-ci-release-new-base.md) | agent decision, owner to review |
| 2026-12-06 | [The new base replaces develop's old build; later old-build work dropped](2026-12-06-rethink-replaces-develop.md) | owner |
| 2026-12-06 | [uBlock's zip goes into the Mac framework only, through one line in chrome/BUILD.gn](2026-12-06-ublock-mac-framework-only.md) | accepted |
| 2026-12-06 | [Mac keys that clash with macOS or Chrome take Aside's, Arc's or Chrome's own](2026-12-06-mac-keys-after-aside.md) | accepted |
| 2026-12-08 | [SSH remote profiles: a profile's own proxy pref carries the tunnel](2026-12-08-ssh-remote-profiles.md) | accepted (owner); slice 1, 2 and 3 (Flatpak) choices: agent decision, owner to review; slice 3 amended after #828's review (owner, 2026-12-10) |
| 2026-12-10 | [The new base's integration branch is a second trusted base line, and nothing is published from it](2026-12-10-new-base-trusted-line.md) | accepted (owner's instruction; base rule agent decision, owner to review) |
| 2026-12-10 | [With several profiles, a start reopens their windows; the profile picker is not shown first](2026-12-10-no-profile-picker-on-start.md) | agent decision, owner to review |
| 2026-12-16 | [6-hour auto-updates and Koan + Chromium version in About on the Webium base](2026-12-16-auto-updates-new-base.md) | accepted |
| 2026-12-16 | [Semantic Chrome Material 3 surface tokens and unified active states in the Webium shell](2026-12-16-shell-semantic-tokens-active-states.md) | agent decision, owner to review |
