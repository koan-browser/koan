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

- **Sidebar** on the left or right (Settings > Appearance > Sidebar position, or the URL bar command "Move sidebar to
  other side"): compact-mode, back, forward and reload buttons and the window buttons at the top; the URL bar under
  them; the tab list; a footer with extensions, downloads, bookmarks, your profile and the app menu. Drag the
  sidebar's inner edge to resize it between 212 px and 480 px (double-click the divider to reset, or focus it and use
  ArrowLeft, ArrowRight, Home and End). The profile button lists your other profiles (a click switches to one) and can
  add a profile, open the Guest profile, customize or close this one and manage them all. Tabs are always vertical.
  Middle click closes a tab; right click opens Chrome's tab menu.
- **The page** sits in a rounded card next to the sidebar.
- **URL bar**: type an address or a search (Brave Search). Open tabs match as "Switch to tab". It also runs
  commands: type a few letters of one ("reload", "settings", "split") or start with `>` to list them all. Commands
  you use rise above the results over time. The star bookmarks the page; the button on the left shows site
  information and permissions; a zoom chip shows when the page isn't at 100%.
- **Ctrl+L and Ctrl+T** float the URL bar over the page. Ctrl+T makes a new tab only once you pick a result; Esc
  makes nothing, and so does Ctrl+W, which closes that bar and leaves the tab behind it open. A new window on a
  blank tab (Ctrl+N, Ctrl+Shift+N, the first start) opens with the URL bar floating, ready to type in; what you
  pick opens in that tab.
- **Compact mode** (Ctrl+S, or the sidebar's toggle button) hides the sidebar; move the pointer to the edge where the
  sidebar sits to peek at it. Each window keeps its own state, also across restarts. On macOS the window buttons go
  with a left sidebar and come back when it peeks; with the sidebar on the right they stay hidden at rest so the page
  keeps full height, and appear in a 34 px top bar when the pointer reaches the top edge.
- **Reorder tabs** by dragging them in the sidebar. Esc, or letting go anywhere outside the sidebar (over the page,
  outside the window), puts the tab back where it was: a tab never tears off into a new window. The tab menu's "Move
  tab to new window" and "Move tab to another window" move it to another window.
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

## Connect a profile over SSH

A profile can load everything through a computer you reach over `ssh`, so that `localhost:3000` in that profile is
that computer's port 3000 and nothing in it loads from your own network. Other profiles stay direct.

- **Connect**: type "ssh" in the URL bar and pick **Connect over SSH**, or click the profile button at the foot of the
  sidebar and pick **Connect over SSH…**. Give the host as you would to `ssh`: `box`, `me@203.0.113.5:2222`, or a
  `Host` from your `~/.ssh/config` (the dialog offers those as you type). Enter connects, Escape cancels. If Koan
  can't use the host, the dialog comes back and says why. Koan runs `/usr/bin/ssh` itself, with your own config,
  keys and agent (in the Linux Flatpak, with less: below).
- **Everything goes through it**: every page of the profile, `localhost` included, and its Incognito windows. Names
  are looked up on that computer. While the connection is down the profile's pages show Chromium's proxy error page;
  they never load directly.
- **The dot** next to the profile button shows the connection: green connected, yellow connecting or reconnecting,
  red failed (or a policy, a command-line switch or an extension sets the proxy instead, so Koan doesn't run the
  connection), grey not running. Its tooltip says why; a click gives the host and state, ssh's last error line,
  **Reconnect** and **Stop using <host>**, which makes the profile direct again at once, with the proxy settings it
  had before (connect again to undo it; an extension whose proxy control Koan removed doesn't get it back). In compact mode a thin line of the dot's colour runs along the window's left edge.
- **ssh's questions** (a password, a one-time code, a key passphrase, an unknown host key) appear in a dialog in the
  profile's windows, its Incognito windows included, one question at a time: if ssh asks something new before the
  last question was answered, the new question replaces it. Koan passes the answer to ssh and keeps nothing; every
  answer field is masked. If ssh can't take an answer (more than 1023 bytes), the dialog says so and asks again. When
  ssh asks again for a password or passphrase right after you gave one, the dialog says "That didn't work. Try
  again." (ssh doesn't say why). Escape cancels the question shown. On a small window the dialog keeps the
  fingerprint, the field and the buttons whole and only ssh's text scrolls. The window's close button still works
  while a question is open; closing the window cancels the question. A host key is never accepted for you: the dialog, "Trust this host key?", says which
  host the profile connects to and shows the key's fingerprint in full; trust it only if it matches the key of the
  host ssh names. **Don't Trust** is the default button, so Enter refuses, and **Trust** ignores clicks for a moment
  after the dialog appears. When a question arrives and none of the profile's windows is in front, the window asks
  for your attention where the desktop supports it (X11). If no window can ask (all of them closed or reloading for
  15 seconds), Koan cancels the question and stops ssh; it never sends an empty answer.
- The connection starts with the profile's first tab, reconnects with a growing wait after a drop, a wake or a
  network change, and stops 30 seconds after the last tab closes and when Koan quits. Tabs that failed while it
  connected reload once it is up.
- If an extension controlled the profile's proxy, Koan takes that control away while the profile is remote and the
  dot's menu names the extension.
- On a shared computer, remember that while connected the local end of the tunnel (a port on `127.0.0.1`) can be
  used by any program on this computer, as with a manual `ssh -D`.

### In the Linux Flatpak

Koan on Linux is a Flatpak, and its sandbox lets ssh see only part of your setup. Koan runs the Flatpak runtime's
own `ssh` (OpenSSH 10.6), with:

- **Your SSH agent**, and only the keys it holds. The sandbox can't read your private key files, so a key that isn't
  in the agent can't be used. Add it with `ssh-add ~/.ssh/<key>` before you connect (once per login, or let your
  agent load it: GNOME's agent offers the keys in `~/.ssh` that have a `.pub` file next to them by itself; KDE runs
  `ssh-agent`, where you add keys with `ssh-add`, for example from an autostart script). The agent must be running
  when Koan starts (Koan sees the `SSH_AUTH_SOCK` your desktop session had then); if you start it later or it
  restarts, restart Koan.
- **Your `~/.ssh/config`**, read-only, and nothing else it names. `Include` of another file, an `IdentityFile`, an
  `IdentityAgent` socket other than `SSH_AUTH_SOCK`, and a `ProxyCommand` program that isn't in the runtime don't
  work there.
- **Your `~/.ssh/known_hosts`**, read-only. Koan checks host keys against it. A host key you trust in Koan's dialog
  is saved in Koan's own file, `~/.var/app/dev.koan.Koan/config/koan/KoanSsh/known_hosts` (or `KoanSsh/known_hosts`
  in the folder `--user-data-dir` names), not in yours; for a host your own file lists, only your file counts, so a
  key that differs from it always fails. If your config sets `UserKnownHostsFile /dev/null` or `none` for a host,
  Koan saves nothing either: it asks about the host's key on every connection, as ssh would.
- **When a host's key has changed**, the dot's menu says which file holds the old key. If it is Koan's own file (a
  key you trusted in Koan), the menu offers **Forget the saved key for <host>**: it removes that host from Koan's
  file only and connects again, and Koan then asks about the new key in the usual dialog. Do this only if you know
  the host was reinstalled or re-keyed. If the old key is in your own `known_hosts`, the menu names that file and
  Koan leaves it alone: remove the old key in a terminal on your computer (`ssh-keygen -R <host>`), then restart
  Koan (`ssh-keygen -R` writes a new file, see below).
- **Passwords, one-time codes and host keys** still go through Koan's dialog. A key passphrase can't be asked for:
  ssh never reads the key file.

What the dot says when the Flatpak is why:

| The dot says | Why | What to do |
| --- | --- | --- |
| Koan in the Flatpak can only use keys your SSH agent holds, and none is reachable | No agent reached the sandbox, or it stopped | Start your agent, `ssh-add` your key, restart Koan |
| … and it holds none | The agent has no keys | `ssh-add` your key, then Reconnect |
| The host refused the keys your SSH agent holds | The right key isn't in the agent | `ssh-add` that key, then Reconnect |
| Your ssh config names a key file the Flatpak can't read | `IdentityFile` with `IdentitiesOnly yes`: ssh then offers only that file's key, and it can't see the file or its `.pub` | `ssh-add` that key and drop `IdentitiesOnly yes` for the host |
| The host name wasn't found. In the Flatpak ssh sees `~/.ssh/config` but not the files it Includes | The `Host` is in an included file | Move that `Host` into `~/.ssh/config` |
| Your ssh config's ProxyCommand runs a program that Koan's Flatpak doesn't have | `cloudflared`, `tailscale` and the like aren't in the runtime | Use `ProxyJump` (ssh itself) if you can |
| Your `~/.ssh/config` or known_hosts was replaced after Koan started | An editor or `ssh-keygen -R` wrote a new file; the sandbox keeps the old one, so Koan starts no connection until then | Restart Koan |
| SSH isn't available: this Flatpak can't reach your SSH agent | The sandbox's `ssh-auth` permission is off (for example `flatpak override --nosocket=ssh-auth`) | `flatpak override --user --socket=ssh-auth dev.koan.Koan`, restart Koan |

`ProxyJump` works (it runs the same ssh), but Koan's own host-key rules don't reach the jump host: ssh starts the
jump's ssh with your config alone. Its key is checked by your config's `StrictHostKeyChecking` for that host and
against your own `known_hosts` only. With `ask` (the default) its question comes to Koan's dialog, on every start if
your file doesn't list it, since the trust can't be saved; with `accept-new` or `no` for the jump host, ssh takes its
key without asking. Set `StrictHostKeyChecking ask` or `yes` for jump hosts you rely on. `Match exec` runs its command
inside the sandbox, where most commands don't exist: such a test fails, so a `Match exec` block doesn't apply and a
`Match !exec` block does. Adding a line to `~/.ssh/config` or `known_hosts` is seen at once; saving a new copy of the
file (most editors do, and so does `ssh-keygen -R`) is seen after a restart, and until then Koan starts no
connection. If `~/.ssh/config` or `known_hosts` didn't exist when Koan started, the sandbox doesn't have it until the
next start.

Your `~/.ssh/config` can run programs, in the Flatpak as outside it: a `ProxyCommand`, a `Match exec` command and a
`PKCS11Provider` library run with Koan's permissions, so whoever can change that file can run code as Koan. In the
Flatpak that is more than your shell has: Koan's sandbox holds your SSH agent, Koan's cookies and saved data. Keep
`~/.ssh/config` writable only by you, and don't give another Flatpak app write access to it. Koan turns off for its
tunnel what it never needs, whatever the config says: agent and X11 forwarding (`ForwardAgent no`, `ForwardX11 no`),
`Tunnel`, a `KnownHostsCommand` and a `LocalCommand`. Your own `LocalForward` and `RemoteForward` for the host still
apply.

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
