// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import './bookmarks/bookmark_editor.js';
import './bookmarks/bookmarks_panel.js';
import './downloads/downloads_button.js';
import './content_region.js';
import './extensions_bar.js';
import './icons.html.js';
import './motion.css.js';
import './remote/remote_dot.js';
import './side_panel.js';
import '/strings.m.js';
import './tab_strip/tab_strip.js';
import './webview.js';
import './webui_browser_searchbox.js';
import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import 'chrome://resources/cr_elements/cr_icon_button/cr_icon_button.js';
import 'chrome://resources/cr_elements/cr_icon/cr_icon.js';

import {ColorChangeUpdater} from '//resources/cr_components/color_change_listener/colors_css_updater.js';
import {assert, assertNotReachedCase} from '//resources/js/assert.js';
// TODO(koan): shell events and commands move to Mojo with the core API
// (shell/AGENTS.md); today they ride WebUIMessageHandler.
// eslint-disable-next-line no-restricted-imports
import {addWebUiListener} from '//resources/js/cr.js';
import {loadTimeData} from '//resources/js/load_time_data.js';
import type {Tab as TabData} from '/tab_strip_api/tab_strip_api_data_model.mojom-webui.js';
import {TrackedElementManager} from 'chrome://resources/js/tracked_element/tracked_element_manager.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {getCss} from './app.css.js';
import {getHtml} from './app.html.js';
import type {BookmarkEditorElement} from './bookmarks/bookmark_editor.js';
import type {BookmarksPanelElement} from './bookmarks/bookmarks_panel.js';
import {bookmarksStore} from './bookmarks/bookmarks_store.js';
import {browserProxyFactory, FullscreenContext, SecurityIcon} from './browser.mojom-webui.js';
import type {ContentRegionElement} from './content_region.js';
import {NO_DOWNLOADS} from './downloads/downloads_button.js';
import type {Downloads} from './downloads/downloads_button.js';
import {placePopover} from './popover_place.js';
import type {ConnectDialogElement} from './remote/connect_dialog.js';
import {dotColor} from './remote/remote_dot.js';
import {DIRECT, remoteCore, setRemoteCoreForDevelopment} from './remote/remote_core.js';
import type {RemoteState, SshPrompt} from './remote/remote_core.js';
import type {SidePanelElement} from './side_panel.js';
import type {TabAdded, TabClosed, TabUpdated} from './tab_strip/events.js';
import type {Split} from './tab_strip/tab_tree.js';
import {TabStripElement} from './tab_strip/tab_strip.js';
import type {WebuiBrowserSearchboxElement} from './webui_browser_searchbox.js';

export interface WebuiBrowserAppElement {
  $: {
    address: WebuiBrowserSearchboxElement,
    appMenuButton: HTMLElement,
    bookmarkEditor: BookmarkEditorElement,
    bookmarksButton: HTMLElement,
    backButton: HTMLElement,
    forwardButton: HTMLElement,
    locationIconButton: HTMLElement,
    contentRegion: ContentRegionElement,
    sidePanel: SidePanelElement,
    main: HTMLElement,
    sidebar: HTMLElement,
    tabstrip: TabStripElement,
  };
}

export class WebuiBrowserAppElement extends CrLitElement {
  static get is() {
    return 'webui-browser-app';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      backButtonDisabled_: {state: true, type: Boolean},
      forwardButtonDisabled_: {state: true, type: Boolean},
      fullscreenMode_:
          {type: String, reflect: true, attribute: 'fullscreen-mode'},
      showingSidePanel_: {state: true, type: Boolean},
      // From the core ("koan-window-state"): the maximize button restores.
      maximized_: {state: true, type: Boolean},
      reloadOrStopIcon_: {state: true, type: String},
      showLocationIconButton_: {type: Boolean, reflect: true},
      locationIcon_: {state: true, type: String},
      tabStripInset_: {state: true, type: Number},
      // Compact mode: the sidebar hides and peeks over the page when the
      // pointer reaches the window's left edge. The core owns it ("koan-sidebar",
      // upstream's vertical tab strip collapse state: per window, restored
      // with the session, Ctrl+Shift+L).
      compact_: {type: Boolean, reflect: true, attribute: 'compact'},
      peek_: {type: Boolean, reflect: true, attribute: 'peek'},
      inactive_: {
        type: Boolean,
        reflect: true,
        attribute: 'inactive',
      },
      // The sidebar shows the bookmarks panel in place of the tabs. Shell
      // state: lost with the shell, like an open menu.
      bookmarksShown_: {type: Boolean, reflect: true, attribute: 'bookmarks'},
      bookmarksCreated_: {state: true, type: Boolean},
      // The active page is bookmarked: the URL bar's star is filled.
      starred_: {state: true, type: Boolean},
      // The active tab's zoom, from the core ("koan-zoom"): a chip in the URL
      // pill while it isn't the default; a click resets it.
      zoomPercent_: {state: true, type: Number},
      zoomChipHidden_: {state: true, type: Boolean},
      // "Copied" after Ctrl+Shift+C or the URL bar's Copy URL.
      copiedShown_: {state: true, type: Boolean},
      // An Incognito window: the profile button says so.
      incognito_: {type: Boolean, reflect: true, attribute: 'incognito'},
      // The window's downloads, from the core ("koan-downloads"): the
      // footer's downloads button and its list.
      downloads_: {state: true, type: Object},
      // The profile's SSH remote and ssh's prompts, from the core
      // ("koan-remote", "koan-ssh-prompts"; remote/remote_core.ts).
      remote_: {state: true, type: Object},
      sshPrompts_: {state: true, type: Array},
      // The state dot's colour while the profile is remote, for compact
      // mode's edge marker; no attribute while direct.
      remoteColor_: {type: String, reflect: true, attribute: 'remote'},
      // The SSH dialogs, built the first time they are needed.
      connectCreated_: {state: true, type: Boolean},
      promptsCreated_: {state: true, type: Boolean},
    };
  }

  private trackedElementManager_: TrackedElementManager;
  private longPressTimer_: number = 0;
  protected accessor backButtonDisabled_: boolean = true;
  protected accessor forwardButtonDisabled_: boolean = true;
  protected accessor fullscreenMode_: string = '';
  protected accessor reloadOrStopIcon_: string = 'icon-refresh';
  protected accessor showingSidePanel_: boolean = false;
  protected accessor maximized_: boolean = false;
  protected accessor showLocationIconButton_: boolean = false;
  protected accessor locationIcon_: string = 'no-encryption';
  protected accessor tabStripInset_: number =
      loadTimeData.valueExists('tabStripInset') ?
      loadTimeData.getInteger('tabStripInset') :
      0;
  protected accessor inactive_: boolean = false;
  protected accessor compact_: boolean =
      loadTimeData.valueExists('koanSidebarCollapsed') &&
      loadTimeData.getBoolean('koanSidebarCollapsed');
  protected accessor peek_: boolean = false;
  protected accessor bookmarksShown_: boolean = false;
  protected accessor bookmarksCreated_: boolean = false;
  protected accessor starred_: boolean = false;
  protected accessor zoomPercent_: number = 100;
  protected accessor zoomChipHidden_: boolean = true;
  protected accessor copiedShown_: boolean = false;
  protected accessor downloads_: Downloads = NO_DOWNLOADS;
  protected accessor incognito_: boolean =
      loadTimeData.valueExists('koanIncognito') &&
      loadTimeData.getBoolean('koanIncognito');
  protected accessor remote_: RemoteState = DIRECT;
  protected accessor sshPrompts_: SshPrompt[] = [];
  protected accessor remoteColor_: string|undefined = undefined;
  protected accessor connectCreated_: boolean = false;
  protected accessor promptsCreated_: boolean = false;
  private copiedTimer_: number = 0;
  // The profile menu was open when the press on its button began.
  private profileMenuWasOpen_: boolean = false;
  // A star click is waiting for the core; the star shows filled meanwhile.
  private starTimer_: number = 0;
  // Where focus goes when the bookmark editor closes.
  private editorFromStar_ = false;
  private peekTimer_: number = 0;
  // The active tab as last reported, so the pill can show its address again.
  private activeTab_: TabData|null = null;

  constructor() {
    super();
    ColorChangeUpdater.forDocument().start();

    this.trackedElementManager_ = TrackedElementManager.getInstance();

    const callbackRouter = browserProxyFactory.getInstance().callbackRouter;
    callbackRouter.showSidePanel.addListener(this.showSidePanel_.bind(this));
    callbackRouter.closeSidePanel.addListener(this.closeSidePanel_.bind(this));
    callbackRouter.onFullscreenModeChanged.addListener(
        this.onFullscreenModeChanged_.bind(this));
    callbackRouter.onPaintAsActiveChanged.addListener((active: boolean) => {
      this.inactive_ = !active;
    });
  }

  override async connectedCallback() {
    // Important. Properties are not reactive without calling
    // super.connectedCallback().
    super.connectedCallback();
    this.listenForNewTab_();
    this.trackedElementManager_.startTracking(
        this.$.address, 'kLocationBarElementId');
    this.trackedElementManager_.startTracking(
        this.$.appMenuButton, 'kToolbarAppMenuButtonElementId');
    // The profile button, or the Incognito chip in its place.
    this.trackedElementManager_.startTracking(
        this.shadowRoot.querySelector<HTMLElement>('#avatarButton')!,
        'kToolbarAvatarButtonElementId');
    this.trackedElementManager_.startTracking(
        this.$.backButton, 'kToolbarBackButtonElementId');
    this.trackedElementManager_.startTracking(
        this.$.forwardButton, 'kToolbarForwardButtonElementId');
    this.trackedElementManager_.startTracking(
        this.$.locationIconButton, 'kLocationIconElementId');
    this.trackedElementManager_.startTracking(
        this.$.contentRegion, 'kContentsContainerViewElementId');
    this.setUpLongPress_(this.$.backButton, /*isBack=*/ true);
    this.setUpLongPress_(this.$.forwardButton, /*isBack=*/ false);
    const {width} =
        await browserProxyFactory.getInstance().handler.getTabStripInset();
    this.tabStripInset_ = width;
  }

  // TabStripControllerDelegate:
  refreshLayout() {
    this.updateToolbarButtons_();
  }

  // Map from SecurityIcon values to the names of icons defined in
  // icons.html.ts.
  private securityIconToIconNameMap = new Map<SecurityIcon, string>([
    [SecurityIcon.HttpChromeRefresh, 'info'],
    [SecurityIcon.SecurePageInfoChromeRefresh, 'page-info'],
    [SecurityIcon.NoEncryption, 'no-encryption'],
    [
      SecurityIcon.NotSecureWarningChromeRefresh,
      'warning',
    ],
    [SecurityIcon.BusinessChromeRefresh, 'domain'],
    [SecurityIcon.DangerousChromeRefresh, 'dangerous-filled'],
    [SecurityIcon.ProductChromeRefresh, 'chrome-product'],
    [SecurityIcon.ExtensionChromeRefresh, 'chrome-extension'],
    [SecurityIcon.OfflinePin, 'OfflinePinIcon-custom'],
  ]);

  protected onAppMenuClick_(_: Event) {
    browserProxyFactory.getInstance().handler.openAppMenu();
  }

  // Bookmarks -------------------------------------------------------------

  protected onBookmarksClick_() {
    this.showBookmarks_(!this.bookmarksShown_);
  }

  // The panel slides in over the tab list's place; it is built the first
  // time it opens.
  private async showBookmarks_(show: boolean) {
    this.bookmarksShown_ = show;
    if (show) {
      this.bookmarksCreated_ = true;
      await this.updateComplete;
      this.bookmarksPanel_?.focusSearch();
    } else if (this.bookmarksPanel_?.matches(':focus-within')) {
      this.$.contentRegion.activeWebview?.setActive(true);
    }
  }

  // Ctrl+Shift+B (from the core): opens the panel, or closes it. In compact
  // mode the sidebar comes out with it and stays while the panel has focus.
  private onBookmarksKey_() {
    const show = !this.bookmarksShown_;
    if (this.sidebarAway_()) {
      clearTimeout(this.peekTimer_);
      this.peek_ = show;
    }
    this.showBookmarks_(show);
  }

  private get bookmarksPanel_(): BookmarksPanelElement|null {
    return this.shadowRoot.querySelector('koan-bookmarks-panel');
  }

  protected onBookmarksPanelClose_() {
    this.showBookmarks_(false);
    // Brought out by the key: back away unless the pointer is on it.
    if (this.sidebarAway_() && !this.$.sidebar.matches(':hover')) {
      this.peek_ = false;
    }
  }

  private updateStar_() {
    if (this.starTimer_) {
      return;
    }
    const url = this.activeTab_?.url;
    this.starred_ = !!url && bookmarksStore.isBookmarked(url);
  }

  // The core bookmarks the page (as Ctrl+D does) and asks for the editor.
  protected onStarClick_() {
    this.editorFromStar_ = true;
    this.starred_ = true;
    clearTimeout(this.starTimer_);
    // Rolled back if the core never confirms it.
    this.starTimer_ = setTimeout(() => {
      this.starTimer_ = 0;
      this.updateStar_();
    }, 1000);
    // eslint-disable-next-line no-restricted-properties
    chrome.send('koanRunCommand', ['bookmark-tab']);
  }

  // Ctrl+D or the star: the core has bookmarked `url`.
  private showBookmarkEditor_(url: string, alreadyBookmarked: boolean) {
    clearTimeout(this.starTimer_);
    this.starTimer_ = 0;
    this.updateStar_();
    const star = this.shadowRoot.querySelector<HTMLElement>('#starButton');
    const rect = star?.getBoundingClientRect();
    // Under the pill, unless the sidebar is out of view (compact mode).
    const visible = !!rect && rect.width > 0 && rect.right > 0 &&
        (!this.sidebarAway_() || this.peek_);
    const slot = this.shadowRoot.querySelector<HTMLElement>('#addressSlot')!
                     .getBoundingClientRect();
    const title = this.activeTab_?.url === url ? this.activeTab_.title : '';
    this.$.bookmarkEditor.show(
        url, alreadyBookmarked, title,
        visible ? {x: slot.left, y: slot.bottom + 6} : null);
  }

  protected onBookmarkEditorClosed_() {
    const fromStar = this.editorFromStar_;
    this.editorFromStar_ = false;
    if (fromStar) {
      this.shadowRoot.querySelector<HTMLElement>('#starButton')?.focus();
    } else {
      this.$.contentRegion.activeWebview?.setActive(true);
    }
  }

  // Zoom ------------------------------------------------------------------

  private onZoom_(percent: number, isDefault: boolean, changed: boolean) {
    this.zoomPercent_ = percent;
    this.zoomChipHidden_ = isDefault;
    if (changed && !isDefault) {
      this.popZoomChip_();
    }
  }

  // A zoom the user just made: the chip gives a small nudge, so the change is
  // seen without a bubble over the page.
  private async popZoomChip_() {
    await this.updateComplete;
    const chip = this.shadowRoot.querySelector<HTMLElement>('#zoomChip');
    if (!chip || matchMedia('(prefers-reduced-motion: reduce)').matches) {
      return;
    }
    chip.animate(
        [{transform: 'scale(0.86)'}, {transform: 'none'}],
        {duration: 320, easing: 'cubic-bezier(0.34, 1.4, 0.64, 1)'});
  }

  // Back to the default zoom; the chip goes at once, the core confirms.
  protected onZoomChipClick_() {
    this.zoomChipHidden_ = true;
    // eslint-disable-next-line no-restricted-properties
    chrome.send('koanRunCommand', ['zoom-reset']);
  }

  // Copied ----------------------------------------------------------------

  // The core copied the page's URL: "Copied" fades in over the top of the
  // page and goes after a moment. Shell state, like an open menu.
  private showCopied_() {
    this.copiedShown_ = true;
    clearTimeout(this.copiedTimer_);
    this.copiedTimer_ = setTimeout(() => {
      this.copiedShown_ = false;
    }, 1600);
  }

  // The profile button: Incognito's chip opens Chromium's Incognito menu;
  // a profile's button opens a small menu with Chromium's profile menu and
  // "Connect over SSH…" (#445).
  protected onAvatarClick_(_: Event) {
    if (this.incognito_) {
      this.openChromiumProfileMenu_();
      return;
    }
    const menu = this.profileMenu_;
    if (menu.matches(':popover-open') || this.profileMenuWasOpen_) {
      // Open when the press began: the press's light dismiss closed it
      // already, and this click must not open it again.
      this.profileMenuWasOpen_ = false;
      menu.hidePopover();
      return;
    }
    menu.showPopover();
    const button = this.shadowRoot.querySelector<HTMLElement>('#avatarButton')!;
    placePopover(
        menu, button.getBoundingClientRect(),
        {prefer: 'above', align: 'end', gap: 6});
    menu.querySelector<HTMLElement>('button')?.focus();
  }

  // A press on the profile button: whether its menu was open then.
  protected onAvatarPointerdown_() {
    this.profileMenuWasOpen_ = !this.incognito_ &&
        this.profileMenu_.matches(':popover-open');
  }

  private openChromiumProfileMenu_() {
    browserProxyFactory.getInstance().handler.openProfileMenu();
  }

  private get profileMenu_(): HTMLElement {
    return this.shadowRoot.querySelector<HTMLElement>('#profileMenu')!;
  }

  protected onProfilesClick_() {
    this.profileMenu_.hidePopover();
    this.openChromiumProfileMenu_();
  }

  protected onConnectSshClick_() {
    this.profileMenu_.hidePopover();
    this.openConnectDialog_(() => this.shadowRoot
                                      .querySelector<HTMLElement>(
                                          '#avatarButton')
                                      ?.focus());
  }

  protected onProfileMenuToggle_(e: ToggleEvent) {
    if (e.newState === 'closed' && this.profileMenu_.matches(':focus-within')) {
      this.shadowRoot.querySelector<HTMLElement>('#avatarButton')?.focus();
    }
  }

  // Up and down move between the menu's items, as in a native menu.
  protected onProfileMenuKeydown_(e: KeyboardEvent) {
    if (e.key !== 'ArrowDown' && e.key !== 'ArrowUp') {
      return;
    }
    e.preventDefault();
    const items =
        [...this.profileMenu_.querySelectorAll<HTMLElement>('button')];
    const at = items.indexOf(this.shadowRoot.activeElement as HTMLElement);
    const step = e.key === 'ArrowDown' ? 1 : -1;
    items[(at + step + items.length) % items.length]?.focus();
  }

  // SSH remote profile ------------------------------------------------------

  // The core's messages; in a binary without the core's side, the
  // development stand-in when asked for (remote/remote_mock.ts).
  private listenForRemote_() {
    let mock = false;
    if (!loadTimeData.valueExists('koanRemoteCore')) {
      try {
        mock = localStorage.getItem('koan-dev-remote-mock') === '1';
      } catch {
        // No storage: no stand-in.
      }
    }
    const listen = () => remoteCore().listen(
        state => this.onRemote_(state), prompts => this.onSshPrompts_(prompts));
    if (!mock) {
      listen();
      return;
    }
    import('./remote/remote_mock.js').then(module => {
      setRemoteCoreForDevelopment(module.createMockRemoteCore());
      listen();
    });
  }

  private onRemote_(state: RemoteState) {
    this.remote_ = state;
    // undefined removes the reflected attribute ('' would set remote="").
    this.remoteColor_ = state.remote ? dotColor(state) : undefined;
  }

  // ssh asks something: the prompt dialog loads the first time.
  private onSshPrompts_(prompts: SshPrompt[]) {
    this.sshPrompts_ = prompts;
    if (prompts.length && !this.promptsCreated_) {
      import('./lazy_load.js').then(() => {
        this.promptsCreated_ = true;
      });
    }
  }

  // A prompt closed: focus goes back where it was in the shell, else to the
  // page.
  protected onSshPromptClosed_(e: CustomEvent<{returnTo: Element|null}>) {
    const back = e.detail.returnTo;
    if (back instanceof HTMLElement && back.isConnected &&
        !composedContains(this.$.contentRegion, back)) {
      back.focus();
    } else {
      this.$.contentRegion.activeWebview?.setActive(true);
    }
  }

  // ssh's prompt is modal, so the caption buttons are inert under its scrim:
  // a click there still minimizes, maximizes or closes the window (closing
  // it is the user's way out; the core then cancels the prompt), and the
  // button under the pointer shows its hover.
  protected onSshBackdropPointer_(
      e: CustomEvent<{x: number, y: number, click: boolean}>) {
    const {x, y, click} = e.detail;
    let hit: HTMLElement|null = null;
    for (const button of this.shadowRoot.querySelectorAll<HTMLElement>(
             '.caption-button')) {
      const box = button.getBoundingClientRect();
      const inside =
          x >= box.left && x < box.right && y >= box.top && y < box.bottom;
      button.toggleAttribute('scrim-hover', inside && !click);
      if (inside) {
        hit = button;
      }
    }
    if (!click || !hit) {
      return;
    }
    switch (hit.id) {
      case 'minimizeButton':
        this.onMinimizeClick_(e);
        break;
      case 'maximizeButton':
        this.onMaximizeClick_(e);
        break;
      case 'closeButton':
        this.onCloseClick_(e);
        break;
    }
  }

  // "Connect over SSH…" from the URL bar or the profile button.
  private async openConnectDialog_(returnFocus: () => void) {
    if (!this.connectCreated_) {
      await import('./lazy_load.js');
      this.connectCreated_ = true;
      await this.updateComplete;
    }
    const dialog = this.shadowRoot.querySelector<ConnectDialogElement>(
        'koan-ssh-connect-dialog');
    dialog?.show(this.remote_, returnFocus);
  }

  protected onMinimizeClick_(_: Event) {
    browserProxyFactory.getInstance().handler.minimize();
  }

  protected onMaximizeClick_(_: Event) {
    const handler = browserProxyFactory.getInstance().handler;
    if (this.maximized_) {
      handler.restore();
    } else {
      handler.maximize();
    }
  }

  protected onRestoreClick_(_: Event) {
    browserProxyFactory.getInstance().handler.restore();
  }

  protected onCloseClick_(_: Event) {
    browserProxyFactory.getInstance().handler.close();
  }

  protected onBackClick_(_: Event) {
    if (this.$.contentRegion.activeWebview) {
      this.$.contentRegion.activeWebview.goBack();
    }
  }

  protected onBackContextmenu_(e: Event) {
    e.preventDefault();
    browserProxyFactory.getInstance().handler.showBackForwardMenu(
        /*isBack=*/ true);
  }

  protected onForwardClick_(_: Event) {
    if (this.$.contentRegion.activeWebview) {
      this.$.contentRegion.activeWebview.goForward();
    }
  }

  protected onForwardContextmenu_(e: Event) {
    e.preventDefault();
    browserProxyFactory.getInstance().handler.showBackForwardMenu(
        /*isBack=*/ false);
  }

  // Long-press on back/forward buttons shows the navigation history menu,
  // matching the 500ms delay used by ToolbarButton in Views.
  private setUpLongPress_(button: HTMLElement, isBack: boolean) {
    const clearTimer = () => {
      window.clearTimeout(this.longPressTimer_);
      this.longPressTimer_ = 0;
    };
    button.addEventListener('pointerdown', (e: PointerEvent) => {
      // Ignore non-left mouse button down.
      if (e.button !== 0) {
        return;
      }
      this.longPressTimer_ = window.setTimeout(() => {
        clearTimer();
        browserProxyFactory.getInstance().handler.showBackForwardMenu(isBack);
      }, 500);
    });
    button.addEventListener('pointerup', clearTimer);
    button.addEventListener('pointerleave', clearTimer);
  }

  protected onReloadOrStopClick_(_: Event) {
    if (this.$.contentRegion.activeWebview) {
      if (this.reloadOrStopIcon_ === 'icon-refresh') {
        this.$.contentRegion.activeWebview.reload();
      } else {
        this.$.contentRegion.activeWebview.stopLoading();
      }
    }
  }

  protected reloadOrStopTooltip_(): string {
    if (this.reloadOrStopIcon_ === 'icon-refresh') {
      return loadTimeData.getString('tooltipReload');
    } else {
      return loadTimeData.getString('tooltipStop');
    }
  }

  protected onTabAdded_(event: CustomEvent<TabAdded>) {
    this.$.contentRegion.addTab(event.detail.id, event.detail.isActive);
    this.refreshLayout();
  }

  protected onTabClosed_(event: CustomEvent<TabClosed>) {
    this.$.contentRegion.removeTab(event.detail);
    this.refreshLayout();
  }

  protected onSplitsChanged_(event: CustomEvent<Split[]>) {
    this.$.contentRegion.setSplits(event.detail);
  }

  // A click in a split's other pane: its tab becomes the active one.
  protected onKoanPaneFocus_(event: CustomEvent<string>) {
    this.$.tabstrip.activateTab(event.detail);
  }

  protected onTabUpdated_(event: CustomEvent<TabUpdated>) {
    const tabData = event.detail;
    if (!tabData.isActive) {
      return;
    }

    // TODO(crbug.com/537801193): store and restore focus on tab switch.
    this.$.contentRegion.activateTab(tabData.id);
    this.updateUrlForActiveTab_(tabData);
    this.refreshLayout();
  }

  // `revert` replaces what is being typed; otherwise an edit in progress
  // (the bar has focus) is kept while the same tab loads or changes its title,
  // as Chrome's omnibox keeps it. Another tab always shows its own address.
  private updateUrlForActiveTab_(active: TabData, revert = false) {
    assert(active.isActive);
    const switched = this.activeTab_?.id !== active.id;
    this.activeTab_ = active;

    let displayUrl = '';
    const activeTabUrl = active.url;
    // TODO(webium): Should match
    // ChromeLocationBarModelDelegate::ShouldDisplayURL and
    // LocationBarModelImpl::GetFormattedURL logic.
    //
    // There are also likely some subtleties about what happens when the user
    // is typing and the tab navigates.
    const isNTP = activeTabUrl.startsWith('chrome://newtab');
    if (!isNTP) {
      displayUrl = activeTabUrl;

      const tabWebView = this.$.contentRegion.activeWebview;
      if (tabWebView) {
        tabWebView.getSecurityIcon().then(securityIcon => {
          // The content may have changed by the time this is resolved.
          if (this.$.contentRegion.activeWebview === tabWebView) {
            const iconName = this.securityIconToIconNameMap.get(securityIcon);
            assert(iconName);
            this.locationIcon_ = iconName;
            // Failure here indicates a new icon needs to be added to
            // icons.html.ts and then to |securityIconToIconNameMap|.
          }
        });
      }
    }
    this.showLocationIconButton_ = !isNTP;
    this.updateStar_();
    if (revert || switched || !this.$.address.matches(':focus-within')) {
      this.$.address.setInputText(displayUrl);
    }
    this.$.contentRegion.classList.toggle('modalScrim', active.isBlocked);
  }

  private async updateToolbarButtons_() {
    const webview = this.$.contentRegion.activeWebview;
    if (webview) {
      const [canGoBack, canGoForward] =
          await Promise.all([webview.canGoBack(), webview.canGoForward()]);
      this.backButtonDisabled_ = !canGoBack;
      this.forwardButtonDisabled_ = !canGoForward;
    } else {
      this.backButtonDisabled_ = true;
      this.forwardButtonDisabled_ = true;
    }
  }

  protected override firstUpdated() {
    browserProxyFactory.getInstance()
        .callbackRouter.setFocusToLocationBar.addListener(
            this.setFocusToLocationBar.bind(this));
    browserProxyFactory.getInstance()
        .callbackRouter.setReloadStopState.addListener(
            this.setReloadStopState.bind(this));
  }

  // The floating URL bar --------------------------------------------------

  // Ctrl+T (from the core) and "+ New Tab" (the sidebar): the bar opens empty,
  // floating; the pick opens a new tab, Esc opens nothing.
  private listenForNewTab_() {
    addWebUiListener('koan-new-tab', () => this.openUrlBarForNewTab_());
    addWebUiListener(
        'koan-window-state',
        (state: {maximized: boolean}) => this.maximized_ = state.maximized);
    addWebUiListener(
        'koan-sidebar',
        (state: {collapsed: boolean}) => this.setCompact_(state.collapsed));
    addWebUiListener(
        'koan-toggle-bookmarks', () => this.onBookmarksKey_());
    addWebUiListener(
        'koan-zoom',
        (zoom: {percent: number, isDefault: boolean, changed: boolean}) =>
            this.onZoom_(zoom.percent, zoom.isDefault, zoom.changed));
    addWebUiListener('koan-url-copied', () => this.showCopied_());
    addWebUiListener(
        'koan-downloads', (downloads: Downloads) => this.downloads_ = downloads);
    addWebUiListener(
        'koan-bookmark-editor',
        (event: {url: string, alreadyBookmarked: boolean}) =>
            this.showBookmarkEditor_(event.url, event.alreadyBookmarked));
    // The star needs the bookmarks; they load after the first frame.
    bookmarksStore.subscribe(() => this.updateStar_());
    setTimeout(() => bookmarksStore.load());
    this.addEventListener(
        'koan-new-tab-request', () => this.openUrlBarForNewTab_());
    // The URL bar asks to switch to an open tab.
    this.addEventListener('koan-switch-to-tab', (e: Event) => {
      const detail = (e as CustomEvent<{url: string, handled: boolean}>).detail;
      if (this.$.tabstrip.activateTabWithUrl(detail.url)) {
        detail.handled = true;
        this.sinkAddressBar_();
      }
    });
    // A command picked in the URL bar: the bar closes and the page gets focus
    // first, so what the command opens (Find, a dialog) takes it from there.
    this.addEventListener('koan-run-command', (e: Event) => {
      const {id} = (e as CustomEvent<{id: string}>).detail;
      this.sinkAddressBar_();
      // The shell's own command.
      if (id === 'bookmarks-panel') {
        this.showBookmarks_(true);
        return;
      }
      if (id === 'connect-ssh') {
        this.openConnectDialog_(
            () => this.$.contentRegion.activeWebview?.setActive(true));
        return;
      }
      this.$.contentRegion.activeWebview?.setActive(true);
      // eslint-disable-next-line no-restricted-properties
      chrome.send('koanRunCommand', [id]);
    });
    // Before "koanShellReady", which makes the core send the state.
    this.listenForRemote_();
    // eslint-disable-next-line no-restricted-properties
    chrome.send('koanShellReady');
  }

  private openUrlBarForNewTab_() {
    this.$.address.newTabMode = true;
    this.floatAddressBar_();
    this.$.address.setInputText('');
    this.$.address.focusInput();
  }

  private get addressBox_(): HTMLElement {
    return this.shadowRoot.querySelector<HTMLElement>('#addressBox')!;
  }

  private floatAddressBar_() {
    const box = this.addressBox_;
    if (box.matches(':popover-open')) {
      return;
    }
    box.setAttribute('popover', 'manual');
    box.showPopover();
  }

  // What was typed and not opened is dropped: the pill shows the page's
  // address again (a navigation it started updates it once more).
  private sinkAddressBar_() {
    this.$.address.newTabMode = false;
    const box = this.addressBox_;
    if (box.matches(':popover-open')) {
      box.hidePopover();
    }
    box.removeAttribute('popover');
    if (this.activeTab_) {
      this.updateUrlForActiveTab_(this.activeTab_, /*revert=*/ true);
    }
  }

  // Esc that undid what was typed: the bar shows the page's address again,
  // selected. In the floating bar the next Esc closes it anyway.
  protected onUrlReverted_() {
    if (this.addressBox_.matches(':popover-open') || !this.activeTab_) {
      return;
    }
    this.updateUrlForActiveTab_(this.activeTab_, /*revert=*/ true);
    this.$.address.selectAll();
  }

  // Esc with nothing left to undo in the bar: back to the page, from the
  // floating bar and the sidebar's alike (agent decision, owner to review:
  // Chrome's omnibox keeps focus there).
  protected onAddressKeydown_(e: KeyboardEvent) {
    if (e.key !== 'Escape' || e.defaultPrevented ||
        this.$.address.hasAttribute('dropdown-is-visible')) {
      return;
    }
    e.preventDefault();
    this.sinkAddressBar_();
    this.$.contentRegion.activeWebview?.setActive(true);
  }

  // Focus left the bar (Esc, a click elsewhere, a result opened): it goes
  // back into the sidebar.
  protected onAddressFocusout_(e: FocusEvent) {
    const next = e.relatedTarget as Node | null;
    if (next && this.addressBox_.contains(next)) {
      return;
    }
    this.sinkAddressBar_();
  }

  // The button shows the change at once; the core confirms it.
  protected onToggleCompactClick_() {
    this.setCompact_(!this.compact_);
    // eslint-disable-next-line no-restricted-properties
    chrome.send('koanSetSidebarCollapsed', [this.compact_]);
  }

  // The sidebar slides away or back (its transform transition), and the page
  // takes its new size at once, then slides from where its left edge was to
  // where it is, so nothing jumps. Transform only: the page isn't resized on
  // every frame.
  private async setCompact_(compact: boolean) {
    if (compact === this.compact_) {
      return;
    }
    const main = this.$.main;
    const before = main.getBoundingClientRect().left;
    this.compact_ = compact;
    this.peek_ = false;
    await this.updateComplete;
    const dx = before - main.getBoundingClientRect().left;
    const style = getComputedStyle(this);
    const duration = parseFloat(style.getPropertyValue('--koan-dur-slow'));
    if (!dx || !duration) {
      return;
    }
    this.toggleAttribute('sliding', true);
    const slide = main.animate(
        [{transform: `translateX(${dx}px)`}, {transform: 'none'}],
        {duration, easing: style.getPropertyValue('--koan-ease-out')});
    slide.finished.catch(() => {}).finally(
        () => this.toggleAttribute('sliding', false));
  }

  // The sidebar is off screen and peeks from the left edge: compact mode, or
  // the window in browser fullscreen (F11).
  private sidebarAway_(): boolean {
    return this.compact_ || this.fullscreenMode_ === 'browser';
  }

  protected onHotZoneMouseenter_() {
    clearTimeout(this.peekTimer_);
    this.peek_ = true;
  }

  protected onSidebarMouseenter_() {
    clearTimeout(this.peekTimer_);
  }

  // A short delay, so the sidebar doesn't snap away when the pointer brushes
  // past its edge.
  protected onSidebarMouseleave_() {
    // Stay out while the URL bar or the bookmarks panel is being used.
    if (!this.sidebarAway_() || this.$.address.matches(':focus-within') ||
        this.bookmarksPanel_?.matches(':focus-within')) {
      return;
    }
    clearTimeout(this.peekTimer_);
    this.peekTimer_ = setTimeout(() => {
      this.peek_ = false;
    }, 400);
  }

  protected onTabDragMousedown_(e: MouseEvent) {
    if (e.target instanceof TabStripElement) {
      this.$.tabstrip.dragMouseDown(e);
    }
  }

  protected setFocusToLocationBar(isUserInitiated: boolean) {
    // From the keyboard (Ctrl+L, a new tab) the bar floats over the page, in
    // the middle of the window (Zen, Arc); a click in the sidebar edits it in
    // place. It is in the top layer, so it shows in compact mode too.
    this.floatAddressBar_();
    if (this.$.address.newTabMode) {
      this.$.address.setInputText('');
    }
    this.$.address.focusInput();

    // If the user initiated the selection (e.g. by pressing Ctrl-L) we want to
    // select everything in order to make it easy to replace the URL. This is
    // also useful for some cases where we auto-focus (e.g. about:blank set as
    // the NTP) if they're not actively using the omnibox, which we check by
    // looking at the focus. See OmniBoxViewViews::SetFocus() for the
    // inspiration.
    if (isUserInitiated || this.shadowRoot.activeElement !== this.$.address) {
      this.$.address.selectAll();
    }
  }

  protected setReloadStopState(isLoading: boolean) {
    this.reloadOrStopIcon_ = isLoading ? 'icon-clear' : 'icon-refresh';
    this.updateToolbarButtons_();
  }


  protected showSidePanel_(guestContentsId: string, title: string) {
    this.showingSidePanel_ = true;
    this.$.sidePanel.show(guestContentsId, title);
  }

  protected closeSidePanel_() {
    this.$.sidePanel.close();
    this.showingSidePanel_ = false;
  }

  // This function is called when the side panel closes itself. For example,
  // when user clicks the close "x" button.
  protected onSidePanelClosed_() {
    this.showingSidePanel_ = false;
  }

  protected onFullscreenModeChanged_(
      isFullscreen: boolean, context: FullscreenContext|null) {
    this.peek_ = false;
    if (!isFullscreen) {
      this.fullscreenMode_ = '';
    } else {
      // When fullscreen is true, we should always have a context
      assert(
          context !== null,
          'Context must be provided when isFullscreen is true');

      switch (context) {
        case FullscreenContext.kTab:
          this.fullscreenMode_ = 'tab';
          break;
        case FullscreenContext.kBrowser:
          this.fullscreenMode_ = 'browser';
          break;
        default:
          assertNotReachedCase(context);
      }
    }
  }

  protected onLocationIconClick_(_: Event) {
    if (this.$.contentRegion.activeWebview) {
      this.$.contentRegion.activeWebview.openPageInfoMenu();
    }
  }
}

// Whether `node` is inside `container`, across shadow roots.
function composedContains(container: Node, node: Node): boolean {
  for (let at: Node|null = node; at;
       at = at.parentNode ?? (at instanceof ShadowRoot ? at.host : null)) {
    if (at === container) {
      return true;
    }
  }
  return false;
}

declare global {
  interface HTMLElementTagNameMap {
    'webui-browser-app': WebuiBrowserAppElement;
  }
}

customElements.define(WebuiBrowserAppElement.is, WebuiBrowserAppElement);
