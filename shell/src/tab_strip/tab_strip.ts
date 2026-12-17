// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import './tab.js';
import './tab_group.js';
import './tab_group_menu.js';
import '//resources/cr_elements/cr_icon/cr_icon.js';
import '//resources/cr_elements/cr_icon_button/cr_icon_button.js';
import '//resources/cr_elements/icons.html.js';

import {assert, assertNotReachedCase} from '//resources/js/assert.js';
// Koan's own core events and commands (koan_shell_events.h).
// eslint-disable-next-line no-restricted-imports
import {addWebUiListener, removeWebUiListener} from '//resources/js/cr.js';
// eslint-disable-next-line no-restricted-imports
import type {WebUiListener} from '//resources/js/cr.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';
import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {Point} from '//resources/mojo/ui/gfx/geometry/mojom/geometry.mojom-webui.js';
import {TabStripService} from '/tab_strip_api/tab_strip_api.mojom-webui.js';
import type {TabStripServiceRemote} from '/tab_strip_api/tab_strip_api.mojom-webui.js';
import type {Tab, TabCreatedContainer, TabGroup} from '/tab_strip_api/tab_strip_api_data_model.mojom-webui.js';
import {OnDataChangedEventFieldTags, whichOnDataChangedEvent} from '/tab_strip_api/tab_strip_api_events.mojom-webui.js';
import type {OnCollectionCreatedEvent, OnDataChangedEvent, OnNodeMovedEvent, OnNodesClosedEvent, OnTabsCreatedEvent} from '/tab_strip_api/tab_strip_api_events.mojom-webui.js';
import type {NodeId, Position} from '/tab_strip_api/tab_strip_api_types.mojom-webui.js';
import {TabStripObservation} from '/tab_strip_api/tab_strip_observation.js';
import type {TabStripObserver} from '/tab_strip_api/tab_strip_observer.js';

import {pointAnchor, readDurationMs} from '../popover_place.js';
import type {PopoverAnchor} from '../popover_place.js';
import {DropTargetReceiver, DropTargetRegistrationRemote, TabDragService} from '../tab_drag_api.mojom-webui.js';
import type {DropTargetInterface, DropTargetRegistrationRemote as DropTargetRegistrationRemoteType, TabDragServiceRemote} from '../tab_drag_api.mojom-webui.js';
import type {Color} from '../tab_group_types.mojom-webui.js';

import type {TabAdded, TabClosed, TabUpdated} from './events.js';
import type {TabStripItem} from './items.js';
import type {TabElement} from './tab.js';
import {TabDragDelegate} from './tab_drag_delegate.js';
import type {TabDragHost} from './tab_drag_host.js';
import type {TabGroupMenuElement, TabGroupMenuTarget} from './tab_group_menu.js';
import {getCss} from './tab_strip.css.js';
import {getHtml} from './tab_strip.html.js';
import {DIVIDER_ID, TILE_DIVIDER_ID, TabTree} from './tab_tree.js';
import type {GroupRow, Row, Split, TabRow} from './tab_tree.js';

export interface TabStripElement {
  $: {
    groupMenu: TabGroupMenuElement,
    pinnedSection: HTMLElement,
    tabScroll: HTMLElement,
    tabstrip: HTMLElement,
    unpinnedList: HTMLElement,
  };
}

// url.mojom.Url arrives as a string in some bindings and as {url} in others.
export function urlString(url: unknown): string {
  return typeof url === 'string' ? url : (url as {url?: string})?.url ?? '';
}

// What the core says of a pinned tab beyond the tab strip API
// ("koan-pinned-tabs", src/browser/koan_shell_events.cc).
interface PinnedTabInfo {
  id: string;
  pinnedUrl: string;
  unloaded: boolean;
  tile: boolean;
}

// Tabs an agent drives, by handle ("koan-agent-tabs",
// src/browser/koan_agent_tabs.h).
type AgentTabIds = string[];

// Zen's Essentials grid: a column is at least 23.7% of the strip (four fit
// from ~230 px) and 48 px, with 4 px between; fewer tiles than that fill the
// width (zen-vertical-tabs.css, research/zen/behaviour/essentials-and-pinned.md).
const TILE_GAP = 4;
const TILE_MIN_WIDTH = 48;
const TILE_MIN_SHARE = 0.237;

// The grid's row gap (tab_strip.css, #tabstrip).
const ROW_GAP = 2;

// Scrolling draws rows in steps of this many.
const SCROLL_STEP_ROWS = 3;

// Sustained multi-frame bursts (moving 1000 tabs across windows, reopening a
// large group, opening a bookmark folder) stream structural events across
// dozens of frames. The first two frames flush on rAF (instant 1-frame feedback
// for normal actions and single-frame batches); if rebuilds keep arriving
// back-to-back within BURST_WINDOW_MS, further rebuilds coalesce onto a
// BURST_INTERVAL_MS timer so the sidebar doesn't rebuild and animate 60-120
// times a second while tabs stream in.
const BURST_WINDOW_MS = 250;
const BURST_INTERVAL_MS = 200;

// Rows of the list that aren't drawn stand in as one block of their height,
// so the list scrolls and its scrollbar sizes as if they were there.
export interface SpacerRow {
  type: 'spacer';
  id: string;
  height: number;
}

export type DrawnRow = Row|SpacerRow;

// Out-of-flow snapshot of a tab fading out while remaining rows FLIP up
// simultaneously (zero dead-gap pause).
export interface LeavingRow {
  row: TabRow;
  top: number;
  left: number;
  width: number;
  height: number;
  pinned: boolean;
  expiresAt: number;
}

// Chrome's "Choose a tab" page, the second half of a split until a tab is
// picked (chrome::kChromeUISplitViewNewTabPageURL).
const SPLIT_PICKER_URL =
    'chrome://tab-search.top-chrome/split_new_tab_page.html';

// A tab strip API node id is "<handle>:<type>"; Koan's core names tabs by
// their handle.
function tabHandle(id: string): string {
  return id.split(':')[0]!;
}

// Same page, ignoring the fragment (a web app's in-page state), as the core
// compares them (koan_pinned_tabs.cc).
function samePage(a: string, b: string): boolean {
  return a.split('#')[0] === b.split('#')[0];
}

function mergeMasked(
    old: Tab, change: Tab, mask: object): Tab {
  const merged = {...old} as unknown as {[field: string]: unknown};
  const source = change as unknown as {[field: string]: unknown};
  for (const [field, set] of Object.entries(mask)) {
    if (set) {
      merged[field] = source[field];
    }
  }
  merged['id'] = change.id;
  return merged as unknown as Tab;
}

export class TabStripElement extends CrLitElement implements
    TabStripObserver, TabDragHost, DropTargetInterface {
  static get is() {
    return 'webui-browser-tab-strip';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      items_: {
        type: Array,
      },
      activeTab_: {
        type: String,
        state: true,
      },
      dragInProgress_: {
        type: Boolean,
        reflect: true,
        attribute: 'drag-in-progress',
      },
      pinnedUnclipped_: {
        type: Boolean,
        reflect: true,
        attribute: 'pinned-unclipped',
      },
      scrollUnclipped_: {
        type: Boolean,
        reflect: true,
        attribute: 'scroll-unclipped',
      },
      inactiveFrame: {
        type: Boolean,
        reflect: true,
        attribute: 'inactive-frame',
      },
      pinnedInfo_: {
        type: Object,
        state: true,
      },
      agentTabs_: {
        type: Object,
        state: true,
      },
      stripWidth_: {
        type: Number,
        state: true,
      },
      focusRow_: {
        type: String,
        state: true,
      },
      leaving_: {
        type: Object,
        state: true,
      },
      openGroupMenuId_: {
        type: String,
        state: true,
      },
    };
  }

  // The rows drawn, top to bottom.
  protected accessor items_: Row[] = [];
  protected accessor leaving_ = new Map<string, LeavingRow>();
  protected accessor activeTab_: string = '';
  // The splits the page card was last told of ("splits-changed"), as JSON.
  private splits_ = '[]';
  protected accessor dragInProgress_ = false;
  protected accessor pinnedUnclipped_ = false;
  protected accessor scrollUnclipped_ = false;
  protected accessor inactiveFrame = false;
  // From the core: each pinned tab's pinned URL and whether it is unloaded,
  // by tab handle.
  protected accessor pinnedInfo_ = new Map<string, PinnedTabInfo>();
  // From the core: the tabs an agent drives now, by handle.
  protected accessor agentTabs_ = new Set<string>();
  // The strip's width, for the tiles' column count.
  protected accessor stripWidth_ = 0;
  // Tabs dropped on (or off) the tiles, by handle, until the core confirms:
  // they stay where they were dropped meanwhile.
  private tileOverride_ = new Map<string, boolean>();
  // Pinned tabs closed here and not yet confirmed unloaded by the core: they
  // dim at once.
  private closing_ = new Set<string>();
  private pinnedListener_: WebUiListener|null = null;
  private agentListener_: WebUiListener|null = null;

  private readonly tabStripService_: TabStripServiceRemote;
  private readonly tabDragService_: TabDragServiceRemote;
  private tabStripObservation_: TabStripObservation|undefined;
  private dragDelegate_ = new TabDragDelegate(this);
  private dropTargetReceiver_: DropTargetReceiver|null = null;
  private dropTargetRegistration_: DropTargetRegistrationRemoteType|null = null;
  private resizeObserver_: ResizeObserver|null = null;
  private tree_: TabTree|null = null;
  // Rows animating out in an out-of-flow overlay after a close or group collapse.
  private leavingTimer_ = 0;
  // A tab the user selected that the core hasn't confirmed yet: its row is
  // active from the click's own frame (shell/AGENTS.md, "Input never waits on
  // a round trip"). `pendingFrom_` is the tab active before it, whose stale
  // events are ignored until the core confirms.
  private pendingActive_ = '';
  private pendingFrom_ = '';
  private pendingTimer_ = 0;
  // Each row's box before an update, for the FLIP animation.
  private firstRects_ = new Map<string, DOMRect>();
  // Rows that just appeared in the list (a new tab): they slide in.
  private entering_ = new Set<string>();
  private enteringTimer_ = 0;
  // Child rows revealed by expanding a tab group, with stagger delay in ms.
  private groupEntering_ = new Map<string, number>();
  private groupEnteringTimer_ = 0;
  // Collapsed group IDs from the previous refresh, to detect expansions.
  private collapsedGroups_ = new Set<string>();
  // Tabs the core added since the last refresh: only their rows slide in.
  // "Not in the last row list" isn't enough: a press on a row (the drag it
  // may start) or a move reshuffles the list, and the row then slid in as if
  // new under the pointer.
  private added_ = new Set<string>();
  // The core's events change the tree at once; the rows are rebuilt from it
  // at most once a frame, however many events came (shell/AGENTS.md, "Work
  // follows what changed": deltas batched per frame). "Close other tabs" on
  // 1000 tabs rebuilt the list 1000 times, and tabs the browser adds one
  // by one arrive one task each (#835). Anything that reads the rows before
  // the frame (a render, a key, a drag, a close) brings them up to date
  // first (flushRows_()).
  private rebuildPending_ = false;
  // Tabs whose own data changed (title, icon, loading) since, when nothing
  // needs a rebuild: their rows are patched, in one copy of the list.
  private patched_ = new Map<string, Tab>();
  private flushFrame_ = 0;
  // One-shot fallback while document.hidden pauses rAF: keeps items_/tabCount_
  // fresh without polling while idle.
  private flushTimer_ = 0;
  // Set when flushing on visibilitychange so changes accumulated while hidden
  // do not replay stale fade-out / slide-in animations.
  private skipMotion_ = false;
  // Back-to-back structural rebuild tracking for sustained multi-frame bursts.
  private lastRebuildAt_ = 0;
  private burstCount_ = 0;

  // The list is virtual (shell/AGENTS.md, "Work follows what changed"): the
  // pinned section is always drawn; of the rest, only the rows within half
  // a screen of the viewport, plus the active, focused and dragged rows, are
  // in the DOM. Row heights are fixed per kind, so each row's place comes
  // from the list, not from layout.
  // Index in items_ of the first row below the pinned divider.
  private listStart_ = 0;
  // Top of each row from listStart_ on, from the first one's; one more entry
  // for the end of the list.
  private offsets_ = new Float64Array(1);
  // Where the first row below the pinned divider sits in the scrolled
  // content, measured after each render.
  private listTop_ = 0;
  private scrollTop_ = 0;
  private viewport_ = 0;
  private rowHeight_ = 32;
  private groupHeight_ = 36;
  // The unpinned rows drawn: [start, end) in items_.
  private range_ = {start: 0, end: 0};
  // Each row's index in items_, and each tab's place among the tabs (for
  // aria-posinset).
  private index_ = new Map<string, number>();
  private ordinal_ = new Map<string, number>();
  private tabCount_ = 0;
  private tileCount_ = 0;
  private pinnedCount_ = 0;
  // A row to bring into view on the next render, and where to scroll for it.
  private reveal_ = '';
  private scrollTarget_: {top: number, smooth: boolean}|null = null;
  // The row holding the keyboard focus (roving tabindex), and whether to
  // move focus to it once it is drawn.
  protected accessor focusRow_ = '';
  protected accessor openGroupMenuId_ = '';
  private focusPending_ = false;
  private initialized_ = false;

  constructor() {
    super();

    this.tabStripService_ = TabStripService.getRemote();
    this.tabDragService_ = TabDragService.getRemote();
  }

  override connectedCallback() {
    super.connectedCallback();

    this.tabStripObservation_ = new TabStripObservation(this);
    this.loadTabStripModel_(this.tabStripObservation_);
    this.pinnedListener_ = addWebUiListener(
        'koan-pinned-tabs',
        (tabs: PinnedTabInfo[]) => this.onPinnedTabs_(tabs));
    this.agentListener_ = addWebUiListener(
        'koan-agent-tabs',
        (ids: AgentTabIds) => this.agentTabs_ = new Set(ids));
    document.addEventListener('visibilitychange', this.onVisibilityChange_);
  }

  get dragInProgress(): boolean {
    return this.dragInProgress_;
  }

  hasOpenPopover(): boolean {
    return this.$.groupMenu?.isOpen() === true;
  }

  private onVisibilityChange_ = () => {
    if (document.hidden) {
      return;
    }
    // Returning from hidden: drop any leaving rows from before or during the
    // hidden period and flush pending changes without replaying animations.
    if (this.leaving_.size) {
      clearTimeout(this.leavingTimer_);
      this.leavingTimer_ = 0;
      this.leaving_ = new Map();
    }
    if (this.rebuildPending_ || this.patched_.size) {
      this.skipMotion_ = true;
      this.flushRows_();
    }
  };

  // Scrolling redraws when the rows to draw move by a few: each redraw then
  // builds a few rows, not a screenful in one frame.
  private onScroll_ = () => {
    this.scrollTop_ = this.$.tabScroll.scrollTop;
    this.updateScrolled_();
    if (this.dragInProgress_) {
      this.updateDragClip_();
    }
    const want = this.rangeAt_(this.scrollTop_);
    const {start, end} = this.range_;
    if (Math.abs(want.start - start) >= SCROLL_STEP_ROWS ||
        Math.abs(want.end - end) >= SCROLL_STEP_ROWS ||
        (want.start === this.listStart_ && start !== want.start) ||
        (want.end === this.offsets_.length - 1 + this.listStart_ &&
         end !== want.end)) {
      this.requestUpdate();
    }
  };

  private onPinnedScroll_ = () => {
    if (this.dragInProgress_) {
      this.updateDragClip_();
    }
  };

  private updateScrolled_() {
    this.$.tabScroll?.toggleAttribute('scrolled', this.$.tabScroll.scrollTop > 0);
  }

  private updateDragClip_() {
    if (!this.dragInProgress_) {
      this.pinnedUnclipped_ = false;
      this.scrollUnclipped_ = false;
      return;
    }
    const pinned = this.$.pinnedSection;
    const scroll = this.$.tabScroll;
    this.pinnedUnclipped_ = !!pinned && pinned.scrollTop === 0 &&
        pinned.scrollHeight <= pinned.clientHeight;
    this.scrollUnclipped_ = !!scroll && scroll.scrollTop === 0;
  }

  private async loadTabStripModel_(observation: TabStripObservation) {
    const tabSnapshot = await this.tabStripService_.getTabs();
    this.tree_ = new TabTree(tabSnapshot.tabStrip);
    this.refresh_();

    // Process initial tabs to identify the active tab and fire tab-added
    // events.
    for (const tab of this.tree_.tabs()) {
      if (tab.isActive) {
        this.setActiveTab_(tab.id);
      }
      this.fire<TabAdded>('tab-added', {id: tab.id, isActive: tab.isActive});
    }
    // The URL bar shows the active tab's address now, not on its next change
    // (a shell reload finds the page already loaded).
    const active = this.tree_.tab(this.activeTab_);
    if (active) {
      this.fire<TabUpdated>('tab-updated', active);
    }

    // Now initial state is processed, start listening to events.
    observation.bind(tabSnapshot.stream.handle);
    this.initialized_ = true;

    // The initial data load should contain at least one active tab.
    assert(this.activeTab_ !== '', 'initial snapshot contains no active tab');
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    if (this.flushFrame_) {
      cancelAnimationFrame(this.flushFrame_);
      this.flushFrame_ = 0;
    }
    if (this.flushTimer_) {
      clearTimeout(this.flushTimer_);
      this.flushTimer_ = 0;
    }
    document.removeEventListener('visibilitychange', this.onVisibilityChange_);
    this.tabStripObservation_ = undefined;
    if (this.pinnedListener_) {
      removeWebUiListener(this.pinnedListener_);
      this.pinnedListener_ = null;
    }
    if (this.agentListener_) {
      removeWebUiListener(this.agentListener_);
      this.agentListener_ = null;
    }
    this.$.tabScroll?.removeEventListener('scroll', this.onScroll_);
    this.$.pinnedSection?.removeEventListener('scroll', this.onPinnedScroll_);
    clearTimeout(this.leavingTimer_);
    clearTimeout(this.enteringTimer_);
    clearTimeout(this.groupEnteringTimer_);
    if (this.resizeObserver_) {
      this.resizeObserver_.disconnect();
      this.resizeObserver_ = null;
    }
    if (this.dropTargetReceiver_) {
      this.dropTargetReceiver_.$.close();
      this.dropTargetReceiver_ = null;
    }
    if (this.dropTargetRegistration_) {
      this.dropTargetRegistration_.$.close();
      this.dropTargetRegistration_ = null;
    }
  }


  // TabStripObserver impl:
  onTabsCreated(tabsCreatedEvent: OnTabsCreatedEvent) {
    const tabsCreated: TabCreatedContainer[] = tabsCreatedEvent.tabs;
    tabsCreated.forEach(container => {
      this.addTab(container.tab, container.position);
    });
  }

  onNodesClosed(nodesClosedEvent: OnNodesClosedEvent) {
    nodesClosedEvent.nodeIds.forEach(nodeId => {
      this.removeItem(nodeId);
    });
  }

  override update(changedProperties: PropertyValues<this>) {
    // First: where every drawn row is now, before the DOM changes.
    if (changedProperties.has('items_' as keyof TabStripElement)) {
      this.firstRects_.clear();
      for (const el of this.shadowRoot.querySelectorAll<HTMLElement>('[data-row]')) {
        this.firstRects_.set(el.dataset['row']!, el.getBoundingClientRect());
      }
    }
    super.update(changedProperties);
    this.dragDelegate_.onUpdate();
  }

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties);
    // A render for any reason draws the tree as it is now.
    this.flushRows_();

    if (changedProperties.has('activeTab_' as keyof TabStripElement)) {
      const previous =
          changedProperties.get('activeTab_' as keyof TabStripElement) as
          string | undefined;
      this.syncActiveRows_(previous ?? '');
      this.reveal_ = this.activeTab_;
    }
    // Which rows to draw: those near the viewport, or near where it is
    // about to scroll to bring a row into view (the active tab, the focused
    // one), so the row is there in the frame the scroll lands.
    this.scrollTarget_ = null;
    if (this.reveal_ && this.viewport_) {
      this.scrollTarget_ = this.scrollFor_(this.reveal_);
      this.reveal_ = '';
    }
    // A glide passes over the rows between; a jump doesn't.
    const there = this.scrollTarget_ && this.rangeAt_(this.scrollTarget_.top);
    this.range_ = there && !this.scrollTarget_!.smooth ?
        there :
        this.rangeAt_(this.scrollTop_);
    if (there) {
      this.range_ = {
        start: Math.min(this.range_.start, there.start),
        end: Math.max(this.range_.end, there.end),
      };
    }
  }

  protected override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties);
    this.$.tabScroll.addEventListener('scroll', this.onScroll_, {passive: true});
    this.$.pinnedSection.addEventListener(
        'scroll', this.onPinnedScroll_, {passive: true});
    this.registerDropTarget_();
  }

  // Last, Invert, Play: rows and tiles that moved slide from where they
  // were, and one that turned from a row into a tile (or back) grows or
  // shrinks from its old box, on the compositor (transform only). Only
  // drawn rows take part; a row that comes into view by scrolling has no
  // "before" and doesn't move.
  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties);
    this.measureList_();
    this.playMoves_();
    if (this.scrollTarget_) {
      const {top, smooth} = this.scrollTarget_;
      this.scrollTarget_ = null;
      this.$.tabScroll.scrollTo({
        top,
        behavior: smooth && this.motionDuration_() ? 'smooth' : 'instant',
      });
      this.scrollTop_ = this.$.tabScroll.scrollTop;
    }
    this.updateScrolled_();
    if (this.dragInProgress_) {
      this.updateDragClip_();
    }
    if (this.focusPending_) {
      this.focusPending_ = false;
      this.getRowElementForDrag(this.focusRow_)?.focus({preventScroll: true});
    }
  }

  private playMoves_() {
    if (this.firstRects_.size === 0) {
      return;
    }
    const duration = this.motionDuration_();
    if (!duration) {
      this.firstRects_.clear();
      return;
    }
    const easing = getComputedStyle(this).getPropertyValue('--koan-ease-out')
                       .trim() ||
        'cubic-bezier(0.22, 1, 0.36, 1)';
    // The dragged row follows the pointer instead, and a cancelling row runs
    // its own settle animation once restored.
    const dragged = this.dragDelegate_.draggedTabId;
    const settling = this.dragDelegate_.settlingTabId;
    for (const el of this.shadowRoot.querySelectorAll<HTMLElement>('[data-row]')) {
      if (el.dataset['row'] === dragged || el.dataset['row'] === settling) {
        continue;
      }
      const first = this.firstRects_.get(el.dataset['row']!);
      if (first === undefined) {
        continue;  // A new row: it animates in by itself (tab.css).
      }
      const last = el.getBoundingClientRect();
      if (!last.width || !last.height || !first.width || !first.height) {
        continue;  // Shown or hidden (a divider), not moved.
      }
      const dx = first.left - last.left;
      const dy = first.top - last.top;
      const sx = first.width / last.width;
      const sy = first.height / last.height;
      if (Math.abs(dx) < 0.5 && Math.abs(dy) < 0.5 &&
          Math.abs(sx - 1) < 0.01 && Math.abs(sy - 1) < 0.01) {
        continue;
      }
      el.animate(
          [
            {
              transformOrigin: '0 0',
              transform: `translate(${dx}px, ${dy}px) scale(${sx}, ${sy})`,
            },
            {transformOrigin: '0 0', transform: 'none'},
          ],
          {duration, easing});
    }
    this.firstRects_.clear();
  }

  // Virtual list -------------------------------------------------------------

  // Measures row and group header heights from the drawn DOM. Unpinned rows
  // live in their own #tabScroll container, so listTop_ is always 0.
  private measureList_() {
    const row = this.$.unpinnedList.querySelector<HTMLElement>(
        'webui-browser-tab:not([tile]):not([leaving])');
    const group = this.shadowRoot.querySelector<HTMLElement>(
        'webui-browser-tab-group');
    const rowHeight = row?.offsetHeight || this.rowHeight_;
    const groupHeight = group?.offsetHeight || this.groupHeight_;
    if (this.listTop_ === 0 && rowHeight === this.rowHeight_ &&
        groupHeight === this.groupHeight_) {
      return;
    }
    this.listTop_ = 0;
    if (rowHeight !== this.rowHeight_ || groupHeight !== this.groupHeight_) {
      this.rowHeight_ = rowHeight;
      this.groupHeight_ = groupHeight;
      this.indexItems_(this.items_);
    }
    this.requestUpdate();
  }

  // The index of the row at `y` (from the list's top), clamped to the list.
  private rowAt_(y: number): number {
    const offsets = this.offsets_;
    let lo = 0;
    let hi = offsets.length - 2;
    while (lo < hi) {
      const mid = (lo + hi + 1) >> 1;
      if (offsets[mid]! <= y) {
        lo = mid;
      } else {
        hi = mid - 1;
      }
    }
    return Math.max(0, lo);
  }

  // The rows to draw with the list scrolled to `scrollTop`: half a screen
  // above the viewport, the viewport and half a screen below.
  private rangeAt_(scrollTop: number): {start: number, end: number} {
    const count = this.offsets_.length - 1;
    if (count <= 0) {
      return {start: this.listStart_, end: this.listStart_};
    }
    const view = this.viewport_ || window.innerHeight;
    return {
      start: this.listStart_ + this.rowAt_(scrollTop - view / 2),
      end: this.listStart_ +
          Math.min(count, this.rowAt_(scrollTop + view + view / 2) + 1),
    };
  }

  // Where to scroll #tabScroll so unpinned row `id` is in full view, or null
  // when it already is (pinned rows scroll inside #pinnedSection directly).
  private scrollFor_(id: string): {top: number, smooth: boolean}|null {
    const i = this.index_.get(id);
    if (i === undefined) {
      return null;
    }
    if (i < this.listStart_) {
      const el = this.getRowElementForDrag(id);
      if (el) {
        el.scrollIntoView({block: 'nearest'});
      }
      return null;
    }
    const k = i - this.listStart_;
    const top = this.offsets_[k]!;
    const height = this.offsets_[k + 1]! - this.offsets_[k]! - ROW_GAP;
    const view = this.viewport_;
    const now = this.scrollTop_;
    // Some room around it, so the row isn't flush with the edge.
    const margin = this.rowHeight_ / 2;
    let target: number;
    if (top < now) {
      target = top - margin;
    } else if (top + height > now + view) {
      target = top + height - view + margin;
    } else {
      return null;
    }
    target = Math.max(0, Math.round(target));
    return {top: target, smooth: Math.abs(target - now) < view};
  }

  // Essentials tiles, their divider, and pinned rows (fixed above #pinnedDivider).
  protected pinnedRows_(): Row[] {
    return this.items_.slice(0, Math.max(0, this.listStart_ - 1));
  }

  protected leavingPinnedRows_(): LeavingRow[] {
    return [...this.leaving_.values()].filter(r => r.pinned);
  }

  protected leavingUnpinnedRows_(): LeavingRow[] {
    return [...this.leaving_.values()].filter(r => !r.pinned);
  }

  // Unpinned rows in range plus the active, focused and dragged rows, with a
  // spacer for each run of rows not drawn.
  protected unpinnedDrawnRows_(): DrawnRow[] {
    const items = this.items_;
    const listStart = this.listStart_;
    const {start, end} = this.range_;
    const rows: DrawnRow[] = [];
    const extra = new Set<number>();
    for (const id
             of [this.activeTab_, this.focusRow_, this.openGroupMenuId_,
                 this.dragDelegate_.draggedTabId ?? '']) {
      const i = this.index_.get(id);
      if (i !== undefined && i >= listStart && (i < start || i >= end)) {
        extra.add(i);
      }
    }
    const runs: Array<[number, number]> = [[start, end]];
    for (const i of extra) {
      runs.push([i, i + 1]);
    }
    runs.sort((a, b) => a[0] - b[0]);
    let cursor = listStart;
    let spacers = 0;
    const spacer = (to: number) => {
      const height = this.offsets_[to - listStart]! -
          this.offsets_[cursor - listStart]! - ROW_GAP;
      rows.push({type: 'spacer', id: `spacer-${spacers++}`, height});
    };
    for (const [from, to] of runs) {
      if (from >= to) {
        continue;
      }
      if (from > cursor) {
        spacer(from);
      }
      for (let i = from; i < to; ++i) {
        rows.push(items[i]!);
      }
      cursor = to;
    }
    if (cursor < items.length) {
      spacer(items.length);
    }
    return rows;
  }

  // Indexes `items` (each row's place, each tab's number, group rail caps,
  // counts, and virtual offsets), and makes the active tab's row the only
  // active one, so a pending selection shows whatever the core sent.
  private indexItems_(items: Row[]) {
    this.index_.clear();
    this.ordinal_.clear();
    let listStart = items.length;
    let tabs = 0;
    let tiles = 0;
    let pinned = 0;
    for (let i = 0; i < items.length; ++i) {
      const row = items[i]!;
      this.index_.set(row.id, i);
      if (row.id === DIVIDER_ID) {
        listStart = i + 1;
      }
      if (row.type !== 'tab') {
        continue;
      }
      this.ordinal_.set(row.id, ++tabs);
      tiles += row.tile ? 1 : 0;
      pinned += row.pinned ? 1 : 0;
      const active = row.id === this.activeTab_;
      let groupPos: TabRow['groupPos'] = undefined;
      if (row.groupId) {
        const prev = i > 0 ? items[i - 1] : undefined;
        const next = i + 1 < items.length ? items[i + 1] : undefined;
        const prevSame = prev?.type === 'tab' && prev.groupId === row.groupId;
        const nextSame = next?.type === 'tab' && next.groupId === row.groupId;
        groupPos = !prevSame && !nextSame ? 'only' :
            !prevSame                     ? 'first' :
            !nextSame                     ? 'last' :
                                            'middle';
      }
      if (row.tabData.isActive !== active || row.groupPos !== groupPos) {
        items[i] = {
          ...row,
          groupPos,
          tabData: row.tabData.isActive === active ?
              row.tabData :
              {...row.tabData, isActive: active},
        };
      }
    }
    this.listStart_ = listStart;
    this.tabCount_ = tabs;
    this.tileCount_ = tiles;
    this.pinnedCount_ = pinned;
    const count = items.length - listStart;
    const offsets = new Float64Array(count + 1);
    for (let k = 0; k < count; ++k) {
      const row = items[listStart + k]!;
      const splitGap = row.type === 'tab' && row.split === 'end' ? 4 : 0;
      offsets[k + 1] = offsets[k]! +
          (row.type === 'group' ? this.groupHeight_ : this.rowHeight_) +
          ROW_GAP + splitGap;
    }
    this.offsets_ = offsets;
  }

  // The rows of the tab that was active and the one that is now, redrawn
  // alone.
  private syncActiveRows_(previous: string) {
    let items: Row[]|null = null;
    for (const id of [previous, this.activeTab_]) {
      const i = this.index_.get(id);
      const row = i === undefined ? undefined : this.items_[i];
      const active = id === this.activeTab_;
      if (row?.type !== 'tab' || row.tabData.isActive === active) {
        continue;
      }
      items ??= [...this.items_];
      items[i!] = {...row, tabData: {...row.tabData, isActive: active}};
    }
    if (items) {
      this.items_ = items;
    }
  }

  // Keyboard (roving tabindex): the list is one stop, on the focused row or
  // else the active tab; arrows, Home and End move along it, Enter or Space
  // selects, Delete closes. A group header is a button: Enter or Space
  // folds it.
  protected tabIndexFor_(id: string): number {
    return (this.focusRow_ || this.activeTab_) === id ? 0 : -1;
  }

  protected tabNumber_(id: string): number {
    return this.ordinal_.get(id) ?? 0;
  }

  protected tabTotal_(): number {
    return this.tabCount_;
  }

  private rowIdIn_(e: Event): string {
    for (const el of e.composedPath()) {
      if (el instanceof HTMLElement && el.dataset['row'] &&
          this.$.tabstrip.contains(el)) {
        return el.dataset['row'];
      }
    }
    return '';
  }

  protected onTabstripFocusin_(e: FocusEvent) {
    const id = this.rowIdIn_(e);
    if (id) {
      this.focusRow_ = id;
    }
  }

  protected onTabstripFocusout_(e: FocusEvent) {
    // A key moved the focus far: the row it left is no longer drawn.
    if (this.focusPending_) {
      return;
    }
    const to = e.relatedTarget;
    if (!(to instanceof Node) || !this.shadowRoot.contains(to)) {
      this.focusRow_ = '';
    }
  }

  // The next row a key can land on from index `from`, going `step`.
  private focusableFrom_(from: number, step: number): string {
    for (let i = from + step; i >= 0 && i < this.items_.length; i += step) {
      const row = this.items_[i]!;
      if (row.type === 'tab' || row.type === 'group') {
        return row.id;
      }
    }
    return '';
  }

  protected onTabstripKeydown_(e: KeyboardEvent) {
    if (e.altKey || e.ctrlKey || e.metaKey) {
      return;
    }
    this.flushRows_();
    const id = this.rowIdIn_(e);
    const i = this.index_.get(id);
    if (i === undefined) {
      return;
    }
    const row = this.items_[i]!;
    let next = '';
    switch (e.key) {
      case 'ArrowDown':
        next = this.focusableFrom_(i, 1);
        break;
      case 'ArrowUp':
        next = this.focusableFrom_(i, -1);
        break;
      case 'Home':
        next = this.focusableFrom_(-1, 1);
        break;
      case 'End':
        next = this.focusableFrom_(this.items_.length, -1);
        break;
      case 'Enter':
      case ' ':
        if (row.type !== 'tab') {
          return;  // The group header's own button.
        }
        e.preventDefault();
        this.activateTab(id);
        return;
      case 'Delete':
        if (row.type !== 'tab') {
          return;
        }
        e.preventDefault();
        // Focus stays in the list, on the row that takes its place.
        next = this.focusableFrom_(i, 1) || this.focusableFrom_(i, -1);
        this.closeTab_(id);
        break;
      case 'ContextMenu':
      case 'F10':
        if (e.key === 'F10' && !e.shiftKey) {
          return;
        }
        if (row.type !== 'group') {
          return;
        }
        e.preventDefault();
        this.openGroupMenuForElement_(id, /*focusName=*/ false);
        return;
      default:
        return;
    }
    e.preventDefault();
    if (next) {
      this.focusRow_ = next;
      this.reveal_ = next;
      this.focusPending_ = true;
      this.requestUpdate();
    }
  }

  private async registerDropTarget_() {
    this.dropTargetReceiver_ = new DropTargetReceiver(this);
    const pendingRemote = this.dropTargetReceiver_.$.associateAndPassRemote();

    this.dropTargetRegistration_ = new DropTargetRegistrationRemote();
    const pendingReceiver =
        this.dropTargetRegistration_.$.associateAndPassReceiver();

    await this.tabDragService_.registerDropTarget(
        pendingRemote, pendingReceiver);
    this.setupResizeObserver_();
  }

  private setupResizeObserver_() {
    this.resizeObserver_ = new ResizeObserver(() => {
      const scrollHeight = this.$.tabScroll.clientHeight;
      if (scrollHeight !== this.viewport_) {
        this.viewport_ = scrollHeight;
        this.requestUpdate();
      }
      this.updateDropTargetBounds();
    });
    this.resizeObserver_.observe(this);
    this.resizeObserver_.observe(this.$.tabstrip);
    this.resizeObserver_.observe(this.$.tabScroll);
    this.resizeObserver_.observe(this.$.pinnedSection);
  }

  updateDropTargetBounds() {
    if (!this.dropTargetRegistration_) {
      return;
    }
    const hostRect = this.getBoundingClientRect();
    const tabstripRect = this.$.tabstrip.getBoundingClientRect();
    const x = tabstripRect.left;
    const y = tabstripRect.top;
    const width = Math.max(0, hostRect.right - tabstripRect.left);
    const height = tabstripRect.height;
    this.stripWidth_ = this.$.pinnedSection.clientWidth || tabstripRect.width;

    this.dropTargetRegistration_.onBoundsChanged({
      x: Math.round(x),
      y: Math.round(y),
      width: Math.round(width),
      height: Math.round(height),
    });

    this.dragDelegate_.onRecalculateBounds();
  }

  /* TODO(webium): get this working.
  private onTabGroupStateChanged_(tabId: NodeId, _: number, groupId?: NodeId) {
    this.tabStrip_.setTabGroupForTab_(tabId, groupId);
  }
  */

  onDataChanged(onDataChangedEvent: OnDataChangedEvent) {
    const tag = whichOnDataChangedEvent(onDataChangedEvent);
    switch (tag) {
      case OnDataChangedEventFieldTags.TAB:
        this.updateTab(
            onDataChangedEvent.tab!.data, onDataChangedEvent.tab!.mask);
        break;
      case OnDataChangedEventFieldTags.TAB_GROUP:
        this.updateTabGroup(onDataChangedEvent.tabGroup!.data);
        break;
      case OnDataChangedEventFieldTags.SPLIT_TAB: {
        const split = onDataChangedEvent.splitTab!.data;
        this.tree_?.updateSplit(split.id, split.data);
        this.fireSplits_();
        this.scheduleRebuild_();
        break;
      }
      default:
        assertNotReachedCase(
            tag, `Received unknown OnDataChangedEvent tag: ${tag}`);
    }
  }

  // A group or split moved in from another window comes as one collection
  // with its tabs in it, and no onTabsCreated: the page card hears of those
  // tabs here, after the splits (content_region.ts draws a split once both of
  // its tabs are known).
  onCollectionCreated(event: OnCollectionCreatedEvent) {
    if (!this.tree_) {
      return;
    }
    const id = this.tree_.insertCollection(event.collection, event.position);
    this.fireSplits_();
    this.scheduleRebuild_();
    for (const tabId of this.tree_.tabIdsIn(id)) {
      this.tabArrived_(this.tree_.tab(tabId)!);
    }
    const group = event.collection.data.tabGroup;
    if (this.initialized_ && group && !document.hidden && !this.inBurst_() &&
        group.data.title === '' && !group.data.isCollapsed) {
      this.autoOpenGroupMenu_(group.id);
    }
  }

  onNodeMoved(event: OnNodeMovedEvent) {
    this.tree_?.move(event.id, event.to);
    this.fireSplits_();
    this.scheduleRebuild_();
  }

  // End TabStripObserver impl:

  private addTab(tab: Tab, position: Position) {
    this.added_.add(tab.id);
    this.tree_?.insertTab(tab, position);
    this.fireSplits_();
    this.scheduleRebuild_();
    this.tabArrived_(tab);
  }

  private tabArrived_(tab: Tab) {
    if (tab.isActive) {
      this.setActiveTab_(tab.id);
    }

    this.fire<TabAdded>('tab-added', {
      id: tab.id,
      isActive: tab.isActive,
    });
  }

  // A pinned tab isn't closed: the core sends it back to its pinned URL and
  // unloads it (koan_pinned_tabs.h). It dims at once; the core confirms.
  protected onTabCloseClick(e: CustomEvent<{id: string}>) {
    this.closeTab_(e.detail.id);
  }

  private closeTab_(id: string) {
    this.flushRows_();
    if (!this.isPinned_(id)) {
      this.tabStripService_.closeNodes([id]);
      return;
    }
    // eslint-disable-next-line no-restricted-properties
    chrome.send('koanClosePinnedTab', [tabHandle(id)]);
    this.closing_.add(id);
    this.requestUpdate();
  }

  // The "back to pinned page" button of a pinned tab away from it: the tab
  // goes back and is selected.
  protected onTabResetClick_(e: CustomEvent<{id: string}>) {
    // eslint-disable-next-line no-restricted-properties
    chrome.send('koanResetPinnedTab', [tabHandle(e.detail.id)]);
    this.activateTab(e.detail.id);
  }

  protected onTabMuteClick_(e: CustomEvent<{id: string, muted: boolean}>) {
    // eslint-disable-next-line no-restricted-properties
    chrome.send('koanSetTabMuted', [tabHandle(e.detail.id), e.detail.muted]);
  }

  private onPinnedTabs_(tabs: PinnedTabInfo[]) {
    this.pinnedInfo_ = new Map(tabs.map(tab => [tab.id, tab]));
    this.closing_.clear();
    this.tileOverride_.clear();
    if (!this.dragInProgress_) {
      this.scheduleRebuild_();  // Tiles may have changed.
    }
  }

  private isPinned_(id: string): boolean {
    const row = this.items_[this.index_.get(id) ?? -1];
    return row?.type === 'tab' && row.pinned;
  }

  // An agent drives this tab (the core says which).
  protected isAgent_(row: TabRow): boolean {
    return this.agentTabs_.has(tabHandle(row.id));
  }

  // An agent drives a tab in this group, shown on its header even while
  // the group is collapsed (OpenCode Browse folds its "Agents" group away).
  protected isAgentGroup_(row: GroupRow): boolean {
    return !!this.tree_ &&
        this.tree_.tabIdsIn(row.id).some(id => this.agentTabs_.has(tabHandle(id)));
  }

  // A pinned tab that holds no page now (and isn't the one shown).
  protected isUnloaded_(row: TabRow): boolean {
    if (!row.pinned || row.tabData.isActive) {
      return false;
    }
    return this.closing_.has(row.id) ||
        !!this.pinnedInfo_.get(tabHandle(row.id))?.unloaded;
  }

  // A pinned tab showing another page than its pinned one.
  protected isAway_(row: TabRow): boolean {
    const pinnedUrl =
        row.pinned ? this.pinnedInfo_.get(tabHandle(row.id))?.pinnedUrl : '';
    return !!pinnedUrl && !samePage(urlString(row.tabData.url), pinnedUrl);
  }

  // Closing an unloaded pinned tab already on its page would do nothing.
  protected isClosable_(row: TabRow): boolean {
    return !(this.isUnloaded_(row) && !this.isAway_(row));
  }

  protected hasPinned_(): boolean {
    return this.pinnedCount_ > 0;
  }

  protected hasTiles_(): boolean {
    return this.tileCount_ > 0;
  }

  private isTile_(id: string): boolean {
    const handle = tabHandle(id);
    return this.tileOverride_.get(handle) ??
        !!this.pinnedInfo_.get(handle)?.tile;
  }

  // As many columns as fit (Zen's rule), never more than there are tiles.
  protected tileColumns_(): number {
    const tiles = this.tileCount_;
    const width = this.stripWidth_;
    const fit = Math.floor(
        (width + TILE_GAP) /
        (Math.max(width * TILE_MIN_SHARE, TILE_MIN_WIDTH) + TILE_GAP));
    return Math.max(1, Math.min(tiles, fit || 1));
  }

  activateTab(tabId: NodeId) {
    // The row turns active now, as pending; the core's event confirms it
    // (setActiveTab_()). If the core never does, the strip goes back to the
    // tab it last reported, so the UI can't stay out of step with the
    // TabStripModel.
    if (tabId !== this.activeTab_) {
      if (!this.pendingActive_) {
        this.pendingFrom_ = this.activeTab_;
      }
      this.pendingActive_ = tabId;
      this.activeTab_ = tabId;
      clearTimeout(this.pendingTimer_);
      this.pendingTimer_ = setTimeout(() => {
        this.pendingActive_ = '';
        this.activeTab_ = this.pendingFrom_;
      }, 1000);
    }
    this.tabStripService_.activateTab(tabId);
  }

  // TODO(webium): implement this.
  // private setTabGroupForTab(/*tabId*/ _: NodeId, /*groupId*/ _2?: NodeId) {
  //}

  private updateTabGroup(group: TabGroup) {
    this.tree_?.updateGroup(group.id, group.data);
    this.syncGroupMenu_();
    this.scheduleRebuild_();
  }

  private groupMenuTarget_(id: string): TabGroupMenuTarget|null {
    const data = this.tree_?.group(id);
    if (!data) {
      return null;
    }
    return {
      id,
      title: data.title,
      color: data.color,
      isCollapsed: data.isCollapsed,
      tabCount: this.tree_!.tabIdsIn(id).length,
    };
  }

  private syncGroupMenu_() {
    const id = this.$.groupMenu?.openGroupId;
    if (!id) {
      return;
    }
    this.$.groupMenu.sync(this.groupMenuTarget_(id));
  }

  private openGroupMenuForElement_(id: string, focusName: boolean) {
    const target = this.groupMenuTarget_(id);
    if (!target) {
      return;
    }
    const el = this.getRowElementForDrag(id);
    const rect = el?.getBoundingClientRect();
    if (!rect || (!rect.width && !rect.height)) {
      return;
    }
    this.openGroupMenuId_ = id;
    this.$.groupMenu.open(target, rect, {focusName, gap: 4});
  }

  private async autoOpenGroupMenu_(id: string) {
    this.reveal_ = id;
    this.flushRows_();
    await this.updateComplete;
    if (!this.isConnected || document.hidden || !this.tree_?.group(id)) {
      return;
    }
    this.openGroupMenuForElement_(id, /*focusName=*/ true);
  }

  protected onGroupMenu_(
      e: CustomEvent<{
        id: string,
        x?: number,
        y?: number,
        anchor?: PopoverAnchor,
        focusName?: boolean,
      }>) {
    const {id, x, y, anchor, focusName} = e.detail;
    const target = this.groupMenuTarget_(id);
    if (!target) {
      return;
    }
    const menuAnchor = anchor ?? pointAnchor(x ?? 0, y ?? 0);
    this.openGroupMenuId_ = id;
    this.$.groupMenu.open(target, menuAnchor, {
      focusName: !!focusName,
      gap: anchor ? 4 : 0,
    });
  }

  protected onGroupMenuKoanPopoverClosed_(e: Event) {
    e.stopPropagation();
    this.openGroupMenuId_ = '';
    this.fire('koan-popover-closed');
  }

  // A group header's click: collapse or expand it in Chrome; the change comes
  // back as a data-changed event.
  protected onGroupToggle_(e: CustomEvent<{id: string}>) {
    const data = this.tree_?.group(e.detail.id);
    if (!data) {
      return;
    }
    this.tabStripService_.update(
        {
          tabGroup: {
            id: e.detail.id,
            data: {...data, isCollapsed: !data.isCollapsed},
            isEphemeral: false,
          },
        },
        ['is_collapsed']);
  }

  protected onGroupUpdateTitle_(e: CustomEvent<{id: string, title: string}>) {
    const {id, title} = e.detail;
    const data = this.tree_?.group(id);
    if (!data) {
      return;
    }
    this.tabStripService_.update(
        {
          tabGroup: {
            id,
            data: {...data, title},
            isEphemeral: false,
          },
        },
        ['title']);
  }

  protected onGroupUpdateColor_(e: CustomEvent<{id: string, color: Color}>) {
    const {id, color} = e.detail;
    const data = this.tree_?.group(id);
    if (!data) {
      return;
    }
    this.tabStripService_.update(
        {
          tabGroup: {
            id,
            data: {...data, color},
            isEphemeral: false,
          },
        },
        ['color']);
  }

  protected onGroupNewTab_(e: CustomEvent<{id: string}>) {
    if (!this.tree_) {
      return;
    }
    const {id} = e.detail;
    const path = this.tree_.pathTo(id);
    if (!path) {
      return;
    }
    const groupTabs = this.tree_.tabIdsIn(id);
    const allTabs = this.tree_.tabs();
    const lastIdx = groupTabs.length ?
        allTabs.findIndex(t => t.id === groupTabs[groupTabs.length - 1]) :
        -1;
    this.tabStripService_.createTabAt(
        {
          path: {components: path},
          index: lastIdx >= 0 ? lastIdx + 1 : allTabs.length,
        },
        null);
  }

  protected async onGroupUngroup_(e: CustomEvent<{id: string}>) {
    if (!this.tree_) {
      return;
    }
    const groupTabs = this.tree_.tabIdsIn(e.detail.id);
    if (!groupTabs.length) {
      return;
    }
    const startUnpinned = this.tree_.unpinnedTabIds().indexOf(groupTabs[0]!);
    if (startUnpinned < 0) {
      return;
    }
    for (let i = 0; i < groupTabs.length; ++i) {
      await this.tabStripService_.moveNode(
          groupTabs[i]!, {path: {components: []}, index: startUnpinned + i});
    }
  }

  protected onGroupClose_(e: CustomEvent<{id: string}>) {
    this.tabStripService_.closeNodes([e.detail.id]);
  }

  // Only the fields the change's mask marks are new; the rest keep what the
  // tab had.
  private updateTab(change: Tab, mask?: object) {
    const old = this.tree_?.tab(change.id);
    const updated = !!old;
    const tab: Tab = old && mask ? mergeMasked(old, change, mask) : change;
    this.tree_?.updateTab(tab);
    // A tab's own change (title, icon, loading) redraws its row alone. Only
    // a change of which tab is active can show or hide a row: a collapsed
    // group shows its active tab. A rebuild already pending reads the tree,
    // and the index isn't up to date until it has run.
    if (!this.rebuildPending_) {
      const i = this.index_.get(tab.id);
      const row = i === undefined ? undefined : this.items_[i];
      const activeChanged = !!old && old.isActive !== tab.isActive;
      if (row?.type === 'tab' && !(activeChanged && row.groupId)) {
        this.patched_.set(tab.id, tab);
        this.queueFlush_();
      } else if (row || activeChanged) {
        this.scheduleRebuild_();
      }
    }

    if (updated) {
      if (tab.isActive) {
        this.setActiveTab_(tab.id);
      }
      this.fire<TabUpdated>('tab-updated', tab);
    }
  }

  // A group or split moved out to another window goes as one node, so every
  // tab under it is closed here for the page card.
  private removeItem(id: NodeId) {
    const tabIds = this.tree_?.tabIdsIn(id) ?? [];
    this.tree_?.remove(id);
    this.syncGroupMenu_();
    // Keep contentRegion.splits_ in sync before 'tab-closed' fires so closing
    // a split pane never leaves a stale split pointing at a dead tab id.
    this.fireSplits_();
    this.scheduleRebuild_();
    for (const tabId of tabIds) {
      this.fire<TabClosed>('tab-closed', tabId);
    }
  }

  // Rows from the tree, plus rows that just disappeared (a closed tab, the
  // tabs of a group that collapsed): those stay drawn for one animation,
  // fading out, while the rows around them slide into place.
  // The page card shows both tabs of a split (content_region.ts); it hears
  // of the window's splits synchronously at structural tree changes (O(splits),
  // O(1) when empty) so contentRegion never sees a stale split on tab events.
  private fireSplits_() {
    if (!this.tree_) {
      return;
    }
    if (!this.tree_.hasSplits() && this.splits_ === '[]') {
      return;
    }
    const splits = this.tree_.splits();
    const json = JSON.stringify(splits);
    if (json !== this.splits_) {
      this.splits_ = json;
      this.fire<Split[]>('splits-changed', splits);
    }
  }

  private scheduleRebuild_() {
    this.rebuildPending_ = true;
    this.queueFlush_();
  }

  private inBurst_(): boolean {
    return this.burstCount_ >= 2 &&
        performance.now() - this.lastRebuildAt_ < BURST_WINDOW_MS;
  }

  private queueFlush_() {
    const inBurst = this.rebuildPending_ && this.inBurst_();
    if (document.hidden || inBurst) {
      // rAF pauses while minimised or occluded, and sustained multi-frame
      // bursts would otherwise rebuild on every 60-120 Hz frame while the
      // browser streams hundreds of tabs in: coalesce onto a one-shot timer.
      if (this.flushFrame_) {
        cancelAnimationFrame(this.flushFrame_);
        this.flushFrame_ = 0;
      }
      if (!this.flushTimer_) {
        this.flushTimer_ = setTimeout(() => {
          this.flushTimer_ = 0;
          this.flushRows_();
        }, document.hidden ? 100 : BURST_INTERVAL_MS);
      }
      return;
    }
    if (!this.flushFrame_ && !this.flushTimer_) {
      this.flushFrame_ = requestAnimationFrame(() => {
        this.flushFrame_ = 0;
        this.flushRows_();
      });
    }
  }

  // Applies the events since the last frame to the rows now.
  private flushRows_() {
    if (this.flushFrame_) {
      cancelAnimationFrame(this.flushFrame_);
      this.flushFrame_ = 0;
    }
    if (this.flushTimer_) {
      clearTimeout(this.flushTimer_);
      this.flushTimer_ = 0;
    }
    if (this.rebuildPending_) {
      this.refresh_();
    } else if (this.patched_.size) {
      this.patchRows_();
    }
  }

  // The rows of the tabs in patched_, with their new data.
  private patchRows_() {
    const items = [...this.items_];
    for (const [id, tab] of this.patched_) {
      const i = this.index_.get(id);
      const row = i === undefined ? undefined : items[i];
      if (row?.type === 'tab') {
        items[i!] = {...row, tabData: {...tab, isActive: id === this.activeTab_}};
      }
    }
    this.patched_.clear();
    this.items_ = items;
  }

  private refresh_() {
    this.rebuildPending_ = false;
    this.patched_.clear();
    if (!this.tree_) {
      return;
    }
    const now = performance.now();
    this.burstCount_ =
        now - this.lastRebuildAt_ < BURST_WINDOW_MS ? this.burstCount_ + 1 : 1;
    this.lastRebuildAt_ = now;
    const inBurst = this.burstCount_ >= 3;
    this.fireSplits_();
    // Pinned tabs come first; of them the tiles, then the tiles' divider,
    // the pinned rows, the pinned divider, the rest.
    const tree: Row[] = this.tree_.rows().map(
        r => r.type === 'tab' && r.pinned ? {...r, tile: this.isTile_(r.id)} :
                                            r);
    // A split's tab picker has no pinned entry, so the core never calls it a
    // tile: it takes its partner's side of the tiles' divider, drawn beside
    // it (#830).
    tree.forEach((r, i) => {
      if (r.type !== 'tab' || !r.pinned || !r.split ||
          !urlString(r.tabData.url).startsWith(SPLIT_PICKER_URL)) {
        return;
      }
      const partner = tree[r.split === 'start' ? i + 1 : i - 1];
      if (partner?.type === 'tab' && partner.split) {
        tree[i] = {...r, tile: partner.tile};
      }
    });
    const pinnedEnd = tree.findIndex(r => !(r.type === 'tab' && r.pinned));
    const pinned = tree.slice(0, pinnedEnd === -1 ? tree.length : pinnedEnd);
    const rows: Row[] = [
      ...pinned.filter(r => r.type === 'tab' && r.tile),
      {type: 'divider', id: TILE_DIVIDER_ID},
      ...pinned.filter(r => !(r.type === 'tab' && r.tile)),
      {type: 'divider', id: DIVIDER_ID},
      ...tree.slice(pinned.length),
    ];
    const ids = new Set(rows.map(r => r.id));
    const duration = this.motionDuration_();
    const animate =
        duration > 0 && !document.hidden && !this.skipMotion_ && !inBurst;
    this.skipMotion_ = false;
    // Detect expanded groups so their newly revealed child tabs stagger in.
    const nextCollapsed = new Set<string>();
    const expandedGroups = new Set<string>();
    for (const row of rows) {
      if (row.type === 'group') {
        if (row.groupData.isCollapsed) {
          nextCollapsed.add(row.id);
        } else if (this.collapsedGroups_.has(row.id)) {
          expandedGroups.add(row.id);
        }
      }
    }
    this.collapsedGroups_ = nextCollapsed;
    // Out-of-flow leaving overlay: disappearing rows fade out at their old
    // position while remaining rows FLIP up immediately with zero pause.
    // Skip for mass bulk closes (e.g. closing hundreds of tabs at once).
    const bulkRemove = this.items_.length - rows.length > 20;
    if (animate && !bulkRemove && !this.dragInProgress_ && this.items_.length) {
      const nowMs = performance.now();
      const leaving = new Map<string, LeavingRow>();
      for (const [id, entry] of this.leaving_) {
        if (entry.expiresAt > nowMs && !ids.has(id) && leaving.size < 12) {
          leaving.set(id, entry);
        }
      }
      let addedLeaving = false;
      for (const row of this.items_) {
        if (leaving.size >= 12) {
          break;
        }
        if (row.type !== 'tab' || ids.has(row.id)) {
          continue;
        }
        const el = this.getTabElement_(row.id);
        if (!el || !el.offsetWidth || !el.offsetHeight) {
          continue;
        }
        leaving.set(row.id, {
          row,
          top: el.offsetTop,
          left: el.offsetLeft,
          width: el.offsetWidth,
          height: el.offsetHeight,
          pinned: row.pinned,
          expiresAt: nowMs + duration,
        });
        addedLeaving = true;
      }
      if (addedLeaving || leaving.size !== this.leaving_.size) {
        this.leaving_ = leaving;
        this.scheduleLeavingPrune_();
      }
    } else if ((!animate || bulkRemove) && this.leaving_.size) {
      clearTimeout(this.leavingTimer_);
      this.leavingTimer_ = 0;
      this.leaving_ = new Map();
    }
    // Rows new to the list slide in (not those of the first snapshot), and
    // tabs revealed by an expanding group slide down from the header.
    if (animate && this.items_.length) {
      let entered = false;
      let groupEntered = false;
      const groupStagger = new Map<string, number>();
      for (const row of rows) {
        if (this.added_.has(row.id) && !this.index_.has(row.id)) {
          this.entering_.add(row.id);
          entered = true;
        } else if (
            row.type === 'tab' && row.groupId &&
            expandedGroups.has(row.groupId) && !this.index_.has(row.id)) {
          const rank = groupStagger.get(row.groupId) ?? 0;
          groupStagger.set(row.groupId, rank + 1);
          this.groupEntering_.set(row.id, Math.min(rank, 5));
          groupEntered = true;
        }
      }
      if (entered) {
        clearTimeout(this.enteringTimer_);
        this.enteringTimer_ = setTimeout(() => {
          this.entering_.clear();
          this.requestUpdate();
        }, 2 * duration);
      }
      if (groupEntered) {
        clearTimeout(this.groupEnteringTimer_);
        this.groupEnteringTimer_ = setTimeout(() => {
          this.groupEntering_.clear();
          this.requestUpdate();
        }, duration + 140);
      }
    }
    this.added_.clear();
    this.setItems_(rows);
    this.syncGroupMenu_();
  }

  private scheduleLeavingPrune_() {
    clearTimeout(this.leavingTimer_);
    this.leavingTimer_ = 0;
    if (!this.leaving_.size) {
      return;
    }
    let nextExpiry = Infinity;
    for (const entry of this.leaving_.values()) {
      if (entry.expiresAt < nextExpiry) {
        nextExpiry = entry.expiresAt;
      }
    }
    const delay = Math.max(0, nextExpiry - performance.now());
    this.leavingTimer_ = setTimeout(() => {
      this.leavingTimer_ = 0;
      const now = performance.now();
      const kept = new Map<string, LeavingRow>();
      for (const [id, entry] of this.leaving_) {
        if (entry.expiresAt > now) {
          kept.set(id, entry);
        }
      }
      this.leaving_ = kept;
      this.scheduleLeavingPrune_();
    }, delay);
  }

  protected isEntering_(id: string): boolean {
    return this.entering_.has(id);
  }

  protected leavingStyle_(item: LeavingRow): string {
    return `top: ${item.top}px; left: ${item.left}px; ` +
        `width: ${item.width}px; height: ${item.height}px`;
  }

  protected isGroupEntering_(id: string): boolean {
    return this.groupEntering_.has(id);
  }

  protected groupEnterRank_(id: string): string {
    const rank = this.groupEntering_.get(id);
    return rank !== undefined ? String(rank) : '';
  }

  // --koan-dur-base in ms; 0 with reduced motion.
  private motionDuration_(): number {
    return readDurationMs(this, '--koan-dur-base');
  }

  // Koan: activates the open tab showing `url` (the URL bar's "switch to
  // tab"), preferring one other than the active tab. False when none is open.
  activateTabWithUrl(url: string): boolean {
    if (!url) {
      return false;
    }
    const tabs = this.tree_?.tabs().filter(tab => urlString(tab.url) === url) ?? [];
    const tab = tabs.find(t => !t.isActive) ?? tabs[0];
    if (!tab) {
      return false;
    }
    this.activateTab(tab.id);
    return true;
  }

  // Koan: "+ New Tab" opens the URL bar for a new tab (app.ts); the tab is
  // created when something is picked (Arc, Zen).
  protected onNewTabButtonClick_() {
    this.fire('koan-new-tab-request');
  }

  // Utility helpers:

  protected getTabElement_(id: string): TabElement|null {
    return this.shadowRoot.querySelector<TabElement>(
        `webui-browser-tab#${this.tabIdToDomId(id)}`);
  }

  // The active tab the core reports.
  private setActiveTab_(id: string) {
    if (this.pendingActive_) {
      // The old tab's events from before the switch don't undo it.
      if (id === this.pendingFrom_) {
        return;
      }
      this.pendingActive_ = '';
      clearTimeout(this.pendingTimer_);
    }
    this.pendingFrom_ = id;
    this.activeTab_ = id;
  }

  protected setItems_(items: Row[]) {
    this.indexItems_(items);
    this.items_ = items;
    // A row that closed while it held the Tab stop (focus moved to it by a
    // key before it was drawn, so no focusout cleared it) gives the stop
    // back to the active tab: otherwise no row has tabindex 0.
    if (this.focusRow_ && !this.index_.has(this.focusRow_)) {
      this.focusRow_ = '';
    }
  }



  // Tab IDs contain ":" characters which are not valid when used as DOM node
  // IDs, and also an ID must contain at least one non-special and non-numeric
  // character.
  protected tabIdToDomId(id: NodeId): string {
    return 'id_' + id.replaceAll(':', '_');
  }

  // TabDragHost impl:

  get tabDragService() {
    return this.tabDragService_;
  }

  get itemsForDrag() {
    this.flushRows_();
    return this.items_ as TabStripItem[];
  }

  // The drop. Above the divider, the tab is pinned, at its place among the
  // pinned tabs (the pinned collection's path). A grouped tab stays in its
  // group (rows don't cross a group's header): it goes right after the
  // group's tab row above it, as an index among the group's tabs (the
  // group's path). Below, it goes right after the unpinned tab row above it,
  // as an index among the unpinned tabs (an empty path), counting those
  // hidden in collapsed groups. Chrome pins or unpins a tab moved across
  // (TabStripModelAdapterImpl::MoveTab).
  commitDrag(nodeId: NodeId, _finalIndex: number) {
    if (!this.tree_) {
      return;
    }
    this.flushRows_();
    const rows = this.items_.filter((r): r is TabRow => r.type === 'tab');
    const dragged = rows.find(r => r.id === nodeId);
    if (!dragged) {
      return;
    }
    // Onto the tiles, or from them to a pinned row: the core places it
    // (koan::PlacePinnedTab), at its index among its kind in the core's
    // list, which has no entry for a split's tab picker (#830): only rows
    // with an entry (a pinned URL) count, and the dragged one.
    const handle = tabHandle(nodeId);
    if (dragged.pinned &&
        (dragged.tile || !!this.pinnedInfo_.get(handle)?.tile)) {
      const kind = rows.filter(
          r => r.pinned && r.tile === dragged.tile &&
              (r === dragged || !!this.pinnedInfo_.get(tabHandle(r.id))?.pinnedUrl));
      this.tileOverride_.set(handle, dragged.tile);
      // eslint-disable-next-line no-restricted-properties
      chrome.send(
          'koanPlacePinnedTab', [handle, dragged.tile, kind.indexOf(dragged)]);
      return;
    }
    // Dropped where it was (a click is a drag that didn't move): nothing to
    // do. A move to the same index would still take a grouped tab out of its
    // group, since the API's empty path is the ungrouped tabs (#830).
    const before = this.tree_.rows().filter((r): r is TabRow => r.type === 'tab');
    if (before.length === rows.length &&
        before.every(
            (r, i) => r.id === rows[i]!.id && r.pinned === rows[i]!.pinned &&
                r.groupId === rows[i]!.groupId)) {
      return;
    }
    if (dragged.pinned) {
      const path = this.tree_.pinnedPath();
      if (!path) {
        return;
      }
      const index = rows.filter(r => r.pinned).indexOf(dragged);
      this.tabStripService_.moveNode(nodeId, {path: {components: path}, index});
      return;
    }
    if (dragged.groupId) {
      const path = this.tree_.pathTo(dragged.groupId);
      if (!path) {
        return;
      }
      const inGroup =
          rows.filter(r => !r.pinned && r.groupId === dragged.groupId);
      const at = inGroup.indexOf(dragged);
      const anchor = at > 0 ? inGroup[at - 1]!.id : null;
      const order = this.tree_.tabIdsIn(dragged.groupId)
                        .filter(id => id !== nodeId);
      const index = anchor ? order.indexOf(anchor) + 1 : 0;
      this.tabStripService_.moveNode(nodeId, {path: {components: path}, index});
      return;
    }
    // Walk backwards in items_ so dropping below a collapsed group anchors
    // after the group's last hidden tab instead of jumping above the group.
    let anchor: string|null = null;
    const draggedAt = this.items_.findIndex(r => r.id === nodeId);
    for (let i = draggedAt - 1; i >= 0; --i) {
      const prev = this.items_[i]!;
      if (prev.id === DIVIDER_ID) {
        break;
      }
      if (prev.type === 'tab' && !prev.pinned) {
        if (prev.groupId && this.tree_.group(prev.groupId)?.isCollapsed) {
          const groupTabs =
              this.tree_.tabIdsIn(prev.groupId).filter(id => id !== nodeId);
          if (groupTabs.length > 0) {
            anchor = groupTabs[groupTabs.length - 1]!;
            break;
          }
        }
        anchor = prev.id;
        break;
      }
      if (prev.type === 'group') {
        const groupTabs =
            this.tree_.tabIdsIn(prev.id).filter(id => id !== nodeId);
        if (groupTabs.length > 0) {
          anchor = groupTabs[groupTabs.length - 1]!;
          break;
        }
      }
    }
    const pinnedIds = new Set(rows.filter(r => r.pinned).map(r => r.id));
    const order = this.tree_.tabs()
                      .map(tab => tab.id)
                      .filter(id => id !== nodeId && !pinnedIds.has(id));
    const index = anchor ? order.indexOf(anchor) + 1 : 0;
    this.tabStripService_.moveNode(nodeId, {path: {components: []}, index});
  }


  getTabElementForDrag(id: string) {
    return this.getTabElement_(id);
  }

  getRowElementForDrag(id: string) {
    return this.shadowRoot.querySelector<HTMLElement>(
        `[data-row="${CSS.escape(id)}"]`);
  }

  setItemsForDrag(items: TabStripItem[]) {
    this.setItems_(items as Row[]);
  }

  restoreItemsForDrag() {
    this.refresh_();
  }

  activateTabForDrag(id: string) {
    this.activateTab(id);
  }

  setDragInProgressForDrag(value: boolean) {
    const was = this.dragInProgress_;
    this.dragInProgress_ = value;
    this.updateDragClip_();
    if (was && !value) {
      this.fire('koan-drag-ended');
    }
  }

  setTabStripNoDrag(noDrag: boolean) {
    this.$.tabstrip.classList.toggle('nodrag', noDrag);
  }

  getDragContainerBounds(): DOMRect {
    const hostRect = this.getBoundingClientRect();
    const tabstripRect = this.$.tabstrip.getBoundingClientRect();
    return new DOMRect(
        tabstripRect.left, tabstripRect.top,
        Math.max(0, hostRect.right - tabstripRect.left), tabstripRect.height);
  }

  dragMouseDown(e: MouseEvent) {
    this.dragDelegate_.onMouseDown(e);
  }

  // DropTargetInterface implementation
  onDragEntered(
      sourceTabIds: NodeId[], localPoint: Point, mouseToTabXRatio: number) {
    const nodeId = sourceTabIds[0]!;
    this.dragDelegate_.onMojoDragEntered(nodeId, localPoint, mouseToTabXRatio);
  }

  onDrag(localPoint: Point) {
    this.dragDelegate_.onMojoDrag(localPoint);
  }

  onDragLeave() {
    this.dragDelegate_.onMojoDragLeave();
    if (!this.dragDelegate_.dragInProgress) {
      this.setDragInProgressForDrag(false);
    }
  }

  onDrop(sourceTabIds: NodeId[], localPoint: Point) {
    const nodeId = sourceTabIds[0]!;
    this.dragDelegate_.onMojoDrop(nodeId, localPoint);
    if (!this.dragDelegate_.dragInProgress) {
      this.setDragInProgressForDrag(false);
    }
  }

  onDragCancelled() {
    this.dragDelegate_.onMojoDragCancelled();
    if (!this.dragDelegate_.dragInProgress) {
      this.setDragInProgressForDrag(false);
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'webui-browser-tab-strip': TabStripElement;
  }
}

customElements.define(TabStripElement.is, TabStripElement);
