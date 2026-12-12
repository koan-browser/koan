# Koan agent notes

Committed agent memory: product direction, features, architecture, upstream audits, design, decisions, research,
findings, and what was discussed with the user. Agents are the main writers and readers; maintainers read it too, so
keep it navigable. User docs live in [`docs/`](../../docs), the contributor process in
[CONTRIBUTING.md](../../CONTRIBUTING.md), the values that drive all of it in [AGENTS.md](../../AGENTS.md).

Code wins. When a note and the code disagree, fix the note in the same change.

## How to read

1. This file, to find the area.
2. [product/overview.md](product/overview.md) for what Koan is and why; [product/roadmap.md](product/roadmap.md) for
   what matters now.
3. The feature note for the code you are about to touch, in [features/](features/), and the `upstream/` audit it
   links if the feature sits on a Chromium feature.
4. [architecture/overview.md](architecture/overview.md) for cross-cutting work: the fork, patches, builds, CI.
5. [decisions/](decisions/README.md) when a note says "decided" and you need the why.

## Map

| Dir                               | Holds                                                                                                 |
| --------------------------------- | ----------------------------------------------------------------------------------------------------- |
| [product/](product/)              | Overview (what, who, positioning, non-goals) and roadmap                                              |
| [features/](features/)            | One note per feature: Product / Flow / Tech / Decisions / Open questions, status and code on top      |
| [architecture/](architecture/)    | The fork and patch layer, build, Chromium releases, macOS and Linux CI, Mac setup, releasing, testing |
| [upstream/](upstream/)            | Audits of the Chromium feature under each Koan feature: states, prefs, Mac paths, lock/override/reuse |
| [design/](design/)                | Larger designs too long for a feature note (agent control, glass, icons, looks, onboarding port)     |
| [decisions/](decisions/README.md) | Dated decision log (`YYYY-MM-DD-slug.md`) with an index                                               |
| [research/](research/)            | Zen reference (spec, behaviour, icons, colours), upstream and competitor research. Input, not policy  |
| [findings/](findings/)            | Reviews, audits, comparisons and lessons. [values.md](findings/values.md) holds standing lessons      |
| [sessions/](sessions/)            | Dated logs of substantial user and agent discussions: asked, found, decided, proposed                |
| [history/](history/)              | Frozen archive: the original plan, old status, old agent brief and decision list. Don't update        |

## Features

| Feature                                              | Area                                                                    |
| ---------------------------------------------------- | ----------------------------------------------------------------------- |
| [sidebar-tabs](features/sidebar-tabs.md)             | Sidebar, vertical tab list, tab menu and drag, Ctrl+Tab, last-tab close |
| [compact-mode](features/compact-mode.md)             | Compact mode, single and multiple toolbar layouts, the content card     |
| [window-chrome](features/window-chrome.md)           | Traffic lights, window controls, corners, glass, window drag, gestures  |
| [url-bar](features/url-bar.md)                       | URL pill and floating bar, omnibox rows, zero suggest, new tab page     |
| [bookmarks](features/bookmarks.md)                   | Bookmarks panel in the sidebar, URL bar star, Ctrl+D editor             |
| [command-palette](features/command-palette.md)       | Command palette and command registry                                    |
| [shortcuts](features/shortcuts.md)                   | Zen shortcut table, shortcut editor                                     |
| [spaces](features/spaces.md)                         | Spaces: switching, swipe, Space bar and menus, moving tabs              |
| [pinned-tabs](features/pinned-tabs.md)               | Pinned tabs and tiles in the new shell: per profile, close sends home   |
| [pinned-essentials](features/pinned-essentials.md)   | Old build: pinned tabs and the Essentials grid                          |
| [folders](features/folders.md)                       | Tab folders                                                             |
| [glance](features/glance.md)                         | Glance link previews                                                    |
| [split-view](features/split-view.md)                 | Split view                                                              |
| [themes-look](features/themes-look.md)               | Theme picker, Space themes, Zen and shadcn looks, accent, fonts, icons  |
| [settings](features/settings.md)                     | Chrome's chrome://settings, dead rows hidden, no Koan settings          |
| [welcome](features/welcome.md)                       | First run: no Koan welcome, Chromium's quiet first window           |
| [library](features/library.md)                       | Library: history, downloads, Spaces                                     |
| [media-notifications](features/media-notifications.md) | Media controller, toasts, notifications, downloads animation          |
| [session-restore](features/session-restore.md)       | Koan session data, crash restore, tab auto-close and unload, power      |
| [quick-window](features/quick-window.md)             | Quick window for links opened from other apps                           |
| [window-sync](features/window-sync.md)               | Keeping windows in sync                                                 |
| [agents](features/agents.md)                         | Agents through OpenCode Browse: agent tab dots, minimized-window capture |
| [agent-control](features/agent-control.md)           | Old build: agent gateway, agent containers, take-over, pairing          |
| [koan-cli](features/koan-cli.md)                     | Old build: the `koan` tool and relay                                    |
| [importer](features/importer.md)                     | Import from other browsers: Chrome's dialog; Chromium profiles next  |
| [remote-profiles](features/remote-profiles.md)       | SSH remote profiles: a profile whose localhost is your Linux box        |
| [updates](features/updates.md)                       | In-app updates on macOS and Linux                                       |
| [ublock](features/ublock.md)                         | Built-in uBlock Origin                                                  |
| [drm-video](features/drm-video.md)                   | Widevine and VMP signing                                                |

These notes describe the **current build**. Every feature is being rethought from scratch and nothing is ported by
default ([decision](decisions/2026-12-05-rethink-features-from-scratch.md)); the to-do list is in the
[roadmap](product/roadmap.md). When a feature is redesigned, its note is rewritten for the new design.

## How to write

**One owner per fact.** Put a fact in the one file that owns it and link from everywhere else; copies drift.

| You did or learned                         | Write it in                                                                                     |
| ------------------------------------------ | ----------------------------------------------------------------------------------------------- |
| Changed a feature's behaviour              | Its feature note: Status, `Updated:`, Tech, code pointers. Same change as the code              |
| Mapped an upstream Chromium feature        | `upstream/<area>.md`, linked from the feature note                                             |
| User made a decision                       | `decisions/YYYY-MM-DD-slug.md`, a row in [decisions/README.md](decisions/README.md), a bullet in the feature's Decisions |
| Proposed something the user hasn't decided | A decision file with `Status: proposed`, or the feature's Open questions                        |
| Substantial discussion or research session | `sessions/YYYY-MM-DD-slug.md`: asked, found, decided, proposed, preferences observed            |
| Zen, competitor or upstream research       | `research/<topic>.md` with sources and dates. Ideas marked as ideas                             |
| Review finding, audit, hard-won lesson     | `findings/<topic>.md`; standing lessons in [findings/values.md](findings/values.md)             |
| Build, CI or machine quirk                 | The matching `architecture/` note                                                               |
| New feature area                           | Copy [features/_template.md](features/_template.md), add a row above                            |
| New work decided                           | A GitHub issue in `koan-browser/koan`, linked from the roadmap and the feature note             |
| Priority change                            | [product/roadmap.md](product/roadmap.md), only after the user approves                          |

Style:

- Feature notes keep language apart: Product and Flow in product language, Tech in implementation language.
- Terse, dense, exact names. Tables and bullets over prose. No emojis.
- Claims about current behaviour are checked against code. Research, proposals and unmeasured numbers are marked as
  such.
- Dates are absolute (`2026-12-05`), never "yesterday".
- Accepted decisions are never rewritten; a new file supersedes them.
- Nothing personal or secret: no keys, tokens, personal paths or data. The repo is public.
- `history/` is frozen; summarise into current notes instead of editing it.
- Screenshots and videos don't go in the repo (history keeps them forever): attach them to the PR or issue and link.
