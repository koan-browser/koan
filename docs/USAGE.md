# Using Koan

Koan is a keyboard-first browser on Chromium: tabs in a sidebar, a URL bar that also runs commands, and room for
local AI agents to work in tabs of their own. This page describes the rebuilt Koan (the new base, Chromium 159) as
it is today. It is an alpha: Linux first, several features of the older builds are not back yet.

The older builds (`develop`, Chromium 158) are described in this file's
[history on `develop`](https://github.com/koan-browser/koan/blob/develop/docs/USAGE.md).

## Installing the Linux build

Linux x86-64, as a Flatpak. The first alpha of the new base is published as the
[`alpha-linux`](https://github.com/koan-browser/koan/releases/tag/alpha-linux) pre-release once it is cut (not yet
as of 2026-12-06): `Koan-<version>-<commit>-x86_64.flatpak`. Install it for your user and start it:

```sh
flatpak install --user --reinstall ./Koan-*.flatpak
flatpak run dev.koan.Koan
```

- It has the same app id as the older builds, so it replaces an installed Koan and opens the same profile
  (`~/.var/app/dev.koan.Koan/config/koan`).
- No updates yet: install a newer bundle the same way. There is no Flatpak repository for the new base.

## Installing the macOS build

Not yet. The Mac build of the new base hasn't been built or tried on a Mac. Where this page
says Ctrl, the Mac build will use Cmd, except for the few keys the shortcuts table gives a Mac key of their own.

## Layout

- **Sidebar** on the left: compact-mode, back, forward and reload buttons and the window buttons at the top; the URL
  bar under them; the tab list; a footer with extensions, downloads, bookmarks, your profile and the app menu.
  The profile button lists your other profiles (a click switches to one) and can add a profile, open the Guest
  profile, customize or close this one and manage them all. Tabs are always vertical. Middle click closes a tab; right click opens Chrome's tab menu.
- **The page** sits in a rounded card next to the sidebar.
- **URL bar**: type an address or a search (Brave Search). Open tabs match as "Switch to tab". It also runs
  commands: type a few letters of one ("reload", "settings", "split") or start with `>` to list them all. Commands
  you use rise above the results over time. The star bookmarks the page; the button on the left shows site
  information and permissions; a zoom chip shows when the page isn't at 100%.
- **Ctrl+L and Ctrl+T** float the URL bar over the page. Ctrl+T makes a new tab only once you pick a result; Esc
  makes nothing, and so does Ctrl+W, which closes that bar and leaves the tab behind it open. A new window on a
  blank tab (Ctrl+N, Ctrl+Shift+N, the first start) opens with the URL bar floating, ready to type in; what you
  pick opens in that tab.
- **Compact mode** (Ctrl+S, or the sidebar's top-left button) hides the sidebar; move the pointer to the left edge
  to peek at it. Each window keeps its own state, also across restarts. On macOS the window buttons go with the
  sidebar and come back when it peeks.
- **Pinned tabs** sit above a line at the top of the tab list. Drag a tab across the line, press Ctrl+Shift+D, or
  use the tab menu to pin or unpin. A pinned tab remembers its page: closing it (Ctrl+W, its close button, middle
  click) sends it back to that page and unloads it instead of closing it; the tab menu's Close removes the pin. A
  slash before its title means it has browsed away; hover its icon for a back arrow home. Pins are shared by every
  window of the profile.
- **Essentials**: up to 12 pinned tabs shown as tiles above the pinned rows. Drag a pinned row up, or use "Add to
  Essentials" in the tab menu.
- **Bookmarks panel** (Ctrl+Shift+B, or the footer's bookmark button) replaces the tab list with your bookmarks as
  one list, with folders and search. Ctrl+D bookmarks the page and opens a small editor under the star. Esc goes
  back to the tabs. Chrome's bookmark manager (`chrome://bookmarks`) handles big reorganisations.
- **Split view**: two tabs side by side (Ctrl+Alt+V; macOS `⇧⌘\`) or stacked (Ctrl+Alt+H; macOS ⇧⌘-) in one card;
  Ctrl+Alt+U (macOS ⌃⇧-) unsplits.
  Drag the divider to resize, double click it to reset. Splits come back after a restart.
- **Downloads button** in the footer shows up when there's a download from the last 24 hours, with a progress ring
  while anything downloads. Click it for the list (pause, resume, open, show in folder). Ctrl+J opens all downloads.
- **History**: Ctrl+H (Chrome's history page).
- **Incognito**: Ctrl+Shift+N. The window is dark and shows an "Incognito" chip in the footer.
- **Tabs come back** after every restart and after a crash. With several profiles, every profile's windows come
  back. The profile picker opens from "Manage Koan profiles"; tick its "Show on startup" to see it at every start.
- **Site prompts** (camera, location, notifications) show as Chrome's bubble under the site-information button. A
  tab's row shows when it plays sound (click to mute) or uses the camera, microphone or screen.

## Keyboard shortcuts

Koan uses Zen's keys where it has the feature, and Chrome's everywhere else. A page that handles a key itself
(Ctrl+S in a document editor, say) keeps it; Ctrl+T, Ctrl+W, Ctrl+N, Ctrl+Tab and quitting always go to the browser.

| Key (Linux) | macOS | Does |
|---|---|---|
| Ctrl+S | ⌘S | Compact mode on or off |
| Ctrl+Alt+Shift+S | ⌥⇧⌘S | Save page |
| Ctrl+Shift+C | ⇧⌘C | Copy the page's address |
| Ctrl+Shift+L | ⌥⌘C | Inspect element (DevTools) |
| Ctrl+Shift+D | ⇧⌘D | Pin or unpin the tab |
| Ctrl+Shift+B | ⇧⌘B | Bookmarks panel |
| Ctrl+Alt+V / Ctrl+Alt+H / Ctrl+Alt+U | `⇧⌘\` / ⇧⌘- / ⌃⇧- | Split side by side / stacked / unsplit |
| Ctrl+T | ⌘T | URL bar for a new tab |
| Ctrl+L | ⌘L | URL bar (Alt+D too) |
| Ctrl+D | ⌘D | Bookmark this page |
| Ctrl+W, Ctrl+Shift+T | ⌘W, ⇧⌘T | Close tab, reopen closed tab |
| Ctrl+N, Ctrl+Shift+N | ⌘N, ⇧⌘N | New window, new Incognito window |
| Ctrl+Tab, Ctrl+1-8, Ctrl+9 | ⌃Tab, ⌘1-8, ⌘9 | Next tab, tab by position (Essentials count first), last tab |
| Ctrl+F, Ctrl+P, Ctrl+R | ⌘F, ⌘P, ⌘R | Find, print, reload |
| Ctrl+H, Ctrl+J | ⌘Y, ⇧⌘J | History, downloads |
| Ctrl+Shift+Delete | ⇧⌘⌫ | Clear browsing data |
| F11, F12 | ⌃⌘F, ⌥⌘I | Full screen, DevTools |
| Ctrl+Q | ⌘Q | Quit |

Keys are not configurable yet.

## Ad blocking (uBlock Origin)

Every profile gets uBlock Origin (gorhill's Manifest V2 release, unmodified), on from the first start. You can turn it
off or remove it in `chrome://extensions`, and that sticks; a newer
Koan updates it and keeps your settings. It stays out of Incognito unless you allow it there.
When Koan starts, web pages (the tabs it restores among them) wait until uBlock Origin is ready to filter them, for
at most 10 seconds. Starting Koan with `--disable-features=KoanUBlockStartupHold` turns that wait off.

## Importing from another browser

Type "import" in the URL bar (the **Import browser data** command), or go to Settings > You and Google > Import
bookmarks and settings. Chrome's import dialog lists:

- Chromium-based browsers Koan finds (Google Chrome, Chromium, Brave, Helium, Vivaldi, Microsoft Edge, native or
  Flatpak), one entry per profile: bookmarks and history only.
- Firefox, and a bookmarks HTML file (Chrome's own importer).

Koan doesn't offer to import on first start.

## Agent control

Local AI agents (Claude Code, OpenCode, Codex, any MCP client) can use Koan through
[OpenCode Browse](https://github.com/anomalyco/browse): they open background tabs of their own, read and act on
pages and take screenshots while you keep working. Koan doesn't ship Browse; today you build its extension and load
it in `chrome://extensions` (Developer mode, Load unpacked), then pair it with `browse pair`.

- Agents stay out of your tabs. An agent can drive only the tabs it opened, tabs those pages opened, and tabs you
  lend it. Anything else is refused.
- A dot on a tab's icon (and on its group) shows an agent is driving it. Agent tabs open in a collapsed "Agents"
  group; your active tab and window focus don't change.
- **Lend a tab**: "Let agent use this tab" in the URL bar's commands (when one agent extension is installed), or
  "Let <extension> use this tab" in the tab menu. A lend is one visible session: the extension has 60 seconds to attach
  while the tab stays on the same origin, or the lend expires. Once attached (the dot shows), the session continues
  across sites until the agent lets go, you stop it, or the tab is discarded; after that, the tab is yours again.
- **Stop and resume**: "Stop agent in this tab" or "Stop all agents" (URL bar commands, tab menu). A stopped tab
  refuses that agent until you lend it again, and it is restored after a restart like your other tabs. "Stop all
  agents" also pauses (disables) the agent extensions that held a tab or were attached, so they can't open new tabs,
  and leaves non-agent extensions alone; Koan shows how many were paused and offers **Resume agents** in the URL bar
  and tab menu (or turn them back on in `chrome://extensions`).
- Tabs an agent opened and used are not restored after a restart (including discarded ones), unless you stopped the
  agent in them.

## Privacy defaults

- **Search**: Brave Search, with its suggestions. Pick another engine in Settings > Search engine.
- **No new tab page**: new tabs and windows open `about:blank`.
- **No Google sign-in or sync**: Google account sign-in is disabled in the build.
- **Safe Browsing off** ("No protection"): no lists or URL checks go to Google. Turn it on in Settings > Privacy and
  security > Security.
- **Passwords, addresses and payment methods are not saved** unless you turn saving on in Settings > Autofill and
  passwords.
- **No background Google requests** the user didn't cause: no clock check, no AI Mode, no sign-in promos, and fewer
  components downloaded at start.
- No welcome page and no default-browser question; set Koan as default in Settings > Default browser.

DRM video (Widevine) works: Chromium downloads Google's CDM by itself on first start (`chrome://components`); a
restart may be needed before the first DRM video plays.

## Saved passwords, cookies and the keyring

Koan encrypts saved passwords, cookies and saved card numbers with a key it keeps in your keyring. The key is Koan's
own, never Chromium's, so it isn't shared with a Chromium on the same computer:

- **macOS:** the login keychain item "Koan Safe Storage" (account "Koan").
- **GNOME Keyring, KeePassXC and other Secret Service keyrings:** the item "Koan Safe Storage" (in Seahorse: Passwords
  and Keys > Login), with the attribute `application` = `koan`.
- **KWallet (KDE):** the entry "Koan Safe Storage" in the folder "Koan Keys" of your network wallet.
- With no keyring, or with `--password-store=basic`, Koan falls back to a fixed key, as Chromium does, which protects
  nothing on disk.

These are the names the old build used, so a profile from the old build keeps its passwords and sign-ins.

**Profiles made by new-base builds before this fix** (the alphas since 2026-12-08) used Chromium's item, "Chromium Safe
Storage" (`application` = `chromium`, KWallet folder "Chromium Keys"). Koan doesn't read it: it may belong to a
Chromium on the same computer, and the key is per app, not per profile, so Koan can't tell which profile needs which
key. After the update such a profile is signed out of sites once, and its saved passwords can't be read (on macOS
Chromium's password store deletes them). Tabs, bookmarks and history stay. To keep your passwords, export them before
you update (`chrome://password-manager/settings`, Export passwords), import the file after the update on the same page,
and delete the file. Koan leaves Chromium's item alone; delete it only if no Chromium on this computer uses it.

## Settings

Settings are Chrome's own `chrome://settings`, in a tab: the app menu in the sidebar footer, or the URL bar's
**Settings** command. Rows for parts of Chrome that Koan doesn't show (the bookmarks bar, tab strip position, the side
panel, hover cards, AI features) are hidden. Koan adds no settings of its own yet. Light and dark follow Settings >
Appearance > Mode.
