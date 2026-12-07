# Using Koan

Koan is a macOS browser (Apple Silicon) built on Chromium with Zen's way of
working: tabs in a sidebar, the page as a floating card, Spaces, Glance and
compact mode, plus [agents](#agent-control) that work in tabs of their own.
Everything web-facing is plain Chromium (rendering, DevTools, extensions,
`chrome://` pages). To install it, see
[Installing the macOS build](#installing-the-macos-build).

## Shortcuts

Koan uses Zen's default shortcuts (Zen shortcuts version 21), in their macOS
form: Zen's "accel" is ⌘ on a Mac, and Zen's Firefox-based macOS differences
are followed. Where Zen deliberately rebinds a key that Chrome uses, Koan
follows Zen; the last column says what the key did in Chrome. Everything not
listed behaves as in Chrome.

| Action | Keys | Chrome had |
|---|---|---|
| Toggle compact mode | ⌘S | Save Page (now ⌘⌥⇧S, also in File) |
| Show the sidebar in compact mode | ⌘⌥S | |
| Next / previous Space | ⌘⌥→ / ⌘⌥← | Tab switching (still ⌃Tab, ⌃⇧Tab, ⇧⌘[ and ⇧⌘]) |
| Space 1 to 10 | ⌃1 … ⌃9, ⌃0 | macOS's Switch to Desktop 1-4, if you turned those on in System Settings |
| Split view: side by side / stacked / grid (two panes in Chromium: side by side) | ⌘⌥V / ⌘⌥H / ⌘⌥G | ⌘⌥H: Hide Others |
| Unsplit | ⌘⌥U | View Source (now ⌘U) |
| New split with an empty tab | ⌘⇧* | |
| New tab (opens the URL bar; the tab opens with what you pick) | ⌘T | New-tab page |
| Edit the address | ⌘L, or click the URL pill | |
| Copy the page's URL (every selected tab's, one per line); as Markdown | ⌘⇧C; ⌘⇧⌥C | Inspect element (now ⌘⌥L; ⌘⌥C still works) |
| Pin / unpin tab (pinned to its Space) | ⌘⇧D | Bookmark All Tabs |
| Close tab; a pinned tab or Essential instead goes back to its pinned URL, unloads and switches away | ⌘W | |
| Close all unpinned tabs (in the Space; keeps the selected one; ⌘⇧T reopens the last closed tab, one per press) | ⌘⇧K | |
| Glance a link | ⌥-click (trigger method in Koan's settings) | (⌥-click downloaded the link) |
| Expand Glance to a tab | ⌘O while Glance is open | Open File (unbound, as in Zen) |
| Close Glance | Esc (twice while typing in the page), or click the dimmed page | |
| Save page | ⌘⌥⇧S | |
| Open / close the Library | ⌥⇧L | |
| Library: History; Downloads | ⌘Y or ⌘⇧H; ⌘J (Firefox's) | History page; Downloads page (⌘⇧J) |
| New window; New Blank Window (no Spaces, not synced) | ⌘N (Chrome's); ⌘⇧N | New Incognito Window (now ⌘⇧P) |
| New Quick Window (Arc's Little Arc: the URL bar, for a quick window) | ⌘⌥N | New Split View |
| New private window | ⌘⇧P | |
| Inspect element | ⌘⌥L, ⌘⇧L | Downloads (⌘⌥L), collapse of the vertical tab strip (⌘⇧L); ⌘⌥C still works |
| Mute site | ⌃M (Control, as in Firefox) | |
| View Source; Bookmark Manager | ⌘U; ⇧⌘O (Firefox's, which Zen keeps) | ⌘⌥U (Unsplit's now); ⌘⌥B |
| Stop loading | ⌘. and the stop button, not Esc (Zen leaves Esc unbound) | Esc |
| Bookmarks sidebar | ⌘B | |
| Reading mode | ⌘⌥R | |
| Settings (Koan's panes and Chromium's, one page; Zen's "Open Preferences") | ⌘, | Preferences… (hidden; it opened the same page) |
| **Koan only:** switch single / multiple toolbars | ⌃⌥B | |
| **Koan only:** create a Space | ⌃⌥N | |

Change any of them in Settings > Keyboard Shortcuts (below).

Koan's shortcut takes the key where it is the same as Chrome's menu key, and
the menu bar says so: the Chrome item that Koan took the key from shows no
key (Hide Others, Bookmark All Tabs ...), and Save Page, New Private
Window, Inspect Element, Mute and Downloads show Koan's key. A Space or tab
shortcut that Chrome treats as reserved (⌘⇧N, ⌘⌥←, ⌘⌥→) is tried before
Chrome's. Settings > Keyboard Shortcuts refuses keys macOS keeps for
itself (⌘Q, ⌘H, ⌘M, ⌘Space, ⌘Tab, ⌘`, ⌃ with the arrow keys, ⇧⌘3/4/5 ...),
and says "Replaces Chromium's shortcut" for the keys it takes from Chrome's
menus.

**Menu bar.** Zen 1.24b's: File, Edit, View, Spaces, History, Bookmarks,
Tools, Window, Help. Chrome's Tab menu is hidden and its Profiles menu removed (Zen sets `browser.profiles.enabled=false`), and the keys
follow the shortcuts in effect (also after you change one in Settings):

- **Zen** (app menu): Settings… (⌘,), which opens Settings on Look and Feel.
- **File:** New Blank Window (⌘⇧N, Zen's: a window without Spaces, outside
  window sync) and New Quick Window (⌘⌥N, see "Quick window") after New
  Window, and New Private Window (⌘⇧P) for Chrome's Incognito.
- **View:** Appearance > Automatic / Light / Dark first, as in Zen; Chrome's
  bookmark bar, full-screen toolbar, full URLs, AI, Lens, vertical tabs, Cast
  and Developer items are hidden. (Zen's Toolbars, Sidebar and Collapse
  Pinned Tabs aren't there: Koan has no such menu items.)
- **Spaces:** Create Space, Edit Theme…, Change Name…, Change Icon…, Next
  Space (⌘⌥→), Previous Space (⌘⌥←). Edit Theme… and Change Icon… open on the
  Space's header. The Library, compact mode, split view, Glance and pinning
  are in the sidebar, the command palette and their keys, as in Zen.
- **Tools:** Downloads (⌘J), Extensions, and Browser Tools (Developer Tools,
  JavaScript Console, View Source ⌘U, Task Manager).

Items are greyed when they don't apply (no Spaces, ...).

**Dock menu:** New Window and New Private Window, as in Zen's Dock menu, and
your Spaces (✓ on the active one) to switch the window that was active last.

**Dock icon:** after you close the last window (⌘⇧W or the red button), a click
on Koan's Dock icon brings that window back, with its Spaces and tabs, as in
Zen. This follows Settings > On startup: with "Continue where you left off" (the
default) the window comes back; otherwise you get a new window.

When a page uses a key itself (for example ⌘S in an online editor), the
page gets it first, as in every browser.

### Linux development builds

Koan is developed, and its off-screen e2e tests run, on Linux. The
development build there, and the Flatpak
([Installing the Linux build](#installing-the-linux-build)), use Zen's
non-Mac keys:
Ctrl where the Mac uses ⌘, and a few keys of their own:

| Action | Keys | Chrome had |
|---|---|---|
| Toggle compact mode | Ctrl+S | Save page (now Ctrl+Alt+Shift+S) |
| Show the sidebar in compact mode | Ctrl+Alt+S | Stays out until pressed again |
| Next / previous Space | Ctrl+Alt+Right / Ctrl+Alt+Left | |
| Space 1 to 10 | None by default, as in Zen (set them in Settings) | |
| Split view: side by side | Ctrl+Alt+V | |
| Split view: stacked | Ctrl+Alt+H | |
| Split view: grid (two panes in Chromium: side by side) | Ctrl+Alt+G | |
| Unsplit | Ctrl+Alt+U | |
| New split with an empty tab | Ctrl+Shift+* | |
| New tab (opens the URL bar; the tab opens with what you pick) | Ctrl+T | New-tab page |
| Copy the page's URL (every selected tab's, one per line) | Ctrl+Shift+C | Inspect element (now Ctrl+Shift+L) |
| Copy the page's URL as Markdown | Ctrl+Shift+Alt+C | |
| Pin / unpin tab (pinned to its Space) | Ctrl+Shift+D | Bookmark all tabs |
| Close tab; a pinned tab or Essential instead goes back to its pinned URL, unloads and switches away | Ctrl+W, Ctrl+F4 | |
| Close all unpinned tabs (in the Space; keeps the selected one; Ctrl+Shift+T reopens the last closed tab, one per press) | Ctrl+Shift+K | |
| Expand Glance to a tab | Ctrl+O while Glance is open | Open file (still, outside Glance) |
| Glance a link | Alt+click (trigger method in Koan's settings) | (Alt+click downloaded the link) |
| Close Glance | Esc (twice while typing in the page), or click the dimmed page | |
| Save page | Ctrl+Alt+Shift+S | |
| Open / close the Library | Alt+Shift+L | |
| Library: History | Ctrl+H or Ctrl+Shift+H | History page (Ctrl+H) |
| Inspect element | Ctrl+Shift+L | |
| New Blank Window (no Spaces, not synced) | Ctrl+Shift+N | New incognito window |
| New Quick Window (Arc's Little Arc: the URL bar, for a quick window) | Ctrl+Alt+Shift+N | |
| New private window | Ctrl+Shift+P | Print using system dialog |
| Mute site | Ctrl+M | |
| Bookmarks | Ctrl+B | |
| Library: Downloads | Ctrl+Shift+Y | |
| Reading mode | Ctrl+Alt+R | |
| Edit the address | Ctrl+L, or click the URL pill | |
| **Koan only:** switch single / multiple toolbars | Ctrl+Alt+B | |
| **Koan only:** create a Space | Ctrl+Alt+N | |
| Koan settings (Zen's "Open Preferences") | Ctrl+, | |
| Quit Koan (Zen's "Quit Application", Firefox's key; every window closes and the session comes back on the next start) | Ctrl+Q | Nothing (Chrome has no quit key on Linux) |

On Linux there is no menu bar, so the sidebar's top row starts with Zen's
app menu button (the menu icon, before back / forward / reload): Chromium's
app menu, opening below it over the page (with tabs on the right, towards
the page too), with New Tab, History, Downloads, Settings and **Exit** (Ctrl+Q)
at the bottom. Its items show Koan's keys (New Incognito window: Ctrl+Shift+P;
Save page as: Ctrl+Alt+Shift+S), and none where Koan gave Chrome's key to
something else (Bookmark all tabs). Quit is in Settings > Keyboard Shortcuts (Window & Tab
Management, "Quit Application"), where you can change or clear its key.

## Layout

Koan starts in Zen's default layout, **single toolbar**: there is no toolbar
across the top, and the page reaches the top of the window. The top row of
the sidebar has the sidebar toggle, back / forward / reload (on Linux after
the app menu button) and the tab groups / tab search buttons; below it is a rounded grey pill with the
current site's icon and name (just the host, like Zen). While the pointer is
over the sidebar, the pill also shows your pinned extensions (click one for
its popup), **Copy URL** (copies the address, with a "Copied" toast) and
the **sliders** button, which opens the site panel, as the site's icon does:
the site's security, permissions, **Cookies and site data** and site
settings, with Share, Screenshot, Reader Mode and Bookmark on top, and an
**Extensions** row for the extensions menu (to manage them or their access to
the site). Click the sliders (or the site's icon, for the panel it opened)
again to close it; clicking the other one while a panel is open swaps it for
that one's. On Chromium's own pages
(`chrome://`), files and extension pages, which have no site panel, the
sliders open the extensions menu instead; on an empty tab they aren't there.

![Single toolbar](screenshots/desktop-single-toolbar.png)

Click the pill or press ⌘L to edit the address (see [URL bar](#url-bar)).

As in Zen, nothing sits above the page but a thin margin: move the pointer
to the top edge of the window to show the window buttons (close, ...); the
page moves down to make room and back up when you leave. When the buttons
are on the sidebar's side of the window (e.g. GNOME's buttons with tabs on
the right, or a "close,minimize,maximize:" button layout with tabs on the
left), they stay in the sidebar's top row instead, as in Zen.

⌃⌥B switches to the multiple-toolbars layout (a toolbar above the
page, as in Chrome) and back. The layout applies to all windows and
persists.

**Sidebar toggle**: the button at the left end of the sidebar's top row
(⌘S) toggles compact mode, as in Zen: the sidebar hides, the page fills the
card and there is no toolbar. Chromium's own collapse to an icon rail, with
its tab group and tab search buttons, is not in Koan: Zen has neither, and
the sidebar is always vertical and always full width. That also goes for the
menus: there is no "Show tabs horizontally" in the tab menu, the View menu or
the app menu, and no "Expand tabs on hover" (always on) in the sidebar
button's menu, which is the sidebar's menu. The View menu's "Toggle Sidebar's
Width" does the same as the button and has no key (⇧⌘L opens the inspector, as
in Zen). The button's tooltip is Zen's, "Toggle Compact Mode". ⇧⌘A searches the
open tabs, as in Zen: the URL bar opens in its tabs mode (a "Tabs" chip; Chromium's @tabs)
listing the open tabs, most recently used first; you type to filter them, and Enter
on a match switches to that tab.

**Tabs on the right**: right-click an empty part of the sidebar and pick
**Tabs on the right** (or Settings > Look and Feel > Vertical Tabs).
Everything mirrors: the sidebar is on the right, its top row and resize
edge too, and compact mode reveals it at the right edge. (In a
right-to-left UI, where the sidebar is normally on the right, it goes to
the left.)

On macOS the window buttons (traffic lights) are AppKit's and stay at the
top left. With the sidebar there they are in its top row; with tabs on the
right they stay at the left, in a strip above the page; with the sidebar
hidden (compact mode) they hide too and come back with the sidebar. With
the toolbar on single toolbar (the default) the pointer at the top edge
shows nothing and moves nothing in the window, as in Zen; where compact mode
hides the toolbar without single toolbar, the top edge still slides the
toolbar in, and the lights with it.

**Fullscreen on macOS** keeps the same layout, as in Zen: with the pointer
at the top edge the menu bar comes down with AppKit's title bar strip (about
32 pt, with the traffic lights), compact mode on or off; no bookmarks bar.
With single toolbar the sidebar's top row has the sidebar toggle and back /
forward / reload; ⌘L or the pill edits the address over the page. With
"Sidebar and Top Toolbar" the toolbar stays above the page, next to the
sidebar, as in a window. Compact mode works as in a window too, also when
you change it in fullscreen: "Hide Tab bar" keeps the toolbar and reveals the
sidebar at the screen's side edge, "Hide Top bar" and "Hide Both" reveal the
toolbar at the top edge. A page's own fullscreen (a video's) hides it all.

**Fullscreen on Linux** (F11) keeps the same layout too, as Zen's does on
Linux: the sidebar stays beside the page, which keeps its gap and rounded
corners; with single toolbar the sidebar's top row has the sidebar toggle
and back / forward / reload, and Ctrl+L, Ctrl+T or the URL pill open the URL
bar over the page; with "Sidebar and Top Toolbar" the toolbar stays above
the page. With compact mode on (and
no split view) the page fills the screen with no gap or corners, and the
pointer at the screen's left edge (the right one with tabs on the right)
slides the sidebar in; where compact mode hides the toolbar, the top edge
slides it in. The window's buttons aren't shown in fullscreen (Zen shows a
thin strip with them at the top edge). A page's own fullscreen (a video's),
from a window or inside F11, hides it all and shows only the page; leaving it
brings the layout back as it was, compact mode included. Chromium's "To exit
full screen, press and hold Esc" notice still shows as fullscreen starts;
F11 or holding Esc leaves it.

**Bookmarks bar**: off, as in Zen: none anywhere, also on the new tab page
and after importing bookmarks. Turn it on in Koan's settings (Look and Feel
> Appearance > Bookmarks bar) or with ⇧⌘B (View > Always Show Bookmarks Bar,
whose check mark follows the setting; Ctrl+Shift+B on Linux); Chromium's own "Show bookmarks bar"
setting doesn't change it. Below it, "Show tab groups in the bookmarks bar"
(Chromium's, under Appearance before) shows the saved tab groups of an old
Chrome profile there. It then shows above every page, the new tab page
too: below the toolbar with Sidebar and Top Toolbar, and with Only Sidebar in
Zen's top bar above the page (34 px, beside the sidebar), also in compact mode
and in fullscreen. While the URL bar floats over the page the bar is out of
sight. (Chromium's View > "Always Show Toolbar in Full Screen" isn't offered:
the toolbar shows in fullscreen as in a window.)

## URL bar

Like Zen's, the URL bar is a card centred over the window (two thirds of
its width, at most 750 px, larger text, a soft shadow over the page) with
the suggestions under it. **⌘L and ⌘T** open it at once,
with no animation; **clicking the pill** edits the address in the pill, which
grows over the page as you type and never floats (Behavior "Normal" does that
for the keyboard too). The box is empty after ⌘T, and an empty box lists
your open tabs (most recent first, each with **Switch to Tab**; Enter
switches to it) and then your most visited sites, all from the browser itself
with no request to a search engine. As you type, a site that is already
open in a tab (in any window or Space with the same profile as the Space
you type in) also says **Switch to Tab** beside its address, and opening it
goes to that tab. A tab of another profile (other cookies and logins) or an
agent's tab is never offered nor switched to: the page opens in a new tab of
this Space's profile instead. Pages such as Settings, which belong to no
profile, are found from any Space. On an empty box, **Tab** enters the
command palette (the ">" mode). The pill is empty meanwhile. Esc, a click
outside the card or opening a result (or running an action) closes it;
switching to another window and back leaves it as it was. In compact mode,
with the sidebar hidden, it floats right away, also when you click the pill
of the peeked sidebar.

| Editing in the pill | Floating once you type | ⌘T |
|---|---|---|
| ![In the pill](screenshots/urlbar-in-pill.png) | ![Floating](screenshots/urlbar-floating.png) | ![⌘T](screenshots/urlbar-new-tab.png) |

**⌘T** (also the sidebar's **+ New Tab** and the menus' New Tab)
opens the URL bar, empty, instead of a new-tab page: the tab opens only
when you open something from it, in a new tab next to the current one.
(With Chromium's horizontal tabs, the tab strip's **+** still opens a
new-tab page.) Esc, a click outside or ⌘T again closes it without
creating anything; what you had typed comes back if you press ⌘T again
within 45 seconds. A click on the sidebar (a Space's button, a tab) also
does what it does: a click on a Space's button closes the bar and shows
that Space.

Hover the pill (or Tab to it) for the **copy** button: it copies the page's
URL, without tracking parameters (utm_*, fbclid ...: Firefox's list, as in
Zen), and says so ("Copied current URL!", with a Share button on macOS), as
do ⌘⇧C and
⌘⇧⌥C (Markdown link). The site's icon at the start of the
pill opens the site's panel: Zen's row of Share (macOS's share sheet),
Screenshot, Reader Mode and Bookmark buttons on top, then security,
permissions, cookies and site settings;
on an empty tab it is a magnifier that edits the address. As in Zen, the pill
and the URL bar show none of Chromium's page actions (site settings, install,
bookmark star).

**Extensions** pinned to the toolbar (the pin in the extensions menu) show as
buttons at the end of the pill while the pointer is over the sidebar, as in
Zen; a click opens the extension's popup there, a right-click its menu. They
take at most 55 % of the pill; the others, and every extension with its access
to the site and Manage Extensions, are under **Extensions** in the site's
panel. An extension's keyboard shortcut opens its popup at its button, or at
the site's icon. In compact mode the sidebar stays out while a popup is open.
Drag a button along the pill to change the order (the toolbar's order, so
every window follows; not in Incognito).

| "Normal": editing in place, widened | Copied |
|---|---|
| ![Normal](screenshots/urlbar-normal.png) | ![Copied current URL!](screenshots/urlbar-toast.png) |

Settings, in Koan's settings (⌘,) under Look and Feel > URL Bar
(profile prefs, Zen's names in brackets):

| Setting | Pref | Default |
|---|---|---|
| Behavior: **Normal** (always edit in the pill; it widens over the page while you type), **Floating only when typing** (as above), **Always floating** | `koan.urlbar.behavior` (`zen.urlbar.behavior`) | Floating only when typing |
| Open the URL bar instead of a new tab page | `koan.urlbar.replace_newtab` (`zen.urlbar.replace-newtab`) | on |
| Show the copy URL button | `koan.urlbar.show_copy_url` (`zen.urlbar.single-toolbar-show-copy-url`) | on |

In the multiple-toolbars layout the address is edited in the toolbar, as
in Chrome; ⌘T still opens it instead of a new-tab page, and Esc closes
it in one press.

## Closing the last tab

Like Zen (`browser.tabs.closeWindowWithLastTab` is off there), closing a
window's last tab keeps the window. It shows the **empty tab**: a blank page
that is never listed (the sidebar shows just **+ New Tab**, the URL pill is
empty) and never navigates: what you open from the URL bar (⌘T, ⌘L) opens in
a **new** tab; close that tab and the empty tab is back. (An empty tab that is
navigated in place anyway, from a bookmark or the Library, becomes an ordinary
tab.) ⌘Tab, ⌘1-9, tab search and extensions (`chrome.tabs.query`) skip
it, as in Zen. Only a **close** keeps the window: moving
the last tab to another window (a drag, "Move to another window") closes it, as
in Zen. **⌘W on the empty tab closes the window.** With Essentials, closing the
last unpinned tab leaves the Essential selected, not the empty tab. In compact
mode the sidebar stays shown while the empty tab is selected (only that
tab: not a tab of yours on about:blank or a new tab page).

A window also **opens** on the empty tab, as Zen's does: a new window (⌘N),
the first launch, and a start on the New Tab page. A restored session keeps
its own tabs, and a new tab page you open later is an ordinary tab.

## New tab page

A new tab page (`chrome://newtab`: a new window, the tab strip's **+** with
horizontal tabs, typing `chrome://newtab`, or **⌘T** with the setting
above off) is an empty page in the window's look, like Zen's empty tab, a card on the
window: shadcn's `card` (#18181b on the #09090b window in the dark shadcn look,
white in the light one), and in the default Zen look Chromium's
theme colour for the page (Zen's empty tab shows its window gradient or glass
there: not matched yet). It follows the window: a change of look or theme loads
it again with the new colour. No Google logo, search box or shortcut tiles, and nothing to load, so it
shows at once. It is `chrome://koan-newtab`, a page with no content and no
script. ⌘T still opens the URL bar instead of a tab. A new window that
starts on the empty page opens the New Tab bar at once (Zen's
`zen.urlbar.open-on-startup`), except the first-run welcome and a restored
session. A start on about:blank counts as the empty page: the bar opens
empty, with its placeholder, as ⌘T's does, never showing "about:blank".

Koan's settings (⌘,), Look and Feel > New tab page > New tabs, choose
between **Blank page** (Koan's, the default; pref `koan.newtab.page`) and
**Chromium's new tab page** (with a search engine other than Google's, that is
the engine's own remote new tab page, which Chromium loads from the web). A new
tab page set by your administrator
(Chromium's `NewTabPageLocation` policy) or by an extension is shown
instead of either, as in Chromium. Private windows keep Chromium's private
browsing page. `chrome://flags/#koan-new-tab` turns Koan's page off.

## Command palette

As in Zen, the URL bar runs actions too. Type three or more letters of an
action ("compact", "pin tab", "dark") and up to three matching actions
appear right below the first suggestion, with their shortcut; pick one with
the arrow keys and Enter, or click it. An action you have run comes first
the next time, and typing its whole name ("toggle compact mode") makes Enter
run it; actions you keep passing over drop below the search suggestions.
Typing the start of an address still opens the site.

To see every action, press Tab in an empty URL bar (⌘L, Backspace,
Tab) or type `>`; Tab again leaves. Typing filters the list, and once you
have typed two letters Enter runs the first match.

The actions, with Zen's names: Toggle Compact Mode, New Split View, Expand
current view (unsplit), Copy Current URL, Settings, Open Private Window,
Open New Window, Pin / Unpin Tab, Add to / Remove from Essentials, Close
Tab, Reopen Closed Tab, Duplicate Current Tab, Reload Tab, Reload Tab
Without Cache, Next / Previous Tab, Capture Screenshot, Find in Page, Manage
Extensions, Toggle Tabs on right, Switch to Automatic Appearance / Light
Mode / Dark Mode, Print;
with workspaces also New Space, Next / Previous Space and "Focus on" each
other Space (type its name); with folders New Folder and Collapse / Expand
All Folders. Only the actions that apply are offered (Unpin
Tab on a pinned tab, Next Space with two Spaces, ...).

## Sidebar

Vertical tabs are on by default, laid out like Zen's. The
**Essentials** are square tiles at the top, up to four across, shared by
every Space. Below them is the Space header (the active Space's icon and
name), then the Space's pinned tabs, a thin line, **+ New Tab** (opens a
tab at the top of the Space's other tabs) and the other tabs. The pinned
tabs, the line, New Tab and the tabs scroll together; the Essentials and
the Space header stay put. With **Move the new tab button to the top** off
(Settings > Look and Feel > Vertical Tabs), **+ New Tab** sits after the last
tab instead, and new tabs open at the end of the Space. A tab's close button shows while you point at
it.

While the selected tab loads, Zen's loading bar pulses at the top middle of
the page (in the gap above it); after three seconds it turns into a wider
track with a sweep. Unlike Zen's, which goes on for as long as the page loads,
the sweep stops after 20 sweeps (about 23 s into the load) and the track rests,
so that a page that never finishes loading doesn't keep redrawing. It isn't
shown while a page is fullscreen. Tabs keep their favicon while loading,
without Chromium's spinner, as in Zen.

A pinned tab or Essential keeps its site, as in Zen: a URL on another site
typed in its URL bar (or a search) opens in a new tab, and a link in it that
would open a new tab on another site opens in Glance instead. Both can be
turned off in Koan's settings (Pinned Tabs, Glance). "Search for ..." in the
context menu of selected text also opens in Glance.

While the pointer is over the sidebar, **↓ Clear** appears at the end of
the line: it closes the Space's unpinned tabs except the selected one and
any playing sound (if those are all there is, it closes them too), the
same as ⌘⇧K. The Space stays: an emptied one shows its empty
tab, a blank page with no row (nothing is left in its list), and a toast reminds you that ⌘⇧T reopens them, the last closed
tab first, one per press.

Drag the sidebar's edge to resize it (163 to 500 px, as in Zen), or click
the edge and press Left or Right (50 px a press; at the narrowest width one
more press toward the window's edge hides the sidebar with compact mode, as
a drag there does). At the
bottom is Zen's bottom bar: the Library button on the left, **+** on the
right (the other way round with tabs on the right, so the Library button is
at the window's edge, where the open Library's back button is), which opens the Create menu (Create Space, Create Folder, New Split
and New Tab), and the Space switcher in the middle: one narrow button per
Space, centred. The current Space shows its emoji (or a dot if it has none)
in colour, the others a small grey dot that turns into their emoji while
you hover it.
The Space buttons only show once there is more than one Space. With more
Spaces than fit, the switcher scrolls sideways: scroll over it with the
touchpad or the mouse wheel, and the current Space always scrolls into view.

Double-click or middle-click the empty space below the last tab to open
the URL bar for a new tab, as in Zen; drag from there to move the window
(macOS and Linux alike). A double-click on the empty part of the top row
still maximises (zooms) the window.

Right-clicking an empty part of the sidebar opens Zen's toolbar menu:
**Compact Mode** (below) and **Tabs on the right**. Dragging the sidebar's
edge resizes it; dragging it closed hides it in compact mode, as in Zen
("Sidebar hidden! Use ⌘S to bring the sidebar back", shown once). If
compact mode was set to hide just the toolbar, the drag makes it hide both.

## Pinned tabs and Essentials

**Dragging tabs** works as in Zen: the tab stays where it is (an Essential's
tile hides) and a copy of its row follows the pointer; with several selected
tabs, up to three stacked copies with their number on a red dot. Nothing
moves while you drag: a thin line with a ring shows where the tabs land,
before or after the row under the pointer, and a bar lights a folder they
drop into. When you let go the copy glides into the tab's new place. Esc
cancels. Dragged over another Koan window's sidebar, the tabs move to that
window as before; out of the sidebar or the window they never tear off into
a window of their own.

As in Zen there are two kinds of pinned tab:

- **Pinned tabs** belong to their Space and sit in its pinned section,
  between the Space header and the line above **+ New Tab**; unpinned, a
  tab moves below New Tab. Pin a tab with ⌘⇧D or "Pin" in its
  context menu. While a pinned tab is loaded, pointing at it shows a dash
  ("Unload and switch to tab") where other tabs have their close button.
  Or drag a tab across the line: dropped above it (on the line, among the
  pinned tabs or on the Space header) it is pinned; dropped below it (on
  **+ New Tab**, among the other tabs or below them) it is a normal tab
  again. While you hold it, a thin line with a ring at its start shows
  where it lands (nothing moves until you let go).
- **Essentials** are shared by the Spaces of a profile, up to 12 per
  profile: "Add to Essentials" in the tab's context menu shows how many of
  its profile's are used ("3 / 12"). As in Zen, each Space shows only the
  Essentials of its profile (see Profiles under Spaces): Spaces with the
  same profile share a grid, and a Space without a profile shows the
  Essentials without one. When you switch to a Space of another profile
  the grid slides with the Space; between Spaces of the same profile it
  stays put. A tab of another profile than the Space's can't become one of
  its Essentials: "Add to Essentials" is greyed out, and a tab dropped on
  the grid goes back with a toast saying why. ⌘1–⌘9 and Ctrl+Tab count only
  the Essentials shown; picking another profile's Essential some other way
  (Switch to Tab in the address bar, an extension) switches to the first
  Space of its profile. To have every Essential in every Space, as before,
  turn off Settings > Pinned Tabs > **Enable profile-specific Essentials**.
  Dragging a tab into the grid also makes it an Essential: the tiles move
  aside to open a gap where it will go (as when you drag an Essential to
  reorder the grid). With no
  Essentials yet, dragging a tab to the top of the sidebar shows Zen's
  "Add to Essentials" drop target; drop it there. Drag an Essential out of
  the grid onto the Space's list to take it out: above the line it becomes
  one of the Space's pinned tabs (keeping its pinned URL), below it a
  normal tab; a line shows where it goes. Several selected Essentials go
  together. An Essential that plays
  sound keeps its icon, with a small speaker badge on its corner: click
  the badge to mute or unmute the tab (it doesn't switch to it).

Both remember the URL they were pinned on, the **pinned URL**. When a pinned
tab goes elsewhere, a slash appears after its icon: hover it to see the
pinned page's icon and "Back to pinned url", click to go back (⌘-click
first moves the current page to a new tab). The context menu also has
"Reset Pinned Tab", "Replace with Current URL" and "Edit Pinned URL…"
("…Essential…" for Essentials).

![A pinned tab away from its pinned URL, and its reset button hovered](screenshots/pinned-tab-reset.png)

Closing a pinned tab or an Essential (⌘W, its close button, a middle
click) doesn't close it: like Zen, it goes back to its pinned URL, is
unloaded to free memory and the next tab is selected. A pinned tab that is
already unloaded closes from its close button. Settings > Tab Management >
Pinned Tabs has Zen's choices for what closing does, and "Restore pinned
tabs to their originally pinned URL on startup" (off by default, as in
Zen). Pinned tabs, like Essentials, are never frozen in the background,
and Close Other Tabs, Close Tabs Below and Back in a tab with no history
leave them open. Drag a pinned tab below the line to unpin it (it forgets
its pinned URL, as in Zen), or a tab above the line to pin it on its
current page; dragging within either part only reorders. Moving a tab with
⌃⇧Page Up / Page Down never pins or unpins it. With several pinned tabs selected,
⌘W does the same to each of them and closes none of the others.
"Duplicate" on a pinned tab or an Essential gives a normal tab of the active
Space showing the page the original is on, as in Zen: the Essentials and
pinned tabs stay as they were, and the copy has no pinned URL, also after a
restart.

Any tab's context menu has "Change Label…" (edit the name in place; Enter
keeps it, Esc cancels, an empty name goes back to the page title, and "Tab
has been successfully renamed!" confirms a new one). Double-clicking a tab's
label in the sidebar does the same; Essentials have no label to rename, and
neither do tabs in a sidebar collapsed to icons. "Change
Icon…" (an emoji instead of the favicon) and "Unload" (free the tab's
memory; it reloads when you select it). Pinned URLs, labels and icons are
kept with the session.

**Every window has the same Essentials and pinned tabs** (Zen's window
sync). Pinning, unpinning, adding to or removing from the Essentials,
reordering, a new pinned URL, label or icon in one window does the same in
the others. Each such tab has one page: the window you select it in (or
switch to with it selected) takes the page over, and the other windows keep
its row with the last title and icon it had there, without loading it.
Closing a window hands its pages to the window you used last. Closing
such a tab closes it in every window, like Zen, and so does unpinning it or
taking it out of the Essentials in one window: it stays there as a normal
tab and closes in the others. An agent container's tabs aren't synced, nor
is a split view itself: a pinned split's tabs are pinned in every window, and
the page stays in the window with the split.

## Spaces

A Space is a set of tabs shown on its own, like Zen's Spaces. The window
always shows one: a new window starts in a Space named "Space", every tab
belongs to a Space, and new tabs open in the active one.

- **Create** a Space with **+ > Create Space** (or ⌃⌥N): the sidebar
  shows Zen's Create-a-Space form (a collapsed sidebar expands over the
  page until you're done). Click the dashed box to pick an emoji
  (search by keyword; the picker closes once you pick), type a name, Theme… to pick its theme (see Space themes), then
  Create Space (or Enter); Escape or Cancel goes back. The new Space opens
  on Zen's empty state (the hidden empty tab, no tab row).
- **Rename**: double-click the Space's name in the header (or right-click
  the header > Change Name…) and type; Enter keeps it, Escape cancels.
  Double-click the icon (or Change Icon…) to pick another emoji, or none.
- From the keyboard, the header takes focus (Tab through the sidebar):
  Enter or the menu key opens its menu, F2 renames the Space.
- **Theme…** (right-click the header) opens Zen's theme picker for
  the Space (see Space themes below).
- **Switch**: click a Space in the bottom bar, ⌘⌥← / ⌘⌥→ (they wrap around unless you turn that off in Settings > Tab
  Management > Workspaces), ⌃1…⌃0 for Space 1 to 10, swipe
  horizontally with two fingers over the sidebar (as in Zen, the Space follows your
  fingers: moving them left brings in the next Space, right the previous
  one, and lifting them after enough travel, or a quick flick, switches
  Space, else it springs back; on a Mac whatever the system's natural
  scrolling setting, on Linux, Wayland or X11, the way the desktop's
  touchpad natural scrolling setting has it, so with it off the Space moves
  the other way, as scrolled content does), or turn the mouse wheel
  there (horizontally, or vertically while holding ⌃; the key and
  natural scrolling, which turns the wheel and the swipe round, are in
  Settings > Tab Management > Workspaces); the right-click
  menu of the header also lists the Spaces. The old Space slides out and
  the new one in, as in Zen, and you land on the tab you left the Space on
  (also after a restart).
- **Swipe past the ends** (on a Mac and on Linux, as in Zen): from the first Space (the
  one next to the Library; the last with the tabs on the right), swiping
  on towards the Library's side (fingers moving right, with the Library on
  the left; the other way round on Linux with natural scrolling off) opens the
  **Library**, which follows your fingers; swipe back over it to close it.
  From the last Space, swiping on (fingers moving left) brings in a round
  **+** badge whose ring fills as you go; once the ring fills the badge
  (the trackpad ticks), lifting your fingers opens the Create-a-Space
  form. With one Space, both. These swipes don't wrap around; ⌘⌥← / ⌘⌥→
  and the wheel still do. Off with
  `koan.workspaces.swipe_actions.edge_actions` (Zen's about:config
  `zen.workspaces.swipe-actions.edge-actions`), as in Zen there is no
  setting for it. Going straight to a tab of another Space (the
  address bar's "Switch to Tab", tab search) shows that tab.
- **Move To**: right-click a tab > Move To moves it (and the other
  selected tabs) to another Space and shows it. Or drag it: hold a dragged
  tab at the sidebar's left or right edge for half a second to go to the
  previous or next Space (again every half second while you stay), or over
  a Space button in the bottom bar to go there at once; the tab joins that
  Space where you let go (at its end if you let go over the button).
  Essentials only switch at the edges. Esc, or letting go over the page,
  puts everything back, the Space you started in included.
- **Reorder** Spaces by dragging their buttons in the bottom bar (the
  others fade while you do; on a Mac the trackpad ticks at each step).
- **Space routing** (right-click the header > Space Routing Settings, or
  "Open Space Routing" in the command palette): routes like "When the link
  contains youtube.com, open it in Media" send new tabs for matching pages
  to that Space, in the background, with a "New tab opened in Media" toast;
  the first matching route wins. Match by Contains, Is Exactly (ignoring
  http(s)://, www. and a final /) or RegEx. "Default route for external
  links" picks the Space links from other apps open in when no route
  matches. On Linux that includes a link given on Koan's command line,
  which is how other apps (and `xdg-open`) open a link in Koan. Right-click a tab > Add Route for Domain adds a route for its
  site (one per selected tab's site) and opens the settings. Essentials and
  pinned tabs are never routed. Links from other apps are a link clicked in
  Mail or Slack, `open <url>` on a Mac, `koan <url>`, `xdg-open <url>` or
  `flatpak run dev.koan.Koan <url>` on Linux while Koan runs.
- **Quick window** (Arc's Little Arc). Settings > Tab Management >
  Workspaces > **Links from other apps open in: A quick window** (the
  default is A Space). A link from another app then opens in a small window
  of its own, centred, over the app you clicked it in, without a sidebar, so
  the main window keeps what it shows. It has one top row and no title bar:
  the site's address (drag it to move the window, double-click it to
  maximize), Move to Space and Close; on a Mac the window buttons sit at the
  row's start and the red one is the close. The page is below it, inset with
  rounded corners like the main window's. Read it and close it (Esc, ⌘W,
  ⇧⌘W, Close or the red button), or keep it:
  **Move to Space** lists your Spaces (the one you used last first) and
  moves the page there as a tab, as it is (no reload, the scroll position
  and what you typed stay); ⌘O moves it to the Space you used last at once.
  A link that matches a Space route still goes to its Space. The page opens
  in the profile of the Space it would have gone to (the default route for
  external links, else the Space you used last), so your logins there
  apply; moved to a Space with another profile it reloads in that Space's
  profile (see Profiles below). Links the page opens in a new tab open in the main
  window: a background tab (⌘-click, middle-click) leaves the quick window
  in front, a foreground one brings the main window forward. **New Quick
  Window** (⌘⌥N on a Mac, Ctrl+Alt+Shift+N on Linux,
  File > New Quick Window, or the command palette) opens the floating URL
  bar for a quick window: what you open from it opens in one. Quick
  windows have no Spaces, aren't synced, aren't in the Library and don't
  come back after a restart. Private windows, a window that shows only a
  new tab page and Koan without any window open keep opening links as
  before.
- **Profiles: separate logins per Space** (Zen's containers per Space).
  Pick one with the Create-a-Space form's **Profile** row, or right-click
  the header > **Set Profile**. You get Default (no profile), your profiles
  (each with a colour) and **New Profile…** (name it, then Create:
  Create waits for a name, and a name longer than 64 characters is
  refused with a message, the dialog staying open). A
  Space with a profile keeps its own cookies and site data: you can be
  signed into a site in one Space and signed out, or signed in as someone
  else, in another, and a site's saved settings (its localStorage) are kept
  per profile. Spaces with the same profile share them. A tab in a Space
  is always in that Space's profile, as in Arc: ⌘T, the address bar,
  bookmarks, history, links from other apps, New Split, links you open
  from a page and extensions' tabs open in it, and a routed link opens in
  its Space's. A tab you move into a Space with another profile (Move To,
  dragging it onto the Space, a split, a folder moved there) reloads in
  that Space's profile, in the same place, with its back and forward
  history; a `window.open()` tab a route sends there reloads with its
  page, and loses its link to the page that opened it. A blank page
  (about:blank) becomes a new tab page there. Changing a Space's
  profile (Set Profile) reloads its tabs in the new one. As in Arc, Koan
  asks first ("Work uses a different profile, so the tab reopens there
  and you might get logged out or lose your progress in it"), for Move
  To, a drop on a Space, a split by drag, a route, the quick window's
  Move to Space and Set Profile, and says so when a tab holds something a
  reload loses (text typed into a form, media playing, a camera or
  screen capture). Cancel leaves the tab where it was. Tick **Don't ask
  again** to stop asking, and turn it back on with Settings > Tab
  Management > Profiles > **Ask before moving a tab to a Space with
  another profile**. New tabs, tabs coming back after a restart, and a
  tab that lands in such a Space some other way (a folder moved there,
  another window's move) reopen without asking. Settings pages (chrome://) stay where
  they opened. Bookmarks, passwords, autofill, site permissions,
  extensions and downloads stay shared. History is kept apart (below).
  Deleting a Space closes its tabs and keeps its profile and its data, so another Space can
  use it. Each profile has its own Essentials (see Pinned tabs and
  Essentials); an Essential whose profile no Space has any more shows in
  the Spaces without a profile. Incognito windows have no profiles.
- **Notifications in a profile.** A site in a Space with a profile can ask
  to notify you and show notifications while its tab is open, as in any
  tab. Allow or Block is the site's answer in every Space. Its
  notifications name the Space after the site ("mail.example.com · Work").
  Clicking a site's notification, in any Space, shows its Space and tab.
  Notifications a site shows from its service worker while it is open (as
  many mail, calendar and chat apps do) work in a profile too, and name a
  Space with that profile. Clicking one, or one of its buttons, and closing
  it reach that site in that profile only, never the same site in another
  Space's profile or in Default; when the site then opens or shows a tab,
  it does so in that profile, in its Space (the one with the site open, else
  the Space shown if it has the profile, else the first that has it). A
  notification still on screen after a restart (macOS keeps them in
  Notification Center) still goes to its profile. Push notifications, which
  a site sends while it is closed, don't work in a profile: the site panel
  (the URL bar's site icon) says so, and a site that only offers push can't
  turn notifications on there
  ([#530](https://github.com/koan-browser/koan/issues/530)).
- **History per profile** (Koan's own; Settings > Tab Management >
  Workspaces > **Keep history apart for each profile**, on). Each visit
  records the profile of its tab. In a Space with a profile, the address
  bar suggests only that profile's pages: history, past searches, the
  shortcuts it learned, and the most visited sites of the empty bar
  (Switch to Tab offers only that profile's tabs, on or off). A
  Space without a profile shows the Default profile's, which includes
  everything visited before this came, and imported history. A page
  visited in two profiles shows in both. A tab moved to another Space
  keeps its profile and its visits stay that profile's. Bookmarks stay
  shared, so a bookmarked page is still suggested as a bookmark. Off,
  every profile's history shows everywhere, as before. Chromium's Clear
  browsing data and `chrome://history` cover every profile's history. One
  thing is not kept apart: a link to a page you visited is drawn in the
  visited colour on that same site in every profile.
- **Connect a Space over SSH** (#445, #470). Right-click the Space's
  header > **Connect over SSH…** and give a host as you would to `ssh`
  (`box`, `me@203.0.113.5:2222`, or a `Host` from `~/.ssh/config`); the
  Space needs a profile of its own (Set Profile) first. The profile's tabs
  then go through an SSH tunnel Koan runs itself (`/usr/bin/ssh -N -D`, with
  your own config, keys and agent), so `localhost:3000` in that Space is the
  host's. Everything goes through it, `localhost` too, and nothing goes
  direct: while the tunnel is down the Space's pages fail. The tunnel starts
  when the profile has a tab, reconnects with a growing wait after a drop,
  after the Mac wakes and when the network changes, and stops 30 s after
  the profile's last tab closes and when Koan quits. A tab that failed while
  it connected reloads once it is up. A password, 2FA code, key passphrase
  or an unknown host key is asked in a dialog in the window (Koan passes
  the answer to ssh and keeps nothing). On the Mac the tunnel uses your
  login Keychain for key passphrases, whatever host you typed and whether
  or not your `~/.ssh/config` says `UseKeychain yes`: a passphrase already
  in the Keychain connects with no dialog, and one you type in the dialog
  is saved there by macOS once it works, as Terminal's `ssh` does with
  `UseKeychain` (this overrides a config's `UseKeychain no`); a host key is never accepted for
  you, even if your config says `StrictHostKeyChecking accept-new` or `no`
  (`yes` stays as strict: an unknown key fails). If the temporary folder is
  mounted noexec, ssh's sign-in helper runs from the profile's folder, and
  if that is noexec too, the tunnel isn't started (it would send an empty
  password). The dot at the end of the Space's header shows the tunnel: green
  connected, yellow connecting or reconnecting, red failed, grey stopped;
  its tooltip says why, and a click gives **Reconnect** and ssh's last
  error line. A connection that doesn't come up within 30 s (not counting
  the time a dialog is open; a "touch your security key" notice counts)
  ends with ssh's last line. If ssh hadn't signed in yet (the host or the
  network stalled, e.g. DNS after a Wi-Fi change), the tunnel tries again
  with the growing wait; if it had, the dot turns red until you press
  Reconnect. The tunnel's
  local SOCKS port (`127.0.0.1`, a new port each time) can be used by any
  program on this computer, of any user, while it is up, as with a manual
  `ssh -D`: on a shared computer, don't connect a Space to a host whose
  services other users mustn't reach. Empty the host to connect directly again. Not in the Linux
  Flatpak: its sandbox can't use your ssh config, keys or agent, so the
  dialog and the dot say so and the profile stays disconnected; run
  `ssh -D 1080 host` yourself and use the switch below. WebRTC's UDP still
  goes direct.
- **A fixed proxy per profile** (#445; switch only). Start Koan with
  `--koan-container-proxy="<profile name>=socks5://127.0.0.1:1080"` (saved
  with the profile; `=ssh:<host>` sets an SSH host, `=none` removes it,
  `=disconnected` makes the Space's pages fail for that run). `http://` and
  `https://` proxies work too; SOCKS4 doesn't (it would resolve names on
  this Mac). With real profiles on, set a profile's proxy in its Profiles
  row instead (#795): the switch names only the older profiles.
- **Extensions per profile.** Right-click the header > **Extensions…**
  (or right-click the URL pill's sliders button > **Extensions in This
  Space…**) lists your extensions with a switch each for the Space's
  profile. An extension you turn off there can't see or change that
  profile's tabs: no content scripts, it sees none of their requests or
  page loads (its ad or tracker rules don't apply there either), it doesn't
  get them in its tab lists or tab and navigation events, it can't reach
  them (scripting, screenshots, the debugger), and its button, side panel,
  keyboard shortcuts and context menu items do nothing while one of those
  tabs is active. It keeps working in every other Space. **Done** saves the list (with the profile, so every Space using the
  profile, every window and a restart agree) and reloads the profile's open
  tabs, which is what makes the change reach them. A Space without a profile
  shares the Default one, so it has no list of its own: turning an
  extension off there asks for a new profile's name and gives the Space that
  profile, with the extension off. Every extension is on everywhere until
  you turn it off, new ones too. It doesn't get the profile's part of what
  every profile shares either: the pages you visited there (a page you
  visited there and in another profile shows with the other visits only),
  the tabs you closed there, the sites you only visit there among the top
  sites, the downloads you started there, and when a tab of the profile is
  switched to, moved or closed. Your bookmarks, reading list and the Spaces'
  names stay readable to an extension with the permission for them, and it
  can still delete history.
- **Manage profiles** in Settings > Tab Management > **Profiles**. Each
  profile shows its colour, its name, the Spaces that use it, its open tabs
  and how much it keeps on this device, and what else is kept with it:
  - **Proxy**: the profile's SSH host and its tunnel's state, its proxy
    server ("Disconnected" when its pages can't connect), or **Direct**
    without one. Read only here: an SSH host is set with Connect over SSH…,
    a server with the switch above.
  - **Extensions off**: the extensions that are off in the profile, with
    their icons, or **All extensions on**. **Change…** opens the Space
    menu's Extensions… for a Space that uses the profile (greyed out when no
    Space does). The row follows at once when you press Done there, and when
    an extension is installed or removed.
  - **Rename**: edit the name and press Return. **Colour**: click one of
    the eight dots. Every window follows at once: the colour line on tabs,
    the Set Profile menu and the Create-a-Space form.
  - **Clear Data…** signs you out of every site in that profile's Spaces:
    its cookies, site data and cache go, and nothing of another profile or
    of Default. Its tabs stay open (reload them to see it).
  - **Delete Profile…** asks first and says which Spaces use it and how
    many of its tabs are open, naming its Essentials and pinned tabs. Then
    those Spaces go back to Default (as in Zen) and keep their other tabs
    (their new tabs open in Default at once), its tabs close, Essentials
    and pinned tabs too (a page that asks before you leave it can keep its
    tab), its notifications close, and its history, the tabs Close tabs I
    haven't used for kept, its extension switches, cookies, logins, site
    data and cache are deleted from disk. Another profile's and Default's
    are kept. A folder still in use goes at the next start, and so do
    visits a crash kept. A closed tab of a deleted profile reopens as a
    blank tab and closes, so the profile never comes back.
- **Real profiles (in progress, off by default; #749, tracker #742).** With
  chrome://flags **Koan real profiles** on (or
  `--enable-features=KoanRealProfiles`), each profile is a Chromium profile
  of its own, a folder `Profile N` in Koan's "User Data", with its own
  cookies, site data, history, passwords, bookmarks and extensions. Make one
  with **New Profile** in Settings > Tab Management > Profiles (type a name,
  press Return or the button) or with New Profile… in a Space's Set Profile
  menu; rename, recolour and Clear Data… work as above. Each profile's row,
  and a **Default** row first, also has the profile's own **Search engine**
  (its default; Chromium keeps one per profile), **Downloads** folder
  (**Change…** picks a folder), and **Manage…** for its **Extensions**
  (its chrome://extensions), **Passwords** (chrome://password-manager) and
  **Addresses and cards** (its chrome://settings/autofill), each opened as
  a tab of that profile in a Space of it (#759). A profile's **Proxy** row
  (#795) sends everything in it through a proxy of its own: **Proxy server**
  (`socks5://`, `http://` or `https://` with a host and port, e.g.
  `socks5://127.0.0.1:1080` for `ssh -D 1080 host`) or **SSH tunnel** (a
  host Koan runs `ssh -D` to while the profile has tabs, as Connect over
  SSH… in its Space's menu sets; not in the Flatpak), then **Save**;
  **Direct** removes it. As a Space proxy does, it covers the profile's
  tabs, service workers, extensions, prefetches and name lookups, localhost
  included (it is the proxy's), never goes around the proxy, and while the
  proxy can't be reached (an SSH tunnel down, or a proxy that stopped)
  nothing in the profile loads. The row shows the tunnel's state, with
  **Reconnect**. **Delete Profile…** follows
  Arc's rule: Default can't be deleted, and while a Space uses the profile
  the dialog lists those Spaces, each with a profile to move it to and
  **Move** (which asks, as Set Profile does, before its tabs reopen there);
  Delete is enabled once no Space uses it. Deleting then "will permanently
  remove any cookies, history, preferences, and logins that belong to this
  Profile": its whole folder goes, bookmarks, passwords and extensions
  included, its tabs left in Koan's windows (an Essential, say) close
  without asking, and its closed tabs leave Recently Closed. Koan's own
  settings (Look and Feel, Glance, close on back, the throbber, renaming
  tabs, pinned tabs, the new tab page, shortcuts and the rest of Koan's
  panes) are one set for every profile, Default's: they apply in every
  profile's tabs, and Koan's panes edit them from any profile's settings
  page. Set
  Profile and the Create-a-Space form list these profiles, and the Space
  remembers its profile across restarts. Every profile loads when Koan
  starts and stays loaded; none shows in Chromium's own profile menus or
  picker. A Space's tabs are tabs of its profile (#750): Cmd+T, the URL bar,
  new tab pages, bookmarks, Essentials, New Split, links from other apps,
  Space routes, Glance (and its Expand and Split), the quick window's page
  and `chrome.tabs.create()` all open there, and a link keeps the profile of
  its page (with its `window.opener` and referrer). An extension's new tab
  opens in a Space of the extension's profile. A tab unloaded (Memory Saver,
  Unload, Unload Space) reloads in its profile. chrome://settings opens as
  Default's (a profile's own settings are in its Profiles row, above), and
  so does the Space's hidden empty tab, which keeps the Space across a restart (a page opened
  from it opens in a new tab of the profile). The window follows the
  active Space's profile (#755): the URL bar suggests only that profile's
  history, bookmarks, past picks, most visited sites and open tabs (Switch
  to Tab never goes to another profile's tab), searches with its default
  search engine and keyword shortcuts, and records what you pick there;
  the downloads bubble and the Library's Downloads list that profile's
  downloads; an extension's side panel is there in its own profile's
  Spaces. Switching Space switches them all; what you typed stays. A
  profile's bookmarks, reading list and history are its own (#784): ⌘D,
  Bookmark This Page and the bookmark bubble (and the editor it opens)
  bookmark a page into its tab's profile, and Move to Reading List adds it
  to that profile's list; the bookmarks bar, its folder menus, the ⋮
  menu's Bookmarks and History (its recently closed tabs), the Reading
  List, bookmarks and history side panels (History > Show history in side
  panel) and the Library's History (its
  pages and closed tabs, and Clear history) show the active Space's
  profile's, and an open side panel shows the other profile's after a
  Space switch. Bookmarks per Space still work inside a profile: a
  bookmark's Spaces are picked among the Spaces of its profile. A tab
  Close tabs I haven't used for closes is kept with its own profile, and a
  notification of a profile's page names its Space (or the profile). Keep
  history apart for each profile and the Library's Which profile? filter
  are for the older profiles and are gone here: each real profile has its
  own history. The bookmark manager (⇧⌘O, chrome://bookmarks) in a tab of a
  profile lists and edits that profile's bookmarks, Bookmark All Tabs (the ⋮
  menu's or the Mac menu bar's Bookmarks) saves the tabs of
  the active Space's profile into its bookmarks, and ⌘⇧T reopens the last
  tab you closed in that profile first (then the last of any profile, in
  its own profile) (#803, #797). On the Mac, the menu bar's Bookmarks and
  History follow the profile the front window shows, as the ⋮ menu does.
  An import from another browser brings each of its profiles into one Koan
  profile (#758, Importing below); Settings > Import on a settings page of
  a profile (its Addresses and cards) brings the profile picked, or the
  other browser's main one, into that profile instead of Default (#816). A
  downloads folder changed on that page shows in Profiles at once, and View
  Source and DevTools follow that profile's DevTools policy.
  A profile has no windows of its own (#751): whatever would open
  one (a page's notification, a download opened in Koan, a chrome:// page
  or a tab an extension of the profile opens, `--profile-directory`) opens
  a tab of the profile in a Koan window instead, in a Space that uses the
  profile (the one shown if it does, else the first, else a new Space named
  after the profile). New Window there and an extension's `windows.create`
  open a Koan window with such a Space; Open Link in New Window on its tab
  opens a New Blank Window with the page in the profile. Its app windows and
  popups stay its own, and Open in App and Open in Koan move its tab between
  them. Chromium's profile menu (Ctrl+Shift+M), the app menu's Profile
  submenu, chrome://profile-picker and chrome://settings/manageProfile are
  gone: the last two open Settings > Tab Management. On the Mac there is no
  Profiles menu, and the Dock menu lists no profiles. The extensions are the
  front tab's profile's (#753): the URL bar's extension buttons, the
  extensions menu (and the site access you give there), pins, badges, popups
  (they run in the profile, so their storage is its own) and keyboard
  shortcuts change with the Space; a tab's right-click menu has its
  profile's extension items; an extension installed from a Space's tab (the
  Web Store, Load unpacked) goes into its profile, and Manage Extensions
  opens that profile's chrome://extensions. uBlock Origin is on in every
  profile. A profile's extensions see Koan's windows as theirs, with only
  that profile's tabs and Spaces in them (#754): `chrome.tabs`,
  `chrome.windows`, `chrome.tabGroups`, `chrome.scripting` and
  `chrome.webNavigation` list, change and report only their own profile's
  tabs, another profile's tab id fails as a closed tab's does, and an
  extension can't close a Koan window; Default's extensions likewise see
  only Default's tabs. A tab's index is its place among the profile's
  tabs (no gaps for other profiles' tabs), `chrome.tabs.move` by index keeps
  a tab in its profile's Spaces (and refuses a move to a window with no
  Space of its profile), a new Space's `tabGroups.onCreated` reaches only
  its profile's extensions, and `chrome.sessions` lists and restores the
  profile's own closed tabs, back into the profile (#796). An agent may work in one of these profiles only if
  you tick it for that agent under Settings > Agent Control > Saved
  containers ("Work (your profile)") and it asks for it by name (`koan open
  --saved Work`), with Your logins on and Strict off (#760): its tabs are
  tabs of Work, in an agent Space of Work, with renderer processes none of
  your own tabs share, so "What agents can use" applies there as in Default
  (Your extensions off: Work's extensions don't run in them at all, don't
  list them, and see no fetch of theirs: their pages use no service or shared
  worker, #798). **Moving today's profiles over (#757):** the first start with
  the flag on turns each profile you made before (a container) into a real
  profile with the same name and colour, before any window opens: its
  cookies, logins to sites and site data (Local Storage, IndexedDB, service
  workers, caches) move into the new profile's folder, its
  history moves there (and leaves Default's at the next start), the extensions that were on in
  it are installed there with their settings (those it had off are not),
  and it gets a copy of Default's passwords, addresses and cards and
  bookmarks (from then on each keeps its own). Its Spaces, Essentials, open
  tabs, synced windows and closed tabs then use the new profile. A profile
  with a proxy of its own (a Space proxy, an SSH tunnel) keeps it as the new
  profile's proxy (#795; one an earlier start left as it was moves at the
  first start with this). It happens once; if Koan is stopped in
  the middle it carries on at the next start, and if a step fails
  everything is put back and your profiles keep working as before (Koan
  tries again at the next two starts). Turning the flag off again doesn't
  move anything back.
  Each profile has its own Essentials (#780), Default's included, as Arc
  keeps Favorites per profile: the grid shows the Essentials of the shown
  Space's profile, an Essential is a tab of its profile (its logins are that
  profile's), a tab you add to Essentials goes into its profile's grid and
  stays in its profile when you take it out again, and the other windows
  show it in the same profile's grid; after a restart (also with "On
  startup" set to open the New Tab page or pages, #808), and after the move
  above, it is in its profile's grid. (Profile-specific Essentials off in
  Settings > Pinned Tabs still shows every Essential in every Space.)
- **Delete browsing data** (Chromium's Clear browsing data: Settings >
  Privacy and security > Delete browsing data) clears every profile too:
  "Cookies and other site data" and "Cached images and files", for the time
  range you pick, in Default and in each profile. With profiles, the
  dialog's rows say "in every profile". Browsing history covers every
  profile's. The Library's **Forget About This Site** forgets the site in
  the profile its Which profile? filter shows (in every profile with All
  profiles), and says so.
- **Unload Space** (right-click the header or a Space button) frees the
  Space's tabs; they reload when you select them. Unload All Other Spaces
  frees all the others. Tabs on screen and tabs in use (playing sound, in
  a call or sharing the screen, open in DevTools, with a half-filled form,
  and others Memory Saver keeps) stay loaded; a toast says how many.
- **Delete Space** (same menu) closes the Space's tabs after asking. The
  last Space can't be deleted.
  It is gone for good: reopening one of its tabs (⌘⇧T, History)
  puts the tab in the Space you're in.
- Closing a Space's last tab leaves the Space with a new tab, where Zen
  shows an empty Space.
- Tabs in other Spaces keep running like any background tab (Koan's
  background-tab policy freezes all but the 5 most recently used ones);
  switching Space doesn't freeze them.

Spaces and the active one are restored on restart (Koan restores the
previous session by default). With Settings > On startup set to the New
Tab page or to pages, the window still opens with your Spaces (their
names, icons and colours; each with a new tab, the startup pages in the
Space that was active). So does a window opened on macOS after you closed
the last one.

After a crash or a forced quit, the next start brings the session back
without asking, as Zen does: each Space once, with its pinned and other tabs
in their order. A link or URL that start was given opens in the Space you
were in. If Koan crashes again within a minute of that, Chromium's "Restore
pages?" bubble asks first.

A tab whose page crashed, or was stopped for lack of memory, shows
Chromium's crashed-tab page ("Aw, Snap!"). If the page crashes again on
reload, its tips name Koan and its key for a private window (⌘⇧P, Ctrl+Shift+P
on Linux, or the key you set in Settings > Keyboard Shortcuts), not Chrome's
⇧⌘N, which is New Blank Window in Koan.

**Every window has the same Spaces** (Zen's window sync,
`koan.window_sync.enabled`): creating, renaming, re-icon'ing, re-theming,
reordering or deleting a Space in one window does the same in the others.
A new window (⌘N) gets all your Spaces; the Space it opened in becomes one
of them, keeping its tabs. Each window still shows its own Space and has its
own tabs in it (only pinned tabs and Essentials are shared, Zen's
`sync-only-pinned-tabs`: `koan.window_sync.sync_only_pinned`). A Space
created in another window shows a new tab here. Private windows have no
Spaces, and an agent container's Space stays in its window.

**New Blank Window** (⌘⇧N, File > New Blank Window, or "New Blank Window" in
the command palette) opens a window outside the sync, like Zen's: no Spaces,
no shared Essentials or pinned tabs, just its own tabs. A link opened in a
new window (Shift+click, "Open Link in New Window") opens a blank window
too while synced windows are open
(`koan.window_sync.open_links_in_blank_window`, Zen's
`open-link-in-new-unsynced-window`, on by default). A blank window comes
back blank after a restart, and when you reopen it from Recently Closed.
With `koan.window_sync.prefer_blank_windows` (Zen's
`prefer-unsynced-windows`, off by default) the two swap: New Window (⌘N)
opens a blank window and New Blank Window a synced one.

**Bookmarks per Space** (Zen's, #480): a bookmark or a folder can belong to
some of your Spaces. The bookmarks bar, its folder menus and » menu, All
Bookmarks, the ⋮ menu's Bookmarks, the macOS Bookmarks menu and the URL bar's
bookmark suggestions then show the active Space's bookmarks and those in no
Space; switching Space switches them. New bookmarks are in no Space, so they
show everywhere. To choose:

- **⌘D** (the bookmark bubble): the **Spaces** row under Folder, "All
  Spaces" or one Space. It is saved with Done, like the name and folder.
- **Right-click** a bookmark or folder (on the bar or in a bookmark menu),
  or several selected ones: **Spaces…** opens a list with a checkbox per
  Space. Tick several to put the bookmark in several Spaces. Tick none to
  show it everywhere.

A folder in a Space hides everything in it in the other Spaces. The bookmark
manager (⌥⌘B, chrome://bookmarks), the bookmarks side panel and extensions
always see every bookmark. Deleting a Space takes it off its bookmarks (one
left with no Space shows everywhere); renaming it changes nothing. Private
windows, New Blank Windows and an agent's Space show every bookmark. The
Spaces are kept in Chromium's Bookmarks file with each bookmark, so they
survive a restart; an HTML bookmarks export doesn't keep them. Turn it off in
Settings > Tab Management > Workspaces ("Bookmarks per Space…",
`koan.bookmarks.per_space`): every bookmark shows, and the Spaces you chose
come back when you turn it on again. Not yet: the bookmark manager doesn't
show each bookmark's Spaces, and an import from Zen doesn't bring Zen's
assignments.

Chrome's tab group commands do Zen's thing in a Space window: ⌘⌃P
(New tab group) opens the Create-a-Space form, ⌘⌃W (Close group) asks to
delete the Space, ⌘⌃X / ⌘⌃Z go to the next / previous Space, ⌘⌃C opens a
new tab as ⌘T does. Tab > Group Tab isn't there (use Move To). A Space is
never collapsed, and a tab group an extension makes becomes a Space with
the default theme (unless the extension sets a colour).

## Folders

As in Zen, a Space's folders are part of its pinned section: after its
pinned tabs, above the separator with Clear and "+ New Tab". A folder's tabs
are pinned tabs of the Space, so they survive Clear and ⌘W runs the pinned
close behaviour on them. A folder has a row with a folder icon and its name;
its tabs sit under it, indented, and subfolders nest inside it (five levels
at most).

- **Create a folder:** click **+** at the bottom of the sidebar and choose
  **Create Folder**, or right-click a tab and choose **Move to Folder >
  New Folder** (the folder takes the selected tabs). Type its name and
  press Enter.
- **Add tabs:** right-click a tab, **Move to Folder** and pick the folder;
  drop a tab on the folder's row (it lights up; the tab becomes the
  folder's first tab), or among its tabs. Near the row's top (or, for a
  closed folder or one with a single item, its bottom) the line shows
  instead, and the tab goes above or below the folder. A tab moved in is
  pinned; an Essential leaves the Essentials and keeps its pinned URL.
- **Take tabs out:** drag the tab among the pinned tabs above the folders
  (it stays pinned) or among the normal tabs (it's unpinned), unpin it
  (⌃⇧D), or use **Move to Folder > Remove from Folder** (it stays pinned).
- **Move a folder:** drag its row. It closes for the drag; the line shows
  where it will land (a folder's own tabs come before its subfolders, and
  folders before the Space's other pinned tabs), a lit row means into that
  folder, and it opens again where you drop it unless it holds the active
  tab. Never among the normal tabs, into itself or deeper than five levels.
  Over a Space button or a sidebar edge it switches Space, as tabs do, and
  dropped there it moves to that Space. While a dragged tab or folder would
  drop into a closed folder, that folder's icon opens.
- **Collapse / expand:** click the folder's row. A collapsed folder shows
  its tab count, and still shows its tab if that's the active one (the
  icon gets three dots).
- **Search a folder:** hover a collapsed folder for half a second; type to
  filter its tabs by title or site, use the arrow keys and Enter, or click
  one.
- **Folder menu** (right-click the row): Rename Folder (not while the
  sidebar is collapsed; as in Zen, a double click doesn't rename), Unload
  All Tabs (frees their memory and collapses the folder), New Subfolder,
  Change Space, Convert folder to Space, Unpack Folder (its tabs and
  subfolders move up a level), Delete Folder (closes its tabs; ⌘⇧T reopens
  them as loose tabs; a folder tab closed on its own reopens in its
  folder). A Space that a folder empties (Delete, Change Space, Convert to
  Space) stays, with a new tab.

![Folders](screenshots/folders-open.png)

Folders are saved with the session and come back after a restart, and with
a reopened window. With startup set to open the New Tab page or other pages,
the folders of the window you were in still come back, with their tabs
(unloaded until you open them), as in Zen.

Every synced window has the same folders (Zen's window sync): creating,
renaming, nesting, moving to another Space, reordering or deleting a folder
in one window does the same in the others,
and its tabs are the same synced pinned tabs, in the same folders. Deleting a
folder in another window leaves its tabs here (the tabs that closed there go
with their own sync). Collapsing or expanding a folder stays in its window,
as in Zen: a new window, and the next restart, open it the way you last
left it. A New Blank Window has no folders.

A window holds at most 1000 folders; past that, **Create Folder** and
**New Folder** do nothing. Folders read back from the session, the
Preferences file or the synced windows' saved state are checked as they
load, so a damaged or hand-edited file can't stop Koan from starting:
only the first 1000 are kept, a folder whose parent is missing (or in
another Space, or would make a loop) moves to the top of its Space, and a
folder nested deeper than five levels moves up next to the fifth level,
where Koan would have put it. Folders made in Koan are never changed.

## Space themes

Every Space has its own gradient theme, as in Zen. Right-click the Space's
header (or a Space in the bottom bar) and choose **Theme…**, or run
**Open Theme Picker** from the command palette (for the active Space), to
open Zen's theme picker beside the sidebar. In the Create-a-Space form,
**Theme…** picks the new Space's theme; the window previews it until
you create the Space or cancel.

- **Colour field**: click to place a colour, drag the big dot to change it,
  right-click it to remove it. Up to three colours.
- **+ / − / harmony**: add or remove a colour; the third button cycles the
  colour harmony (Complementary, Split, Analogous, Triadic, Floating) that
  places the other dots around the big one.
- **Presets**: five pages of Zen's preset swatches (arrows to page).
- **Opacity**: the wave slider; a flatter wave is a lighter tint. On macOS,
  over the glass (the blurred desktop behind the window), it sets how much
  of the blur shows: to the left Zen's most transparent, to the right fully
  opaque (no blur). It works without colours there too, and each Space keeps
  its own value.
- **Grain**: drag the handle around the dial for Zen's grain texture.
- **Automatic / Light / Dark** (top of the field): the window scheme, which
  websites follow too.

From the keyboard: Tab to the field, Enter adds a colour, the arrow keys
move the big dot (Shift for bigger steps), Delete removes it; the swatches
are one Tab stop (arrows move between them, Space applies one); the opacity
slider and the grain dial take the arrow keys, Home and End.

Changes show on the window at once and are saved when the panel closes.
A Space's theme is kept with its tabs in the session, so it comes back
after a restart; a tab moved to another Space takes that Space's theme.
The window's sidebar, toolbar and the margin around the page show the
gradient; switching Spaces cross-fades to the next Space's gradient. A
theme also decides whether the window's own colours are light or dark and
sets their accent, like Zen; websites keep following the appearance setting.

What websites use (Automatic, Light or Dark) is the picker's scheme
buttons, and the palette's "Switch to ... Appearance / Mode".
**Settings > Look and Feel > Dark Theme Styles** picks Default, Night (a
black window) or Colorful (dark surfaces tinted with the accent); Night and
Colorful are Koan's own (Zen has only the setting's name so far).
**Settings > Tab Management > Workspaces** turns Space themes off. Both
rows are the Zen look's: in the shadcn look (the default) they are greyed
out, with a note. The
custom colour list of Zen's picker is off by default, as in Zen; turn it on
with the pref `koan.theme.gradient.show_custom_colors`.

With a Chrome Web Store theme installed, the theme keeps the window's look
and Space themes are off until you remove it. (Chromium's Theme and Reset to
default rows are hidden, #300: the look draws over such a theme.)

## Compact mode

⌘S hides the sidebar; the page fills the window with a thin margin.
Move the pointer to the left edge (or press ⌘⌥S) to slide the
sidebar out, with its navigation buttons and URL pill. ⌘L and ⌘T
open the floating URL bar. The setting applies to all windows and persists.
The sidebar slides in over the page; the page doesn't move or reflow.

In the multiple-toolbars layout you choose what compact mode hides, in the
sidebar's menu under **Compact Mode**: **Hide sidebar** (the default, as in
Zen), **Hide toolbar** or **Hide both**. A hidden toolbar slides down when
the pointer reaches the top edge, with the window buttons.

The same choices are in Settings (⌘,) > Look and Feel > Show in
compact view, with Zen's "Briefly make the toolbar popup when switching or
opening new tabs in compact mode" (off by default): the hidden sidebar then
pops up for a moment whenever you switch tabs.

## Glance

⌥-click a link (or ⌥↩ on a focused link) to preview it in a card
over the page, as in Zen. The card grows out of the click and shrinks back
into it when it closes; the page behind fades into the window background.
**Open Link in Glance** in the link context menu does the same. An ⌥-click
on a link in the Glance page shows that link in the card. Shift+click opens
a new window, as in Zen and Firefox. Same-site links with a `download`
attribute still download.

Beside the card: close (Esc, or a click on the faded page), **Expand
Glance** to a tab (⌘O) and **Split Glance** with the
current tab. As in Zen, while you type in the Glance page the first Esc
only turns the close button red ("Press Esc again to close"); a second Esc
within 3 seconds closes. A page that asks before you leave it ("Leave
site?") gets to ask.

While the card is open, the browser's page commands act on the Glance page,
not the tab under it, from the keyboard, the menu bar or the toolbar, as in
Zen: Close Tab (⌘W) closes the card; Reload, Back and Forward, Stop
and zoom act on the Glance page (the Back, Forward and Stop buttons follow
it); Focus Location (⌘L) opens the URL bar in the sidebar with the
Glance page's address, and what you open from it loads in the Glance; Copy
Current URL (⌘⇧C) copies the Glance page's address. Find
(⌘F) is off in a Glance for now, and so is reloading a page that
came from a form. Bookmark, Print, Save Page, DevTools and View Source still
act on the tab under the card.

On macOS, as in Zen (whose default trigger is `alt` on every platform):
Alt is the Option key, so ⌥+click opens Glance, Meta is ⌘, and the split
view shortcuts are ⌘⌥V / ⌘⌥H / ⌘⌥G / ⌘⌥U, which take over View Source
(⌘⌥U) and Hide Others (⌘⌥H) from the keyboard. ⌃-click is a right-click
on macOS, so it isn't offered as a trigger there. On macOS the card
appears and goes without growing and shrinking (not verified on a Mac
yet).

**Settings** (Koan's settings, Look and Feel → Glance; Zen's
`zen.glance.enabled` and `zen.glance.activation-method`): **Enable Glance**,
and **Trigger method**: Ctrl + Click, Alt + Click (the default), Shift +
Click or Meta (Command) + Click (on Linux "Super + Click", which GNOME and
KDE often keep for moving windows). Both apply at once, in the pages already
open too, as in Zen. With another trigger
method, a click Glance can't open (not a web link, an app window) does
what that modifier does without Glance (⌘: a background tab; Shift: a
window). The "Koan Glance" flag in `chrome://flags` removes Glance
altogether.

## Split view

Besides the shortcuts above:

- **New Empty Split View** (⌘⇧*, the palette's New Split View, the Create
  menu's New Split, **Add Split View...** on the current tab) is Zen's
  one-tab split: an empty pane opens on the
  right with the URL bar over it. What you open from the URL bar fills the
  pane; Esc (or clicking away) takes the empty pane away again. Not from an
  Essential, a tab already in a split, or the empty pane itself.
- Split panes have no toolbar of their own (Chromium's favicon, domain and
  close over a pane's corner). Instead, as in Zen, a small header hangs from
  the middle of a pane's top edge while the pointer is over the pane:
  - its **expand** button takes that pane's tab out of the split and selects
    it (Shift-click keeps the selection where it was);
  - drag its **grip** (anywhere on it, also right at the window's top) to
    rearrange: the panes dim, the dragged one most, a thumbnail of it
    follows the pointer, and over the other pane a drop zone
    shows where it goes. Dropped on the other pane's middle the two swap; on
    one of its edges the dragged pane goes on that side, side by side or
    stacked, at half the space. Esc (or switching tabs) cancels.
  The header doesn't show in a page's own fullscreen or under Glance. A pane
  also closes and swaps from the tab context menu, and ⌘⌥U unsplits.
- Tab context menu: **Add Split View...** splits the tab with the current
  one (or opens an empty split, for the current tab), **Join 2 Tabs** splits a
  two-tab selection, **Split Out Tab** separates a split (Zen's labels).
  Upstream's **Arrange split view** and **Move tab into split view** stay.
- Link context menu: **Split Link to New Tab** opens the link beside the
  page; in a split, "Open link in left/right view" loads it in the other
  view.
- **Split by dragging**, as in Zen: hold a dragged tab over the middle of
  another tab's row for half a second; half the row lights up, and letting
  go splits the two side by side, the dragged tab on that half. Or drag it
  onto the page, near an edge (not the outer 10 px): the drag image turns
  into a card, a pane opens on that edge, and letting go splits the dragged
  tab with the page you were on (dragged onto its own page, the new pane is
  empty, with the URL bar). The top and bottom edges stack. Not for several
  tabs, Essentials or tabs already split; a split that would take a third
  pane shows Zen's toast instead.
- **Move a split by dragging:** a split view's row drags whole, as in
  Zen: the drag image shows both its tabs, and the split keeps together
  where you drop it.
- **Unsplit by dragging:** drag a pane's grip (the header's left button)
  onto the sidebar: the line shows where its tab will go, and letting go
  takes the tab out of the split, to that place, selected (hold Shift to
  keep the selection). The header's unsplit button does it in place.
- **Split shortcuts** (⌘⌥V / ⌘⌥H, Ctrl+Alt+V / Ctrl+Alt+H on Linux): with
  another tab selected, the two split; else the tab splits with the next tab
  of its Space, wrapping to the Space's first, never a tab of another Space.
  An Essential pairs with the next Essential. With nothing to pair, a new
  tab opens in an empty pane next to it, as in Zen.
- Chromium's split views have two panes (Zen's take four, in a grid): a
  third panel (Split Glance over a split, a split shortcut with more tabs
  selected) shows Zen's "Can't add more panels to the split view!" toast.

## Look

Koan's default look is **Zen's**: its colours (Zen 1.24b's zen-theme.css:
window frame `#181717` / `#e5e5e5`, content `#101010` / `#fafbff`, dialogs, panels, text, borders,
the system accent colour), per-Space gradient themes and, on macOS, glass.
Everything Koan or Chromium draws (the frame, sidebar, tabs, Essentials,
Spaces bar, URL bar, menus, bubbles, dialogs, find bar, settings, the new tab
page) takes its colours from that token set, so Chromium's own surfaces
match Zen too. The Zen look follows the system's light or dark mode.

**shadcn/ui's design system** is a second look, dark and near-black
(Chromium's greys never show): the same surfaces take their colours from
shadcn's tokens (`background`, `foreground`, `card`, `popover`, `primary`,
`secondary`, `muted`, `accent`, `destructive`, `border`, `input`, `ring`, the
`sidebar-*` set) and their corner radii from `--radius` (10px: sm 6, md 8,
lg 10, xl 14). The font is Geist (bundled, SIL OFL), from the next start,
on macOS and Linux (in the Flatpak and outside it).

**Settings > Look and Feel > Appearance** (browser-wide, applies at once to
every window):

- **Look**: shadcn/ui (default) or Zen. A profile that never chose a look
  follows the default; one that picked Zen keeps it. Zen has its gradient themes and the
  theme picker's per-Space colours; the choices below are shadcn's, and
  greyed out in the Zen look.
- **Mode** (shadcn only; Zen follows the system): Dark (default), Light, or Automatic (follow the system). The
  mode is the window's colour mode, so on macOS the title bar, scrollbars and
  native menus follow it. Websites keep their own colour scheme
  (Chromium's colour scheme, which this row sets once you change it, as the
  macOS View > Appearance menu does), as in Zen. Private windows are always
  dark.
- **Base colour**: Black (default), Neutral, Zinc, Slate, Stone or Gray.
  Black is Koan's near-black Zinc: background and frame `#09090b`, cards and
  popovers `#18181b`, borders and hover surfaces `#27272a`. The others are
  shadcn's own (Neutral's dark background is `#0a0a0a`, its cards `#171717`).
- **Accent colour**: none (the base's own primary colour), Blue, Green,
  Orange, Red, Rose, Violet or Yellow.
- **Paste a theme**: the CSS that ui.shadcn.com/themes or tweakcn.com makes
  (`:root { --background: oklch(...); ... } .dark { ... }`, in oklch, hsl,
  rgb or hex, and `--radius`). Unknown variables are ignored and missing
  ones keep the base colour's; text without any token is refused. Remove
  it to go back to the base colour.

The colours are shadcn's own OKLCH values, converted to sRGB exactly, and
generated from its registry (`scripts/gen_shadcn_palettes.py`).

In both looks the floating URL bar (typing in the URL bar, or ⌘T / ⌘L) is a
command-dialog card with a magnifier, a "Search..." placeholder (muted, also
while focused), a thin divider under the field and "title — url" suggestions.
It is the same card when there is nothing to suggest (an empty box on a fresh
profile), just without the rows (and without the divider), never Chromium's
own rounded field with its focus ring (#680).

- **Zen look**: the card is two thirds of the window wide (at most 750 px),
  centred as Zen centres it, on a flat `#181818` (white in light mode) fill
  with a 0.5 px outline, radius 15 and Zen's long soft shadow. The input row
  is 62 pt high with 17 pt medium text and no focus ring; the divider is
  inset from the card's edges. Suggestion rows are 49 pt high, radius 8, in
  14 pt medium text, the selected row in the accent colour. These row
  styles apply only to this card: any other omnibox popup keeps Chromium's.
- **shadcn look**: the card is 55% of the window wide, a little above the
  middle, on `popover` (#18181b), in Geist. With suggestions the card is
  Chromium's suggestions frame (its `rounded-xl` corners, its shadow); with
  none the input row keeps that frame's size, corners and shadow. Suggestions below it are
  `popover` too, with `accent` for the selected row, and the url in
  `muted-foreground`. Not yet: the background blur and the card's 0.9 alpha.

Limits: menus macOS draws itself (page context menus, the menu bar) are
dark or light with the mode but not coloured by the tokens; the font is
loaded at start. The system's high-contrast setting is not
followed by the colours the look sets itself (the system and core colours);
only Chromium's own high-contrast paths still apply.

## Settings

Settings is one page, `chrome://settings`, as Zen's are Firefox's
about:preferences with Zen's panes added. ⌘,, the ⋮ menu's
Settings and every link to a Chromium setting open it. Koan's panes come first
in its menu (`chrome://settings/koan/looks`, `/koan/tabs`, `/koan/shortcuts`,
`/koan/agents`), laid out like Zen's preferences, and Chromium's sections
follow (Profile, Autofill, Privacy, Fonts and zoom, Search engine ...). In the
shadcn look Chromium's sections are drawn with shadcn's components too
(cards, switches, drop-downs, buttons, fields, the menu); in the Zen look they
keep Chromium's own. The rows Zen hides in Firefox aren't shown either: the
AI section, the Theme row and Show home button (while the URL bar
replaces the new tab page), and the browser sign-in switch. A
link to one of Chromium's sections (`chrome://settings/privacy`, page info's
Site settings) opens that section in the same page, and ⌘, in a settings
tab goes back to Look and Feel there. The old address `chrome://koan-settings`
(and `chrome://koan-settings/<pane>`) still opens Koan's panes.

**Search.** The box at the top searches everything: Koan's settings and
shortcuts are listed first, then Chromium's sections with their matches
highlighted; "No results" only when neither has any.

- **Look and Feel**: the look (see "Look" above), the browser layout (Only
  Sidebar / Sidebar and Top Toolbar), the side panel's position (left or
  right) and Customize the toolbar (Customize Chrome's toolbar editor; the
  buttons show only in the Sidebar and Top Toolbar layout: in Only Sidebar
  the editor still opens, but the sidebar keeps its own buttons and its
  note says so), tabs on the right,
  compact mode, what it hides and its flash popup, and on Linux desktops
  that draw title bars (X11, KDE) the system title bar and borders.
- **Tab Management**: whether windows show the active Space's theme,
  whether background tabs freeze (see "Memory and power"), and Zen's tab
  behaviours (Zen's defaults):
  - closing a tab switches to the **most recently used** tab rather than a
    neighbour (on);
  - **Back** in a tab with no history (one opened from a link in another
    tab) closes it and returns to that tab (on; never for pinned tabs);
  - **⌃Tab** (and ⌃Page Up/Down) cycles within the Essentials or
    within the other tabs, whichever you are on (off), and can skip tabs
    that haven't loaded yet (off). With "Ctrl+Tab cycles through tabs in
    recently used order" on (Chromium's, the row above them), ⌃Tab
    follows that instead, as the page notes; ⌃Page Up/Down still follow
    Koan's settings.
  - **Browsing**: dragging a tab to the window's edge opens it in split
    view (on), and on macOS warn before quitting with ⌘Q and Tab
    highlighting links (Firefox keeps these in General > Tabs and Browsing).
- **Keyboard Shortcuts**: Zen's shortcut editor. Click a shortcut, type
  the new keys and press **Esc** (or **Enter**) to save them; **Backspace** clears the
  shortcut, **Tab** leaves it unchanged. A key another shortcut already
  uses is refused ("Conflicts with ..."), and so are ⌃Tab and
  ⌃Page Up/Down, which switch tabs. A key needs ⌘, ⌃ or ⌥ (the keys
  macOS keeps for itself are refused too), or is a function key. **Reset to Default** restores Zen's keys.
  Shortcuts for features switched off in `chrome://flags` aren't listed.

Changes apply at once to every window, private windows included (they
share the regular profile's settings), and the page follows changes made
elsewhere (e.g. ⌘S or ⌃⌥B). From a private window, ⌘, opens
the page in a regular one, like Chromium's settings.

**Look.** In the shadcn style Koan's panes take the look's tokens and font,
and so do Chromium's sections where they use Chromium's own text, card,
border, link and accent colours; their layout and controls stay Chromium's
(a full restyle is a follow-up). Drop-downs in Koan's panes show a chevron
centred at their right, like shadcn's Select: on a filled button in the Zen
style, on a bordered field in shadcn.

**Chromium's rows Koan replaces.** Chromium's Appearance section is gone
(#685): Koan's Look and Feel is the one place for how Koan looks. Its rows
that still do something are in Koan's panes (above) and write the same
prefs, following changes made elsewhere and greyed out when your
organisation sets them. What stays is Firefox's Fonts and Zoom: the section
and its menu item are **Fonts and zoom** (font size, Customize fonts, page
zoom; "Home button, fonts and zoom" while Show home button is offered).
`chrome://settings/appearance` opens it and `chrome://settings/fonts` its
Customize fonts subpage. Rows that would do nothing in Koan are hidden:
Show bookmarks bar (Look and Feel > Bookmarks bar decides), Show tab search
button (the sidebar has none), Automatically pin new tab groups (Spaces are
never saved tab groups), the tab hover card rows (the sidebar shows no hover
cards), the tab strip position, and Mode. In the shadcn style Koan's Look
and Feel > Mode and the macOS View > Appearance menu are one setting:
changing one changes the other (and a switch to the Zen style keeps that
mode); in the Zen style the theme picker and the palette's "Switch to ...
Appearance" set it, as in Zen. Every row's audit: `docs/SETTINGS_AUDIT.md`.

![Settings](screenshots/settings-look-and-feel.png)

## Memory and power

Koan is set up to stay light (details in `PERFORMANCE.md`):

- **Tabs restore on demand**: after a restart, or when you reopen a closed
  window, only the tab you see loads; the others load when you open them,
  as in Zen. Until then their rows show the page's title (and icon) from
  before the restart, also after a crash.
- **Memory Saver is on**: a tab hidden for 4 hours (for example in a Space
  you haven't used) is unloaded and reloads when you open it. Pinned tabs,
  tabs playing audio and sites you exempt are kept. Change it, or add
  exceptions, in Settings > Performance.
- **Background tabs freeze**: apart from the 5 tabs you used last, tabs in
  the background stop running (they wake for a few seconds each minute).
  Pinned tabs never freeze, nor do tabs that played audio in the last hour
  (so media keys still work), are in a call, use a device or show
  notifications; that holds under energy saver too. Sites on Settings > Performance > "Always keep these
  sites active" never freeze either. Turn freezing off in Koan's settings
  (Settings > Tab Management > Performance).
- **Energy saver** works as in Chrome: on a MacBook it turns on below 20 %
  battery (Settings > Performance > Energy saver).
- **Close tabs you haven't used** (off by default, Arc's auto-archive):
  Settings > Tab Management > Performance > "Close tabs I haven't used
  for": Never, 12 hours, 24 hours, 7 days or 30 days. A tab counts as used
  while it is the tab its window shows; the time goes on while Koan is
  closed, so an old tab goes at the next start, once the session is back.
  Never closed: Essentials, pinned tabs, tabs in a folder, the tab each
  Space shows, a Space's empty tab, agent tabs, a split view with a tab
  that stays, and tabs in use (playing sound, in a call, sharing the
  screen, open in DevTools, with a form you started, downloading, in
  picture-in-picture, or with a page that would ask before closing).
  Before the first close ever, a notice says so (with a **Settings**
  button), and nothing closes until the next check a few minutes later.
  Closed tabs are in the Library: History > Filter > Closed tabs, kept for
  120 days (up to 500), apart from ⌘⇧T's recently closed tabs. Click one
  to reopen it in its Space and profile; forget it with its row's button.
  Clearing history forgets those it covers; when the Library shows one
  profile, only that profile's. A tab opened in the background and never
  looked at counts from when it was opened, across restarts too. To try it
  without waiting, start Koan with `--koan-auto-close-tabs-after=<seconds>`
  (it shortens whatever time is set, not Never).

## Library

Zen's Library: press ⌥⇧L or click the Library button (the box with
sparkles, at the start of the sidebar's bottom bar, before the Space
buttons). It slides in over the sidebar
with three sections down its side, and opens on the one you used last:

- **Downloads** (⌘J): every download, newest first, with its size,
  site and date (hover a row for where it came from). Search, or filter by
  file type (images, video, audio, documents, archives, apps) and date.
  Hover or focus a row for cancel / retry / show in folder and **⋯** (open,
  cancel, retry, copy the file or its link, remove from the list, delete
  the file after asking); right-click or the menu key opens the same menu.
  Click a finished download to show it in the file manager, or open it from
  **⋯** (a download in progress isn't set to open when done: a file only
  opens when you open it). A download Chrome warns about (dangerous or
  insecure) is never opened from here: clicking it shows Chrome's warning,
  where you keep or delete it. While anything downloads, the Downloads tab
  shows a progress ring. Right-click the Downloads tab to clear the list or open
  `chrome://downloads`.
- **Spaces**: a card per Space with its tabs, tinted with its theme's main
  colour. Click the name to rename it, the icon for the Spaces' emoji
  picker, the brush for the theme picker; drag the arrows at the bottom to reorder the Spaces (the
  bottom bar follows). **⋯** has Change Icon, Theme…, Unload Space,
  Unload All Other Spaces, Create Space and Delete Space (it asks, and not
  for the only Space). **+** after the last card, like Create Space, closes
  the Library and opens the Create-a-Space form. Click a tab to go there.
  The Library widens to fit the cards.
- **History** (⌘Y or ⌘⇧H): the last 120 days by day. Search, or **Filter**:
  when (today since midnight, this week, this month), sort (by date, site, most visited,
  last visited), what to look through (history or the tabs closed
  recently, including those Koan closed because you hadn't used them; see
  Memory and power) and, once you have a profile, which profile (each
  opening shows the active Space's; All profiles shows everything). Click a page to open it in a new tab; ⌘-click or
  middle-click opens it in the background and keeps the Library open.
  Hover a row for its visit time and the forget / reopen buttons;
  right-click for "Forget About This Site" (its history, cookies, site data
  and cache, in Default and in every Space profile). Right-click the History tab to clear history from the last
  hour, 12 hours, today, week, month or everything (it asks first, naming
  the range), or to open `chrome://history`. Forgetting and clearing act
  on the profile the filter shows, and the question names it ("in the
  Work profile"); with All profiles they act on every profile. Where policy forbids deleting
  history (AllowDeletingBrowserHistory) nothing here offers to, as on
  Chrome's History page.

Esc, the back arrow at the bottom of the side column, the same shortcut
again, opening a tab, or (with a touchpad) a two-finger swipe back over it closes
the Library; swiping past the first Space opens it (see Spaces). Incognito
windows have no
Library: there ⌘Y shows Chrome's notice that history isn't saved, as
in Chrome, and the Downloads key opens `chrome://downloads`.
With "Reduce motion" set in the system, it opens and closes without
sliding.

## Media

When a tab in the background plays music or video, a card appears at the
bottom of the sidebar, as in Zen (macOS Now Playing and the media keys
control the same media): the site's icon, previous / play-pause / next and
mute. Hover it for the title and artist, the progress (click or drag to
seek; the media pauses while you drag, as in Zen), picture-in-picture and
close. Cards are only in windows with the sidebar (tabs on top have none). Click the card (or the icon) to go to
its tab, in its Space; the card hides while that tab is selected. Up to
three cards stack, the newest in front. Close pauses the media and
dismisses its card. From the keyboard, Tab into a card to expand it; on the
progress bar Left/Right seek by 5 seconds, Home/End jump to the ends.

![Media card, collapsed and on hover](screenshots/media-cards.png)

## DRM video

Koan plays DRM-protected video and music (Widevine), as Zen does with
Firefox's Widevine plug-in. Chromium can't ship Google's Widevine CDM
inside an unbranded app, so, as in Chromium, Koan downloads it from
Google's component update server shortly after the first launch (about
10 MB, into the profile's `WidevineCdm` folder). Until then, and when you
are offline on the first launch, DRM sites say the browser isn't supported;
wait a minute or open `chrome://components` and click **Check for update**
under **Widevine Content Decryption Module**. It updates itself from then
on.

**On Linux, restart Koan once after the download.** Chromium on Linux loads
the CDM only when the browser starts (before its sandbox locks down), so the
first download plays only after a restart; later updates, too, take effect
at the next start. Each profile folder keeps its own copy: in the Flatpak
it is `~/.var/app/dev.koan.Koan/config/koan/WidevineCdm/`, or
`<folder>/WidevineCdm/` for a profile started with `--user-data-dir=<folder>`
(on the command line or in `koan-flags.conf`), and Koan lets the sandbox read
the copy of the profile it runs with. Netflix's VMP signature (below) is a macOS
and Windows matter; on Linux, Netflix and other services that need a
higher security level may play at a lower resolution or not at all, as in
other Chromium-based browsers.

**Settings > Privacy and security > Site settings > Additional content
settings > Protected content** ("Sites can play protected content") turns
it on or off; it is on by default, and works in Incognito windows too.

**Netflix needs more:** on macOS, Netflix (and some other services) only
licenses video to a browser whose framework carries a Widevine **VMP**
(Verified Media Path) signature. Koan's builds can carry one
(`Koan Framework.framework/.../Resources/Koan Framework.sig`), but don't
yet: without it the CDM still plays content that doesn't require VMP
(for example Bitmovin's DRM demo), and Netflix shows an error (M7121 or
similar). See "VMP signing" below for where that stands.

### Checking it (Mac)

1. Start Koan with a fresh profile, wait a minute, and open
   `chrome://components`: **Widevine Content Decryption Module** has a
   version (not `0.0.0.0`).
2. <https://bitmovin.com/demos/drm>: the Widevine stream plays.
3. Spotify Web (<https://open.spotify.com>, signed in) plays a song.
4. Netflix: expected to fail with an error until Koan is VMP-signed; with a
   VMP signature it plays.
5. Scripted: `scripts/mac/suite.sh --all-e2e --only widevine --skip-cxx
   --skip-visual <Koan.app>` (`scripts/e2e/widevine.mjs`: the component
   installs and `requestMediaKeySystemAccess('com.widevine.alpha')`
   resolves). It needs the network, so it isn't part of the regular suite.

### Checking it (Linux Flatpak)

1. Install the bundle and start Koan with an empty profile
   (`flatpak run dev.koan.Koan`; to start over, quit and delete
   `~/.var/app/dev.koan.Koan/config/koan`).
2. Wait a minute, open `chrome://components`: **Widevine Content Decryption
   Module** has a version (not `0.0.0.0`). If it doesn't, click **Check for
   update**.
3. `~/.var/app/dev.koan.Koan/config/koan/WidevineCdm/` has a version folder
   and `latest-component-updated-widevine-cdm`.
4. Quit Koan completely and start it again.
5. <https://bitmovin.com/demos/drm>: the Widevine stream plays. If the
   player shows "The MediaKey object could not be created/initialized
   (`DRM_MEDIA_KEY_INITIALIZATION_FAILED`)", Koan found the CDM but the
   sandbox can't load it; Koan's output (start it with `flatpak run
   dev.koan.Koan` in a terminal) then says `CDM at
   <profile>/WidevineCdm/<version>/... could not be loaded`. Until the
   restart after the download, the page finds no Widevine at all.
6. Spotify Web (<https://open.spotify.com>, signed in) plays a song.
7. The same with another profile folder: steps 1 to 5 with
   `flatpak run dev.koan.Koan --user-data-dir=<folder>`, where `<folder>` is
   one the Flatpak can write to (under `~/.var/app/dev.koan.Koan/`, or
   Downloads, Documents and the other folders it has access to); its CDM
   goes to `<folder>/WidevineCdm/`.

### VMP signing

`scripts/mac/widevine_vmp_sign.sh <Koan.app>` writes the VMP signature with
castLabs' EVS service (the `castlabs-evs` Python package, installed by the
script into a virtualenv). It must run after the app is built and
**before** Apple code signing, because the signature file sits in the
framework's sealed Resources (the VMP hash itself doesn't cover the code
signature, so re-signing ad hoc later, as above, keeps it valid). The
packaging step (`scripts/ci/mac_package.sh`) and `scripts/build.sh` run
it themselves when an EVS login is available, and skip it otherwise.

**Known limit:** EVS's free tier signs the binaries it recognises: castLabs'
own Electron for Content Security releases. A Chromium fork's framework is
expected to be refused ("Binary signature denied"); the script then keeps
the unsigned app, prints a warning, and the build goes on
(`KOAN_VMP_REQUIRED=1` makes it fail instead). A VMP signature for Koan
itself needs a Widevine agreement: Google's Widevine programme (as Brave
and Vivaldi have) or castLabs' commercial 3PL service. The signing step
stays the same.

To set it up (maintainer):

1. On the Mac, in a plain Terminal: `python3 -m pip install --user
   castlabs-evs`, then `python3 -m castlabs_evs.account signup` (email,
   name, organisation, an account name and a password; then the code
   castLabs emails). This caches the login in `~/.config/evs/config.json`.
2. Local builds: `scripts/build.sh` now signs after each build. To sign an
   existing build: `scripts/mac/widevine_vmp_sign.sh
   chromium/src/out/Koan/Koan.app`, and check it with `--verify`. Tokens
   expire after about a month; `python3 -m castlabs_evs.account reauth`
   renews them.
3. Nightly builds: in the GitHub repository, **Settings > Secrets and
   variables > Actions > New repository secret**, add `EVS_ACCOUNT_NAME`
   (the account name) and `EVS_PASSWD` (its password). The nightly and
   manual macOS runs pass them to the packaging step only; pull request
   runs never get them.

## Downloads

With the system's reduced motion setting on, Koan skips its animations
(the download animation, the welcome screen's, the media cards' fades).

Starting a download sends a small download icon flying from where you
clicked to the Library button at the bottom of the sidebar (or the
downloads button, with the toolbar showing and no Library button). While
compact mode hides the sidebar, it lands on a tile with the Library icon
that slides in at the bottom corner on the sidebar's side for a moment.

![Download animation](screenshots/download-animation.png)

## Moving the window

Drag empty space at the very top of a page (the top 5%) to move the window,
like a title bar, as in Zen. Text, links, buttons, videos and anything else
on the page that you can click or select keep working as usual; a click
there is still a click. Turn it off in Settings > Look and Feel > Window
dragging.

## Welcome

The first time Koan starts with a new profile it offers a short, optional
setup over the first window: "The only browser you need", then four
steps (five in the Zen look). Every step but the colours one has Skip, and **Skip setup** (top right) or Esc leaves at
any point; nothing changes until a step's Next. It shows once (start Koan
with `--force-first-run` and a new user data directory to see it again).
It covers the whole window; the window buttons stay usable, and the empty
space around the card drags the window.

- **Shortcuts** (macOS): Koan uses Zen's keys, which give a few of Chrome's
  keys another job. Keep Zen's, take Chrome's, or pick per key:

  | Key | Zen's shortcuts (default) | Chrome's shortcuts |
  |---|---|---|
  | ⌘S | Compact mode | Save page (compact mode moves to ⌃⌘S) |
  | Inspect | ⌥⌘L | ⌥⌘C |
  | Downloads | ⌘J | ⇧⌘J |
  | Private window | ⇧⌘P | ⇧⌘N |
  | ⌥⌘← → | Switch Space | Switch tab |
  | ⇧⌘D | Pin tab | Bookmark all tabs |

  Your choice is saved as your own keys in Settings > Keyboard Shortcuts,
  where you can change any of them later.
- **Import** (one click, #648): the browsers Koan finds on your Mac (or on
  Linux: [On Linux](#on-linux)), each with its app's icon (Zen, Arc, Google
  Chrome and the others in [Importing from another
  browser](#importing-from-another-browser), the one you used last first;
  then Safari, Firefox and a bookmarks file), or, if it finds none, "Import
  from another browser…". If it finds a Chromium-based browser (Helium,
  Chrome, Brave, Arc...), it picks the one you used last for you, its "All
  profiles" when it has several, and the button reads **Import from
  Helium**. Press it and everything that browser has comes along: nothing
  to tick. **Choose what to bring** lists the items, all ticked, if you want
  less.
  - **The browser still open**: the step says "Quit Helium to continue" and
    waits. Koan never quits it or sends it anything. Once it has quit, the
    import starts by itself, with no other click (Cancel goes back to the
    list). Koan sees that a Chromium-based browser is open from its
    profile's `SingletonLock` and the lock on its History database on Linux
    (a crash's leftover lock doesn't count), and from its running app on
    the Mac.
  - **One keychain prompt** (macOS): the step says first that macOS will ask
    once for the browser's key; passwords, sign-ins and cards share that one
    answer. On Linux the key comes from your keyring without a prompt
    (KWallet may ask once).
  - **Progress, then a summary**: each item turns into a check as it comes
    along, then "Everything from Helium is here", with what can't come
    along (sites that tie a sign-in to that browser on this device, and its
    passkeys, may ask you to sign in again).
  - **Finishing**: with sign-ins and site data, the step then says
    "Finishing…" while it gets the browser's site storage (Local Storage,
    IndexedDB...) ready for Koan's own profile, which is open and can only
    take it at a start (#661). The last step then says Koan restarts once,
    and **Start browsing** restarts it by itself: it comes back signed in,
    sites that keep a sign-in in their storage too.
  - **Then**: "Make Koan your default browser" (left out when it already
    is): **Make Koan the default** shows the system's own confirmation on
    the Mac; **Not now** moves on. When the import brought the browser's
    settings, the search engine step is left out: its default search
    engine came along.
  - Safari and Firefox import the same way. A bookmarks file, or "Import
    from another browser…", opens Chromium's import dialog once the setup is
    over. "Start fresh" (the first choice) or the step's Skip imports
    nothing.
  - Koan remembers the browser you imported from (also from Settings).
  The setup never waits for the list: if finding the browsers (or loading
  the search engines, which waits for your keyring) takes more than a few
  seconds, the step offers "Import from another browser…" and the list
  replaces it once it is ready.
- **Colours** (the Zen look only, as Zen's welcome; the shadcn look has no
  Space themes): "Your space, your colors." Zen's theme picker opens on the
  card; what you pick there is your first Space's theme, shown on the
  window as you go and saved when you leave the step (it fades out). Back
  and Next only: the picker's theme is the choice. Change it later with the
  Space's **Theme…**.
- **Search engine**: Brave Search is chosen; pick another if you like. It
  applies on Next. In the European Economic Area (and the other regions where
  Chromium shows a search engine choice screen) the step *is* that choice
  screen: Chromium's list in its order, with nothing chosen for you, and Next
  records your choice so Chromium doesn't ask again. If you skip the step
  there, Chromium asks later. Each engine shows its logo, bundled with
  Koan so it shows on a fresh profile and offline (Brave, Google, Bing, Yahoo,
  DuckDuckGo, Ecosia, Perplexity, Qwant, Startpage, Mojeek, Yandex, Baidu,
  Sogou, Naver); the few others some regions list (PrivacyWall, Yep, You.com,
  Seznam, Daum, 360, Cốc Cốc) their initial (Chromium's own logos are only in
  Google Chrome builds, and nothing is fetched before you choose).
- **Done**: "You're all set. Enjoy browsing." with **Start browsing**.

## Ad blocking (uBlock Origin)

Koan comes with **uBlock Origin**, on in every profile from the first start
(and in existing profiles after the update that brought it), as Helium does.
It is uBlock Origin's own release, unmodified, installed as an ordinary
extension: it is in the extensions menu (Extensions in the site's panel),
where you can pin it to the pill, open its dashboard (filter lists, your own
filters, per-site switches) or turn it off. Turning it off or removing it is
remembered for that profile; Koan never turns it back on or reinstalls it.
Its filter lists update by themselves; a newer uBlock Origin comes with a Koan
update, which keeps its settings and whether it is on. To use it in
Incognito windows, allow it there in its details (Manage Extensions).

**Manifest V2 extensions** still install and run in Koan, as in Helium: Load
unpacked (Manage Extensions, Developer mode), a `.crx`, or ones an import or
another Chromium browser's profile brings, with no "no longer supported"
notice. Chromium's own deprecation turns them off; Koan keeps them on, and turns
back on the ones Chrome turned off. The Chrome Web Store no longer offers MV2
extensions, so there is nothing to install from there.

## Importing from another browser

The welcome's import step, and **Import bookmarks and settings** in
Settings (also Koan > Import Bookmarks and Settings… in the menu bar),
list the browsers whose data Koan finds in your Mac's
`~/Library/Application Support`, the one you used most recently first:

| Browser | What comes along |
|---|---|
| Zen | bookmarks, history, form entries, and its Spaces and pinned tabs (below) |
| Floorp, LibreWolf, Waterfox | bookmarks, history, form entries |
| Arc | bookmarks, history, saved passwords, search engines you added, form entries, settings and site permissions, cookies and site data (you stay signed in), and its Spaces and pinned tabs (below) |
| Dia, Google Chrome, Brave, Microsoft Edge, Vivaldi, Chromium, Helium | bookmarks, history, saved passwords, search engines you added, form entries, settings and site permissions, cookies and site data (you stay signed in), open tabs (below); with All profiles, each profile as a Koan profile with its Space (below) |
| Safari, Firefox (Chromium's own) | bookmarks, history, and what Chromium brings from them |
| A bookmarks HTML file | bookmarks |

A browser with several profiles is listed once per profile, under the
profile's name. A Chromium-based one (Arc, Dia, Chrome, Brave, Edge,
Vivaldi, Chromium, Helium) with two profiles or more is listed first as
**All profiles**, picked by default: one import brings every profile's
bookmarks, history, saved passwords, search engines and form entries.
In the welcome, one click brings everything (above); in Settings, pick
what to bring in the dialog, then Import.

- **Profiles as Koan profiles** (Helium, Chrome and the other Chromium
  browsers but Arc, below; with All profiles and **Spaces and pinned
  tabs** on): each of the browser's profiles becomes a Koan profile of the
  same name (one you already have of that name is reused), with a Space of
  that name in it, so each keeps its own cookies and logins from then on.
  **Order:** the profile you used last in that browser comes first, then
  the others in the order the browser lists them (its Local State's
  `last_used`, then `profiles_order`). So the first Space is the profile you
  were in when you quit it, which may not be its default profile. That
  first Space takes your window's own Space while that has no pinned tabs:
  it keeps the tabs it has, which move into that profile, and it stays the
  one shown. The other Spaces are added after it, not shown. With **Open
  tabs** on, each Space gets its profile's open tabs (below). With **Cookies and site data**, each profile's sign-ins come
  along into its Koan profile (below).
- **Open tabs** (Helium, Chrome and the other Chromium browsers but Arc,
  whose Spaces bring its tabs; on in the dialog, where it shows when the
  browser has a last session): the windows and tabs the browser had open
  when it last quit, from its session files (Koan reads a copy). From one
  profile they go in the Space you're in; it takes the profile's name only
  if it is still Koan's untouched first Space and you named that profile
  yourself (never "Person 1" or "Your Helium"). With All profiles each
  profile's go in its own Space. Pinned tabs stay pinned. **Each tab group
  becomes a folder with its name, and its tabs become pinned tabs in that
  folder.** Every other tab comes as an ordinary tab, in order (the window
  you used last first, then the others), each with its back and forward
  history, and its title (from the session, else from that profile's
  history) shows before it loads. The tab you had selected is the one
  shown; the others don't load until you open them. A pinned tab the browser shows in every window
  (Helium) comes once. New tab pages, `chrome://` pages and extensions'
  pages are left out, and so are popups and app windows. Quit the browser
  first: its session files are only complete once it has closed. A session
  the browser saved only encrypted can't be read.
- **Cookies and site data (stay signed in)** (every Chromium-based browser;
  on by default): the browser's cookies come along with everything they
  had (expiry, Secure, HttpOnly, SameSite, partitioned cookies' top-level
  site), so you stay signed in to the sites you were signed in to. They are
  encrypted with the same key as the passwords (the same one keychain
  prompt on the Mac). One profile's go into Koan's own profile; with All
  profiles (and Arc's profiles), each profile's go into its Koan profile.
  Expired ones are left out. The sites' own stored data (Local Storage,
  IndexedDB, service workers and their caches, File System) comes along
  only into a Koan profile the import makes, before anything opens it; a
  profile you already had keeps its own and gets the cookies only, which
  the dialog says when it's done. The exception is the first import, from
  the welcome (#648), into Koan's own profile, which holds nothing of yours
  yet: its site data is set aside and swapped in when Koan restarts by
  itself, so sites that keep you signed in with stored data (Slack,
  Discord, Notion...) do too. Koan's own data from before is kept beside it
  until the start after (`<name>.replaced-<date>` in the profile's folder),
  and if the swap fails partway Koan's own comes back. From a browser on a newer Chromium than
  Koan's, IndexedDB and service workers stay behind (Koan might not read
  their newer format). Sign-ins bound to that browser's device key
  (Google's Device Bound Session Credentials) and passkeys kept in its own
  store may still ask you to sign in again.
- **Each profile's history in its Koan profile** (#656; with All profiles,
  and Arc's profiles): a profile's history is that Koan profile's, so its
  Spaces' URL bar suggests it and the other profiles' don't (with Keep
  history apart for each profile, on by default). This makes the Koan
  profiles even without Spaces and pinned tabs. With the Spaces, each
  profile's bookmarks go on the bookmarks bar as they were in that browser,
  shown only in that profile's Spaces (bookmarks per Space; its other
  folders in an "Imported from …" folder on the bar); without them, or with
  bookmarks per Space off, in a folder per profile, named after it.
  Passwords, search engines, form entries, settings and site permissions
  are shared by every Koan profile, as in Firefox's containers: every
  profile's come in, once each.
- **With real profiles** (#758; chrome://flags **Koan real profiles** on):
  each of the browser's profiles comes in whole into one Koan profile, and
  into no other: its bookmarks (on that profile's own bar, as Chromium's
  import puts them), history, saved passwords, search engines, form
  entries, settings and site permissions (default search engine, site
  exceptions, zoom levels, addresses and cards), cookies and site data,
  extensions (installed in that profile only, each with its own settings
  and data), Spaces, open tabs and Essentials (Arc's Spaces keep their
  profile). The browser's main profile (its `Default` folder) goes into
  Koan's Default; each other one into the Koan profile of its name, made
  by the import or reused if you have one of that name. One profile picked
  on its own goes into Koan's Default. A new Koan profile gets its site
  data before it first opens; Koan's Default (and a profile you already
  had) gets its cookies at once and its other site data at the restart
  the welcome does. **Replace with … data** in Settings replaces every Koan
  profile too, each with the site data of the browser's profile of the
  same name, and **Restore my previous Koan data** brings them all back.
  A page an extension opens as the import installs it is closed, in any
  profile.
- **Search engines**: only the ones you added in that browser (Settings >
  Search engines), not its built-in ones nor those it picked up from sites;
  one whose keyword or address Koan already has is skipped. **Form
  entries** are the values it suggests in forms.
- **Settings and site permissions** (the Chromium-based browsers; on by
  default in the dialog): its default search engine (Koan's own when it has
  the same one, else added), its site exceptions (camera, microphone,
  location, notifications, pop-ups, sound, clipboard, automatic downloads
  and the other per-site choices of Site settings; not one-time or
  temporary grants, and not over a choice you already made for that site
  in Koan), the zoom of each site and the default zoom, its saved addresses
  and cards (Settings > Autofill and passwords; a card's number is
  decrypted with the same key as the passwords, so the same keychain
  answer covers both; its security code stays behind) and IBANs, the
  downloads folder (if it exists on this computer) and "Ask where to save
  each file", "Continue where you left off" or the pages to open on
  startup (opened as well as your session, which Koan keeps by default; not
  "Open the New Tab page"), and the languages and translate settings. With All profiles,
  the settings of the last-used profile, and every profile's site
  exceptions, zoom levels, addresses and cards (once each). Not its sync
  and account settings, nor its look.
- **Extensions and their settings** (#645; the Chromium-based browsers, on
  by default in the dialog): each extension from the Chrome Web Store is
  installed again from the store, with no prompt (you accepted its
  permissions in that browser) and the same id, so its settings and data
  come along (its `chrome.storage` and IndexedDB). It is on or off as it
  was, keeps Incognito and file access, its site access ("On click" or "On
  specific sites", with the sites you allowed) and its toolbar pin, in the
  same order. An extension Koan already has is left as it is. Extensions
  that aren't in the Chrome Web Store (loaded unpacked, from Edge's store or
  another site) are named when the import ends but not installed; themes
  and the browser's own built-in extensions are skipped. **uBlock Origin**
  (the store's, or Helium's built-in one) isn't installed from the store,
  which no longer serves it: its filters, lists, trusted sites, rules and
  settings go to Koan's own uBlock Origin, as its "Restore from file" would
  (its settings show "Last restore: Helium (imported by Koan)"). If the
  store can't be reached, or Koan has no uBlock Origin of its own yet, the
  import says which are still to come and Koan tries again when it next
  starts, for up to 14 days after the import. Settings kept for later only
  go into a uBlock Origin you haven't changed since, never over your own
  filters, lists or trusted sites. With All profiles, each extension comes
  once (Koan's profiles share them) and is turned off in the Koan profiles
  whose browser profile didn't have it. The welcome, onboarding or "please
  pay" tabs an extension opens when it is installed are closed at once (you
  had set it up in the other browser). A toast says how it went: how many
  extensions came (each once), which are still to come or not brought and
  why, and whose install tabs were closed.
- **What can't come along**: cookies from Firefox-based browsers and
  Safari (only Chromium-based ones' come along).

If the bookmarks bar is empty the bookmarks go on it; otherwise into an
"Imported from …" folder on it.

- **Passwords and cookies** from Arc, Chrome and the other Chromium
  browsers are encrypted with that browser's key in your keychain ("Arc
  Safe Storage", "Chrome Safe Storage", Helium's "Helium Storage Key"…),
  asked once even for All profiles (cards share it too). When you import them, macOS asks whether Koan may
  use that key: choose **Allow** (or Always Allow). If you deny it, the
  rest is imported without the passwords and cookies.
- **Zen's passwords** can't be imported directly: Chromium can't decrypt
  Firefox-based passwords on macOS. In Zen, open `about:logins`, then ⋯ >
  Export Passwords, and import the CSV file in Koan's Password Manager
  (Settings > Autofill and passwords > Password Manager > Settings >
  Import passwords).
- **Zen must be closed** to import from it (it locks its profile); Koan
  asks you to close it. Arc and Chrome can stay open (Koan reads a copy of
  their files), though closing them first brings the very latest.
- **Spaces and pinned tabs** (Zen and Arc; on in the welcome's import step
  and in the dialog, where it shows for those two): each of the browser's
  Spaces becomes a Koan Space, with its name, emoji and colours, its pinned
  tabs and its folders, and its Essentials (Arc's Favorites) become Koan's
  Essentials. The first Space takes your window's own Space while that has
  no pinned tabs yet; the others are added after your Spaces, and the window
  stays where it is. The tabs don't load until you open them. Koan has room
  for 12 Essentials: the rest are pinned in the first imported Space. From
  Zen this comes from its session file (Zen must be closed, as for the
  rest); unpinned tabs, Glance tabs and live folders stay behind, and Zen's
  drawn Space icons (Koan's are emoji) too. Without this option, Arc's
  pinned tabs and Favorites arrive as bookmarks instead: a folder per Space
  (Arc's folders inside it) and a "Favorites" folder.
- **Arc's profiles.** In Arc each Space belongs to a profile with its own
  logins; so it does in Koan. Each Arc profile becomes a Koan profile of the
  same name (one you already have of that name is reused), and each Space
  and Favorite comes in the profile it had in Arc. Arc's main profile is
  Koan's Default. With several Arc profiles, Arc is listed first as **All
  profiles**: one import brings every profile's Spaces, each in its profile,
  and each profile's history, bookmarks, cookies and site data into it (as
  above; Arc's main profile is Koan's Default); passwords are every Koan
  profile's. Each Arc profile is also listed on its own, and its data goes
  to its Koan profile too.
- **Arc's link rules** (Air Traffic Control) become Koan's Space routes
  (Settings > Spaces > Space routing) when you import the Spaces: a rule
  "URL contains" or "URL is" a text, sending links to a Space you import,
  routes them to that Koan Space, after your own routes. Its default for
  links from other apps comes along if it names an imported Space and you
  have none set. Rules for Little Arc or the most recent Space, rules on
  the app a link came from, and rules with several conditions are left out.
- Arc's import reads only its files (Arc doesn't need to run, or even
  start again). Arc runs only on macOS and Windows: on Linux, and on the
  Mac without Arc, there is nothing to list.
- Not imported yet: open (unpinned) tabs.

### On Linux

On Linux (#493) Koan looks in your home folder, for each browser both where
its own package keeps its data and where its Flatpak does
(`~/.var/app/<app id>`):

| Browser | Folders | What comes along |
|---|---|---|
| Zen | `~/.zen` or `~/.config/zen`; Flatpak `app.zen_browser.zen` | bookmarks, history, form entries, saved passwords, and its Spaces and pinned tabs |
| Firefox | `~/.mozilla/firefox` or `~/.config/mozilla/firefox`, the Snap's; Flatpak `org.mozilla.firefox` | bookmarks, history, form entries, saved passwords |
| Floorp, LibreWolf, Waterfox | `~/.floorp`, `~/.librewolf`, `~/.waterfox` (or under `~/.config`); their Flatpaks | bookmarks, history, form entries, saved passwords |
| Google Chrome, Brave, Microsoft Edge, Vivaldi, Chromium | `~/.config/google-chrome`, `BraveSoftware/Brave-Browser`, `microsoft-edge`, `vivaldi`, `chromium`; their Flatpaks | bookmarks, history, saved passwords, search engines, form entries, cookies and site data, extensions; All profiles as on the Mac |
| Helium | `~/.config/net.imput.helium` (its AppImage and its packages; it has no Flatpak) | bookmarks, history, saved passwords and cookies (its key is Chromium's: "Chromium Safe Storage"), search engines, form entries, site data, extensions (its uBlock Origin's settings into Koan's); All profiles as on the Mac |
| A bookmarks HTML file | | bookmarks |

Arc and Dia don't exist on Linux. A browser installed both ways is listed
once, with the profiles of both. Each one shows the icon its package or
Flatpak installed, else its initial.

- **In Koan's Flatpak** Koan may read those folders and nothing else of your
  home folder (read-only), plus the Flatpak apps' icons. It sees a browser
  installed after Koan started once Koan restarts.
- **Passwords and cookies** from Chrome and the other Chromium browsers are
  encrypted with that browser's key in your keyring ("Chrome Safe Storage"
  in GNOME Keyring or KeePassXC, "Chrome Keys" in KWallet). Koan reads that
  one key, once, only when you import passwords, cards or cookies. KWallet
  asks whether Koan may open the wallet: choose **Allow**. Koan never unlocks a locked keyring; if the key
  isn't there or you refuse, the passwords and cookies saved without a
  keyring (a browser run with `--password-store=basic`) still come along
  and the others stay behind, as on the Mac when you deny the keychain.
  Passwords and cookies a Flatpak browser saved through the desktop's
  secret portal (its key is bound to that app) can't be imported: export
  the passwords as CSV from that browser's password manager and import the
  file in Koan's, and sign in again.
- **Zen's and Firefox's passwords** come along through Chromium's Firefox
  importer (NSS), as Chromium offers Firefox's on Linux, unless the profile
  has a Primary Password.
- A browser kept somewhere else (another `XDG_CONFIG_HOME`, a custom
  profile path outside its folder, Chromium's Snap) isn't found: import its
  bookmarks from an exported HTML file.

### Replacing Koan's data with your old browser's (#655)

Settings > Look and Feel > **Switch to Koan** remembers the browser you
imported from (from the welcome or from Settings) and offers:

- **Replace with Helium's data** (the remembered browser's name; hidden
  once its folder is gone). Koan shows a confirmation over the window listing
  what is replaced: bookmarks, history, passwords saved in Koan, Spaces and
  pinned tabs, extensions and their settings, sign-ins and site data, open
  tabs, and settings and site permissions. **Cancel** is the default. Koan's
  own look and layout stay. **Replace and restart** waits for Helium to quit
  if it is open ("Quit Helium to continue"), gets its data ready and
  restarts Koan. When Koan is back, it brings everything from Helium by
  itself, with each item's progress and a summary. Re-importing replaces;
  it never merges: what you added in Koan since switching (a bookmark, a
  saved password) is gone afterwards.
- **Choose another browser…**: the browsers Koan finds, then the same
  confirmation.
- **Run setup again**: the welcome, from its first step.

The old profile folder is kept as `<profile>.replaced-<date>` in Koan's
user data folder until the import after the restart has succeeded and
Koan has started once more; then it is deleted. If the swap at the restart
fails, Koan's data stays as it was.

If the import after the restart fails, or hasn't finished by the next
start (Koan quit or crashed meanwhile, or Helium's folder is gone), the
welcome says so and offers **Restore my previous Koan data**: Koan restarts
and swaps the kept folder back, all or nothing, as if the replace never
happened. **Try again** (or **Choose a browser** when Helium's data isn't
there any more) imports again instead.

Koan's own uBlock Origin is installed as a fresh profile starts; the import
waits for it (up to 30 seconds) before it restores the source's uBlock Origin
filters and settings into it, so they come along at once.

Users who switched before Koan brought extensions, sign-ins, tabs and
settings see a card once: "Bring the rest from Helium: extensions,
sign-ins, tabs and settings", whose button opens the same confirmation.
Settings keeps the button.

## Updates

Koan checks its [GitHub releases](https://github.com/koan-browser/koan/releases)
for a newer version and tells you in the sidebar. Then it updates itself, as
Zen does: on the Mac it downloads the new version in the background and
installs it the next time you restart or quit Koan; on Linux, the Flatpak
asks Flatpak to update it in the background from Koan's Flatpak repository,
and the new version starts when you restart Koan. A build
from your own clone updates with `git pull && scripts/build.sh`
([BUILDING-MAC.md](BUILDING-MAC.md#updating)); the check still looks at the
releases, not at your clone.

- **Update Available!** A minute after the first window opens, and then at
  most every 12 hours, Koan reads the latest release's update manifest
  (`koan-update.json`). If that release is newer than yours (by version,
  pre-releases included: 0.0.3-alpha.1 comes before 0.0.3), the sidebar says
  so once for that version: **What's new** opens the release notes and
  **Download** the release's page. On Linux, **Download** also copies the
  command that installs it once it is in your Downloads folder, `flatpak
  install --user --reinstall ~/Downloads/Koan-<version>-x86_64.flatpak`.
  Releases from 0.0.3 on carry the Flatpak and a signed Linux entry in the
  manifest, so a Linux Koan 0.0.3 hears about the next release. From 0.0.4
  on, the Flatpak updates itself (below), and this notice is only for a
  Koan that can't: one installed from a 0.0.3 or nightly file, or run
  outside a Flatpak.
- **Restart to update (Mac).** With **Automatically download and install
  updates** (the default), a newer release downloads into
  `~/Library/Application Support/Koan/Updates/` without asking. If a download
  is interrupted, the next try resumes it. Koan keeps the file only if its
  size and SHA-256 are the ones the manifest signs. It then copies the new
  `Koan.app` out of the disk image and checks the copy. Its signature must be
  the release certificate's ("Koan Release Signing"), and its bundle ID and
  version must be right. Then the sidebar says **Restart to update**, and so
  does the app's menu (Koan > Restart to Update Koan). Chromium's
  **Relaunch to update** joins them in the toolbar's menu after a while (its
  own schedule: 2 days, then a coloured badge). If you don't restart, the
  sidebar reminds you after 6 days.
  - **Restart to update** quits Koan as Chromium's restart does, so your
    windows and tabs come back. A small helper swaps the new app in and
    opens it.
  - **Quitting** with an update ready installs it too: the next start is the
    new version.
  - Nothing restarts on its own. If an agent is using Koan (connected, or
    holding a tab), Restart to update asks first: "An agent is using Koan.
    Restart anyway?"
  - Koan never replaces itself while it runs. The helper waits until every
    process from the app has exited (another profile's Koan included). So
    while another Koan runs from the app (one started with its own profile
    folder), Restart to update says "Quit the other Koan first" instead of
    restarting.
  - Before it swaps, the helper checks the new copy's signature again, and
    it only ever replaces the app it came with. If anything goes wrong on a
    restart, it still opens Koan again.
  - The copy waiting in the Updates folder (and the old app after the swap)
    is named `Koan.app.noindex`, so macOS doesn't take it for a second Koan:
    Spotlight skips it, and it isn't in Open With or chosen for links. After
    each swap the helper tells LaunchServices which Koan is installed.
  - **Rollback:** the old app stays (in the Updates folder) until the new
    version has started and had a window for 10 seconds, or quit normally.
    Right after the swap the helper runs the new `Koan --version`; if that
    fails (the new version can't start at all), it puts the old app back at
    once. If the new version exits before its 10 seconds after a restart,
    the helper puts the old app back and opens it; if it fails to get that
    far twice, its next start does the same. Putting the old app back
    checks it against its own signature, read before the swap. That version then isn't installed
    automatically for 7 days (never again after a second time); the sidebar
    offers its release page instead.
  - **When Koan can't update itself** it shows the release page's
    **Download**, as on Linux, and you install the disk image by hand:
    - Koan runs from the disk image or from a quarantined copy macOS moved
      ("App Translocation"; move Koan to Applications first);
    - your user can't change the folder Koan is in (a standard account and
      `/Applications`);
    - Koan is on a volume that can't swap two files in one step (HFS+ or
      exFAT; APFS can);
    - a download fails twice without getting any further (a slow download
      that keeps going resumes until it is done), or the copy fails a
      check. A copy that couldn't be made for another reason (a full disk,
      say) is tried again later.
  - **Check for updates, but let me choose to install them** (Settings >
    Look and Feel > Updates, under Check for updates): nothing downloads
    until you click **Update** in "Update Available!" (shown at each start
    until you do). Then it goes on as above. Switching to it while a
    download runs stops the download and asks; switching back starts it.
    Turning **Check for updates** off stops a download too; an update that
    is already ready still installs when you restart or quit, as in
    Firefox.
- **Restart to update (Linux Flatpak).** The release's `.flatpak` (from
  0.0.4 on) names Koan's Flatpak repository,
  `https://koan-browser.github.io/koan/repo/`, as where Koan comes from
  (its *origin*; also after `flatpak install` of the `.flatpakref`, see
  [Installing the Linux build](#installing-the-linux-build)). Koan asks
  Flatpak's portal (`org.freedesktop.portal.Flatpak`, which every Flatpak
  app may use) to watch it. When a newer release is out and the repository
  serves the very commit that release's signed manifest names, the portal
  updates Koan in the background (with **Automatically download and install
  updates**, the default; with **let me choose**, after you click **Update**
  in "Update Available!"), and the sidebar says **Restart to update**.
  Chromium's **Relaunch to update** joins it in the toolbar's menu after a
  while, and the sidebar reminds you after 6 days.
  - The first update asks once, in a dialog of the desktop's: "Update Koan?
    The application wants to update itself." Click **Update**. Your answer
    is kept (`flatpak permission-show dev.koan.Koan` shows it, as `flatpak
    updates`; `flatpak permission-reset dev.koan.Koan` forgets it).
  - **Restart to update** quits Koan as Chromium's restart does and starts
    the new version, so your windows and tabs come back. If an agent is
    using Koan it asks first, as on the Mac. Quitting works too: the next
    start is the new version (Flatpak keeps the old one until then).
  - The portal checks the repository every 30 minutes, so the update starts
    up to half an hour after Koan finds the release. If the repository
    doesn't serve the release's commit within 75 minutes (no origin: Koan
    was installed from a 0.0.3 or nightly file; or the repository serves
    something else), Koan shows "Update Available!" with **Download**, as
    before, and doesn't update itself.
  - `flatpak update` (and GNOME Software, KDE Discover) update Koan from the
    same repository. If one did, Koan finds the new version installed and
    offers **Restart to update** without updating again.
  - The portal won't update a version that asks for more permissions than
    the installed one; Koan then shows **Download**, and `flatpak update`
    asks you.
- **Trust:** Koan only believes a manifest signed with the release key built
  into it (Ed25519; the key is
  [`src/browser/updates/koan_update_public_key.txt`](../src/browser/updates/koan_update_public_key.txt)).
  The signature covers the version and the file's size and SHA-256 for your
  platform. A manifest that isn't signed, or is signed with another key, or
  names a file or release notes anywhere but
  `github.com/koan-browser/koan/releases/`, is ignored. Pre-releases, drafts
  and the nightlies are never offered: they aren't the latest release. On
  Linux the manifest also signs the release's commit in the Flatpak
  repository, and Flatpak installs only commits signed with the
  repository's GPG key
  ([`scripts/ci/flatpak_repo_key.asc`](../scripts/ci/flatpak_repo_key.asc))
  that aren't older than the installed one. Koan asks for an update only
  while the repository serves the signed commit, so it takes both
  signatures.
- **About Koan** (Settings > About Koan, `chrome://settings/help`) shows
  the same updater, as Zen's About dialog does. Opening it checks for updates
  now (the same request as the timed check, so with the same rules; not again
  if a check is running or one succeeded in the last 10 minutes), and its
  status line follows along: **Checking for updates**, **Koan is up to date**,
  **Updating Koan** while the release downloads (Mac) or the portal installs
  it (Linux Flatpak), with a percentage when it is known, and **Nearly up to
  date! Relaunch Koan to finish updating** with **Relaunch**, which is
  **Restart to update** (an agent using Koan is asked first). When Koan can't
  install a release itself, or waits for you to click **Update**, it says why
  in a sentence with a link to the release page. With **Check for updates**
  off it says so, links the setting and doesn't check. It never shows a
  Chromium or Google Update error code (Koan has no Chromium updater).
- **Update Complete!** After you start a build whose Koan or Chromium
  version differs from the last one you started, the sidebar shows Zen's
  notification for 15 seconds (it waits while you point at it). **What's new
  in Koan** opens this version's release page; **Something broke?** opens the
  issues.
- **Privacy:** the check is one `GET` of
  `https://github.com/koan-browser/koan/releases/latest/download/koan-update.json`
  (GitHub redirects it to its file host). It sends no cookies or
  credentials, and nothing about you or your build; GitHub sees your IP
  address, as for any page. No telemetry. Incognito windows never start it.
- **Turn off:** Settings > Look and Feel > Updates: **Check for updates**
  (on the Mac and in the Linux Flatpak, **When a new version is out**
  chooses between installing automatically and asking first) and **Show a
  notification after Koan was updated**.
- **Trying it without a release** (developers): a test build (CI makes one
  for each pull request, never for a release or a nightly) also takes
  `--koan-update-manifest-url=<URL>` and `--koan-update-public-key=<base64>`,
  to read a local manifest signed with a throwaway key
  (`scripts/ci/update_manifest.py make --key-file <test key>`). On the Mac
  it also takes `--koan-update-download-url=<URL>` (fetch the disk image
  from a local server; it must still match the manifest's size and SHA-256)
  and `--koan-update-code-requirement=<requirement>` (check the staged copy's
  signature against another identity, e.g. `certificate leaf =
  H"<SHA-1 of your local signing certificate>"`). The helper logs to
  `Updates/helper.log`. In the Flatpak they go in
  `~/.var/app/dev.koan.Koan/config/koan-flags.conf`, with
  `--koan-update-repo-wait=<seconds>` to give up on the repository sooner
  than 75 minutes; a local repository is made with
  `scripts/ci/flatpak_repo.sh` and a throwaway GPG key (its header). Builds
  people install don't have them.

## Haptic feedback (macOS)

As in Zen, the trackpad ticks as a dragged tab's drop line moves to another
slot or another row lights up (not the first time), as a
Space button passes another while you reorder them, and as the theme picker's
sliders pass a step. Turn it off with "Haptic feedback on the trackpad" in
Settings (Look and Feel, Theme Settings).

## Translucent window (macOS)

Like Zen's, the window is glass: the sidebar, the toolbar and the gutter
around the page show the desktop through, blurred, and the page is an opaque
card on top, with Zen's default theme's tint over the blur (dark: black at
40%, light: none). Turn it off with "Translucent window" in
Settings (Look and Feel, Theme Settings); it is off by itself
while macOS's Reduce Transparency (System Settings, Accessibility, Display)
is on, and while the window is being captured. An inactive window goes flat and opaque,
like Zen's. It needs macOS 26 or later, and on an Intel Mac it is off until you turn it on; not on other platforms.

Zen's `zen.theme.acrylic-urlbar` is "Glass URL bar" (Settings,
URL Bar): the floating URL bar (⌘T / ⌘L) turns translucent with the page
blurred behind it. Off by default, as in Zen; it also stays opaque while
macOS's Reduce Transparency is on and in a window that isn't active (Zen's
rules; on Linux only the second, and its note says so). The card is translucent over a blur of the page; only the card of
the window it opens in changes. The suggestion list under it stays opaque. Off
macOS only the page is blurred.

## Icons

Icons have Zen's look: the same vocabulary (back, reload, sidebar, +, close,
...), sizes (17 pt toolbar, 16 pt favicon and close, 18 pt menus, 20 pt
bottom-bar +), weight and rounded caps, in monochrome that takes the text
colour. Zen's own icons can't be redistributed (Nucleo), so Koan draws them
from [Lucide](https://lucide.dev) (ISC); see `.agent/notes/koan-icons.md`
for the table. Icons that Chromium's UI asks for in its Material style
(toolbar, tabs, location bar, menus, permission chips, download bubble) are
swapped for them. Web pages of Chromium (Settings, History, New Tab) keep their
own icons.

## Turning things off

Every Koan feature has a switch in `chrome://flags` (search "Koan"): Koan
sidebar, compact mode, workspaces, Glance, restore tabs on demand, freeze
background tabs, command palette, pinned tabs and Essentials, Library, media
controls, download animation, window dragging from pages, welcome screen,
folders.

The media controller and the download animation are on by default; like
Zen's (which keeps them in about:config), they have no setting yet, only
the prefs `koan.media_controls.enabled` and
`koan.downloads.download_animation`. The same goes for renaming tabs
(`koan.tabs.rename_tabs`, Zen's `zen.tabs.rename-tabs`), the loading bar
(`koan.view.loading_indicator`, `zen.view.enable-loading-indicator`) and
hiding the tab spinner (`koan.theme.hide_tab_throbber`,
`zen.theme.hide-tab-throbber`), all on by default. A change of the last one
reaches each tab the next time it changes.

In compact mode with the sidebar hidden, a tab a page opens in the
background shows Zen's "New background tab opened!" toast; its button
switches to the tab (not while Glance opens or closes; Settings > Look and
Feel > Show in compact view turns it off). Renaming a Space in its header shows "Workspace has
been successfully renamed!".

Scrollbars are thin overlay bars that show while you scroll, like Zen's. For
classic, always-visible scrollbars start Koan with
`--disable-features=OverlayScrollbar`.

## Remote debugging

For scripts and tools that drive Koan over the DevTools protocol, start it
with its own profile (a throwaway directory is fine):

```sh
/Applications/Koan.app/Contents/MacOS/Koan --user-data-dir=/tmp/koan-test --remote-debugging-port=9222
```

On Koan's default profile (`~/Library/Application Support/Koan`) the
`--remote-debugging-port` and `--remote-debugging-pipe` switches are
refused, as in Chrome, so another program can't take over your real
browser by relaunching it. See [SECURITY.md](../SECURITY.md#remote-debugging).

## Installing the macOS build

Koan runs on Macs with Apple Silicon (M1 and later), macOS 13 or later.
Intel Macs aren't supported.

- **Alpha releases** (start here): the newest is at the top of the
  [Releases page](https://github.com/koan-browser/koan/releases/latest),
  `Koan-<version>-arm64.dmg` and its `.sha256`. How releases are made and
  what an alpha promises: [RELEASING.md](RELEASING.md).
- **Nightly pre-release:** a test build made every night from `develop`,
  the `nightly` release on the
  [Releases page](https://github.com/koan-browser/koan/releases/tag/nightly),
  `Koan-<version>-<commit>-arm64.dmg` and its `.sha256`. Each new nightly
  replaces it. Once the nightly signing is set up, it is signed with Koan's
  own nightly certificate and carries the nightly channel's update manifest
  ([RELEASING.md, "Nightlies"](RELEASING.md#nightlies)).
- **Any run** (also of a branch): open a run of the
  [macOS nightly workflow](https://github.com/koan-browser/koan/actions/workflows/macos.yml)
  and click the `Koan-….dmg` under "Artifacts" (you need to be signed in to
  GitHub). The file is the .dmg itself, not a zip. From a terminal
  (`gh run download` can't fetch it, because it expects a zip):

  ```sh
  run=<run id>
  id=$(gh api repos/koan-browser/koan/actions/runs/$run/artifacts \
    --jq '.artifacts[] | select(.name | endswith(".dmg")) | .id')
  gh api repos/koan-browser/koan/actions/artifacts/$id/zip > Koan.dmg
  ```

Open the .dmg and drag Koan to Applications.

The app isn't signed with an Apple Developer ID or notarised (it is only
signed ad hoc, which Apple Silicon needs to run it). So the first time,
macOS says "'Koan' Not Opened: Apple could not verify 'Koan' is free of
malware", with only **Done** and **Move to Bin**. On current macOS,
right-click → Open no longer gets past this. Allow it once:

1. **In Terminal**, remove the quarantine flag that the download added
   (simplest):

   ```sh
   xattr -dr com.apple.quarantine /Applications/Koan.app
   ```

2. Or click **Done**, then open **System Settings → Privacy & Security**,
   scroll down to the message about Koan and click **Open Anyway** (and
   confirm with your password).

If macOS instead says Koan **"is damaged and can't be opened"**, sign it
again on your Mac (ad hoc, with the `codesign` tool that comes with
macOS), then open it:

```sh
codesign --force --deep -s - /Applications/Koan.app
```

After that it opens like any other app. Every new build has a new ad-hoc
signature, so macOS asks again for access to the "Koan Safe Storage"
keychain item (where saved passwords and cookies are encrypted) after you
install a new nightly. Click **Always Allow**. The profile is in
`~/Library/Application Support/Koan`.

## Installing the Linux build

A Flatpak for x86_64 Linux. Every tagged release has it next to the Mac
disk image, on the [Releases page](https://github.com/koan-browser/koan/releases):
`Koan-<version>-x86_64.flatpak` and its `.sha256`. It is also built every
night from `develop` (when something that goes into the app changed): the
`nightly-linux` pre-release on the
[Releases page](https://github.com/koan-browser/koan/releases/tag/nightly-linux),
`Koan-<version>-<commit>-x86_64.flatpak` and its `.sha256`. Any run of the
[Linux nightly workflow](https://github.com/koan-browser/koan/actions/workflows/linux.yml)
also has it under "Artifacts" for 7 days (the file is the bundle itself, not
a zip; fetch it from a terminal as in [Installing the macOS
build](#installing-the-macos-build), with `.flatpak` for `.dmg`). Only
`develop`'s nightly is published as the pre-release: the bundle of a pull
request's build (a maintainer labels it `linux-build`) holds that pull
request's unreviewed code.

Install it for your user and start it:

```sh
flatpak install --user ./Koan-*.flatpak
flatpak run dev.koan.Koan
```

Or install it straight from Koan's Flatpak repository, on GitHub Pages, with
its `.flatpakref` (a double click on the file in a file manager opens GNOME
Software or KDE Discover too):

```sh
flatpak install --user https://koan-browser.github.io/koan/dev.koan.Koan.flatpakref
```

or add the repository and install Koan from it:

```sh
flatpak remote-add --user --if-not-exists koan https://koan-browser.github.io/koan/koan.flatpakrepo
flatpak install --user koan dev.koan.Koan
```

Flatpak fetches the Freedesktop runtime (and your graphics drivers for it)
from Flathub the first time. Koan then shows up in your app menu.

**Updates.** A release's file (from 0.0.4 on), the `.flatpakref` and the
repository all make that repository Koan's origin, so Koan updates itself in
the background and offers **Restart to update** (see [Updates](#updates)),
and `flatpak update` updates it too. The repository holds the latest
release and the one before it, signed with its own GPG key
([`scripts/ci/flatpak_repo_key.asc`](../scripts/ci/flatpak_repo_key.asc)).
A Koan installed from a 0.0.3 file, or from a nightly, has no origin: install
the newer file over the old one, which keeps your profile (a plain `flatpak
install` stops at "already installed"; Koan's "Update Available!" copies
this command for you). Do that once with 0.0.4's file, and later releases
come by themselves:

```sh
flatpak install --user --reinstall ./Koan-*.flatpak
```

`flatpak info --user dev.koan.Koan` says where yours comes from (Origin:
`koan-origin` or `koan` with the repository, under `flatpak remotes --user
--show-details`).

**Nightlies** have a repository of their own,
`https://koan-browser.github.io/koan/nightly/`, once the nightly signing is
set up: `flatpak install --user
https://koan-browser.github.io/koan/nightly/dev.koan.Koan.flatpakref` for a
first install. A Koan moves between the releases and the nightlies with
`flatpak remote-add` and `flatpak install --user --reinstall <remote>
dev.koan.Koan`, which keeps the profile and never goes back to an older
build ([RELEASING.md, "Nightlies"](RELEASING.md#nightlies) has the commands).

To remove it, `flatpak uninstall dev.koan.Koan` (add `--delete-data` to
remove the profile too).

- The profile is in `~/.var/app/dev.koan.Koan/config/koan`.
- Extra command-line flags go in
  `~/.var/app/dev.koan.Koan/config/koan-flags.conf`, one per line (for
  example `--ozone-platform=wayland`).
- Koan sees your Downloads, Documents, Pictures, Music and Videos folders,
  not the rest of your home folder. `flatpak override --user
  --filesystem=home dev.koan.Koan` gives it more.
- Agent control works with one step of your own, and asks you about each
  agent session, because the sandbox can't check which program connects:
  see [Agent control on Linux](#agent-control-on-linux).
- Koan's window is in Koan's colours, as on the Mac, whatever GTK or Qt
  theme the desktop uses: light or dark follows the desktop's colour-scheme
  setting (in the shadcn look, Settings > Look and Feel > Mode decides), and
  changes with it while Koan runs. Chromium's "Use GTK" / "Use Qt" theme
  choice is not offered, and a profile that used it moves back to the
  classic theme when Koan starts.

### Saved passwords, cookies and the keyring

Koan encrypts saved passwords, cookies and other private profile data with
a key it keeps in your desktop's keyring. The key is Koan's own, not
Chromium's, so Koan never shares it with a Chromium or another
Chromium-based browser on the same computer:

- **GNOME Keyring, KeePassXC and other Secret Service keyrings:** the item
  "Koan Safe Storage" (in Seahorse: Passwords and Keys > Login), with the
  attribute `application` = `koan`.
- **KWallet (KDE):** the entry "Koan Safe Storage" in the folder
  "Koan Keys" of your network wallet.
- With no keyring (or with `--password-store=basic` in
  `koan-flags.conf`), Koan falls back to a fixed key, as Chromium does,
  which protects nothing on disk. Use a keyring.

**If the keyring is locked when Koan starts** (it isn't unlocked at
login), Koan asks to unlock it, and pages wait until you answer. If you
cancel, Koan can't read what the keyring's key encrypted: you are signed
out of sites for this session, and saved passwords don't fill. Nothing is
deleted. Unlock the keyring (or have it unlock at login), quit Koan
(Ctrl+Q) and start it again, and the sign-ins come back. A site you sign
in to again while the keyring is locked keeps that newer sign-in.
Clearing cookies while the keyring is locked doesn't reach the cookies
Koan couldn't read; clear them again once it is unlocked.

**Profiles from nightlies before this change** (built before #503) used
Chromium's item, "Chromium Safe Storage" (application `chromium`, KWallet
folder "Chromium Keys"). Koan doesn't read or copy that item: it may belong
to a Chromium on the same computer, and copying it would keep Koan's key
shared with that browser. So after you update, such a profile loses its
saved passwords, the cookies set before the update (you are signed out of
sites) and saved card numbers; everything else (tabs, Spaces, bookmarks,
history) stays. Data written while no keyring was reachable still decrypts.
To keep your passwords, export them from the old nightly first
(`chrome://password-manager/settings`, Export passwords), then import the
file into the new one on the same page (Import passwords), and delete the
file. Koan leaves
the old "Chromium Safe Storage" item alone; delete it in Seahorse only if no
Chromium on this computer uses it.

## Agent control

**Agent ready** (Settings > Agent Control, on by default) lets a local agent,
such as Claude Code or a script, open and work in background tabs. Koan listens
on a private unix socket in `~/Library/Application Support/Koan/AgentControl/`
(in the profile's `AgentControl/` on Linux,
`~/.var/app/dev.koan.Koan/config/koan/AgentControl/` in the Flatpak), and
**every new program has to be approved in a dialog that names it** before
it can do anything (in the Linux Flatpak, every new `koan` process, named as
it names itself and marked unverified: see
[Agent control on Linux](#agent-control-on-linux)). While an agent is connected, a **chip** at the bottom of the
sidebar, above the Spaces, shows a dot and the agent's name (and how many tabs
wait for you, if any); click it to go to an agent's tab (**Go to** *title*
(*agent*): an agent's own tabs are in a Space of its own, and Go to switches
to it) or to **Stop all agents**. Tabs an agent holds carry the same dot in
the sidebar. With compact
mode hiding the sidebar, a small dot in the page's bottom corner stands in for
the chip. On the tab an agent controls, while you look at it, a pill in the
page's bottom corner says so ("Claude Code is controlling this tab") with
**Take back** (your tab) or **Take over** (the agent's own tab: pauses it),
**Hand back** once you paused it, and **Stop**, and the page gets a thin accent
border (the accent with a thin line inside it in the colour on the accent,
so that it shows on light and dark pages); a page there that waits for you
shows **Open** and **Dismiss** in the
pill instead. A short toast says when an agent connects or disconnects and when
your input pauses it. **Stop** closes every agent connection and forgets every
approval.

Clicking or typing in a tab an agent drives pauses the agent there. When you
stop using the tab, the agent carries on from where you left it: about 5
seconds after your last input if you went to another tab, window or app, or,
if you stay on the tab, after the pill counts down ("Claude Code continues in
5s"). Moving the mouse over the page makes it wait longer. **Keep paused** in
the pill keeps it paused until you press **Hand back**, and so do Take over, a
password or card field you are in, and anything the page asks you. Settings >
Agent Control sets the wait (2 to 60 seconds), or turns this off so that only
Hand back gives the tab back. Turning Agent ready off closes everything at once. It is off in
Incognito and Guest launches and with another `--user-data-dir` unless you turn
it on there. Your organisation's `RemoteDebuggingAllowed` policy turns it off.

The limits are settings: awake agent tabs (4, halved on battery in Low Power
Mode; on Linux, in the desktop's power saver mode), approval requests per minute (3) and failed attempts before a 5-minute
block (5). Approvals last until Koan quits for now. The command line tool and
the tab features come next (see `.agent/notes/agent-control.md`).

Agents use the browser as you do. **What agents can use** (Settings > Agent
Control) has a switch for each part, all on: **Your logins** (agent tabs are
signed in as you: they share your cookies and sessions), **Saved passwords**,
**Addresses and cards**, **Your extensions** and **History** (agent visits go
into your history and suggestions). Agent tabs are still the agent's: they
open in the background in a Space of their own, show in the pill, and close
when the task ends; they never come back after a restart. Turning a switch off
blocks that part in agent tabs from the next page on (Your logins: from the
next task). With Your logins on, turning Your extensions off can't stop your
extensions' content scripts in agent tabs (they share your tabs' processes);
it still keeps extensions from finding, debugging or watching them. Whatever
the switches say, a site's permission prompt for an agent tab waits until you
open that tab, and File System Access pickers (`showOpenFilePicker()`) and
passkey autofill are refused in agent tabs.

With **Your logins** off, an agent's tabs open in a container of their own: a
new, empty one for each task, cleared when the task ends. **Saved containers**
(Settings > Agent Control) keep their logins between tasks, for an agent you sign in once
("GitHub bot"). Add one by name and tick the agents that may use it; an agent
gets it only if you ticked it **and** it asks for that container by name, and
never while another task has it open. Delete removes its cookies and site data.
The ticks last until Koan quits or you press Stop, like the approvals. With
real profiles on (chrome://flags **Koan real profiles**), your profiles are
listed there too ("Work (your profile)"): an agent you tick may work in Work,
with Work's logins, when it asks for it by name, and only while Your logins is
on and Strict is off. Its tabs get renderer processes of their own, so with
Your extensions off none of Work's extensions run in them (no content
scripts, no webRequest, no messaging), while your own Work tabs keep them.
Work's extensions don't see those tabs either: `chrome.tabs`, `chrome.windows`
and `chrome.tabGroups` don't list them or their Space and send no events about
them. Their pages use no service worker and no shared worker (those are
Work's, shared with your own tabs of the site, and run where Work's
extensions see what they fetch), so they load from the network, as in a
browser without service workers. Changing Your extensions applies to the
agent's tabs opened after the change.

**Strict** (Settings > Agent Control) goes further: each task gets a hidden
profile of its own, with none of your settings, extensions or permissions, in
a background window of that profile. It takes a moment longer to start, and
the profile is deleted when the task ends. Hidden profiles never show in the
profile menu or bring up the profile picker at launch. Its row is greyed out
while Agent ready is off.

An agent can ask to control one of your own tabs; Koan asks you first, every
time. Once you allow it, the agent keeps control wherever the tab goes, until
you use the tab yourself (that pauses it), take it back, or press Stop. Turn on
**Limit a taken-over tab to its site** to keep it to the site you were asked
about: leaving that site then leaves the agent able to look at the tab only.

What a page asks of you while an agent works in its tab (its own tab, or one
of yours it controls) never pops up over your work: a "Leave site?" dialog,
an `alert`/`confirm`/`prompt`, a link that opens an app, a sign-in prompt,
`window.print()`, a request for focus, a file picker, a device chooser (USB,
Bluetooth, HID, serial), a screen-share picker or a passkey sign-in or
sign-up (Touch ID, a security key, a phone) waits in the pill instead
("a.test asks you to sign in · Open · Dismiss"). **Open** switches to the tab
and shows it as Chrome would; **Dismiss** says no (stay on the page, no
sign-in, no print, no file, no device, no screen, no passkey). The agent is
told, and can still answer a dialog itself. A picker or passkey request still
waiting when the agent is done with the tab is cancelled, and one goes when
its page does. In an agent container (Your logins off) pickers, device
choosers, screen sharing and passkeys are refused.

### The `koan` tool

Agents use Koan through `koan`, in `Koan.app/Contents/Resources/bin/`
(`out/Koan/koan` in a build; Linux: see [Agent control on
Linux](#agent-control-on-linux)). `koan pair --label "Claude Code"` asks you to
approve the agent; then `koan open <url>`, `koan snapshot <tab>`,
`koan act <tab> click @12`, `koan screenshot <tab>`, `koan take-over` (asks
you, then takes the tab you have in front) and `koan end`.

`koan screenshot <tab>` copies what Koan has already drawn for the tab,
scaled to the size asked for (`--size micro|mini|normal|full`, `--clip` for
one element). The page is not drawn again and can't tell, so a tab of yours
that an agent took over or reads doesn't flicker or resize while it is
captured, and it gets the same small sizes as the agent's own tabs.

A plain `koan pair` asks for everything an agent can do: tabs of its own,
listing your tabs, looking at and controlling a tab you give it, and keeping
the display awake. The dialog has a switch, on, for each; turn off what it
shouldn't have. `--capabilities space` (or another list) asks for less. Each
take-over still asks you. `koan status` asks Koan whether the pairing is
still good: "paired: no (Koan forgot this pairing; run koan pair)" after you
revoked it, it went unused for 30 days, or Koan's profile was replaced.
`koan` then removes that record by itself, and uses the newest pairing of
the agent that runs it, so `--client` is only for several agents that pair
from the same program.

An agent's tab keeps rendering (animations, timers, screenshots) while the
agent works in it, even with Koan's window covered or the tab in the
background: while a command runs and for 3 s after, while it waits with
`koan act ... --until`, while `koan watch <tab>` runs, and while an
agent-browser screencast of it is open. In between it is a normal background
tab. While an agent is at work, Koan keeps the Mac from idle sleep and, for an
agent allowed to keep the display awake, the display on too ("Koan: an agent
is working" in `pmset -g assertions`; the agent chip's tooltip says "keeping
the display awake"). On battery with Low Power Mode on the display is never
kept awake. Closing the lid still sleeps the Mac.

**Set up agents on this Mac** (Settings > Agent Control) lets the coding
agents on your Mac find Koan without being told, as ego lite does. One
click links `~/.local/bin/koan` to the `koan` in this app and writes a small
`koan-browser` skill into the skills folder of each agent it finds installed:
`~/.claude/skills` (Claude Code), `~/.agents/skills` (Codex, and the folder
Amp, Cline, Pi and `npx skills` share) and `~/.cursor/skills` (Cursor). It
only writes when you click, never over a file that isn't Koan's, and says
which agents it set up; **Remove** takes it out again. Set up again after
moving Koan. The same skill is in the repo for `npx skills add
koan-browser/koan`. The skill only says what Koan is and "run `koan skill`",
whose guide comes from the installed Koan. An agent on another machine runs
`koan` on the Mac over ssh, by its full path
(`~/Applications/Koan.app/Contents/Resources/bin/koan`); screenshots are
saved on the Mac.

`koan screenshot <tab>` saves the viewport as a PNG and says what it costs
an agent's model, which pays for an image by its pixels (about one token per
28×28): `saved koan-ab12cd34.png (640×400, ~330 image tokens, 1 px = 2.25 CSS
px)`. `--size normal` (the default) is the page at its CSS pixels, about 1,650
tokens for a 1440×900 window; `--size mini` (640 px on the long side, ~330
tokens) and `--size micro` (320 px, ~80) are for checking the state of a page;
`--size full` is the Retina display's own pixels (at most 2576 on the long
side, up to ~4,800 tokens). `--clip @12` (a ref or a locator) or `--clip
x,y,w,h` captures one element or rectangle, sharp: the snapshot gives a named
image, canvas or figure (a chart) a ref of its own for that. A clip is the
element's box with 8 CSS px round it, rounded outwards to whole points. Koan draws the page at
that size, so small images keep their text as crisp as they can. `koan act
<tab> ... --screenshot micro` adds one after the steps. Sizes and clips work
on every tab, yours too: Koan scales a copy of the frame the tab already drew
(`Koan.captureScaled`), so it never resizes or re-lays out a tab of yours.

Agents fill forms with your saved addresses, cards and logins the way you do,
through Chrome's own autofill, never by typing them. `koan autofill <tab>
@ref --list` prints what Chrome would offer for that field, as the dropdown
shows it ("1. Ada Lovelace · 12 Main St, …", "2. Visa ••••4242 · exp
08/29", "3. ada@example.com (saved password)"); `koan autofill <tab> @ref
--pick 2` (or `--pick "Visa"`) fills the form with it, and `koan act <tab>
autofill @ref 2 click @31` does it as a step of a batch. The agent never
sees a password, a card number, a CVC or an IBAN: a filled one reads "••••
(filled)" in its snapshots, script in that page is refused (Koan.secretField)
until the page moves on or the field is cleared (clicks, keys in other
fields and Sign in still work), screenshots show filled card fields as solid
boxes, and any copy of a value Koan filled reads "[secret]" in what the
agent gets. The same holds for a password or card number Koan did not fill:
one Chrome's password manager filled when the page loaded, or one you typed
yourself before you handed a tab back. Koan checks those fields itself
(where neither the page nor the agent can see) before the agent runs script
in the page. When Chrome asks you first (Touch ID, your device password, a
card's CVC), the pill says "Claude Code needs you to verify a card":
**Open** brings the tab forward and Chrome asks you there; the agent waits.
A login is filled only on its own site, into a form that sends it there
(Koan.offSite otherwise), and agent tabs get no password filled when a page
loads and no silent sign-in, so every password in them is one you or the
agent picked. Turning off Saved passwords or Addresses and cards in What
agents can use stops it (Koan.autofillOff). Every fill is in the activity
log with the field's kind and the row's label, never a value. Filling a card
is not paying: an agent stops before the last Pay, Place order or Confirm
button, tells you the amount and the card or account the page shows, and
hands you the tab to click it yourself.

Agents attach the files you gave them (a resume, a photo, a document) the
way you would pick them, without the open panel. `koan act <tab> upload
@ref ~/work/resume.pdf` clicks the file input, the site's "Upload" button
or its drop zone and answers the file chooser the page opens; `koan upload
<tab> <path>` answers one a click already opened (the page's chooser waits
as "… wants you to choose a file" in the pill meanwhile, and you can still
Open it and pick yourself). The page gets the files through Chrome's own
chooser path, so it sees them exactly as your pick, with its change event;
no panel or sheet shows over your work. The chooser's rules hold: one file
unless the input takes several, of a type its `accept` list allows
(Koan.notAccepted on a clear mismatch, such as a .docx where only .pdf is
accepted); folder inputs are not supported yet (Koan.notSupported: you pick
the folder). The paths are on the Mac that runs Koan; each must be a
readable file (Koan.fileNotFound, Koan.notAFile, Koan.fileUnreadable), and
Koan never uploads from its own profile, `~/.koan`, `~/.ssh`, `~/.gnupg`,
your keychains, or cloud and developer credentials (`~/.aws`, `~/.azure`,
`~/.config/gcloud`, `~/.config/gh`, `~/.docker`, `~/.kube`,
`~/.git-credentials`, `~/.netrc`, `~/.npmrc`, `~/.pypirc`). An agent on another machine copies the file over first:
`scp resume.pdf mac:/tmp/` and then, over ssh, `koan upload <tab>
/tmp/resume.pdf`. Files in Desktop, Documents or Downloads make macOS ask
you once to let Koan read that folder. Uploads work only on the agent's
own tabs and on tabs of yours you let it drive, and not while you are
using the tab (Koan.paused). The pill says "Claude Code attached
resume.pdf" for a few seconds, the window holding the tab shows a toast,
and the activity log keeps each file's name and size, never its contents.
There is no size limit: the page reads the file itself, as with your pick.
Pages that use the File System Access picker (`showOpenFilePicker()`)
still need you (#434).

`koan snapshot` prints the page as a compact outline: controls, links,
landmarks and headings with `@refs`, each block's text on one line, and
states such as `[checked]`, `[selected]`, `[expanded]`, `[disabled]` and
`[required]`. `koan snapshot <tab> --full` prints every node of the
accessibility tree instead (inline text boxes and every text run); the refs
are the same in both. `koan act <tab> fill @ref <text>` types into a field,
`koan act <tab> select @ref <option>` chooses a dropdown's option by its
label or value (without opening its menu, so it works in a background tab;
`fill` on a dropdown does the same), and `click` on an option of a closed
dropdown chooses it. An action that changes nothing fails with a reason
instead of printing `ok` (`fill` on a checkbox, an option the list lacks, a
field that would not take the text). A ref belongs to the page its snapshot
read: once the tab has navigated or reloaded, an old ref is refused with
`Koan.staleRef` (take a new snapshot) rather than acting on whatever node
of the new page has that number. Errors are Koan's, with what to do next
(`Koan.notVisible`, `Koan.pageChanged`, ...), never raw DevTools errors.
Every `koan act` waits until the page has settled (a navigation it started
committed and loaded, no request in flight and the DOM unchanged for a
quarter of a second, at most about 3 s) before it prints `ok`, and
`--snapshot` prints the new snapshot in the same reply, so an agent needs
no `sleep` and no second command. `koan act <tab> navigate <url>` returns
as soon as the server answers: a 4xx or 5xx is `ok (HTTP 504 Gateway
Timeout)` (the tab shows the server's page; exit code 0), no answer within
15 s is `Koan.timeout` (`--timeout <seconds>` changes it). `koan act <tab>
choose @ref <option>` chooses in any dropdown: a `<select>` as `select`
does, and a custom one (a Material or react-select dropdown) by opening it,
waiting for its list, clicking the option and checking that the control
shows it; it fails naming the options there are. An open dropdown's list,
a menu or a dialog is printed first in a snapshot, under a `popup` line,
even when the page renders it at the end of the body. `koan shell` runs
commands read from stdin, one per line, over one connection (each answer
ends with `--- exit N`; JSON lines get JSON answers), which is how an
agent on another machine sends many commands through one ssh session.
One `koan act` can also run several steps (`koan act <tab> fill @12 "Ada"
fill @13 "Lovelace" choose @20 "UK" click @31 --until url~/step-2
--snapshot`, at most 50), each once the page settled from the one before.
Before each step it checks the tab: when you start using it (or press Take
over) or the page waits for you, the batch stops there and says which steps
did not run, so it never keeps typing after you take the mouse. A step can
name its element by a locator, `loc:role=button[name="Continue"]`, which
must match exactly one. `koan snapshot --interactive` prints only what can
be acted on, `--diff` only what changed since the agent's last snapshot of
the tab, and a long page is cut to the viewport with `[more below: N
nodes]` (`--scope full` prints all of it). `koan help <command>` lists a
command's options.
If `koan` is started by another program than the agent you approved (the
approval pins that agent), Koan asks you again and `koan` says why while it
waits. `koan skill` prints the guide
agents follow; `skills/koan-browser/SKILL.md` is the entry for an agent's
skills folder. The agent's tabs stay open between its commands, for as long as its
task lasts: `koan end`, or 30 minutes without a command, closes them.
Each task is one Space, and the guide tells an agent to keep one task for a
whole job (reusing its tab for the next site, not opening a new Space per site)
and to end it as soon as that work is done, before it answers you. It leaves a
task open past its answer only when the page can't be opened again as it is (a
half-filled form, a sign-in or a payment waiting for you), and says which.
An agent-created Space disappears when its last tab closes. User tabs you
opened in that Space stay open when the agent ends its task.
The agent's Space and tabs open in the background: the tab you're on (an
Essential too) and the Space you're in stay as they are.
`koan open --saved <name>` uses a saved container, or one of your profiles,
that you allowed that agent; otherwise it is refused, never opened in a
throwaway one instead.

An agent that uses Vercel's agent-browser runs `koan agent-browser <args>`.
The first time, Koan asks you to approve **koan-relay** (started by the
agent): it is a second client of its own, that carries agent-browser's
connection to Koan over a private loopback address. After that it works like
`koan`: the agent's own tabs only, and every rule of agent control. `koan relay
stop` ends it; so do Stop and revoking it in Settings.

### Agent control on Linux

It needs Linux 6.5 or later (the kernel tells Koan which process
connected), and the agent's `koan` must run on the host, not inside another
sandbox (a terminal inside a sandboxed editor won't do).

**In the Flatpak.** Koan listens on
`~/.var/app/dev.koan.Koan/config/koan/AgentControl/agent.sock` (the host
sees that folder at the same path) and needs no extra permission. Agents use
the `koan` inside the Flatpak, run on the host from the Flatpak's files:
`~/.local/share/flatpak/app/dev.koan.Koan/current/active/files/koan/koan`
for an install with `--user`, `/var/lib/flatpak/app/...` for a system one.
Koan's sandbox can't write to your home folder, so **Set up agents on this
computer** (Settings > Agent Control) shows a command instead of a button;
copy it and run it once in a terminal:

```sh
~/.local/share/flatpak/app/dev.koan.Koan/current/active/files/koan/koan setup
```

It links `~/.local/bin/koan` to that `koan` (by the path that follows
Koan's updates) and writes the `koan-browser` skill for each agent it finds,
as the Mac's button does. `koan setup --remove` takes it out.

**What the Flatpak asks, and why.** The Flatpak runs in a user namespace of
its own, and the kernel won't let it look at a host program's executable
(`/proc/<pid>/exe`), so Koan can't check which program connects. What the
kernel does tell it is the connecting process itself (a pidfd, which can't
be passed on or reused while the process lives) and its user. So in the
Flatpak Koan approves **processes, not programs**:

- `koan pair --label "Claude Code"` shows Koan's dialog with the name and
  command line the program gives itself, marked **unverified**, and the
  label. Allow it only if you just started an agent.
- Every new `koan` process asks once: in practice once per agent session,
  when its first command starts the `koan` that holds the connection (so a
  second dialog follows `koan pair`), and again after that one ends
  (`koan end`, or 30 minutes without a command). The same process
  reconnecting isn't asked again; another process is, even a copy of the
  same program.
- The approval ends when that process exits, and when Koan quits. Nothing
  about the program is remembered, so an update of the agent or of Koan
  doesn't ask more than usual.
- Only your own user's processes on the host can ask; a process of another
  user, or one inside another sandbox, is turned away.

What this doesn't do: it can't stop a program you run yourself from
starting its own `koan` and asking you; the dialog's name is that
program's own word. It still can't connect without your yes, can't use
another process's approval, and shows up in the indicator like any agent.

Files an agent attaches (`koan upload`) must be where the Flatpak can read
them: Documents, Downloads, Music, Pictures or Videos, not `/tmp`.

**Outside the Flatpak** (a build of your own, `out/Koan/chrome`) agent
control works as on the Mac. **Set up agents on this computer** links
`~/.local/bin/koan` to `out/Koan/koan` and writes the `koan-browser` skill
for each agent it finds; `koan setup` and `koan setup --remove` do the same
from a terminal. Then `koan status`, and
`koan pair --label "Claude Code"`: Koan's dialog names the program that asks
(Linux has no code signatures, so it says "unsigned", and Koan tells
programs apart by their executable file: an update of the agent or of Koan
asks again).
