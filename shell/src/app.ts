// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import './bookmarks/bookmark_editor.js';
import './bookmarks/bookmarks_panel.js';
import './downloads/download_indicator.js';
import './downloads/downloads_button.js';
import './content_region.js';
import './extensions_bar.js';
import './icons.html.js';
import './motion.css.js';
import './remote/remote_dot.js';
import './side_panel.js';
import '/strings.m.js';
import './tab_strip/tab_strip.js';
import './updates/update_banner.js';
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
import {addWebUiListener, sendWithPromise} from '//resources/js/cr.js';
import {loadTimeData} from '//resources/js/load_time_data.js';
import type {Tab as TabData} from '/tab_strip_api/tab_strip_api_data_model.mojom-webui.js';
import {TrackedElementManager} from 'chrome://resources/js/tracked_element/tracked_element_manager.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {getCss} from './app.css.js';
import {getHtml} from './app.html.js';
import type {BookmarkEditorElement} from './bookmarks/bookmark_editor.js';
import type {BookmarksPanelElement} from './bookmarks/bookmarks_panel.js';
import {bookmarksStore} from './bookmarks/bookmarks_store.js';
import {browserProxyFactory, FullscreenContext, SecurityIcon} from './browser.mojom-webui.js';
import type {ContentRegionElement} from './content_region.js';
import {createDownloadTrackerState, dismissDownloadIndicator, IDLE_DOWNLOAD_INDICATOR, NO_DOWNLOAD_PULSE, NO_DOWNLOADS, reduceDownloadSnapshot, setDownloadsPopoverOpen} from './downloads/download_activity.js';
import type {DownloadIndicatorState, DownloadPulse, Downloads, DownloadTrackerState} from './downloads/download_activity.js';
import type {DownloadsButtonElement} from './downloads/downloads_button.js';
import {placePopover, pointAnchor, readDurationMs} from './popover_place.js';
import type {PopoverAnchor} from './popover_place.js';
import type {ConnectDialogElement} from './remote/connect_dialog.js';
import {dotColor} from './remote/remote_dot.js';
import {DIRECT, remoteCore, setRemoteCoreForDevelopment} from './remote/remote_core.js';
import type {RemoteState, SshPrompt} from './remote/remote_core.js';
import type {SidePanelElement} from './side_panel.js';
import {buildSidebarMenuItems} from './sidebar_menu.js';
import type {SidebarMenuActionId, SidebarMenuEntry} from './sidebar_menu.js';
import {clampPersistedSidebarWidth, computeDraggedSidebarWidth, computeKeyboardSidebarWidth} from './sidebar_resize.js';
import type {TabAdded, TabClosed, TabUpdated} from './tab_strip/events.js';
import type {Split} from './tab_strip/tab_tree.js';
import {TabStripElement} from './tab_strip/tab_strip.js';
import {NO_UPDATE} from './updates/update_banner.js';
import type {KoanUpdateState} from './updates/update_banner.js';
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
    hotZone: HTMLElement,
    sidePanel: SidePanelElement,
    main: HTMLElement,
    sidebar: HTMLElement,
    sidebarMenu: HTMLElement,
    sidebarResizer: HTMLElement,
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
      // From the core ("koan-window-state"): the maximize button restores.
      maximized_: {type: Boolean, reflect: true, attribute: 'maximized'},
      reloadOrStopIcon_: {state: true, type: String},
      showLocationIconButton_: {type: Boolean, reflect: true},
      locationIcon_: {state: true, type: String},
      tabStripInset_: {state: true, type: Number},
      // The window is fullscreen (macOS's green button too), from the core
      // ("koan-window-state"). AppKit then hides the traffic lights.
      windowFullscreen_:
          {type: Boolean, reflect: true, attribute: 'window-fullscreen'},
      // macOS: the traffic lights are at the window's top left, so the
      // sidebar's header keeps room for them (tabStripInset_).
      trafficLights_:
          {type: Boolean, reflect: true, attribute: 'traffic-lights'},
      // The core positions the traffic lights via "koanSetWindowButtonsLayout".
      tlLayout_: {type: Boolean, reflect: true, attribute: 'tl-layout'},
      // Compact mode: the sidebar hides and peeks over the page when the
      // pointer reaches the window's left edge. The core owns it ("koan-sidebar",
      // upstream's vertical tab strip collapse state: per window, restored
      // with the session, Ctrl+Shift+L).
      compact_: {type: Boolean, reflect: true, attribute: 'compact'},
      peek_: {type: Boolean, reflect: true, attribute: 'peek'},
      sidebarRight_:
          {type: Boolean, reflect: true, attribute: 'sidebar-right'},
      topLightsShown_:
          {type: Boolean, reflect: true, attribute: 'top-lights'},
      sidebarWidth_: {state: true, type: Number},
      sidebarResizing_:
          {type: Boolean, reflect: true, attribute: 'sidebar-resizing'},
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
      // A short message over the page: "Copied" after Ctrl+Shift+C or the
      // URL bar's Copy URL, what "Stop all agents" paused.
      toastShown_: {state: true, type: Boolean},
      toastText_: {state: true, type: String},
      // An Incognito window: the profile button says so.
      incognito_: {type: Boolean, reflect: true, attribute: 'incognito'},
      // The window's downloads, from the core ("koan-downloads"): the
      // footer's downloads button, its list, and the spatial download pill.
      downloads_: {state: true, type: Object},
      downloadIndicator_: {state: true, type: Object},
      downloadPulse_: {state: true, type: Object},
      // The profile's SSH remote and ssh's prompts, from the core
      // ("koan-remote", "koan-ssh-prompts"; remote/remote_core.ts).
      remote_: {state: true, type: Object},
      sshPrompts_: {state: true, type: Array},
      // The state dot's colour while the profile is remote, for compact
      // mode's edge marker; no attribute while direct.
      remoteColor_: {type: String, reflect: true, attribute: 'remote'},
      // The window's update, from the core ("koan-update";
      // updates/update_banner.ts): the banner above the sidebar's footer.
      update_: {state: true, type: Object},
      // The SSH dialogs, built the first time they are needed.
      connectCreated_: {state: true, type: Boolean},
      promptsCreated_: {state: true, type: Boolean},
      sidebarCommandStates_: {state: true, type: Object},
    };
  }

  private trackedElementManager_: TrackedElementManager;
  private longPressTimer_: number = 0;
  protected accessor backButtonDisabled_: boolean = true;
  protected accessor forwardButtonDisabled_: boolean = true;
  protected accessor fullscreenMode_: string = '';
  protected accessor reloadOrStopIcon_: string = 'icon-refresh';
  protected accessor maximized_: boolean = false;
  protected accessor showLocationIconButton_: boolean = false;
  protected accessor locationIcon_: string = 'no-encryption';
  protected accessor tabStripInset_: number =
      loadTimeData.valueExists('tabStripInset') ?
      loadTimeData.getInteger('tabStripInset') :
      0;
  protected accessor windowFullscreen_: boolean = false;
  protected accessor trafficLights_: boolean = false;
  protected accessor tlLayout_: boolean =
      loadTimeData.valueExists('koanWindowButtonsLayout') &&
      loadTimeData.getBoolean('koanWindowButtonsLayout');
  protected accessor inactive_: boolean = false;
  protected accessor compact_: boolean =
      loadTimeData.valueExists('koanSidebarCollapsed') &&
      loadTimeData.getBoolean('koanSidebarCollapsed');
  protected accessor peek_: boolean = false;
  protected accessor sidebarRight_: boolean =
      loadTimeData.valueExists('koanSidebarOnRight') &&
      loadTimeData.getBoolean('koanSidebarOnRight');
  protected accessor topLightsShown_: boolean = false;
  protected accessor sidebarWidth_: number =
      loadTimeData.valueExists('koanSidebarWidth') ?
      clampPersistedSidebarWidth(loadTimeData.getInteger('koanSidebarWidth')) :
      0;
  protected accessor sidebarResizing_: boolean = false;
  protected accessor bookmarksShown_: boolean = false;
  protected accessor bookmarksCreated_: boolean = false;
  protected accessor starred_: boolean = false;
  protected accessor zoomPercent_: number = 100;
  protected accessor zoomChipHidden_: boolean = true;
  protected accessor toastShown_: boolean = false;
  protected accessor toastText_: string = '';
  protected accessor downloads_: Downloads = NO_DOWNLOADS;
  protected accessor downloadIndicator_: DownloadIndicatorState =
      IDLE_DOWNLOAD_INDICATOR;
  protected accessor downloadPulse_: DownloadPulse = NO_DOWNLOAD_PULSE;
  private downloadTracker_: DownloadTrackerState =
      createDownloadTrackerState();
  private downloadsPopoverOpen_ = false;
  private downloadIndicatorHovered_ = false;
  protected accessor incognito_: boolean =
      loadTimeData.valueExists('koanIncognito') &&
      loadTimeData.getBoolean('koanIncognito');
  protected accessor remote_: RemoteState = DIRECT;
  protected accessor sshPrompts_: SshPrompt[] = [];
  protected accessor remoteColor_: string|undefined = undefined;
  protected accessor update_: KoanUpdateState = NO_UPDATE;
  protected accessor connectCreated_: boolean = false;
  protected accessor promptsCreated_: boolean = false;
  protected accessor sidebarCommandStates_: Record<string, boolean> = {};
  private sidebarMenuAnchor_: PopoverAnchor|null = null;
  private sidebarMenuGen_ = 0;
  // The profile menu was open when the press on its button began.
  private profileMenuWasOpen_: boolean = false;
  private toastTimer_: number = 0;
  // A star click is waiting for the core; the star shows filled meanwhile.
  private starTimer_: number = 0;
  // Where focus goes when the bookmark editor closes.
  private editorFromStar_ = false;
  private peekTimer_: number = 0;
  private sidebarHovered_ = false;
  private hotZoneHovered_ = false;
  private topLightsTimer_: number = 0;
  private topHotZoneHovered_ = false;
  private topLightsBarHovered_ = false;
  // What the core was last asked for ("koanSetWindowButtonsHidden" /
  // "koanSetWindowButtonsLayout").
  private windowButtonsHidden_ = false;
  private windowButtonsDx_ = 0;
  private windowButtonsCenterY_ = 0;
  // The core takes "koanSetWindowButtonsHidden" and reports fullscreen. An
  // older core has neither, and an unknown message is fatal there.
  private readonly windowButtonsCore_ =
      loadTimeData.valueExists('koanWindowButtons') &&
      loadTimeData.getBoolean('koanWindowButtons');
  private readonly windowButtonsLayoutCore_ =
      loadTimeData.valueExists('koanWindowButtonsLayout') &&
      loadTimeData.getBoolean('koanWindowButtonsLayout');
  private readonly sidebarLayoutCore_ =
      loadTimeData.valueExists('koanSidebarLayoutCore') &&
      loadTimeData.getBoolean('koanSidebarLayoutCore');
  private persistedSidebarWidth_ =
      loadTimeData.valueExists('koanSidebarWidth') ?
      clampPersistedSidebarWidth(loadTimeData.getInteger('koanSidebarWidth')) :
      0;
  private sidebarDrag_: {
    pointerId: number,
    startX: number,
    startWidth: number,
    lastWidth: number,
  }|null = null;
  private sidebarResizeRaf_ = 0;
  private pendingDragWidth_ = 0;
  private boundsSyncRaf_ = 0;
  private readonly onDocumentMouseleave_ = () => {
    this.sidebarHovered_ = false;
    this.hotZoneHovered_ = false;
    this.maybeDismissPeek_(/*immediate=*/ false);
    this.topHotZoneHovered_ = false;
    this.topLightsBarHovered_ = false;
    this.maybeDismissTopLights_(/*immediate=*/ false);
  };
  private readonly onWindowBlurPeek_ = () => {
    this.sidebarHovered_ = false;
    this.hotZoneHovered_ = false;
    this.maybeDismissPeek_(/*immediate=*/ false);
    this.topHotZoneHovered_ = false;
    this.topLightsBarHovered_ = false;
    this.maybeDismissTopLights_(/*immediate=*/ true);
  };
  // The active tab as last reported, so the pill can show its address again.
  private activeTab_: TabData|null = null;
  // Whether the URL bar currently holds focus / raw editable URL text.
  private addressEditing_ = false;
  // Pending cleanup timer removing [popover] after the exit transition ends.
  private addressPopoverTimer_ = 0;
  // Generation counter for compact sidebar slide animations.
  private slideGen_ = 0;
  private slideAnim_: Animation|null = null;
  private windowButtonsShowTimer_ = 0;
  // The window lost focus while the bar had it, and the bar stayed
  // (sinkKeptAddressBar_).
  private addressKeptOnBlur_ = false;
  // The back and forward buttons are asked for once per task, however many
  // tab events it brought (#835).
  private toolbarUpdateQueued_ = false;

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
    // Suppress Chromium's default page context menu on non-editable shell
    // chrome and modal dialog backdrops, while preserving text input menus
    // and custom handlers (tabs, bookmarks, back/forward history).
    this.addEventListener('contextmenu', (e: MouseEvent) => {
      if (e.defaultPrevented) {
        return;
      }
      const allow = e.composedPath().some(
          el => el instanceof HTMLInputElement ||
              el instanceof HTMLTextAreaElement ||
              (el instanceof HTMLElement &&
               (el.isContentEditable || el.classList.contains('quote'))));
      if (!allow) {
        e.preventDefault();
      }
    });
  }

  override async connectedCallback() {
    // Important. Properties are not reactive without calling
    // super.connectedCallback().
    super.connectedCallback();
    this.applySidebarWidth_(this.sidebarWidth_);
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
    document.addEventListener('mouseleave', this.onDocumentMouseleave_);
    window.addEventListener('blur', this.onWindowBlurPeek_);
    const {width} =
        await browserProxyFactory.getInstance().handler.getTabStripInset();
    this.tabStripInset_ = width;
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    document.removeEventListener('mouseleave', this.onDocumentMouseleave_);
    window.removeEventListener('blur', this.onWindowBlurPeek_);
    this.slideAnim_?.cancel();
    this.slideAnim_ = null;
    if (this.sidebarResizeRaf_) {
      cancelAnimationFrame(this.sidebarResizeRaf_);
      this.sidebarResizeRaf_ = 0;
    }
    if (this.boundsSyncRaf_) {
      cancelAnimationFrame(this.boundsSyncRaf_);
      this.boundsSyncRaf_ = 0;
    }
    this.sidebarDrag_ = null;
    this.sidebarResizing_ = false;
    clearTimeout(this.windowButtonsShowTimer_);
    this.windowButtonsShowTimer_ = 0;
    clearTimeout(this.addressPopoverTimer_);
    this.addressPopoverTimer_ = 0;
    clearTimeout(this.peekTimer_);
    this.peekTimer_ = 0;
    clearTimeout(this.topLightsTimer_);
    this.topLightsTimer_ = 0;
    clearTimeout(this.starTimer_);
    this.starTimer_ = 0;
    clearTimeout(this.toastTimer_);
    this.toastTimer_ = 0;
    window.clearTimeout(this.longPressTimer_);
    this.longPressTimer_ = 0;
  }

  // TabStripControllerDelegate:
  refreshLayout() {
    if (this.toolbarUpdateQueued_) {
      return;
    }
    this.toolbarUpdateQueued_ = true;
    queueMicrotask(() => {
      this.toolbarUpdateQueued_ = false;
      this.updateToolbarButtons_();
    });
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

  protected onToolbarMousedown_(e: MouseEvent) {
    if (e.button !== 0) {
      return;
    }
    const path = e.composedPath();
    if (path.some(
            el => el instanceof HTMLElement &&
                (el.hasAttribute('popover') ||
                 el instanceof HTMLInputElement ||
                 el instanceof HTMLTextAreaElement ||
                 el instanceof HTMLSelectElement))) {
      return;
    }
    if (this.shadowRoot.activeElement === this.$.address) {
      let focused: Element|null = this.$.address;
      while (focused?.shadowRoot?.activeElement) {
        focused = focused.shadowRoot.activeElement;
      }
      if (focused instanceof HTMLElement) {
        focused.blur();
      }
      this.$.address.blur();
    }
    this.blurSidebarResizer_();
    // Keep pointer clicks on header/footer chrome buttons from trapping focus
    // rings; keyboard Tab navigation and :focus-visible stay intact.
    e.preventDefault();
  }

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
    this.maybeDismissPeek_(/*immediate=*/ true);
  }

  protected onBookmarksFocusout_(e: FocusEvent) {
    const next = e.relatedTarget as Node | null;
    if (next && this.bookmarksPanel_?.contains(next)) {
      return;
    }
    this.maybeDismissPeek_(/*immediate=*/ true);
  }

  protected onKoanDragEnded_() {
    this.maybeDismissPeek_(/*immediate=*/ false);
  }

  protected onKoanPopoverClosed_() {
    this.maybeDismissPeek_(/*immediate=*/ false);
  }

  protected onKoanDownloadsOpenChanged_(e: CustomEvent<{open: boolean}>) {
    this.downloadsPopoverOpen_ = e.detail.open;
    this.downloadTracker_ = setDownloadsPopoverOpen(
        this.downloadTracker_, this.downloadsPopoverOpen_);
    this.downloadIndicator_ = this.downloadTracker_.indicator;
  }

  protected onKoanDownloadDismiss_() {
    this.downloadTracker_ = dismissDownloadIndicator(this.downloadTracker_);
    this.downloadIndicator_ = this.downloadTracker_.indicator;
  }

  protected async onKoanDownloadOpenList_() {
    if (this.sidebarAway_() && !this.peek_) {
      clearTimeout(this.peekTimer_);
      this.peek_ = true;
      await this.updateComplete;
    }
    const button = this.shadowRoot.querySelector<DownloadsButtonElement>(
        '#downloadsButton');
    button?.openPopover(/*focusFirstRow=*/ false);
  }

  protected onKoanDownloadAction_(
      e: CustomEvent<{id: string, command: string}>) {
    const {id, command} = e.detail;
    // eslint-disable-next-line no-restricted-properties
    chrome.send('koanDownloadCommand', [id, command]);
  }

  protected onKoanDownloadReview_() {
    // eslint-disable-next-line no-restricted-properties
    chrome.send('koanRunCommand', ['downloads']);
  }

  protected onDownloadIndicatorMouseenter_() {
    this.downloadIndicatorHovered_ = true;
    if (this.peek_) {
      clearTimeout(this.peekTimer_);
    }
  }

  protected onDownloadIndicatorMouseleave_() {
    this.downloadIndicatorHovered_ = false;
    this.maybeDismissPeek_(/*immediate=*/ false);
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
        rect.left < window.innerWidth && (!this.sidebarAway_() || this.peek_);
    const slot = this.shadowRoot.querySelector<HTMLElement>('#addressSlot')!
                     .getBoundingClientRect();
    const title = this.activeTab_?.url === url ? this.activeTab_.title : '';
    this.$.bookmarkEditor.show(
        url, alreadyBookmarked, title,
        visible ? {
          x: this.sidebarRight_ ? slot.right : slot.left,
          y: slot.bottom + 6,
          align: this.sidebarRight_ ? 'end' : 'start',
        } :
                  null);
  }

  protected onBookmarkEditorClosed_() {
    const fromStar = this.editorFromStar_;
    this.editorFromStar_ = false;
    if (fromStar) {
      this.shadowRoot.querySelector<HTMLElement>('#starButton')?.focus();
    } else {
      this.$.contentRegion.activeWebview?.setActive(true);
    }
    this.maybeDismissPeek_(/*immediate=*/ false);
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
    if (!chip) {
      return;
    }
    const duration = readDurationMs(this, '--koan-dur-slow');
    if (!duration) {
      return;
    }
    const style = getComputedStyle(this);
    const easing = style.getPropertyValue('--koan-ease-spring').trim() ||
        'cubic-bezier(0.34, 1.35, 0.64, 1)';
    chip.animate(
        [{transform: 'scale(0.86)'}, {transform: 'none'}], {duration, easing});
  }

  // Back to the default zoom; the chip goes at once, the core confirms.
  protected onZoomChipClick_() {
    this.zoomChipHidden_ = true;
    // eslint-disable-next-line no-restricted-properties
    chrome.send('koanRunCommand', ['zoom-reset']);
  }

  // Toast ------------------------------------------------------------------

  // A short message fades in over the top of the page and goes after
  // `duration` ms. Shell state, like an open menu.
  private showToast_(text: string, duration: number) {
    this.toastText_ = text;
    this.toastShown_ = true;
    clearTimeout(this.toastTimer_);
    this.toastTimer_ = setTimeout(() => {
      this.toastShown_ = false;
    }, duration);
  }

  // "Stop all agents" ran in this window ("koan-agents-stopped"): what it
  // paused. "Resume agents" (URL bar, tab menu) turns them back on.
  private showAgentsStopped_(paused: number) {
    const text = paused === 0 ? 'Agents stopped.' :
        `Agents stopped. ${paused} extension${paused === 1 ? '' : 's'} paused.`;
    this.showToast_(text, 5000);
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
    this.openConnectDialog_(() => {
      this.shadowRoot.querySelector<HTMLElement>('#avatarButton')?.focus();
      this.maybeDismissPeek_(/*immediate=*/ false);
    });
  }

  protected onProfileMenuToggle_(e: ToggleEvent) {
    if (e.newState === 'closed') {
      if (this.profileMenu_.matches(':focus-within')) {
        this.shadowRoot.querySelector<HTMLElement>('#avatarButton')?.focus();
      }
      this.maybeDismissPeek_(/*immediate=*/ false);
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

  // Sidebar context menu ----------------------------------------------------

  protected sidebarMenuItems_(): SidebarMenuEntry[] {
    return buildSidebarMenuItems({
      compact: this.compact_,
      sidebarRight: this.sidebarRight_,
      sidebarLayoutCore: this.sidebarLayoutCore_,
      hasCustomWidth: this.sidebarWidth_ > 0,
      bookmarksShown: this.bookmarksShown_,
      isMac: navigator.userAgent.includes('Mac'),
      commandStates: this.sidebarCommandStates_,
    });
  }

  protected async onSidebarContextmenu_(e: MouseEvent) {
    if (e.defaultPrevented) {
      return;
    }
    const skip = e.composedPath().some(
        el => el instanceof HTMLInputElement ||
            el instanceof HTMLTextAreaElement ||
            (el instanceof HTMLElement &&
             (el.isContentEditable || el.classList.contains('quote') ||
              el.tagName === 'KOAN-BOOKMARKS-PANEL' ||
              el.id === 'sidebarMenu' || el.id === 'profileMenu' ||
              el.matches(':popover-open') || el.matches('dialog[open]'))));
    if (skip) {
      return;
    }
    e.preventDefault();
    e.stopPropagation();
    const menu = this.$.sidebarMenu;
    const anchor = pointAnchor(e.clientX, e.clientY);
    this.sidebarMenuAnchor_ = anchor;
    const gen = ++this.sidebarMenuGen_;
    if (!menu.matches(':popover-open')) {
      menu.showPopover();
    }
    placePopover(menu, anchor);
    menu.querySelector<HTMLButtonElement>('button:not([disabled])')?.focus();
    try {
      const states =
          await sendWithPromise<Record<string, boolean>>('koanCommandStates');
      if (gen !== this.sidebarMenuGen_ || !menu.matches(':popover-open')) {
        return;
      }
      this.sidebarCommandStates_ = states ?? {};
      await this.updateComplete;
      if (gen !== this.sidebarMenuGen_ || !menu.matches(':popover-open')) {
        return;
      }
      if (this.sidebarMenuAnchor_) {
        placePopover(menu, this.sidebarMenuAnchor_);
      }
      const active = this.shadowRoot.activeElement as HTMLButtonElement | null;
      if (active && menu.contains(active) && active.disabled) {
        menu.querySelector<HTMLButtonElement>('button:not([disabled])')
            ?.focus();
      }
    } catch {
      // Older core without koanCommandStates: keep current command states.
    }
  }

  protected onSidebarMenuToggle_(e: ToggleEvent) {
    if (e.newState === 'closed') {
      this.sidebarMenuAnchor_ = null;
      ++this.sidebarMenuGen_;
      this.maybeDismissPeek_(/*immediate=*/ false);
    }
  }

  protected onSidebarMenuKeydown_(e: KeyboardEvent) {
    const items = [
      ...this.$.sidebarMenu.querySelectorAll<HTMLButtonElement>(
          'button:not([disabled])'),
    ];
    if (!items.length) {
      return;
    }
    const at = items.indexOf(this.shadowRoot.activeElement as HTMLButtonElement);
    let next = -1;
    if (e.key === 'ArrowDown') {
      next = at === -1 ? 0 : (at + 1) % items.length;
    } else if (e.key === 'ArrowUp') {
      next = at === -1 ? items.length - 1 :
                         (at - 1 + items.length) % items.length;
    } else if (e.key === 'Home') {
      next = 0;
    } else if (e.key === 'End') {
      next = items.length - 1;
    }
    if (next !== -1) {
      e.preventDefault();
      items[next]!.focus();
    }
  }

  protected onSidebarMenuItemClick_(e: Event) {
    const action = (e.currentTarget as HTMLElement).dataset['action'] as
        SidebarMenuActionId | undefined;
    const menu = this.$.sidebarMenu;
    if (menu.matches(':popover-open')) {
      menu.hidePopover();
    }
    if (!action) {
      return;
    }
    switch (action) {
      case 'new-tab':
        this.openUrlBarForNewTab_();
        return;
      case 'toggle-sidebar':
        this.onToggleCompactClick_();
        return;
      case 'reset-sidebar-width':
        this.applySidebarWidth_(0);
        this.commitSidebarWidth_(0);
        return;
      case 'bookmarks-panel':
        this.showBookmarks_(!this.bookmarksShown_);
        return;
      default:
        this.$.contentRegion.activeWebview?.setActive(true);
        // eslint-disable-next-line no-restricted-properties
        chrome.send('koanRunCommand', [action]);
        return;
    }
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
    this.maybeDismissPeek_(/*immediate=*/ false);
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

  // The back and forward buttons are the active tab's: a background tab
  // opening or closing doesn't change them (two Mojo round trips per tab
  // otherwise, #835).
  protected onTabAdded_(event: CustomEvent<TabAdded>) {
    this.$.contentRegion.addTab(event.detail.id, event.detail.isActive);
    if (event.detail.isActive) {
      this.refreshLayout();
    }
  }

  protected onTabClosed_(event: CustomEvent<TabClosed>) {
    const wasActive = this.$.contentRegion.activeWebview?.tabId === event.detail;
    this.$.contentRegion.removeTab(event.detail);
    if (wasActive) {
      this.refreshLayout();
    }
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

    const switched = this.activeTab_?.id !== tabData.id;
    const hadAddressBar = switched && !document.hasFocus() &&
        (this.addressKeptOnBlur_ ||
         this.addressBox_.matches(':popover-open') ||
         this.addressBox_.contains(this.shadowRoot.activeElement));
    // TODO(crbug.com/537801193): store and restore focus on tab switch.
    this.$.contentRegion.activateTab(tabData.id);
    this.updateUrlForActiveTab_(tabData);
    this.refreshLayout();
    if (hadAddressBar) {
      this.sinkKeptAddressBar_();
    }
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
      displayUrl = this.addressEditing_ ? activeTabUrl :
                                          formatDisplayUrl(activeTabUrl);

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
    // By the focused element, not :focus-within, which an unfocused window
    // never matches: a title change there would replace what was typed.
    if (revert || switched || this.shadowRoot.activeElement !== this.$.address) {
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

  override willUpdate(changed: PropertyValues<this>) {
    super.willUpdate(changed);
    this.trafficLights_ = this.tabStripInset_ > 0 && !this.windowFullscreen_;
  }

  protected override firstUpdated() {
    browserProxyFactory.getInstance()
        .callbackRouter.setFocusToLocationBar.addListener(
            this.setFocusToLocationBar.bind(this));
    browserProxyFactory.getInstance()
        .callbackRouter.setReloadStopState.addListener(
            this.setReloadStopState.bind(this));
  }

  protected onTopHotZoneMouseenter_() {
    if (!this.sidebarRight_ || !this.trafficLights_ ||
        this.fullscreenMode_ === 'tab') {
      return;
    }
    this.topHotZoneHovered_ = true;
    clearTimeout(this.topLightsTimer_);
    this.topLightsTimer_ = 0;
    this.topLightsShown_ = true;
  }

  protected onTopHotZoneMouseleave_() {
    this.topHotZoneHovered_ = false;
    this.maybeDismissTopLights_(/*immediate=*/ false);
  }

  protected onTopLightsBarMouseenter_() {
    if (!this.topLightsShown_) {
      return;
    }
    this.topLightsBarHovered_ = true;
    clearTimeout(this.topLightsTimer_);
    this.topLightsTimer_ = 0;
  }

  protected onTopLightsBarMouseleave_() {
    this.topLightsBarHovered_ = false;
    this.maybeDismissTopLights_(/*immediate=*/ false);
  }

  private maybeDismissTopLights_(immediate: boolean) {
    if (this.topHotZoneHovered_ || this.topLightsBarHovered_) {
      return;
    }
    clearTimeout(this.topLightsTimer_);
    this.topLightsTimer_ = 0;
    if (!this.topLightsShown_) {
      return;
    }
    if (immediate) {
      this.topLightsShown_ = false;
      return;
    }
    this.topLightsTimer_ = window.setTimeout(() => {
      this.topLightsTimer_ = 0;
      if (!this.topHotZoneHovered_ && !this.topLightsBarHovered_) {
        this.topLightsShown_ = false;
      }
    }, 200);
  }

  private syncWindowButtonsNow_() {
    clearTimeout(this.windowButtonsShowTimer_);
    this.windowButtonsShowTimer_ = 0;
    const hasLights = this.tabStripInset_ > 0;
    const hidden = hasLights &&
        (this.sidebarRight_ ? !this.topLightsShown_ :
                              (this.compact_ && !this.peek_));
    const dx =
        hasLights && !this.sidebarRight_ && this.compact_ && this.peek_ ? 5 : 0;
    const centerY = hasLights ?
        (this.sidebarRight_ ? 17 : (this.compact_ && this.peek_ ? 29 : 24)) :
        0;
    if (this.windowButtonsLayoutCore_) {
      if (hidden !== this.windowButtonsHidden_ ||
          dx !== this.windowButtonsDx_ ||
          centerY !== this.windowButtonsCenterY_) {
        this.windowButtonsHidden_ = hidden;
        this.windowButtonsDx_ = dx;
        this.windowButtonsCenterY_ = centerY;
        // eslint-disable-next-line no-restricted-properties
        chrome.send('koanSetWindowButtonsLayout', [hidden, dx, centerY]);
      }
    } else if (this.windowButtonsCore_ &&
               hidden !== this.windowButtonsHidden_) {
      this.windowButtonsHidden_ = hidden;
      // eslint-disable-next-line no-restricted-properties
      chrome.send('koanSetWindowButtonsHidden', [hidden]);
    }
  }

  override updated(changed: PropertyValues<this>) {
    super.updated(changed);
    // macOS: the traffic lights belong to the window, not the sidebar, so
    // they would stay over the page's top left while compact mode keeps the
    // sidebar away. They go with it and come back with the peeking sidebar,
    // shifted inside the floating card corner (Arc). With the sidebar on the
    // right they stay hidden at rest so the page keeps full height (Zen), and
    // slide in with the top bar on top-edge hover. The core keeps them in
    // fullscreen.
    if (this.windowButtonsLayoutCore_ || this.windowButtonsCore_) {
      const hasLights = this.tabStripInset_ > 0;
      const hidden = hasLights &&
          (this.sidebarRight_ ? !this.topLightsShown_ :
                                (this.compact_ && !this.peek_));
      if (hidden) {
        this.syncWindowButtonsNow_();
      } else if (this.windowButtonsHidden_) {
        if (!this.windowButtonsShowTimer_) {
          const slideMs = readDurationMs(
              this,
              this.sidebarRight_ ? '--koan-dur-base' : '--koan-dur-slow');
          const delay =
              slideMs ? Math.min(150, Math.round(slideMs * 0.5)) : 0;
          if (delay > 0) {
            this.windowButtonsShowTimer_ = window.setTimeout(() => {
              this.windowButtonsShowTimer_ = 0;
              this.syncWindowButtonsNow_();
            }, delay);
          } else {
            this.syncWindowButtonsNow_();
          }
        }
      } else {
        this.syncWindowButtonsNow_();
      }
    }
  }

  // The floating URL bar --------------------------------------------------

  // Ctrl+T (from the core) and "+ New Tab" (the sidebar): the bar opens empty,
  // floating; the pick opens a new tab, Esc opens nothing.
  private listenForNewTab_() {
    // The core takes the bar as open from here (it was told at ready that
    // this shell reports it), so the shell answers with what it ended with,
    // also when the bar didn't open.
    addWebUiListener('koan-new-tab', () => {
      try {
        this.openUrlBarForNewTab_();
      } finally {
        this.reportNewTabMode_();
      }
    });
    // Ctrl+W / Cmd+W with the bar open for a new tab: close the bar, as Esc
    // does, not the tab behind it.
    addWebUiListener('koan-close-new-tab-bar', () => {
      this.sinkAddressBar_();
      this.$.contentRegion.activeWebview?.setActive(true);
    });
    addWebUiListener(
        'koan-window-state',
        (state: {maximized: boolean, fullscreen?: boolean}) => {
          this.maximized_ = state.maximized;
          // Absent from an older core: the header keeps its room.
          const fullscreen = state.fullscreen === true;
          if (fullscreen !== this.windowFullscreen_) {
            this.windowFullscreen_ = fullscreen;
            this.hotZoneHovered_ = false;
            this.sidebarHovered_ = false;
            this.maybeDismissPeek_(/*immediate=*/ true);
            this.topHotZoneHovered_ = false;
            this.topLightsBarHovered_ = false;
            this.maybeDismissTopLights_(/*immediate=*/ true);
          }
        });
    addWebUiListener(
        'koan-sidebar',
        (state: {collapsed: boolean}) => this.setCompact_(state.collapsed));
    addWebUiListener(
        'koan-sidebar-layout',
        (layout: {onRight: boolean, width: number}) => {
          this.setSidebarRight_(layout.onRight === true);
          const width = clampPersistedSidebarWidth(layout.width);
          const prevWidth = this.persistedSidebarWidth_;
          this.persistedSidebarWidth_ = width;
          if (!this.sidebarDrag_) {
            this.applySidebarWidth_(width);
            if (width !== prevWidth) {
              this.scheduleBoundsSync_();
            }
          }
        });
    addWebUiListener(
        'koan-toggle-bookmarks', () => this.onBookmarksKey_());
    addWebUiListener(
        'koan-zoom',
        (zoom: {percent: number, isDefault: boolean, changed: boolean}) =>
            this.onZoom_(zoom.percent, zoom.isDefault, zoom.changed));
    addWebUiListener('koan-url-copied', () => this.showToast_('Copied', 1600));
    addWebUiListener(
        'koan-agents-stopped',
        (paused: number) => this.showAgentsStopped_(paused));
    addWebUiListener('koan-downloads', (downloads: Downloads) => {
      this.downloadTracker_ = reduceDownloadSnapshot(
          this.downloadTracker_, downloads, this.downloadsPopoverOpen_);
      this.downloads_ = downloads;
      this.downloadIndicator_ = this.downloadTracker_.indicator;
      this.downloadPulse_ = this.downloadTracker_.pulse;
    });
    addWebUiListener(
        'koan-update', (update: Partial<KoanUpdateState>) => {
          this.update_ = {
            ...NO_UPDATE,
            ...update,
            channel: update.channel === 'nightly' ? 'nightly' : 'release',
          };
        });
    addWebUiListener(
        'koan-bookmark-editor',
        (event: {url: string, alreadyBookmarked: boolean}) =>
            this.showBookmarkEditor_(event.url, event.alreadyBookmarked));
    // The star needs the bookmarks; they load after the first frame.
    bookmarksStore.subscribe(() => this.updateStar_());
    setTimeout(() => bookmarksStore.load());
    this.addEventListener(
        'koan-new-tab-request', () => this.openUrlBarForNewTab_());
    window.addEventListener('blur', () => {
      this.addressKeptOnBlur_ = this.addressBox_.matches(':popover-open') ||
          this.addressBox_.contains(this.shadowRoot.activeElement);
    });
    window.addEventListener('focus', () => {
      const kept = this.addressKeptOnBlur_ ||
          this.addressBox_.matches(':popover-open') ||
          this.$.address.hasAttribute('dropdown-is-visible');
      this.addressKeptOnBlur_ = false;
      if (kept && !this.addressBox_.contains(this.shadowRoot.activeElement)) {
        this.sinkKeptAddressBar_();
      }
    });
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
    // A core that takes "koanNewTabBar" is told this shell reports the bar
    // (an older core ignores the argument).
    // eslint-disable-next-line no-restricted-properties
    chrome.send(
        'koanShellReady',
        loadTimeData.valueExists('koanNewTabBarCore') ? [true] : []);
  }

  private openUrlBarForNewTab_() {
    this.floatAddressBar_();
    if (!this.addressBox_.matches(':popover-open')) {
      return;
    }
    this.setNewTabMode_(true);
    this.$.address.resetMatches();
    this.$.address.setInputText('');
    this.$.address.focusInput();
  }

  // The core closes the bar, not the tab behind it, on the close-tab key
  // while it is open for a new tab, so it is told (a core that knows the
  // message says so in loadTimeData).
  private setNewTabMode_(on: boolean) {
    if (this.$.address.newTabMode === on) {
      return;
    }
    this.$.address.newTabMode = on;
    this.reportNewTabMode_();
  }

  private reportNewTabMode_() {
    if (loadTimeData.valueExists('koanNewTabBarCore')) {
      // eslint-disable-next-line no-restricted-properties
      chrome.send('koanNewTabBar', [this.$.address.newTabMode]);
    }
  }

  private get addressBox_(): HTMLElement {
    return this.shadowRoot.querySelector<HTMLElement>('#addressBox')!;
  }

  private floatAddressBar_() {
    if (this.hasOpenModalDialog_()) {
      return;
    }
    this.slideAnim_?.cancel();
    this.slideAnim_ = null;
    clearTimeout(this.windowButtonsShowTimer_);
    this.windowButtonsShowTimer_ = 0;
    clearTimeout(this.addressPopoverTimer_);
    this.addressPopoverTimer_ = 0;
    const box = this.addressBox_;
    if (box.matches(':popover-open')) {
      return;
    }
    box.setAttribute('popover', 'manual');
    box.showPopover();
  }

  private finishSink_() {
    this.slideAnim_?.cancel();
    this.slideAnim_ = null;
    clearTimeout(this.windowButtonsShowTimer_);
    this.windowButtonsShowTimer_ = 0;
    clearTimeout(this.addressPopoverTimer_);
    this.addressPopoverTimer_ = 0;
    const box = this.addressBox_;
    if (!box.matches(':popover-open')) {
      box.removeAttribute('popover');
    }
  }

  protected onAddressSlotPointerdown_(e: PointerEvent) {
    if (e.button !== 0 || !this.addressPopoverTimer_) {
      return;
    }
    e.preventDefault();
    this.finishSink_();
    this.$.address.focusInput();
    this.$.address.selectAll();
  }

  // What was typed and not opened is dropped: the pill shows the page's
  // clean host again (a navigation it started updates it once more).
  private sinkAddressBar_() {
    this.addressKeptOnBlur_ = false;
    this.addressEditing_ = false;
    this.setNewTabMode_(false);
    this.slideAnim_?.cancel();
    this.slideAnim_ = null;
    clearTimeout(this.windowButtonsShowTimer_);
    this.windowButtonsShowTimer_ = 0;
    clearTimeout(this.addressPopoverTimer_);
    this.addressPopoverTimer_ = 0;
    const box = this.addressBox_;
    const wasFloating = box.matches(':popover-open');
    if (wasFloating) {
      box.hidePopover();
    }
    const fast = readDurationMs(this, '--koan-dur-fast');
    if (wasFloating && fast > 0) {
      this.addressPopoverTimer_ = setTimeout(() => this.finishSink_(), fast);
    } else {
      this.finishSink_();
    }
    this.$.address.resetMatches();
    if (this.activeTab_) {
      this.updateUrlForActiveTab_(this.activeTab_, /*revert=*/ true);
    }
  }

  // Swaps from the clean unfocused host string to the full raw URL when the
  // user begins editing.
  protected onAddressFocusin_(e: FocusEvent) {
    if (!e.composedPath().includes(this.$.address)) {
      return;
    }
    if (this.addressEditing_) {
      return;
    }
    this.addressEditing_ = true;
    if (!this.$.address.newTabMode && this.activeTab_ &&
        !this.activeTab_.url.startsWith('chrome://newtab')) {
      this.$.address.setInputText(this.activeTab_.url);
    }
  }

  // Esc that undid what was typed: the bar shows the page's full address
  // again, selected. In the floating bar the next Esc closes it anyway.
  protected onUrlReverted_() {
    if (this.addressBox_.matches(':popover-open') || !this.activeTab_) {
      return;
    }
    this.addressEditing_ = true;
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
    this.maybeDismissPeek_(/*immediate=*/ true);
  }

  // Focus left the bar (Esc, a click elsewhere, a result opened): it goes
  // back into the sidebar. The window losing focus (another app, another
  // window) is not leaving the bar: what was typed stays, and focus comes
  // back to it with the window.
  protected onAddressFocusout_(e: FocusEvent) {
    const next = e.relatedTarget as Node | null;
    if (next && composedContains(this.$.address, next)) {
      return;
    }
    if (this.$.address.keepsFocusOnWindowBlur(e)) {
      return;
    }
    if (this.addressEditing_ || this.addressBox_.matches(':popover-open')) {
      this.sinkAddressBar_();
    }
    this.maybeDismissPeek_(/*immediate=*/ true);
  }

  // A bar kept while the window was unfocused closes when the active tab
  // changes meanwhile (an agent, a tab closed from elsewhere; what was typed
  // was for the other tab), or when the window gets focus back and focus is
  // no longer in the bar. An unfocused window fires no focusout for either,
  // so this does what a focusout would have done.
  private sinkKeptAddressBar_() {
    this.addressKeptOnBlur_ = false;
    this.$.address.focusLeft();
    this.sinkAddressBar_();
  }

  private scheduleBoundsSync_() {
    if (this.boundsSyncRaf_) {
      cancelAnimationFrame(this.boundsSyncRaf_);
    }
    this.boundsSyncRaf_ = requestAnimationFrame(() => {
      this.boundsSyncRaf_ = 0;
      if (!this.isConnected) {
        return;
      }
      this.$.tabstrip.updateDropTargetBounds();
      document.dispatchEvent(new Event('scroll'));
    });
  }

  private async setSidebarRight_(onRight: boolean) {
    if (onRight === this.sidebarRight_) {
      return;
    }
    if (this.sidebarDrag_) {
      if (this.sidebarResizeRaf_) {
        cancelAnimationFrame(this.sidebarResizeRaf_);
        this.sidebarResizeRaf_ = 0;
      }
      this.sidebarDrag_ = null;
      this.sidebarResizing_ = false;
      this.applySidebarWidth_(this.persistedSidebarWidth_);
    }
    this.slideAnim_?.cancel();
    this.slideAnim_ = null;
    this.removeAttribute('sliding');
    this.removeAttribute('peek-handoff');
    ++this.slideGen_;
    if (this.compact_) {
      this.peek_ = false;
    }
    this.topHotZoneHovered_ = false;
    this.topLightsBarHovered_ = false;
    this.maybeDismissTopLights_(/*immediate=*/ true);
    this.sidebarRight_ = onRight;
    await this.updateComplete;
    this.scheduleBoundsSync_();
  }

  private applySidebarWidth_(width: number) {
    const clamped = clampPersistedSidebarWidth(width);
    this.sidebarWidth_ = clamped;
    if (clamped > 0) {
      this.style.setProperty('--koan-sidebar-custom-width', `${clamped}px`);
    } else {
      this.style.removeProperty('--koan-sidebar-custom-width');
    }
  }

  private commitSidebarWidth_(width: number) {
    const clamped = clampPersistedSidebarWidth(width);
    this.persistedSidebarWidth_ = clamped;
    if (this.sidebarLayoutCore_) {
      // eslint-disable-next-line no-restricted-properties
      chrome.send('koanSetSidebarWidth', [clamped]);
    }
    this.scheduleBoundsSync_();
  }

  private blurSidebarResizer_() {
    if (this.shadowRoot.activeElement === this.$.sidebarResizer) {
      this.$.sidebarResizer.blur();
    }
  }

  protected onSidebarResizerPointerdown_(e: PointerEvent) {
    if (e.button !== 0 || this.hasAttribute('sliding')) {
      return;
    }
    e.preventDefault();
    e.stopPropagation();
    this.blurSidebarResizer_();
    const startWidth = this.$.sidebar.getBoundingClientRect().width;
    this.sidebarDrag_ = {
      pointerId: e.pointerId,
      startX: e.clientX,
      startWidth,
      lastWidth: Math.round(startWidth),
    };
    this.sidebarResizing_ = true;
    (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId);
  }

  protected onSidebarResizerPointermove_(e: PointerEvent) {
    const drag = this.sidebarDrag_;
    if (!drag || e.pointerId !== drag.pointerId) {
      return;
    }
    this.pendingDragWidth_ = computeDraggedSidebarWidth(
        drag.startWidth, drag.startX, e.clientX, this.sidebarRight_,
        window.innerWidth);
    if (!this.sidebarResizeRaf_) {
      this.sidebarResizeRaf_ = requestAnimationFrame(() => {
        this.sidebarResizeRaf_ = 0;
        if (!this.sidebarDrag_) {
          return;
        }
        this.sidebarDrag_.lastWidth = this.pendingDragWidth_;
        this.applySidebarWidth_(this.pendingDragWidth_);
      });
    }
  }

  protected onSidebarResizerPointerup_(e: PointerEvent) {
    const drag = this.sidebarDrag_;
    if (!drag || e.pointerId !== drag.pointerId) {
      return;
    }
    if (this.sidebarResizeRaf_) {
      cancelAnimationFrame(this.sidebarResizeRaf_);
      this.sidebarResizeRaf_ = 0;
    }
    const target = e.currentTarget as HTMLElement;
    if (target.hasPointerCapture(e.pointerId)) {
      target.releasePointerCapture(e.pointerId);
    }
    const width = computeDraggedSidebarWidth(
        drag.startWidth, drag.startX, e.clientX, this.sidebarRight_,
        window.innerWidth);
    this.sidebarDrag_ = null;
    this.sidebarResizing_ = false;
    this.applySidebarWidth_(width);
    this.commitSidebarWidth_(width);
    if (this.compact_ && this.peek_) {
      const r = this.$.sidebar.getBoundingClientRect();
      this.sidebarHovered_ = e.clientX >= r.left && e.clientX <= r.right &&
          e.clientY >= r.top && e.clientY <= r.bottom;
    }
    this.maybeDismissPeek_(/*immediate=*/ false);
  }

  protected onSidebarResizerPointercancel_(e: PointerEvent) {
    const drag = this.sidebarDrag_;
    if (!drag || e.pointerId !== drag.pointerId) {
      return;
    }
    if (this.sidebarResizeRaf_) {
      cancelAnimationFrame(this.sidebarResizeRaf_);
      this.sidebarResizeRaf_ = 0;
    }
    const target = e.currentTarget as HTMLElement;
    if (target.hasPointerCapture(e.pointerId)) {
      target.releasePointerCapture(e.pointerId);
    }
    this.sidebarDrag_ = null;
    this.sidebarResizing_ = false;
    this.applySidebarWidth_(this.persistedSidebarWidth_);
    this.maybeDismissPeek_(/*immediate=*/ false);
  }

  protected onSidebarResizerDblclick_(e: MouseEvent) {
    e.preventDefault();
    this.blurSidebarResizer_();
    this.applySidebarWidth_(0);
    this.commitSidebarWidth_(0);
  }

  protected onSidebarResizerKeydown_(e: KeyboardEvent) {
    const current = this.sidebarWidth_ > 0 ?
        this.sidebarWidth_ :
        Math.round(this.$.sidebar.getBoundingClientRect().width);
    const next = computeKeyboardSidebarWidth(
        e.key, current, this.sidebarRight_, window.innerWidth);
    if (next === null) {
      return;
    }
    e.preventDefault();
    this.applySidebarWidth_(next);
    this.commitSidebarWidth_(next);
  }

  // The button shows the change at once; the core confirms it.
  protected onToggleCompactClick_() {
    this.setCompact_(!this.compact_);
    // eslint-disable-next-line no-restricted-properties
    chrome.send('koanSetSidebarCollapsed', [this.compact_]);
  }

  // Smooth compositor-only compact mode toggle without vertical sidebar jump
  // or exposing a blank edge gap on expand.
  private async setCompact_(compact: boolean) {
    if (compact === this.compact_) {
      return;
    }
    if (compact) {
      this.blurSidebarResizer_();
    }
    const wasPeeking = this.peek_;
    const sidebar = this.$.sidebar;
    const right = this.sidebarRight_;
    const wasAnimating =
        this.hasAttribute('sliding') || this.slideAnim_ !== null;
    const startOffset = wasAnimating ?
        (right ? sidebar.getBoundingClientRect().right - window.innerWidth :
                 sidebar.getBoundingClientRect().left) :
        null;
    this.slideAnim_?.cancel();
    this.slideAnim_ = null;
    this.removeAttribute('peek-handoff');
    const gen = ++this.slideGen_;
    const duration = readDurationMs(this, '--koan-dur-slow');
    const shouldSlide = duration > 0 && !(!compact && wasPeeking);
    if (shouldSlide) {
      // Set [sliding] before Lit reflects [compact] so #sidebar keeps docked
      // geometry with CSS transition disabled on Frame 0 (no +5px jump, no
      // blank void, and no WAAPI-vs-CSS-transition fight).
      this.setAttribute('sliding', compact ? 'out' : 'in');
    } else {
      this.removeAttribute('sliding');
    }
    this.compact_ = compact;
    this.peek_ = false;
    this.sidebarHovered_ = false;
    this.hotZoneHovered_ = false;
    await this.updateComplete;
    if (gen !== this.slideGen_) {
      return;
    }
    if (!shouldSlide) {
      this.removeAttribute('sliding');
      return;
    }
    const style = getComputedStyle(this);
    const easing = style.getPropertyValue('--koan-ease-sheet').trim() ||
        style.getPropertyValue('--koan-ease-out').trim() ||
        'cubic-bezier(0.2, 0.9, 0.25, 1)';
    const offscreen = right ?
        'translateX(calc(100% + var(--koan-peek-inset) + 24px))' :
        'translateX(calc(-100% - var(--koan-peek-inset) - 24px))';
    const from = startOffset !== null ?
        `translateX(${startOffset}px)` :
        (compact ? 'none' : (right ? 'translateX(100%)' : 'translateX(-100%)'));
    const to = compact ? offscreen : 'none';
    const slide = sidebar.animate(
        [{transform: from}, {transform: to}], {duration, easing});
    this.slideAnim_ = slide;
    slide.finished.catch(() => {}).finally(() => {
      if (gen === this.slideGen_) {
        this.slideAnim_ = null;
        this.removeAttribute('sliding');
      }
    });
  }

  // The sidebar is off screen and peeks from the window edge when compact mode
  // is on (including in browser fullscreen, matching Arc).
  private sidebarAway_(): boolean {
    return this.compact_;
  }

  private isPeekHovered_(): boolean {
    return this.sidebarHovered_ || this.hotZoneHovered_ ||
        (this.peek_ && this.downloadIndicatorHovered_);
  }

  private hasOpenModalDialog_(): boolean {
    for (const sel of ['koan-ssh-connect-dialog', 'koan-ssh-prompt-dialog']) {
      if (this.shadowRoot.querySelector(sel)
              ?.shadowRoot?.querySelector('dialog[open]')) {
        return true;
      }
    }
    return false;
  }

  private hasOpenPopover_(): boolean {
    if (this.$.sidebarMenu?.matches(':popover-open')) {
      return true;
    }
    if (this.$.tabstrip.hasOpenPopover()) {
      return true;
    }
    if (!this.incognito_ && this.profileMenu_?.matches(':popover-open')) {
      return true;
    }
    if (this.shadowRoot.querySelector('#downloadsButton')
            ?.shadowRoot?.querySelector('#card')
            ?.matches(':popover-open')) {
      return true;
    }
    if (this.$.bookmarkEditor.shadowRoot?.querySelector('#card')
            ?.matches(':popover-open')) {
      return true;
    }
    if (this.bookmarksPanel_?.shadowRoot?.querySelector('#menu')
            ?.matches(':popover-open')) {
      return true;
    }
    if (this.shadowRoot.querySelector('#remoteDot')
            ?.shadowRoot?.querySelector('#menu')
            ?.matches(':popover-open')) {
      return true;
    }
    return false;
  }

  private shouldKeepPeek_(): boolean {
    return this.$.address.matches(':focus-within') ||
        !!this.bookmarksPanel_?.matches(':focus-within') ||
        this.hasOpenPopover_() || this.hasOpenModalDialog_() ||
        this.$.tabstrip.dragInProgress || this.sidebarResizing_;
  }

  private maybeDismissPeek_(immediate: boolean) {
    if (!this.sidebarAway_() || !this.peek_ || this.shouldKeepPeek_() ||
        this.isPeekHovered_()) {
      return;
    }
    clearTimeout(this.peekTimer_);
    const dismiss = () => {
      if (this.slideAnim_) {
        ++this.slideGen_;
        this.slideAnim_.cancel();
        this.slideAnim_ = null;
      }
      this.removeAttribute('peek-handoff');
      this.peek_ = false;
    };
    if (immediate) {
      dismiss();
      return;
    }
    this.peekTimer_ = setTimeout(() => {
      if (!this.shouldKeepPeek_() && !this.isPeekHovered_()) {
        dismiss();
      }
    }, 150);
  }

  protected async onHotZoneMouseenter_() {
    if (!this.sidebarAway_()) {
      return;
    }
    this.hotZoneHovered_ = true;
    clearTimeout(this.peekTimer_);
    const wasSliding =
        this.hasAttribute('sliding') || this.slideAnim_ !== null;
    if (!wasSliding) {
      this.peek_ = true;
      return;
    }
    const sidebar = this.$.sidebar;
    const right = this.sidebarRight_;
    const rect = sidebar.getBoundingClientRect();
    const style = getComputedStyle(this);
    const peekInset = parseFloat(style.getPropertyValue('--koan-peek-inset')) || 5;
    const fromX = right ?
        rect.right - (window.innerWidth - peekInset) :
        rect.left - peekInset;
    const duration = readDurationMs(this, '--koan-dur-slow');
    const gen = ++this.slideGen_;
    this.slideAnim_?.cancel();
    this.slideAnim_ = null;
    this.removeAttribute('sliding');
    this.toggleAttribute('peek-handoff', duration > 0);
    this.peek_ = true;
    if (!duration) {
      return;
    }
    await this.updateComplete;
    if (gen !== this.slideGen_ || !this.peek_) {
      this.removeAttribute('peek-handoff');
      return;
    }
    const easing = style.getPropertyValue('--koan-ease-sheet').trim() ||
        style.getPropertyValue('--koan-ease-out').trim() ||
        'cubic-bezier(0.2, 0.9, 0.25, 1)';
    const anim = sidebar.animate(
        [{transform: `translateX(${fromX}px)`}, {transform: 'none'}],
        {duration, easing});
    this.slideAnim_ = anim;
    anim.finished.catch(() => {}).finally(() => {
      if (gen === this.slideGen_) {
        this.slideAnim_ = null;
        this.removeAttribute('peek-handoff');
      }
    });
  }

  protected onHotZoneMouseleave_() {
    this.hotZoneHovered_ = false;
    this.maybeDismissPeek_(/*immediate=*/ false);
  }

  protected onSidebarMouseenter_() {
    this.sidebarHovered_ = true;
    clearTimeout(this.peekTimer_);
  }

  // A short delay, so the sidebar doesn't snap away when the pointer brushes
  // past its edge, while staying open for popovers, menus, dialogs, and drags.
  protected onSidebarMouseleave_() {
    this.sidebarHovered_ = false;
    this.maybeDismissPeek_(/*immediate=*/ false);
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
    const wasFloating = this.addressBox_.matches(':popover-open');
    this.floatAddressBar_();
    if (!this.addressBox_.matches(':popover-open')) {
      return;
    }
    this.addressEditing_ = true;
    if (!wasFloating || this.$.address.newTabMode) {
      this.$.address.resetMatches();
    }
    if (this.$.address.newTabMode) {
      this.$.address.setInputText('');
    } else if (
        this.activeTab_ && !this.activeTab_.url.startsWith('chrome://newtab')) {
      this.$.address.setInputText(this.activeTab_.url);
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

  // The active tab's page attached and is about to take focus (webview.ts).
  // On a new tab page (a new window, Ctrl+N, Incognito, the Mac's Cmd+T with
  // no window open) there is nothing to type into, so the URL bar opens and
  // takes focus instead, as Chrome's omnibox does for its new tab page
  // (ShouldFocusLocationBarByDefault, which Webium never asks). The page
  // doesn't take focus at all: focus moving to it is what closes the bar.
  // Picks open in this tab (not newTabMode); Esc or a click on the page
  // closes the bar as usual. A window restored with real tabs isn't touched.
  protected onKoanPageAttach_(e: CustomEvent<string>) {
    const tab = this.activeTab_;
    if (tab?.id !== e.detail || !tab.url.startsWith('chrome://newtab')) {
      return;
    }
    e.preventDefault();
    // Already open (Ctrl+L, Ctrl+T, or pill edit before the page was ready):
    // keep what is being typed. Check the bar's own state rather than
    // :focus-within, which never matches in an unfocused window.
    if (!this.addressBox_.matches(':popover-open') &&
        !this.$.address.newTabMode &&
        this.shadowRoot.activeElement !== this.$.address) {
      this.setFocusToLocationBar(/*isUserInitiated=*/ false);
    }
  }

  protected setReloadStopState(isLoading: boolean) {
    this.reloadOrStopIcon_ = isLoading ? 'icon-clear' : 'icon-refresh';
    this.updateToolbarButtons_();
  }


  protected showSidePanel_(guestContentsId: string, title: string) {
    this.$.sidePanel.show(guestContentsId, title);
  }

  protected closeSidePanel_() {
    this.$.sidePanel.close();
  }

  protected onFullscreenModeChanged_(
      isFullscreen: boolean, context: FullscreenContext|null) {
    this.peek_ = false;
    this.sidebarHovered_ = false;
    this.hotZoneHovered_ = false;
    this.topHotZoneHovered_ = false;
    this.topLightsBarHovered_ = false;
    this.maybeDismissTopLights_(/*immediate=*/ true);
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

// Clean Arc-style domain string for the unfocused URL pill: strips http(s)://,
// leading www., and trailing slashes; keeps chrome:// and special URLs readable.
function formatDisplayUrl(rawUrl: string): string {
  if (!rawUrl) {
    return '';
  }
  try {
    const parsed = new URL(rawUrl);
    if (parsed.protocol === 'http:' || parsed.protocol === 'https:') {
      const host = parsed.hostname.replace(/^www\./i, '');
      return parsed.port ? `${host}:${parsed.port}` : host;
    }
    return rawUrl.replace(/\/+$/, '');
  } catch {
    return rawUrl;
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
