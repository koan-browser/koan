# Media and notifications

> Status: new base: permission prompts, page info, page dialogs and tab sound/capture indicators work in the shell; download indication and animation rebuilt in the Lit shell ([library](library.md)); media card and old toasts not ported · Platforms: Linux verified, macOS unbuilt · Updated: 2026-12-16
> Code (new base): `patches/chrome/browser/ui/webui_browser/webui_stub_location_bar.cc.patch` (`IsDrawn`), `src/browser/koan_shell_events.cc` (`koanSetTabMuted`), `shell/src/tab_strip/tab.{ts,html.ts,css}` (speaker, capture icons)
> Related: [decision 2026-12-06](../decisions/2026-12-06-permissions-media-indicators.md), [sidebar-tabs](sidebar-tabs.md), [library](library.md), [url-bar](url-bar.md), [upstream audit §4 media](../upstream/split-glance-library-media.md)

## New base (rethink, 2026-12-06)

What it is for: a site asks for something (notifications, location, camera, clipboard, several downloads) and the
user must see the question, answer it, find the answer again and change it; and the user must see which tab makes
sound or uses the camera, mic or screen, and silence it. Chrome does all of this; in the Webium window its location
bar chips and tab strip indicators don't exist, so the work is to get Chrome's UI on screen, not to build new UI.

Checked on Linux (Wayland) against a local page served on `http://localhost` (a secure context) with a button per
request; native bubbles read through AT-SPI (CDP screenshots don't show native windows). Scratch helpers in
`.tmp/s4-perms/` (not committed): `www/index.html` test page, `server.py` (basic auth at `/auth/`, user `u`/`p`),
`pg.mjs` (click a page button with a real gesture), `at.py`/`press2.py`/`ext.py`/`toggles.py` (AT-SPI dump, press,
extents, page-info toggle states).

| Request | Before | Now |
|---|---|---|
| Notifications, geolocation, camera+mic, clipboard read, multiple downloads | Never shown: Chrome chose its location-bar chip, which nothing draws; the request hung | Chrome's prompt bubble, anchored under the URL pill's site-info button (AT-SPI extents: 4,72 in the window, under the 28 px button at 10,48). Allow / Block / Allow this time / Never allow all answer it; the page gets the answer |
| Answer kept, changed later | n/a | Site-info button opens Chrome's page info: each permission with a toggle, "Reset permissions", "Site settings". Flipping Location there took effect for the next request |
| Pop-up without a gesture | Blocked silently | Same: `window.open` returns null. **No "pop-up blocked" indicator** (Chrome's is a location-bar content-setting icon) |
| JS alert / confirm / prompt, beforeunload | Worked | Page-modal Views dialogs over the page card (`koan::TabModalDialogPosition`); "Leave site?" Cancel/Leave work |
| HTTP basic auth | Worked | "Sign in" dialog over the page card; Cancel works. Typing into it not verified (AT-SPI can't set Views text here) |
| Screen share picker | n/a | Chrome's "Choose what to share" dialog shows; sharing not completed in the test (Share needs a row picked) |
| Sound in a tab | Not shown | Speaker on the row while it plays or is muted; click mutes/unmutes without selecting the tab; URL bar "mute site" from the keyboard |
| Camera / mic / screen in use | Not shown | Camera, mic, screen icons on the row in the theme's error colour (kMediaRecording seen with a fake camera) |

How (Tech):
- `WebUIStubLocationBar::IsDrawn()` returns false (Koan patch). Chrome's `permission_prompt_factory.cc` then never
  picks `PermissionPromptChip`; `PermissionPromptBubble` anchors through `bubble_anchor_util_views.cc` to the stub's
  `GetChipAnchor()`, the shell's tracked `#locationIconButton` (`kLocationIconElementId`, `app.ts`). Same anchor as
  page info. REBASE.md row "Site permission prompts as bubbles".
- Tab rows read `tabData.alertStates` (Chrome's `TabAlertController`, sent by the tab strip API on every tab
  change). Speaker for `kAudioPlaying`/`kAudioMuting`; camera for `kVideoRecording`/`kMediaRecording`; mic for
  `kAudioRecording`/`kMediaRecording`; screen for `kDesktopCapturing`/`kTabCapturing`. The speaker fires
  `tab-mute-click`; `tab_strip.ts` sends `koanSetTabMuted` [id, muted]; the core calls `SetTabAudioMuted(...,
  kAudioIndicator)`. The row shows the clicked state until the next `tabData` (shell principle: input never waits).
- Test gotcha: `--use-fake-ui-for-media-stream` bypasses Chrome's capture indicator, so no recording alert state
  shows; use `--use-fake-device-for-media-stream` alone and answer the prompt.

Gaps (not built; open):
- No pop-up blocked / automatic downloads blocked indicator, and no "reload to apply" infobar after a page info
  change. Both are Chrome location-bar or infobar UI the Webium window lacks.
- Geolocation has no in-use icon (not a tab alert state in M159), and geolocation itself fails without a Google API
  key ("Failed to query location from network service"): a build/keys question for the owner.
- Tiles (Essentials) hide the speaker and capture icons; a tile playing sound shows nothing.
- Clipboard read after "Allow" failed with NotAllowedError in the CDP test, probably because the page wasn't
  focused (CDP input on an unfocused window); not checked by hand.
- Light mode not looked at: the icons use `currentColor` and `--color-sys-error` from Chrome's colour pipeline,
  forcing `browser.theme.color_scheme2` in Preferences didn't switch the shell in the test run.
- macOS unbuilt (the patch and shell code are shared).

## Before the rethink (old build on `develop`)

Zen's small feedback surfaces, ported to native Views: the sidebar media card, the toast, the sidebar notification
card, the download fly-to-Library animation, the styled status panel, the page-load bar, page dialog layout and the
emoji picker. Also Koan's own fixes to OS notifications in Spaces and to the crashed-tab page. Each one is a
self-contained surface that other features call into, so they share one note.

## Product

- **Media card** (Zen's ZenMediaController): media playing in a *background* tab gets a card at the bottom of the
  sidebar. It hides while its tab is selected or in picture-in-picture. Only in windows with the vertical sidebar;
  tabs on top get no card. Media keys and macOS Now Playing are Chromium's and drive the same media (Linux MPRIS
  unverified in Koan).
- **Toast** (ZenToasts): one pill per window, top corner away from the sidebar. A new toast replaces the old one.
  Zen's texts wherever Zen has one.
- **Sidebar notification** (ZenSidebarNotification): card above the Spaces bottom bar, heading + link rows. Only in
  an expanded sidebar with Spaces, as in Zen. Today only [updates](updates.md) uses it ("Update Complete!").
- **Download animation** (ZenDownloadAnimation): icon flies from the last click to the Library button (or the
  downloads button). With the sidebar hidden by compact mode, a Library tile slides in on the sidebar's side and the
  icon lands there. Chrome's own "download started" animation never plays at the same time.
- **Status panel** (Zen's `zen.theme.styled-status-panel`): hovered-link URL as a pill 6px off the page corner,
  semibold. Zen turns it on by default only on macOS; Koan uses it on both platforms, in both looks.
- **Loading bar** (`zen.view.enable-loading-indicator`): pill at top middle of the selected page while it loads,
  long-load sweep after 3 s, hidden in page fullscreen. Koan differs: sweep stops after 20 sweeps (~23 s into the
  load) so a never-ending load doesn't redraw forever.
- **Page dialogs** (alert/confirm/prompt): Zen's layout (margins, 32em width, 18px radius in the Zen look). Partial:
  Chromium's fade timing; long text wraps where Zen widens (ZEN_PARITY).
- **Emoji picker**: 250px panel, search + grid + None. Koan's own keyword list (smaller than Zen's), no SVG icon page.
  Can stay open while picking (Zen's `closeOnSelect: false`).
- **OS notifications in Spaces**: clicking any page notification shows its tab, in its Space and window (Chromium
  leaves that to the page). In a Space with a profile the line under the title says "site · Space". Push stays
  refused in a Space's profile.
- **Crashed tab** ("Aw, Snap!"): Chromium's page, but tips name Koan and Koan's private-window key, not Chrome's ⇧⌘N
  (which is New Blank Window in Koan).
- Reduced motion (system setting) skips the download animation, toast and card fades, and the bar's pulse/sweep.

## Flow

| Surface | What the user sees / does |
|---|---|
| Media card | Site icon, previous / play-pause / next, mute. Hover: title, artist, seekable progress (media pauses while dragging), PiP, close. Click card: go to tab (switches Space). Close: pauses + dismisses until it plays again. Up to 3 stacked, newest in front. Keyboard: Tab into a card expands it; on progress Left/Right ±5 s, Home/End |
| Toast | Springs in from top, stays 2 s once in (longer while hovered), fades out. Some carry a key cap ("Tabs Closed! Use [⌘⇧T] to undo.") or an icon button ("New background tab opened!" + switch-to-tab; copy URL + Share on macOS) |
| Sidebar notification | Slides in 1 s after shown; close button; link click runs it and closes; optional auto-hide with progress line (held on hover) |
| Download | Arc ~1 s to Library button; compact-hidden sidebar: tile slides in, icon lands, tile slides out |
| Status panel | Hover a link: pill bottom corner |
| Loading bar | Pulse, then wider track with sweep after 3 s; in split view over the active pane |
| Page dialog | Standard alert/confirm/prompt in Zen's spacing |
| Emoji picker | Space header icon, Space menu Change Icon…, Library Spaces card, Create-a-Space form; Esc or click outside closes |
| Notification click | Window, Space and tab come forward; a closed tab's Space shows so upstream's new tab opens there |
| Site panel | In a Space profile: note "Push notifications aren't available in this Space's profile…" |

Toast callers (all via `KoanBrowserViewController::toast()`): split view limit, background tab (compact), Space
renamed, Tabs Closed, copy URL, pinned URL replaced/updated/invalid, Space routing "New tab opened in X", tab drag,
tab auto-close, import summary, welcome, updates, Library history.

Settings: none of these has a settings row. Switches: `chrome://flags` "Koan media controls", "Koan download
animation"; prefs `koan.media_controls.enabled`, `koan.downloads.download_animation`, `koan.view.loading_indicator`
(all default true). Background-tab toast: Settings > Look and Feel > Show in compact view
(`koan.compact_mode.show_background_tab_toast`). No agent or CLI surface.

## Tech

All `src/browser/ui/views/` unless noted. Per-window objects are owned by `KoanBrowserViewController`
(`media_`, `download_animation_`, `loading_indicator_`, `toast_`), driven by its `OnAddedToWidget` /
`OnBrowserViewLayout` / `OnBrowserViewDestroying`.

- **Media**: `KoanMediaController` (TabStripModelObserver; per-tab `TabWatcher` on audible / mute / PiP) + `KoanMediaCard`
  (a `media_session::mojom::MediaSessionObserver` on `content::MediaSession`; Suspend/Resume `kUI`, Previous/Next,
  `SeekTo`, `EnterPictureInPicture`, tab mute via `SetTabAudioMuted`). Card after `kMediaStillPlayingDelay` (1 s) of
  sound with a non-inactive session; reveal `kMediaTabSwitchDelay` (500 ms). Constants + `FormatMediaTime` in
  `koan_zen_media.*`. Installed into the sidebar column (`GetSidebarContentColumn()`); hidden below
  `kMediaMinSidebarWidth` (150, `koan_sidebar_metrics.h`). Gate: `features::kKoanMediaControls` +
  `prefs::kMediaControlsEnabled` + vertical tabs. **No upstream patch**; upstream media stack (GMC button, auto-PiP,
  Cast) runs beside it, see audit §4.
- **Toast**: `KoanToast` (child widget, `Show` / `ShowWithAction`, `AnnounceAlert`), strings in `koan_zen_toasts.h`.
  No patch. Header comment lists only 4 callers; there are many more (Flow).
- **Sidebar notification**: `ShowSidebarNotification(BrowserView*, SidebarNotificationParams)`, false if no Spaces
  sidebar or narrower than `kMediaMinSidebarWidth`. Sizes/timing/update strings in `koan_zen_sidebar_notification.h`.
  Caller: `koan_updates.cc`. No patch.
- **Download animation**: `KoanDownloadAnimation` (DownloadManager::Observer `OnDownloadCreated`; pre-target
  `ui::EventHandler` on the root view for presses on browser views; `OnPagePressed` from
  `KoanWindowDragController`'s page mouse callback, since on macOS the page is a native view). Arc maths
  `ComputeDownloadArc` / `GetDownloadArcFrame` in `koan_zen_download_animation.*`. Overlay child widget, no input.
  Gate: `features::kKoanDownloadAnimation` + `prefs::kDownloadAnimation`; `koan::ShowsDownloadAnimation()`
  (`koan_browser_view_hooks.cc`) also requires rich animation.
- **Status panel**: `koan_status_bubble.*` constants + `PaintStatusBubble`; colours are Chromium's
  `kColorStatusBubble*` set by Koan's mixer. Not gated by look or platform.
- **Loading bar**: `KoanLoadingBar` (pure timing logic, `kLongLoadDelay` 3 s, `kLongLoadSweeps` 20) +
  `KoanLoadingIndicator` (child widget, `ui::CompositorAnimationObserver`, WebContentsObserver on the selected tab,
  hides on `IsTabFullscreen()`, reads `kSingleToolbarEnabled` for placement). Pref `prefs::kLoadingIndicator`; no
  feature flag. No patch.
- **Dialogs**: `StyleJavaScriptDialog` / `StyleJavaScriptDialogButtons`; radius only when not shadcn style.
- **Emoji picker**: `KoanEmojiPicker::Show(anchor, allow_none, close_on_pick, cb)` returns an owning `Bubble`.
  Callers: `koan_workspaces.cc`, `koan_space_creation.cc`. Tab "Change Icon…" uses its own smaller picker
  (`koan_pinned_tab_views.cc`), not this one.
- **Notifications**: `koan_page_notifications.*` (design and partition plumbing: upstream/space-containers.md
  "Notifications" and "Service-worker notifications"). Content-side N3-N8 patches belong to
  [space-profiles](../upstream/space-containers.md).
- **Sad tab**: `src/browser/koan_sad_tab.*` (`//koan/browser:sad_tab`) overrides `IDS_SAD_TAB_RELOAD_INCOGNITO`
  via `ResourceBundle::OverrideLocaleStringResource()` per page; `koan_sad_tab_tip.*` (`:sad_tab_tip`) pure logic
  reading `prefs::kShortcuts`. Product name from branding (`scripts/branding.py`).

Hook patches owned (REBASE.md rows: "Download started animation", "Look: page dialogs (Z47)", "Look: status bubble
(Z48)", "Crashed-tab page", "Notifications in a Space's profile"):

| Patch | Hook |
|---|---|
| `chrome/browser/ui/views/download/bubble/download_toolbar_ui_controller.cc` (+ `views/download/BUILD.gn`) | `ShowPendingDownloadStartedAnimation`: skip Chrome's while `ShowsDownloadAnimation()`. Same file's `OnBubbleAnchorAssembled` anchor hook belongs to bubble anchoring ([url-bar](url-bar.md)) |
| `chrome/browser/ui/views/status_bubble_views.cc` | padding, font, `OnPaint` → `PaintStatusBubble`, `Reposition` overlap, `GetPreferredHeight` |
| `chrome/browser/ui/views/javascript_tab_modal_dialog_view_views.cc` | constructor: style before / after `ShowWebModalDialogViews` |
| `chrome/browser/ui/sad_tab_controller.cc` (+ `ui/BUILD.gn`) | `ReinstallInWebView`: `PrepareSadTabStrings()` |
| `chrome/browser/notifications/platform_notification_service_impl.cc` | `OnShowingPageNotification` / `OnShowingServiceWorkerNotification` |
| `chrome/browser/notifications/non_persistent_notification_handler.cc` | `OnClick`: `OnPageNotificationClicked` |
| `chrome/browser/notifications/persistent_notification_handler.cc` | `OnClick`/`OnClose`: `LoadNotificationPartition` |
| `chrome/browser/chrome_content_browser_client.cc` (shared) | `OpenURL`: `PlaceServiceWorkerWindow` |

Related, owned elsewhere: `chrome/browser/download/download_prefs.cc.patch` turns the partial download bubble off by
default ([library](library.md)).

Tests:
- `koan_unittests`: `koan_loading_bar_unittest.cc`, `koan_zen_logic_unittest.cc` (`KoanZenMediaTest`,
  `KoanZenDownloadAnimationTest`), `koan_sad_tab_tip_unittest.cc`, `koan_look_providers_unittest.cc`
  (`StatusBubbleTextIsReadable`).
- `koan_browsertests`: `src/test/browser/koan_space_notifications_browsertest.cc` (9 tests; 4 fail in linux-build and
  are filtered out, #718), `koan_theme_repaint_browsertest.cc` (`SidebarNotificationRepaintsWhenTheModeChanges`).
  No browsertest for media, toast, download animation, loading bar, dialogs, emoji picker or sad tab.
- e2e: `scripts/e2e/media.mjs`, `download_animation.mjs`, `background_tab_toast.mjs`. Mac flow:
  `scripts/mac/steps/space_notifications.md`, `tab_rename_loading.md`.

## Decisions

- 2026-10-21: one `KoanToast` per window, first used for the split view limit (https://github.com/koan-browser/koan/pull/54).
- 2026-11-02: media card, toasts, download animation ported from Zen; media reuses `content::MediaSession`, changes no upstream media code (https://github.com/koan-browser/koan/issues/44, https://github.com/koan-browser/koan/pull/66).
- 2026-11-02: download animation learns page clicks from the window-drag controller's page mouse callback (page is a native view on macOS) (https://github.com/koan-browser/koan/pull/66).
- 2026-11-02: emoji picker is Koan's own keyword list, no SVG page (https://github.com/koan-browser/koan/pull/57).
- 2026-11-05: partial download bubble off by default; started downloads fly to the Library (https://github.com/koan-browser/koan/pull/163).
- 2026-11-11: loading bar as a child widget over the page, pure-logic `KoanLoadingBar` for tests (https://github.com/koan-browser/koan/pull/215).
- 2026-11-11: styled status panel on all platforms, via Chromium's colour ids (https://github.com/koan-browser/koan/pull/236).
- 2026-11-11: page dialogs get Zen's layout through a constructor hook (https://github.com/koan-browser/koan/pull/240).
- 2026-11-11: sidebar notification ported for "Update Complete!" (https://github.com/koan-browser/koan/pull/253); media/toast follow-ups and shared sidebar column (https://github.com/koan-browser/koan/pull/255).
- 2026-11-11: emoji picker closes on outside click / Esc after Mac pass (https://github.com/koan-browser/koan/pull/292).
- 2026-11-26: loading bar rests after 20 sweeps instead of animating forever (https://github.com/koan-browser/koan/pull/462).
- 2026-11-27: page notifications allowed in a Space's profile; click shows tab in its Space (https://github.com/koan-browser/koan/issues/478, https://github.com/koan-browser/koan/pull/511).
- 2026-11-28: service-worker notifications reach their Space profile; push stays refused (https://github.com/koan-browser/koan/pull/594).
- 2026-11-28: Koan's layered views (sidebar notification, media cards) repaint on colour mode change (https://github.com/koan-browser/koan/pull/571).
- 2026-12-01: crashed-tab tip names Koan's private-window key via resource-string override, no new strings (https://github.com/koan-browser/koan/issues/677, https://github.com/koan-browser/koan/pull/678).

## Open questions

- Push in a Space's profile still refused (#530 open after #594): https://github.com/koan-browser/koan/issues/530
- Space notification browser tests fail in linux-build, filtered out: https://github.com/koan-browser/koan/issues/718
- Media audit §4 fixes, none done and no issue filed: MD1 Chromium media toolbar button beside the card, MD2 auto-PiP
  on Space switch (Zen ships it off), MD3 Ctrl+M still `IDC_WINDOW_MUTE_SITE` (site mute; Zen mutes the tab), MD5 Cast,
  MD7 controllers also built in PiP/popup windows, MD8 no PiP key. Needs a decision before any work.
- Page dialogs: Zen's fade timing and widening for long text not copied (ZEN_PARITY "Partial"). No issue.
