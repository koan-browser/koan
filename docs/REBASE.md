# Updating Koan to a new Chromium

Chromium ships a milestone about every 2 weeks (since M153). Koan stays small on purpose so that
moving to a new revision is mechanical:

- All Koan code lives in `src/` (seen by GN as `//koan`).
- Upstream files carry one-to-a-few-line **hook patches**, one file per
  patched upstream file in `patches/`. Each calls into `//koan`, except the
  freezing exemptions in `components/performance_manager` (a `component()`
  shared library, which can't depend on `//koan`), which carry their logic in
  the patch; see the table. A static library linked only into `chrome`, such
  as `components/omnibox/browser`, may call into `//koan` through a
  header-only hooks target; the definition lives in `//koan/browser/ui/views:impl`,
  so a binary that links the library without `//chrome/browser` (e.g.
  `components_unittests`) wouldn't link.
- Bulk branding (product name strings, `BRANDING`, logos) is applied by
  `scripts/apply_branding.sh` rather than stored as patches.
- Upstream feature defaults Koan relies on are set in one place,
  `src/browser/koan_feature_overrides.cc`.

## Following Chromium releases

Koan is a daily-driver browser, so it takes Chrome's security fixes, which
ship in Stable point releases about weekly. A trunk snapshot gets none of
them. So the pin is always a **release tag of the milestone we're on**,
never a main commit:

- `CHROMIUM_VERSION` line 1 is the tag (`158.0.8127.18`), line 2 the commit
  it points to. `scripts/bootstrap.sh` (Linux, the Mac CI and a local Mac
  alike) checks out exactly that commit; `scripts/ci/check_patches.sh`
  checks the patches against it.
- A milestone's tags are on its **release branch**, `refs/branch-heads/<BUILD>`
  (158.0.8127.x is `branch-heads/8127`), not on main. Fetch a tag by name:
  `git fetch --depth=1 origin refs/tags/158.0.8127.18`. A branch-head moves
  past its last tag (it collects fixes before they are tagged); don't pin it.
- Where Chromium is: [chromiumdash](https://chromiumdash.appspot.com/releases?platform=Mac)
  lists the Mac channels; the API behind it,
  `https://chromiumdash.appspot.com/fetch_releases?channel=Stable&platform=Mac&num=5`
  (also `Beta`), is what the watcher below reads.

| What happens | Do | Within |
|---|---|---|
| Our milestone gets a **point release** (`158.0.8127.x` -> `158.0.81xx.y`), Beta or Stable | bump the pin ("Point release" below) | a few days |
| A **newer milestone reaches Stable** | rebase onto it ("New milestone" below) | about 2 weeks of it reaching Stable |
| A newer milestone is only Beta or Dev | nothing | |

Until we take a new milestone we stay on our milestone's latest Stable point
release. A Beta of our own milestone is fine as the pin until the milestone
is promoted: its tags are the Stable ones.

### The watcher

`.github/workflows/chromium-releases.yml` (ubuntu, every 6 hours, `contents:
read` and `issues: write` only) polls chromiumdash for Mac Beta and Stable
(`scripts/ci/chromium_releases.py`). When our milestone has a newer point
release, or a newer milestone is at Stable, it runs
`scripts/ci/check_patches.sh` against that version and opens or updates the
one issue labelled `chromium-update`: versions, release dates, the date each
is due, and which patches fail. It closes the issue when the pin has caught
up, and says nothing while nothing changed. Run it by hand from the Actions
tab ("Run workflow", with *dry run* to only print), or locally with
`python3 scripts/ci/chromium_releases.py --dry-run`.

The same run keeps an early warning, report only: the newest Beta of the first
milestone that is neither ours nor at Stable yet is checked the same way, and
ONE other issue, labelled `chromium-next-beta`, says whether the patches still
apply (title "M159 Beta early warning: 159.0.8200.5, 1 of 114 patches fail").
It has no due date and asks for no pin change. It stays open: when M159
reaches Stable the issue is retitled to the next milestone's Beta (M160), and
it closes only when no later Beta exists. A comment is posted only when the
set of failing patches changes. See "Rehearsing the next milestone".

### Point release

Rarely touches the hooks.

```sh
scripts/ci/check_patches.sh 158.0.8140.5     # no checkout needed; what the issue shows
```

1. If every patch is `ok`: change `CHROMIUM_VERSION` to the new tag and its
   commit (`scripts/update_chromium.sh` writes it; or
   `git ls-remote https://chromium.googlesource.com/chromium/src refs/tags/158.0.8140.5`)
   and open a PR. CI checks the patches against it.
2. A `CONFLICT` or `MISSING` (upstream moved or renamed the file): port the
   hook on the PR's branch, as for a new milestone below.
3. Switch the checkout you build in: `scripts/update_chromium.sh 158.0.8140.5`.
   A point release changes few files, but a toolchain roll (`CLANG_REVISION` in
   `tools/clang/scripts/update.py`) rebuilds everything: look first. On
   macOS, the nightly build CI (#69, `macos.yml`, once PR #70 is merged)
   builds whatever `CHROMIUM_VERSION` pins, so it follows on its own; a local
   Mac build runs `scripts/update_chromium.sh` too.
   For static checks only (no build), the shared Linux checkout can skip
   `gclient sync` when nothing rolled: check out the tag and move just the
   deps whose revisions changed in `DEPS` (`git diff <old> <new> -- DEPS`;
   158.0.8127.2 -> .18 moved skia, v8, angle and devtools-frontend), then
   re-apply the patches and branding. Under the build and syn locks.
   Generated files in `out/` stay at the last build until the next one.

### New milestone

As above, and a milestone rebases more:

1. `scripts/ci/check_patches.sh <tag>`, then port every conflict on a branch
   (below). Open PRs that touch hook patches need the same port: list them
   with `gh pr diff <n> --name-only | grep ^patches/` and check those patch
   files against the tag.
2. Upstream renames code and enums between milestones (M158 split the tab
   layouts into `*_vertical_layout.cc` files and renamed
   `WindowOpenDisposition::NEW_FOREGROUND_TAB` to `kNewForegroundTab`):
   patches that apply can still fail to compile. `grep` `src/` and the `+`
   lines of the patches for what the build breaks on.
3. `scripts/update_chromium.sh <tag>`, build, and the audit and smoke tests
   below.
4. Update the tables and prose here that name moved files.

### Rehearsing the next milestone

A new milestone's Beta comes about 4 weeks before it is Stable. Rehearse it
then, so that when it reaches Stable the 2-week window is a pin bump and not a
port. The rehearsal never moves the pin on `develop`, and never merges its
ports early: they target the new milestone and don't apply to the pin.

1. **Start.** The watcher opens an issue labelled `chromium-next-beta`
   ("M159 Beta early warning: ...") with the patch check against the newest
   Beta of the next milestone. Run it yourself any time:
   `scripts/ci/check_patches.sh 159.0.8200.5`. No conflicts is good news, not
   the end: go on to 3.
2. **Patches.** Branch `rehearsal/m159` from `develop`. Port every `CONFLICT`
   and `MISSING` on it (see "Procedure"), keeping each patch a call into
   `//koan` (rules in `.agents/notes/history/agent-brief.md`, "Upgrade-safe code").
   Open PRs that add patches need the same port (list them with
   `gh pr diff <n> --name-only | grep ^patches/`). `python3
   scripts/ci/patch_report.py --base origin/develop` shows what the ports cost.
   Rebase the branch on `develop` weekly, and re-run the check when the Beta
   changes (the issue updates itself).
3. **Compile.** On the branch set **both lines** of `CHROMIUM_VERSION`: the
   Beta's tag, then the commit it points to (`check_patches.sh` stops if they
   disagree; `scripts/update_chromium.sh <tag>` writes both, but it moves the
   checkout under its own `$ROOT/chromium/src`). So use a **second Koan
   clone with its own `chromium/`** (the daily clone keeps its objects; a new
   milestone changes the compiler and rebuilds everything, plan for an
   overnight build). Build there through the Mac loop, the first
   time with `autoninja -C out/Koan -k 0 chrome` (`scripts/build.sh` has no
   pass-through) so one pass lists every compile error. For M158 that found
   one failing step in about 58,000: `PopupBlockerTabHelper` had become a
   per-tab helper. Fix `src/` on the branch: same code on every milestone
   (rule 5), so an API rename is fixed at rebase time, not behind an `#if`.
4. **Regression.** Run the Mac checks against the new build and against the
   pin's build, and compare: the `scripts/mac` drivers (`vtabs.sh` modes) and
   `steps/*.md`, and every guard in
   `.agents/notes/upstream/behaviour-guards.md` that is runnable. A guard that
   fails is an upstream behaviour that changed: fix the hook, or update the
   guard and the REBASE row. Rows with no guard ("none") are where a break is
   silent: look at those by hand.
5. **Record.** Write `.agents/notes/upstream/rehearsal-m159.md`: the patch
   table, the compile errors and their fixes, the guards that failed, the
   hours spent. When the milestone reaches Stable and the `chromium-update`
   issue opens, rebase the branch on `develop`, set the Stable tag (a point
   release of the same branch: re-run the patch check and the build), open the
   PR, and delete the branch.

What the rehearsal does not touch: the pin and the patches on `develop`, and
the daily Chromium checkout.

### Keeping the next rebase mechanical

The rules every change follows are in `.agents/notes/history/agent-brief.md`
("Upgrade-safe code"). What enforces and measures them:

- `scripts/ci/patch_report.py` runs on every PR (job "Patch health"): the
  patch count, changed upstream lines, new and grown patches, and it fails a
  new patch without a row in the hook table below.
- Every row names the upstream **behaviour** the hook assumes, and
  `.agents/notes/upstream/behaviour-guards.md` says which test fails when it
  changes (and which rows have none).
- `.agents/notes/findings/patch-audit.md` lists what the current patches get
  wrong against the rules, with a fix for each; work through it when a file is
  open anyway.

## Procedure

```sh
scripts/ci/check_patches.sh 159.0.8150.0    # will today's patches apply? (no checkout)
scripts/update_chromium.sh --check          # ... to the checkout's HEAD
scripts/update_chromium.sh 159.0.8150.0     # un-brand, un-patch, fetch the tag, sync, re-apply
scripts/build.sh                            # most of the tree rebuilds
```

`update_chromium.sh` takes a release tag (not a commit or branch), checks the
patches against it before changing anything, and stops if one conflicts. It un-patches by putting back every file any
Koan patch set touched (this branch's, which may be newer than what is applied,
and the list in `$KOAN_PATCHED_FILES`, default `.cache/patched-files`), and
stops if anything else is modified.
Port that hook on a branch first: get the new file
(`curl -s 'https://chromium.googlesource.com/chromium/src/+/<tag>/<path>?format=TEXT' | base64 -d`
for a checkout-less port, or the file in `chromium/src` after the checkout),
make the same small change, and write `patches/<path>.patch`
(`scripts/apply_patches.sh export` from a checkout); renamed upstream files
get a renamed patch. Then `scripts/apply_branding.sh`.

## Shared hooks for Koan features

Several features need the same upstream places. Each is one hook, and
features plug into it in `src/` rather than patching upstream again:

- **Tab context menu**: `src/browser/ui/views/koan_tab_menu.h`. One hook at
  the end of `TabMenuModel::Build()` (`koan::AddKoanTabMenuItems`, with a
  `koan_submenus_` member in `TabMenuModel` that owns features' submenus) and
  one in each of `TabStripModel::IsContextMenuCommandEnabled()` /
  `ExecuteContextMenuCommand()`. A feature adds a `TabMenuFeature` (add its
  items, enabled state, run a command) to `kFeatures` in `koan_tab_menu.cc`
  and gets its own range of 100 command ids (`TabMenuFeatureId`: split view
  3000, pinned tabs 3100, Spaces 3200, folders 3300). Items are found by
  command id, never by position. `TabMenuContext::AddSubmenu()` gives a
  submenu whose items run like the menu's.
- **Session data, per tab and per window**:
  `src/browser/ui/views/koan_session_data.h`. A feature keeps its data under
  its own key ("koan.<feature>"), as Chromium's session extra data:
  - Per tab: `koan::SetTabSessionData(contents, key, data)` /
    `GetTabSessionData(contents, key)`. It comes back after a restart, when
    a closed tab or window is reopened and when a discard replaces the tab's
    WebContents, and follows the tab, not its index (e.g. folder
    membership).
  - Per window: `koan::SetWindowSessionData(browser, key, data)` /
    `GetWindowSessionData(browser, key)`, for state of the window rather
    than a tab (e.g. folders themselves: names, collapsed, empty ones). It
    comes back after a restart and when a closed window is reopened. Kept on
    `KoanBrowserViewController`, so only windows with Koan's UI have it.

  The store keeps a copy: call `Set...()` after every change. A feature that
  acts while a tab or window is restored adds a `TabRestoreHook` (it may
  replace the tab's pages) or `WindowRestoreHook` (the window exists, its
  tabs don't yet) to `kTabRestoreHooks` / `kWindowRestoreHooks` in
  `koan_session_data.cc`. The hooks: `SessionServiceBase::BuildCommandsForTab`
  and `BuildCommandsForBrowser` (the session file's rebuild drops extra data
  otherwise), `CreateRestoredTab` in `browser_tabrestore.cc`,
  `SessionRestoreImpl` in `session_restore.cc` (`CreateRestoredBrowser`, and
  where the first window is restored into the open browser), and
  `BrowserLiveTabContext::GetExtraDataForTab`, `GetExtraDataForWindow` and
  `Create` in `browser_live_tab_context.cc`.
- **"Is this tab pinned?"**: `koan::IsPinnedForUser(tab)` in
  `src/browser/ui/views/koan_pinned.h`: an Essential (Chromium's
  pinned tab) or a tab pinned to its Space, which Chromium doesn't know as
  pinned. Upstream's Close Other Tabs, Close Tabs Below and back-to-opener,
  and Koan's Clear, ask it; any feature that leaves pinned tabs alone (moving
  tabs between Spaces or into folders) should too. The freezing and Memory
  Saver exemptions get these tabs through the page's pinned state, which
  Koan sets for them.

Folders use them: "Move to Folder" is in folders' range (3300+), and the
window's folders and each tab's folder are session data under
"koan.folders", with a `WindowRestoreHook`. Features that adopt them later
(Spaces) drop their own copies of the same files: `koan_tab_menu.{h,cc}`,
`koan_session_data.{h,cc}`, and the `tab_menu_model.{h,cc}`,
`tab_strip_model.cc`, `sessions/BUILD.gn` and `session_service_base.cc`
patches, adding their entries in `src/` instead. Their menu ids move into
their `TabMenuFeatureId` range.

## After every rebase, re-audit the hooks

`update_chromium.sh` prints every `koan::` call site in `chromium/src`.
For each, check the surrounding upstream code still means what the hook
assumes. A new patch needs a row here (CI fails without one): what it hooks,
why no extension point fits, and the upstream **behaviour** it assumes, with
the test that fails if that changes (see
`.agents/notes/upstream/behaviour-guards.md` for the existing ones):

| Hook | File | Assumption to re-check |
|---|---|---|
| Always restore tabs (clean M159 base) | `chrome/browser/prefs/session_startup_pref.cc` (`GetDefaultStartupType`), `chrome/browser/ui/startup/infobar_utils.cc` (where `ShowSessionCrashedBubbleIfNotOffTheRecordProfile` is called), and the `BUILD.gn` of both directories (`//koan/browser:session_defaults`) | `kRestoreOnStartup`'s default still comes from `GetDefaultStartupType()`; the crash bubble is still the only thing that releases `ExitTypeService`'s wait after a crash (a `CrashedLock` released after `SessionRestore::RestoreSessionAfterCrash`); if upstream gives Webium its own crash bubble or restores after a crash itself, recheck. Test: open tabs, `kill -9` the browser, start it with no flags, then quit cleanly and start again: every tab comes back both times ([decision](../.agents/notes/decisions/2026-12-05-always-restore-tabs.md)) |
| Koan's own profile folder (clean M159 base) | `chrome/common/chrome_paths_linux.cc` (`GetDefaultUserDataDirectory`), `chrome/common/chrome_paths_mac.mm` (`ProductDirNameForBundle`) | the unbranded default folder is still the string literal "chromium" / "Chromium" in these functions; Koan's is `koan` / `Koan` (the old build's, so its profiles carry over). `flatpak/cobalt.ini` `ConfigDir` must match; `scripts/tests/test_widevine.py` checks it |
| Koan shell built into the binary (clean M159 base) | `chrome/browser/resources/BUILD.gn` (resources group), `chrome/browser/ui/webui_browser/BUILD.gn` (`webui_browser` deps), `third_party/lit/v3_0/BUILD.gn` (`build_ts` visibility), `tools/gritsettings/resource_ids.spec` (one key) | `//koan/shell:build` (`shell/src/BUILD.gn`) replaces `//chrome/browser/resources/webui_browser:build` with the same `grd_prefix`, so `chrome/grit/webui_browser_resources*.h` and `webui_browser_resources.pak` keep their names. Re-check that nothing else depends on the upstream target (GN reports duplicate outputs if it does), and that upstream's `ts_deps`, `mojo_files` and `mojo_files_deps` (copied into `shell/src/BUILD.gn`) still match what Webium's frontend needs; diff them on every rebase |
| Shell events and compact mode (clean M159 base) | `chrome/browser/ui/webui_browser/webui_browser_ui.cc` (`WebUIBrowserUI` ctor: `koan::CreateShellEventsHandler(browser_, source, commands)`), `webui_browser/BUILD.gn` (`//koan/browser:shell_events`) | Compact mode is upstream's vertical tab strip collapse state: `VerticalTabStripStateController` still exists for every tabbed Webium window, still has no other `Delegate` there (`SetDelegate()`; Views' `VerticalTabStripRegionView` sets one, Webium has none), still tells its delegate it is going away with `SetCollapsedStateUpdatedCallback(base::DoNothing())` from its destructor (the handler relies on that second call), still saves `vertical_tab_strip_collapsed` in window session data and `vertical_tabs.collapsed_state` for new windows, and `IDC_TOGGLE_VERTICAL_TABS_COLLAPSE` (Koan's key: Ctrl+S, Cmd+S, see the keys row) is still enabled only while `ShouldDisplayVerticalTabs()` (`CommandActionUpdater` mirrors `kActionToggleCollapseVertical`), which is why the handler keeps `vertical_tabs.enabled` true. `MaybeShowExpandOnHoverIPH()` dereferences `BrowserUserEducationInterface::From()` without a check: Webium has one today. Test: toggle the sidebar, quit with Ctrl+Q, start: the window comes back compact; Ctrl+N opens compact; Ctrl+S toggles one window only ([compact-mode](../.agents/notes/features/compact-mode.md)) |
| Menus without the horizontal/vertical switch (clean M159 base) | `chrome/browser/ui/tabs/tab_strip_api/tab_strip_model_impl/tab_context_menu_adapter_impl.cc` (`ShowTabContextMenu`, after `TabMenuModel` is built) + its `BUILD.gn` (`//koan/browser:menus`); `chrome/browser/ui/webui_browser/webui_browser_page_handler.cc` (`OpenAppMenu`, after `AppMenuModel::Init()`) | `TabMenuModel::Build()` still adds `CommandToggleVertical` whenever the window has a `VerticalTabStripStateController` and `CommandAddToReadLater` ("Add tab to reading list", removed too: Koan has no reading list surface), and `ToolsMenuModel::Build()` (More tools, `IDC_MORE_TOOLS_MENU`) still adds `IDC_TOGGLE_VERTICAL_TABS` and is still a `ui::SimpleMenuModel` (`koan::AdjustAppMenu()` casts to it). Both models are built once in their constructors / `Init()`, so removing items afterwards sticks. Test: right-click a tab: no "Show tabs horizontally", no "Add tab to reading list", "New tab below"; app menu > More tools: no switch |
| Koan's keys: Zen's defaults over Chromium's (clean M159 base) | `chrome/browser/ui/webui_browser/webui_browser_window.cc` (`LoadAccelerators`: iterates `koan::Accelerators(GetAcceleratorList())`; `AcceleratorPressed`: `koan::RunShellAccelerator(web_view_->GetWebContents(), command_id)` first, `SetFocusToLocationBar` for `IDC_NEW_TAB`; `PreHandleKeyboardEvent`: `koan::PageGetsKeyFirst(browser_, command_id, event)` returns `NOT_HANDLED_IS_SHORTCUT` before `accelerator_manager_.Process`; non-Mac `HandleKeyboardEvent`: `koan::HandleKeyPageLeft(event, accelerator_manager_)` in place of `return false`) + `webui_browser/BUILD.gn` (`//koan/browser:accelerators`) | Webium still builds its key table from `GetAcceleratorList()` in `LoadAccelerators()` and runs keys through `AcceleratorPressed()`; `AcceleratorMapping` is still `{keycode, modifiers, command_id, action_id}`; `IDC_TOGGLE_VERTICAL_TABS_COLLAPSE`, `IDC_SAVE_PAGE`, `IDC_COPY_URL`, `IDC_WINDOW_PIN_TAB`, `IDC_SHOW_BOOKMARK_SIDE_PANEL`, `IDC_DEV_TOOLS_INSPECT` still exist and keep their meaning; `PreHandleKeyboardEvent()` still runs every table key before the page unless Koan's hook says the page goes first (an active tab's page has focus and `BrowserCommandController::IsReservedCommandOrKey()` says no), and Webium's non-Mac `HandleKeyboardEvent()` is still a `return false` stub (if upstream fills it in with `UnhandledKeyboardEventHandler`, drop Koan's line); the tab's delegate still forwards unhandled keys to `BrowserWindow::HandleKeyboardEvent()`. Test: a page that calls `preventDefault()` on Ctrl+S keeps it (compact mode doesn't toggle), a plain page sees Ctrl+S and then the sidebar toggles, Ctrl+T never reaches the page; Ctrl+S, Ctrl+Shift+D, Ctrl+Shift+C, Ctrl+Shift+B from the page and from the shell; Ctrl+Shift+L inspects instead of toggling compact mode ([shortcuts](../.agents/notes/features/shortcuts.md)) |
| Koan's keys on macOS (clean M159 base; unbuilt on Mac when added) | `chrome/browser/ui/webui_browser/webui_browser_window_mac.mm` (`HandleKeyboardEvent`: `koan::HandleKeyPageLeft(event, accelerator_manager_)` before the menu redispatch; `WebUIBrowserNativeWidgetMac::ExecuteCommand`: `koan::RunShellAccelerator(WebUIBrowserWindow::FromBrowser(browser_)->GetWebUIBrowserUI()->web_ui()->GetWebContents(), command)` before `chrome::ExecuteCommandWithDisposition`, `SetFocusToLocationBar` for `IDC_NEW_TAB`) | On the Mac, Cmd keys reach Webium two ways: `ChromeCommandDispatcherDelegate::prePerformKeyEquivalent` runs reserved menu commands (Cmd+T) through the native widget's `ExecuteCommand()` before the page or shell sees them, and keys a page leaves come back through the Mac `HandleKeyboardEvent()`, which redispatches them to the main menu. Koan's hooks put its own commands ahead of both, as the Linux hooks above do. Check the widget still executes through `ExecuteCommand()`/`WillExecuteCommand()`, the Mac `HandleKeyboardEvent()` still ends in `RedispatchKeyEvent`, and `WebUIBrowserWindow::FromBrowser()`/`GetWebUIBrowserUI()` stay public. Test on a Mac: Cmd+T (key and File > New Tab) opens the URL bar for a new tab; Cmd+S from a page toggles the sidebar, not Save Page; Cmd+Shift+B from a page opens the bookmarks panel ([shortcuts](../.agents/notes/features/shortcuts.md)) |
| Settings rows Koan's shell doesn't back are hidden (clean M159 base) | `chrome/browser/resources/settings/page_visibility.ts` (`createPageVisibility()`: a non-guest profile gets Koan's `PageVisibility` instead of `undefined`: `ai: false`, Appearance `homeButton`, `bookmarksBar`, `hoverCard`, `sidePanel` false), `appearance_page/appearance_page.html.ts` (`hidden` on `#toolbarRow`, Tab strip position `cr-row` and the vertical-tab options `list-frame`, `#showTabSearchButton`, `#showSavedTabGroups`, `#autoPinNewTabGroups`, the side panel position row and its `list-frame`, `#splitViewDragAndDrop`), `performance_page/performance_page.html.ts` (`hidden` on `#performanceInterventionToggleButton`, `#discardRingTreatmentToggleButton` and the tab hover preview `cr-link-row`) | **Not a call into `//koan`** (WebUI templates; no load-time flag exists for these rows, and Koan has no `settings_ui.cc` hook on the new base). `pageVisibility` is upstream's own switch (route, menu and search follow it; the guest branch is unchanged); M159's template ignores `pageVisibility.sidePanel`, hence the `hidden` there too. Every other hide is a bare `hidden` attribute, so a moved or renamed row fails the patch loudly. Re-check on rebase: rows newly added to Appearance or Performance that drive Views-only UI (toolbar, tab strip, bookmarks bar, hover cards, side panel); `normalizePageVisibility()` still returns a given object as-is. Settings search skips `hidden` rows. Test: chrome://settings has no AI innovations; Appearance shows Theme, Mode (Classic), Ctrl+Tab, fonts and zoom only; Performance starts at "Always keep these sites active"; searching "bookmarks bar" finds nothing ([settings](../.agents/notes/features/settings.md), [decision](../.agents/notes/decisions/2026-12-06-settings-new-base.md)) |
| Find bar over the page (clean M159 base) | `chrome/browser/ui/webui_browser/find_bar_owner_webui_browser.cc` (`GetFindBarBoundingBox`) + `webui_browser/BUILD.gn` (`//koan/browser:find_bar`) | `kContentsContainerViewElementId` is still the shell's content region (`app.ts` tracks it) and `FindBarHost` still puts the bar at the top right of the box. Test: Ctrl+F on a page: the bar sits at the page's top right, not over the sidebar's tabs |
| Tab-modal dialogs over the page card (clean M159 base) | `chrome/browser/ui/webui_browser/webui_browser_modal_dialog_host.cc` (`GetDialogPosition`: `koan::TabModalDialogPosition(contents_bounds, size)` in place of the centred point 10 px above the contents) + `webui_browser/BUILD.gn` (`//koan/browser:modal_dialogs`) | `GetContentsBoundsInScreen()` is still the shell's content region (`kContentsContainerViewElementId`) and the host still answers in window coordinates. Test: Ctrl+P on a page: print preview's top sits on the page card's top edge, centred on the card, not at the window's top edge |
| Bookmark editor in the shell (clean M159 base) | `chrome/browser/ui/webui_browser/webui_browser_window.cc` (`ShowBookmarkBubble`, 4 lines: `koan::ShowBookmarkEditor(web_view_->GetWebContents(), url, already_bookmarked)`) | `chrome::BookmarkCurrentTab()` (Ctrl+D, Cmd+D, `IDC_BOOKMARK_THIS_TAB`) still bookmarks the page first and then calls `BrowserWindow::ShowBookmarkBubble()` only while the window `IsActive()`, and Webium's `ShowBookmarkBubble` is still a stub. If upstream gives Webium its own bubble, decide whether Koan keeps the shell's editor. The panel's opening (`koanOpenBookmark`) relies on the bookmarks API still filling `legacy.id` with the model id (its UUIDs are mapped, `bookmark_uuid_mapper.h`). Test: Ctrl+D on a page: the card shows under the URL bar's star with the name selected; Remove clears the star ([bookmarks](../.agents/notes/features/bookmarks.md)) |
| The shell reloading itself, and chrome://webui-browser outside a window (clean M159 base) | `chrome/browser/ui/webui_browser/webui_browser_web_contents_delegate.cc` (`OpenURLFromTab`, 4 lines: `koan::OpenShellURLInShell(source, params, navigation_handle_callback)` first), `webui_browser_ui.h` + `.cc` (`WebUIBrowserUIConfig::CreateWebUIController` override, 4 lines: `koan::CreateInertShellController(web_ui)` when `WebUIBrowserWindow::FromWebShellWebContents()` is null) | A renderer-initiated load in the shell (`location.reload()`, the shell's DevTools reload) still reaches the window's delegate as `OpenURLFromTab` with `kCurrentTab`, which `Browser::OpenURL` would run in the active tab; and `WebUIBrowserUI`'s constructor still dereferences `FromWebShellWebContents()` unchecked, so chrome://webui-browser in a tab segfaults the browser. If upstream checks either itself, drop that half. Test: `Runtime.evaluate location.reload()` on the `browser_ui` target reloads the shell (new `performance.timeOrigin`); `Page.navigate chrome://webui-browser/` on a tab leaves a blank tab, browser alive ([finding](../.agents/notes/findings/shell-reload-crash-2026-12-05.md)) |
| Keys leave the page when the shell takes focus (clean M159 base) | `components/surface_embed/browser/surface_embed_host.cc` (`OnEmbedElementFocused`, the `!focused` branch: `connector->ClearFocus()` unless `focus_type` is `kPage`), `content/public/browser/surface_embed_connector.h` (new pure virtual `SurfaceEmbedConnector::ClearFocus()`), `content/browser/surface_embed/surface_embed_connector_impl.{h,cc}` (`ClearFocus()` calls the existing private `ClearFocusOnInnerWebContents()`) | **Not a call into `//koan`**: a fix to upstream's own open question (the TODO crbug.com/508638062 above the branch asks whether blur should take page focus off the embedded page). Webium's page is a SurfaceEmbed `<embed>` in the shell; without this, Ctrl+L focuses the shell's URL bar but keys keep going to the page. No extension point: the connector is content-internal and the host has no delegate for blur. `kPage` blur is the window losing OS focus, not focus moving inside the shell, so it is left alone (the focused branch skips `kPage` for the same reason). Re-check on rebase: whether upstream resolved the TODO (then drop all four files), whether `ClearFocusOnInnerWebContents()` still exists and still hands focus back to the outer contents, and whether another `SurfaceEmbedConnector` implementation appeared (it must implement `ClearFocus()`). Test: click into a page's text field, press Ctrl+L, type: the text lands in the URL bar, not the page ([finding](../.agents/notes/findings/shell-dev-loop-2026-12-05.md)) |
| `--koan-shell-source` wins over in-process WebUI loading (clean M159 base) | `content/browser/webui/web_ui_data_source_impl.h` (new `HasRequestFilter()`: `should_handle_request_callback_` is set), `content/browser/webui/web_ui_impl.cc` (`ShouldIncludeDataSource`: `return false` first for a source with a filter) | **Not a call into `//koan`** (content-internal; `//koan` can't depend on it). `koan::MaybeServeShellFromFolder()` (`src/browser/koan_shell_source.cc`) serves the shell from a folder through `WebUIDataSource::SetRequestFilter()`, which runs in the browser; in-process resource loading (`kWebUIInProcessResourceLoading`, `kWebUIInProcessResourceLoadingV2`) serves trusted WebUI files from the renderer's resource bundle and never asks the filter, so the dev switch silently served the built-in shell. Chromium's `--load-webui-from-disk` avoids it by turning in-process loading off. Side effect: every upstream source that sets a request filter (a few in `chrome/browser/ui/webui`) is now served by the browser too, as before in-process loading existed. Re-check on rebase: `ShouldIncludeDataSource()` still decides per source, the filter callback member keeps its name, and whether upstream made in-process loading honour filters (then drop both files). Test: run with `--koan-shell-source=<shell/out>`, change a string in `shell/out`, reload the shell: the change shows ([finding](../.agents/notes/findings/shell-dev-loop-2026-12-05.md)) |
| Open tabs match without `@tabs` (clean M159 base) | `chrome/browser/ui/omnibox/omnibox_controller.cc` (`OmniboxController` ctor: `autocomplete_controller_config.unscoped_open_tab_suggestions = true`, one line) | **Not a call into `//koan`**: one config field. `OmniboxController` builds its `AutocompleteControllerConfig` itself with no delegate or pref, and only ChromeOS's launcher sets the field upstream. With `kWebUISearchboxWithoutModelController` on (`koan_feature_overrides.cc`) the URL bar's suggestions come from `koan_searchbox_handler.cc`'s own controller, which sets the same field, so this patch only reaches the edit model's controller (paste-and-go, classification, the feature turned off): check at a rebase whether anything Koan shows still runs through it, and drop the patch if not. Re-check: the field still exists in `autocomplete_controller_config.h` and still gates `OpenTabProvider` outside `@tabs`. Test: with a tab open on a site, type part of its title in the URL bar: a "Switch to tab" row shows ([url-bar](../.agents/notes/features/url-bar.md), [research](../.agents/notes/research/omnibox.md)) |
| Site permission prompts as bubbles, Ctrl+L, and Ctrl+K/Ctrl+E (clean M159 base) | `chrome/browser/ui/webui_browser/webui_stub_location_bar.cc` (`FocusLocation` and `FocusSearch`: `window_->SetFocusToLocationBar(...)`, upstream's `FocusSearch` is `NOTIMPLEMENTED()`; `IsDrawn`: `return false`) | Webium's stub location bar still says it is drawn while nothing renders its permission chips (`WebUIPermissionDashboard` pushes state through `LocationBar::OnChanged()`, a no-op in the stub), so `permission_prompt_factory.cc` (`IsLocationBarDisplayed`, `ShouldUseChip`) would pick `PermissionPromptChip` and the request would wait unseen. Koan's `false` makes it pick `PermissionPromptBubble`, which `bubble_anchor_util_views.cc` (`GetPageInfoAnchorConfiguration`, no BrowserView: `GetLocationBar()->GetChipAnchor()`) anchors to the shell's `kLocationIconElementId`. Re-check every `LocationBar::IsDrawn()` caller (`git grep -n 'IsDrawn()' chrome/browser/ui/views/permissions chrome/browser/ui/views/bubble_anchor_util_views.cc`): quiet requests that must be dropped when they can't show quietly are dropped (`IsFullScreenMode`). If upstream renders the chips in Webium, drop the line and draw them in the shell's URL pill. Test: the local permission page in `.agents/notes/features/media-notifications.md`: notifications, geolocation, camera, clipboard and multiple downloads each show a bubble under the site-info button (AT-SPI) |
| Closing a window with downloads asks first (clean M159 base) | `chrome/browser/ui/webui_browser/webui_browser_window.cc` (`ConfirmBrowserCloseWithPendingDownloads`, 1 statement: `koan::ConfirmCloseWithDownloads(browser_, GetNativeWindow(), download_count, dialog_type, std::move(callback))`) + `webui_browser/BUILD.gn` (`//koan/browser:downloads`, also the shell's download list) | Webium's `ConfirmBrowserCloseWithPendingDownloads` is still a `NOTIMPLEMENTED()` stub that never runs its callback (so the window can't close while a download runs); if upstream fills it in, drop Koan's line. Koan calls Views' `DownloadInProgressDialogView::Show(parent, count, type, callback)`: check its signature. After "Exit" Koan posts `UnloadController::OnWindowClosing()` if the window's tab strip is empty and its delete isn't scheduled: Webium's `OnWindowCloseRequested()` doesn't re-arm `MakeCloseSynchronous` once a close is allowed, so the close from `Browser::TabStripEmpty()` never calls `OnWindowClosing()` again (BrowserView's `OnWindowCloseRequested()` does), and `UnloadController::ClearUnloadState()` posts no `ProcessPendingTabs()` while the dialog's answer holds its weak pointers (`weak_factory_.HasWeakPtrs()`). If either changes upstream, drop the nudge. The shell's list relies on `DownloadBubbleUpdateService` (`GetAllModelsToDisplay`, `GetProgressInfo`, `IsInitialized`), `DownloadBubbleRowViewInfo` (`quick_actions`, `primary_button_command`, `has_subpage`, `main_button_enabled`, `has_progress_bar`, `is_progress_bar_looping`) and `DownloadCommands`, all non-Views. Test: start a slow download, close the window: "Download is in progress" asks; Continue keeps it, Exit (from the close button or Ctrl+Q) quits within ~2 s; the sidebar's download button rings, its list pauses, cancels and retries ([library](../.agents/notes/features/library.md)) |
| Pinned tabs and tiles: one list per profile, entry id in the session, close resets, tile menu items (clean M159 base) | `chrome/browser/chrome_browser_main.cc` (`PreMainMessageLoopRunImpl`, after `OfflinePageInfoHandler::Register()`: `koan::StartPinnedTabs()`), `chrome/browser/profiles/pref_service_builder_utils.cc` (`RegisterProfilePrefs`, before Koan's defaults: `koan::RegisterPinnedTabPrefs(pref_registry)`; + `profiles/BUILD.gn` `profile_util_impl`), `chrome/browser/ui/browser_commands.cc` (`chrome::CloseTab`, after the active-tab check: `if (koan::HandleCloseTabCommand(browser)) return;`), `chrome/browser/ui/tabs/tab_strip_api/tab_strip_model_impl/tab_context_menu_adapter_impl.cc` (`koan::AdjustTabMenu(*menu_model, handle.Get())`; `IsContextMenuCommandEnabled` and `ExecuteContextMenuCommand` ask `koan::IsTabMenuCommandEnabled` / `koan::ExecuteTabMenuCommand` first), `chrome/browser/BUILD.gn` (`core`) and `chrome/browser/ui/BUILD.gn` (`browser_commands_impl`): `//koan/browser:pinned_tabs_hooks` (header only; the definitions link through `webui_browser/BUILD.gn`'s `//koan/browser:pinned_tabs`) | The entry id is a `sessions::ExtendedInfoHandler` (`koan_pinned_id`) on every navigation entry: registration must still come after `ContentSerializedNavigationDriver::SetInstance()` and before any session restore; `ContentSerializedNavigationBuilder` must still write and read `extended_info_map` for each entry (session file, rebuild in `BuildCommandsForTab`, tab restore), `SessionServiceBase::UpdateTabNavigation()` must stay public, and `NavigationEntryImpl::Clone()` must still copy user data (`CloneDataFrom`). Keeping windows in line relies on: `GlobalBrowserCollection` existing from `BrowserProcessImpl`'s constructor; `TabStripModel::closing_all()` set for every window close and quit (otherwise a window closing would remove its pins from the profile); `TabRemovedReason::kDeleted` only for real closes; `SessionRestore::IsRestoring()` and `RegisterOnSessionRestoredCallback()`; `chrome::AddRestoredTab(..., select=false, pin=true, from_session_restore=true)` leaving the tab unloaded until selected; `TabUIHelper::SetPendingNavigationState()` giving it the history favicon. `chrome::CloseTab` must still be the one path for Ctrl+W / Cmd+W, the app menu and `IDC_CLOSE_TAB` (the tab context menu's Close and `chrome.tabs.remove` still close a pinned tab for real, which removes the pin from every window). `TabStripModelAdapterImpl::MoveTab` must still pin or unpin a tab moved into or out of the pinned collection (the shell's drag relies on it). Test: pin a tab and make another a tile, open a second window: both there unloaded and greyed; browse away in one, Ctrl+W: it goes back to its page, unloads, the previous tab is selected; restart and kill -9: same pins, tiles and order in every window ([pinned-tabs](../.agents/notes/features/pinned-tabs.md)) |
| Agent scope: chrome.debugger only on tabs the extension opened or the user lent, the user's stop, agent tabs left out of session restore (clean M159 base) | `chrome/browser/extensions/api/debugger/debugger_api.cc` (`DebuggerAttachFunction::Run`, after the already-attached check: `koan::MayExtensionDebug()` refuses with its message; `ExtensionDevToolsClientHost::Attach`, after `AttachClient`: holds `koan::OnExtensionDebuggerAttached()`'s runner as `koan_stop_`, whose stop is `WarningUiDestroyed`), `chrome/browser/extensions/open_tab_helper.cc` (`OpenTabHelper::OpenTab`, once `new_contents` exists: `koan::OnExtensionOpenedTab()`), `chrome/browser/extensions/api/tabs/windows_api.cc` (`WindowsCreateFunction::OnBrowserWindowCreated`, after each URL's `Navigate()`: `koan::OnExtensionOpenedTab()`), `chrome/browser/sessions/session_restore.cc` (`ProcessSessionWindows`, after `PruneWindows()`: `koan::DropAgentTabs(*windows)`), and the `BUILD.gn` of `extensions/api/debugger`, `extensions` and `sessions`: `//koan/browser:agent_scope_hooks` (header only; the definitions link through `//koan/browser:menus` and `:shell_events`) | Why patches: Chromium has no hook that decides which tabs an extension may debug (`ExtensionMayAttachToWebContents` is file-local), nothing records which extension opened a tab, and session restore has no filter. Assumes: `DebuggerAttachFunction::Run()` is the only door for an untrusted extension client (its sessions stay `TargetHandler::AccessMode::kAutoAttachOnly`, so `Target.attachToTarget` can't reach other tabs); `WarningUiDestroyed()` still sends `onDetach` with `canceled_by_user` and deletes the client (OpenCode Browse releases the tab on that reason and re-attaches on `target_closed`); `chrome.tabs.create` still goes through `OpenTabHelper::OpenTab` and `chrome.windows.create` through `Navigate()` in `OnBrowserWindowCreated`; `SessionWindow::selected_tab_index` indexes `tabs` and `RestoreTabGroupMetadata` still `at()`s every group in `tab_groups` (DropAgentTabs drops emptied groups and windows); the `koan_agent_tab` extended info is written per entry (`ContentSerializedNavigationBuilder`, `UpdateTabNavigation`) and read back into `SerializedNavigationEntry::extended_info_map()` without a handler. Test (OpenCode Browse, `--load-extension`): `browse navigate` works; `chrome.debugger.attach` from its worker on a user's tab is refused; the URL bar's "Let agent use this tab" lends it (`browse tabs` lists it `lent`); "Stop agent in this tab" / "Stop all agents": `browse` says the tab is gone (canceled by the user) and attaching again is refused; a link the agent opens in a new tab is the agent's; quit and `kill -9` with agent tabs (and an agent window) open: none come back, the user's tabs and groups do ([agents](../.agents/notes/features/agents.md)) |
| Discarding a Webium tab (clean M159 base) | `components/performance_manager/performance_manager_tab_helper.cc` (`AboutToBeDiscarded`, ~12 lines) | **Not a call into `//koan`** (a component). Every Webium tab is a Surface Embed child whose PM page node has the shell's frame as embedder, and `PageNodeImpl::OnAboutToBeDiscarded()` `DCHECK`s there is none, so any discard (Koan's pinned-tab close, `chrome.tabs.discard`, Memory Saver) crashed a DCHECK build. The patch unhooks the embedder for the discard and hooks it back when the page node stays (`kWebContentsDiscard`, discard in place). Drop it when upstream lets Surface Embed children be discarded; recheck when `OnAboutToBeDiscarded` or Surface Embed's PM wiring changes. The shell drops a discarded tab's webview and makes a new one when the tab is shown (`content_region.ts`, core event "koan-tab-pages"), because Surface Embed shows a sad face after the tab reloads |
| Backport: no viewport intersection for an orphaned Surface Embed child (clean M159 base) | `components/performance_manager/performance_manager_tab_helper.cc` (`OnFrameVisibilityChanged`, 8 lines) | Not a call into `//koan`: upstream commit `c12550916750` (main #1746010, crbug 584370933) copied unchanged. Without it, a crashed shell renderer crashes the browser when its tabs detach (`mojo::ReportBadMessage` outside a Mojo message). Drop the patch once `CHROMIUM_VERSION` contains that commit; M159 does not |
| Profile pref defaults: Safe Browsing off, no password or autofill saving, Brave Search, no new tab page (clean M159 base) | `chrome/browser/profiles/pref_service_builder_utils.cc` (end of `RegisterProfilePrefs`, after both `RegisterProfilePrefsForServices` calls: `koan::SetPrivacyPrefDefaults(pref_registry)`) + `chrome/browser/profiles/BUILD.gn` (`//koan/browser:privacy_defaults` in `profile_util_impl`) | No extension point sets a profile pref's default (only policy or `initial_preferences`, which write values, and only for some profiles). Called after the keyed services register theirs, because `default_search_provider_data.template_url_data` is registered by `TemplateURLServiceFactory` (`DefaultSearchManager::RegisterProfilePrefs`), not by `chrome::RegisterProfilePrefs()`; `SetDefaultPrefValue` CHECKs an unregistered pref. Assumes: `prefs::kSafeBrowsingEnabled`, `password_manager::prefs::kCredentialsEnableService`, `autofill::prefs::kAutofillProfileEnabled`, `kAutofillCreditCardEnabled`, `prefs::kNewTabPageLocationOverride` and `DefaultSearchManager::kDefaultSearchProviderDataPrefName` are still registered by then; `DefaultSearchManager::LoadDefaultSearchEngineFromPrefs` still reads the pref with `GetDict` (so a default counts, as `FROM_USER`); `TemplateURLPrepopulateData::brave` still exists (id 109); `HandleNewTabPageLocationOverride` (`chrome_content_browser_client.cc`) still rewrites chrome://newtab for a non-Incognito profile from that pref; single-field autocomplete still follows `IsAutofillProfileEnabled()`; Safe Browsing's list updates still stop when no profile has `safebrowsing.enabled`. GN arg `choice_screen_in_chrome = false` (`build/koan*.gn`) keeps Chromium's EEA search engine choice screen from asking again. Test: fresh profile, chrome://settings/security "No protection", password, address and payment saving off; chrome://settings/search shows Brave; a fresh-profile net log has no `safebrowsing.googleapis.com`, typing sends `search.brave.com/api/suggest` only, Enter loads `search.brave.com/search`, chrome://newtab's document is `about:blank` and nothing goes to `www.google.com` ([decisions](../.agents/notes/decisions/2026-12-05-safe-browsing-passwords-off.md), [owner](../.agents/notes/decisions/2026-12-06-owner-answers-shell-base.md), [finding](../.agents/notes/findings/base-network-traffic-2026-12-06.md)) |
| Picked from ungoogled-chromium: `extensions-manifestv2`, unchanged (clean M159 base) | `chrome/browser/extensions/api/developer_private/extension_info_generator.cc`, `chrome/browser/ui/webui/extensions/extensions_ui.cc`, `extensions/browser/manifest_v2_handler.cc`, `extensions/common/extension.cc` | **Not a call into `//koan`: picked unchanged.** Source: ungoogled-chromium `patches/core/ungoogled-chromium/extensions-manifestv2.patch` at `66abce4538136ae66fed6fee6beafbc9df9952e0` (draft PR [#4083](https://github.com/ungoogled-software/ungoogled-chromium/pull/4083), "Update to Chromium 159.0.8154.58"), BSD-3-Clause. Why: Manifest V2 extensions (uBlock Origin) install and run; upstream's `ShouldDisableLegacyExtensions()` returns true with no flag or policy left. The patch makes it false, drops the "MV2 is deprecated" warning for unpacked extensions and the MV2 notices in chrome://extensions. On a break, take ungoogled's refreshed copy for the new milestone, split per file, don't edit it. Assumes `ShouldDisableLegacyExtensions()` is still the one MV2 gate. Test: load uBlock Origin's MV2 release unpacked; it is enabled, with no deprecation warning, and blocks an ad request ([owner](../.agents/notes/decisions/2026-12-06-owner-answers-shell-base.md), [research](../.agents/notes/research/base-picked-patches.md)) |
| Picked from ungoogled-chromium: `disable-gaia`, unchanged (clean M159 base) | `google_apis/gaia/gaia_auth_fetcher.cc` (`GaiaAuthFetcher::CreateAndStartGaiaFetch` emptied) | **Not a call into `//koan`: picked unchanged.** Source: ungoogled-chromium `patches/core/ungoogled-chromium/disable-gaia.patch` at `66abce4538136ae66fed6fee6beafbc9df9952e0` (draft PR [#4083](https://github.com/ungoogled-software/ungoogled-chromium/pull/4083)), BSD-3-Clause. Why: `accounts.google.com/ListAccounts` went out at every start even with `signin.allowed=false` (measured); no config stops it. Costs Google sign-in (owner: remove it). On a break, take ungoogled's refreshed copy. Assumes every Gaia request still starts in `CreateAndStartGaiaFetch` and a fetch that never completes is harmless to its callers (no crash in chrome://settings/people or the profile menu). Test: fresh-profile net log has no `accounts.google.com`; chrome://settings/people and the profile button open ([owner](../.agents/notes/decisions/2026-12-06-owner-answers-shell-base.md), [finding](../.agents/notes/findings/base-network-traffic-2026-12-06.md)) |
| Koan's feature defaults (clean M159 base) | `chrome/browser/chrome_browser_field_trials.cc` (`ChromeBrowserFieldTrials::RegisterFeatureOverrides`, after `feature_overrides` is made: `koan::RegisterFeatureOverrides(feature_overrides)`) | No upstream extension point sets a product's feature defaults (field trial testing config is off: `disable_fieldtrial_testing_config`). `koan_feature_overrides.cc` turns on Webium (`kWebium`, `kSurfaceEmbed`, `kExtensionsMenuAccessControl`) and `kWebUISearchboxWithoutModelController`, and turns off the background Google requests and components the rows around this one list. Assumes `RegisterFeatureOverrides()` still runs before the `FeatureList` is final, and that `variations::FeatureOverrides` still yields to the command line (`--enable-features`/`--disable-features` win) and to field trials. Test: a fresh profile opens the Webium window (the shell, not Chrome's Views window); chrome://version's command line has no `--enable-features=Webium` |
| Components Koan doesn't download (clean M159 base) | `chrome/browser/browser_process_impl.cc` (`component_updater()`: right after `ComponentUpdateServiceFactory`, `component_updater_ = koan::FilterComponentUpdates(std::move(component_updater_))`) + `chrome/browser/BUILD.gn` (`//koan/browser:component_filter` in `core`) | No feature, pref or switch stops the On Device Models Manifest, Actor Safety Lists, Amount Extraction, Zxcvbn or WASM TTS registering (each `Register*` call is unconditional; the manifest registers from `OptimizationGuideGlobalState` with an immediate foreground check); the `ComponentUpdatesEnabled` policy is all or nothing (Widevine too). The wrapper refuses `RegisterComponent` for those CRX ids (`koan_component_filter.cc`) and forwards everything else. Assumes every registration goes through `g_browser_process->component_updater()` and `ComponentUpdateService`'s virtuals are what the wrapper overrides (a new pure virtual fails to compile, loudly). The others (Optimization Hints, geolocation permission predictions, OnDeviceHeadSuggest) are feature overrides in `koan_feature_overrides.cc`. Test: fresh profile, chrome://components lists none of the cut ones after the first update cycle; the net log has no `edgedl` download for their ids ([owner](../.agents/notes/decisions/2026-12-06-owner-answers-shell-base.md), [finding](../.agents/notes/findings/base-network-traffic-2026-12-06.md)) |
| uBlock Origin in every profile (clean M159 base) | `chrome/browser/chrome_browser_main.cc` (`PreMainMessageLoopRunImpl`, right after `koan::StartPinnedTabs()`: `koan::ublock::Start()`), `chrome/browser/profiles/pref_service_builder_utils.cc` (`RegisterProfilePrefs`, after `koan::RegisterPinnedTabPrefs`: `koan::ublock::RegisterProfilePrefs(pref_registry)`), `chrome/browser/BUILD.gn` (`core`) and `chrome/browser/profiles/BUILD.gn` (`profile_util_impl`): `//koan/browser/ublock:hooks` (header only; the definitions link through `webui_browser/BUILD.gn`'s `//koan/browser/ublock`) | No upstream path installs a non-store, non-external extension once per profile: `preinstalled_extensions::Provider` has a `NullLoader` since the default apps went, external JSON providers need a signed CRX (no private key for Koan's ID) and remove orphans, component extensions need Helium's ~15 hunks ([ublock](../.agents/notes/features/ublock.md), "New base"). Assumes: `ProfileManager` exists at the hook and `GetLoadedProfiles()` plus `ProfileManagerObserver::OnProfileAdded()` cover every profile; `ExtensionSystem::ready()` still signals at the end of `ExtensionService::Init()`, after installed extensions are in the registry; `CrxInstaller::InstallUnpackedCrx()` / `UpdateExtensionFromUnpackedCrx()` still take an ID and public key, install as `kInternal` with `set_allow_silent_install`, and an update keeps disable reasons; a `kInternal` extension without an update URL is still no external or store extension (no sideload prompt, no orphan removal, no content verification); Safety Hub's off-store warning still yields to `kPrefAcknowledgeSafetyCheckWarningReason` (`developer_private_api.h`) at level `OFFSTORE` and below. Test: `koan_ublock_unittests`; fresh profile: chrome://extensions lists uBlock Origin on with no Safety Check panel and no MV2 notice, an ad script fetched from a page is redirected to uBO's no-op; turn it off, restart: off; remove it (`uninstallSelf`), restart: not back |
| No update check to Google for the built-in uBlock Origin (clean M159 base) | `chrome/browser/extensions/updater/extension_updater.cc` (`EraseUnupdatableIds`, after the blocked check: `if (id == koan::kUBlockOriginId) return true;`) + `chrome/browser/extensions/BUILD.gn` (`extensions`: `//koan/browser/ublock:ids`, a header-only constant) | **Not a call into `//koan`: one comparison with Koan's ID.** The bundled zip's manifest has no `update_url`, so `GetEffectiveUpdateURL()` is empty and `CanUseUpdateService()` sends Koan's ID to the Web Store's update service (`update.googleapis.com/service/update2/json`, with OS, CPU flags, RAM and versions) at every start and about every 5 h; Google answers `error-unknownApplication` (measured on the Linux build, 2026-12-10). No config stops it for one extension: a manifest `update_url` must be a valid URL (an empty one is a manifest error) and still gets fetched, and policy `ExtensionSettings` marks it managed. uBlock Origin updates only with a Koan release (`koan_ublock.cc`). Assumes `EraseUnupdatableIds()` still filters both full and single checks (chrome://extensions' Update button) before either update stack sees the ID. Test: profile with uBlock installed, start twice with `--log-net-log` and `--net-log-capture-mode=Everything` `--disable-quic`: no `update.googleapis.com` request carries `koancjiblbkecmacjenahiifpijdapjl` (`scripts/e2e/ublock_no_update_check.py`) |
| uBlock's zip in the Mac framework only (clean M159 base; unbuilt on Mac when added) | `chrome/BUILD.gn` (`chrome_framework`'s `bundle_deps`, one line: `//koan/third_party/ublock:ublock_bundle_data`) | **Not a call into `//koan`: one dep.** A `bundle_data` reached through a linked target is collected by every bundle that links it: as a dep of `//koan/browser/ublock` it landed in `Koan.app/Contents/Resources` and the four helper apps too, ~6 MB each ([decision](../.agents/notes/decisions/2026-12-06-ublock-mac-framework-only.md)). Assumes `chrome_framework` is still a `mac_framework_bundle` whose `bundle_deps` go only into the framework, and `koan_ublock.cc` still reads `Resources/koan_ublock` from the framework bundle. Test: Mac `gn gen`, then in `toolchain.ninja` `koan_ublock/` appears only under `Koan Framework.framework/.../Resources`; on a Mac build, the framework has it and `Koan.app` and the helpers don't; a fresh profile installs uBlock |
| URL bar learns which commands get used (clean M159 base) | `chrome/browser/profiles/pref_service_builder_utils.cc` (`RegisterProfilePrefs`, after `koan::ublock::RegisterProfilePrefs`: `koan::RegisterCommandRankingPrefs(pref_registry)`), `chrome/browser/profiles/BUILD.gn` (`profile_util_impl`): `//koan/browser:command_ranking_hooks` (header only; the definition links through `webui_browser/BUILD.gn`'s `//koan/browser:shell_events`) | A Koan profile pref (`koan.urlbar.command_ranking`) needs registering with the profile's registry, and Koan has no other profile pref hook; one line in the existing Koan block ([url-bar](../.agents/notes/features/url-bar.md), "Command ranking"). Assumes: `RegisterProfilePrefs` still registers every regular profile's prefs and off-the-record profiles still get an overlay that reads them. Test: `koan_command_ranking_unittests`; use a command from the URL bar, restart: it shows above the results for a short query |
| Background Google requests off (no patch, clean M159 base) | `koan_feature_overrides.cc`: `network_time::kNetworkTimeServiceQuerying`, `omnibox::kAimEnabled`, `ntp_features::kNtpOneGoogleBar` | Each feature still gates its request: network time (`clients2.google.com/time`), AI Mode eligibility (`www.google.com/async/folae`, sent at start and on every Google cookie change, so `kAimServerRequestOnStartupEnabled` alone is not enough), the new tab page's OneGoogleBar (`www.google.com/async/newtab_ogb` and the remote script that logs to `play.google.com`). `kNtpLogo` does not stop the doodle fetch (`ntp-logo` calls `getDoodle()` even when hidden), so it is not set. Components (owner, 2026-12-06): `optimization_guide::features::kOptimizationHints` still gates `RegisterOptimizationHintsComponent` (and the whole optimization guide service), `permissions::features::kPermissionOnDeviceGeolocationPredictions` / `kPermissionOnDeviceNotificationPredictions` still gate the prediction model components (`PredictionModelHandlerProvider`), and OnDeviceHeadSuggest still registers only if `omnibox::kOnDeviceHeadProviderIncognito` or `kOnDeviceHeadProviderNonIncognito` is on. Test: the fresh-profile net log in the [finding](../.agents/notes/findings/base-network-traffic-2026-12-06.md) shows none of those hosts, and chrome://components none of those components |
| Import from Chromium-based browsers: bookmarks and history in Chrome's import dialog (clean M159 base) | `chrome/browser/importer/importer_list.cc` (`DetectSourceProfilesWorker`, after the platform's Firefox/Safari detection and before the bookmarks file: `koan::importer::AddChromiumSources(profiles)`), `chrome/browser/importer/external_process_importer_host.cc` (`LaunchImportIfReady`, after the readiness checks and before the bridge and utility process client are made: `if (koan::importer::MaybeStartChromiumImport(source_profile_, items_, profile_, writer_.get(), weak_ptr_factory_.GetWeakPtr())) return;`), `chrome/browser/importer/BUILD.gn` (`impl` deps: `//koan/browser/importer`) | M159 has no Chromium-profile importer on any platform, and the utility process can't take one without new `ImporterType` values, IPC traits and `importer_creator.cc` (more patches); `ImporterList` has no extension point for sources. Koan's sources carry `user_data_importer::TYPE_UNKNOWN` with a `source_path` (`IsChromiumSource()`): re-check no upstream source is ever listed with `TYPE_UNKNOWN` and a path, and that `LogImporterUseToMetrics` still takes `TYPE_UNKNOWN`. Assumes: the worker still builds one `std::vector<SourceProfile>` on a MAY_BLOCK thread pool task and the dialog (`ImportDataHandler`) still lists sources and offers items only from it (`services_supported`: Koan's offer FAVORITES and HISTORY only, so no passwords checkbox); `LaunchImportIfReady` still runs once, after the bookmark model and TemplateURLService are loaded, and `Cancel()` before it starts still ends and deletes the host (the weak pointer then drops the write); `NotifyImportStarted/ItemStarted/ItemEnded/Ended` stay public and the dialog still counts an import as succeeded on `ImportItemEnded`; `InProcessImporterBridge` still converts `ImporterURLRow`s to `history::URLRow`s and `ProfileWriter::AddBookmarks` still fills an empty bookmarks bar with `in_toolbar` entries (skipping the first path element) and puts the rest in a uniquely named folder. Test: `koan_chromium_import_unittests`; scratch `HOME` with a Koan-made profile copied under `.config/google-chrome` (bookmarks in folders, a few visits) and the source browser running: chrome://settings/importData lists Google Chrome first with Browsing history and Bookmarks only; Import: folders in the sidebar's bookmarks panel, visits with their original times in chrome://history and in URL bar suggestions; import again: no new bookmarks ([importer](../.agents/notes/features/importer.md)) |
| macOS keychain item | `components/os_crypt/common/keychain_password_mac.mm` | `kDefaultServiceName`/`kDefaultAccountName` still name the Safe Storage item, and nothing else hard-codes "Chromium Safe Storage" on macOS. Never rename it once profiles exist |
| Linux keyring item (#503) | `components/os_crypt/async/browser/freedesktop_secret_key_provider.h` (the non-Chrome-branded `kKWalletFolder`/`kKeyName`/`kAppName` become references to `koan::kLinuxKWalletFolder`/`kLinuxSecretKeyName`/`kLinuxSecretAppName`, `src/common/koan_branding.h`), + its `BUILD.gn` (`freedesktop_secret_key_provider` deps `//koan/common:branding`) | `FreedesktopSecretKeyProvider` is still the only code on Linux that names the key: it searches the Secret Service for `application` = `kAppName`, labels the item it creates `kKeyName`, and keeps the KWallet entry `kKeyName` in `kKWalletFolder` (the `v11` key); `SecretPortalKeyProvider` (`v12`) is keyed by the portal's app id and only decrypts while `kSecretPortalKeyProviderUseForEncryption` is off; `PosixKeyProvider` (`v10`) has a fixed key; `components/os_crypt/sync` (the old libsecret/KWallet backends) is gone since 158. Re-check with `git grep -n 'Safe Storage\|Chromium Keys\|kAppName' -- components/os_crypt chrome/browser/browser_process_impl.cc` that no new provider or path names the key another way. A rename or move of the three constants makes the patch fail to apply (`scripts/ci/check_patches.sh`); `scripts/tests/test_linux_safe_storage_patch.py` (CI) pins what the patch swaps and Koan's values; `KoanLinuxSafeStorageTest` (`koan_unittests`, Linux; the Linux build's C++ tests) checks the compiled provider's constants through upstream's `FreedesktopSecretKeyProviderCompatTest` friend. Never rename them once profiles exist |
| Cookies survive a locked keyring (#610) | `components/os_crypt/async/browser/freedesktop_secret_key_provider.cc` (`FinalizeFailure`: `kTemporarilyUnavailable` instead of `kPermanentlyUnavailable`), `net/extras/sqlite/cookie_crypto_delegate.h` (a virtual `DecryptStringWithKeyStatus()`, its default in `sqlite_persistent_cookie_store.cc`), `services/network/network_context.cc` (`CookieOSCryptAsyncDelegate` overrides it with the Encryptor's `DecryptFlags::temporarily_unavailable`), `net/extras/sqlite/sqlite_persistent_cookie_store.cc` (`MakeCookiesFromSQLStatement`: a row whose key is temporarily unavailable is skipped without `ok = false`, so its eTLD group isn't deleted; `DoCommit`'s add is `INSERT OR REPLACE`) | No extension point: the cookie store's only view of the key is `CookieCryptoDelegate`, which returns a bool, and the provider's error kind is private. Assumes: the freedesktop provider still reports every failure (a cancelled unlock prompt is `kUnlockFailed`) through `FinalizeFailure` alone, as `SecretPortalKeyProvider` reports all of its own as temporary; `OSCryptAsync::HandleKey` keeps a temporarily unavailable provider in the key ring as `std::nullopt` (so encryption falls back to `v10`) and the Encryptor mojom keeps the `Key?`; `Encryptor::DecryptData` sets `temporarily_unavailable` only for a matching tag with no key; `LoadCookiesForDomains` still deletes the whole group on `ok == false`; the cookies table's unique index is still the key `DoCommit`'s delete uses, so `OR REPLACE` only replaces a row CookieMonster doesn't know. Re-check `git grep -n 'DecryptString' -- net/extras/sqlite services/network` for a new decrypt path (the v14 migration's already keeps undecryptable rows). Guards: `scripts/tests/test_keyring_cookie_patches.py` (CI) pins the four patches; `KoanCookieStoreKeyringTest` (`koan_unittests`, the Linux build's C++ tests) runs the patched store with a locked, unlocked and lost key; `scripts/e2e/run.sh keyring_cookies` (Linux) locks a throwaway GNOME Keyring on a private D-Bus and checks the row stays and the cookie comes back, and that cookies set while it is locked (a new one, and an old one with a new value) are sent, stored `v10` with one row each, and kept; `keyring_cookies_clear` pins the known limit (a clear while locked doesn't reach the kept row) |
| Remote debugging on the default profile | `chrome/browser/devtools/remote_debugging_server.cc` (`g_enable_default_user_data_dir_check_for_chromium_branding_for_testing`, `IsRemoteDebuggingAllowed`, `GetInstance`; no `//koan` dep) | upstream refuses `--remote-debugging-port` / `--remote-debugging-pipe` when `DIR_USER_DATA` is the default directory, but only under `GOOGLE_CHROME_BRANDING`; the patch makes the non-branded check default to on, so Koan refuses them on `~/Library/Application Support/Koan`. Re-check: the variable still exists and is read by `IsRemoteDebuggingAllowed`, both switches still go through it (`GetInstance`), and `chrome::IsUsingDefaultDataDirectory()` still compares against `GetDefaultUserDataDirectory()`; if upstream renames the knob or makes the check unconditional, drop the patch. Behaviour test: `scripts/mac/remote_debugging.sh` |

Then look for new upstream pinned checks: Zen's pinned tabs (pinned to their
Space) aren't Chromium's pinned tabs, so every `IsPinned()` / `IsTabPinned()`
upstream adds is a place that may close, move or freeze them. Compare the
call sites with the previous revision's and decide for each new one whether
it needs `koan::IsPinnedForUser()` (closing or moving tabs) or not (layout,
Chromium's own pinned container):

```sh
cd chromium/src
for rev in <previous-revision> HEAD; do
  git grep -nE 'IsTabPinned\(|->IsPinned\(\)' $rev -- chrome/browser/ui \
    chrome/browser/performance_manager components/performance_manager |
    sed -E "s/^[^:]+:([^:]+):[0-9]+:/\1:/" | sort > /tmp/pinned-$rev.txt
done
diff /tmp/pinned-<previous-revision>.txt /tmp/pinned-HEAD.txt
```

Upstream unit and browser tests that expect Chromium's defaults fail with
Koan's (they aren't run today): `background_tab_loading_policy_unittest.cc`,
the session-restore browser tests and `tab_restore_browsertest.cc` (restored
tabs now load on demand), and the `freezing_policy` tests that enumerate
`CannotFreezeReason`s or expect infinite-tabs freezing of pinned tabs.

Then run Koan's unit tests (`scripts/test_unit.sh`) and, for the session and
Spaces hooks, the browser tests (`scripts/test_browser.sh`): they fail where a
new Chromium changed an API Koan's logic reads. Then the smoke tests (all
off-screen, see `.agents/notes/architecture/build.md`):

```sh
scripts/shot_ui.sh /tmp/k.png -- https://example.com            # look
PREFS='{"koan":{"compact_mode":{"enabled":true}}}' \
  scripts/shot_ui.sh /tmp/c.png -- https://example.com           # compact
```

and the interactive ones (`ui_session.sh` + `ui_input.mjs`, `run_profile.sh` +
`cdp_click.mjs`) for workspaces, Glance and session restore.
