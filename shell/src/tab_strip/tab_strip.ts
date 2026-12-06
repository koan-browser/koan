// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import './tab.js';
import './tab_group.js';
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

import {DropTargetReceiver, DropTargetRegistrationRemote, TabDragService} from '../tab_drag_api.mojom-webui.js';
import type {DropTargetInterface, DropTargetRegistrationRemote as DropTargetRegistrationRemoteType, TabDragServiceRemote} from '../tab_drag_api.mojom-webui.js';

import type {TabAdded, TabClosed, TabUpdated} from './events.js';
import type {TabStripItem} from './items.js';
import type {TabElement} from './tab.js';
import {TabDragDelegate} from './tab_drag_delegate.js';
import {DIVIDER_ID, TILE_DIVIDER_ID, TabTree} from './tab_tree.js';
import type {GroupRow, Row, TabRow} from './tab_tree.js';
import type {TabDragHost} from './tab_drag_host.js';
import {getCss} from './tab_strip.css.js';
import {getHtml} from './tab_strip.html.js';

export interface TabStripElement {
  $: {
    tabstrip: HTMLElement,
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
    };
  }

  // The rows drawn, top to bottom, including rows still animating out.
  protected accessor items_: Row[] = [];
  protected accessor activeTab_: string = '';
  protected accessor dragInProgress_ = false;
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
  // Rows animating out after their tab closed, and when they go.
  private leaving_ = new Map<string, {row: Row, index: number}>();
  private leavingTimer_ = 0;
  // A tab the user selected that the core hasn't confirmed yet: its row is
  // active from the click's own frame (shell/AGENTS.md, "Input never waits on
  // a round trip"). `pendingFrom_` is the tab active before it, whose stale
  // events are ignored until the core confirms.
  private pendingActive_ = '';
  private pendingFrom_ = '';
  private pendingTimer_ = 0;
  private left_ = new Set<string>();
  // Each row's box before an update, for the FLIP animation.
  private firstRects_ = new Map<string, DOMRect>();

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

    // The initial data load should contain at least one active tab.
    assert(this.activeTab_ !== '', 'initial snapshot contains no active tab');
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    this.tabStripObservation_ = undefined;
    if (this.pinnedListener_) {
      removeWebUiListener(this.pinnedListener_);
      this.pinnedListener_ = null;
    }
    if (this.agentListener_) {
      removeWebUiListener(this.agentListener_);
      this.agentListener_ = null;
    }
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
    // First: where every row is now, before the DOM changes.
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

    if (changedProperties.has('activeTab_' as keyof TabStripElement)) {
      this.syncTabActiveStates_();
    }
  }

  protected override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties);
    this.registerDropTarget_();
  }

  // Last, Invert, Play: rows and tiles that moved slide from where they
  // were, and one that turned from a row into a tile (or back) grows or
  // shrinks from its old box, on the compositor (transform only).
  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties);
    if (this.firstRects_.size === 0) {
      return;
    }
    const duration = this.motionDuration_();
    if (!duration) {
      this.firstRects_.clear();
      return;
    }
    // The dragged row follows the pointer instead.
    const dragged = this.dragDelegate_.draggedTabId;
    for (const el of this.shadowRoot.querySelectorAll<HTMLElement>('[data-row]')) {
      if (el.dataset['row'] === dragged) {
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
          {duration, easing: 'cubic-bezier(0.22, 1, 0.36, 1)'});
    }
    this.firstRects_.clear();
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
      if (!this.dropTargetRegistration_) {
        return;
      }
      const hostRect = this.getBoundingClientRect();
      const tabstripRect = this.$.tabstrip.getBoundingClientRect();
      const x = tabstripRect.left;
      const y = tabstripRect.top;
      const width = Math.max(0, hostRect.right - tabstripRect.left);
      const height = tabstripRect.height;
      this.stripWidth_ = tabstripRect.width;

      this.dropTargetRegistration_.onBoundsChanged({
        x: Math.round(x),
        y: Math.round(y),
        width: Math.round(width),
        height: Math.round(height),
      });

      this.dragDelegate_.onRecalculateBounds();
    });
    this.resizeObserver_.observe(this);
    this.resizeObserver_.observe(this.$.tabstrip);
  }

  private syncTabActiveStates_() {
    let hasChanges = false;
    const updatedItems = [...this.items_];
    for (let i = 0; i < updatedItems.length; ++i) {
      const item = updatedItems[i]!;
      const shouldBeActive = item.id === this.activeTab_;

      if (item.type !== 'tab' || item.tabData.isActive === shouldBeActive) {
        continue;
      }

      updatedItems[i] = {
        ...item,
        tabData: {...item.tabData, isActive: shouldBeActive},
      };
      hasChanges = true;
    }

    if (hasChanges) {
      this.setItems_(updatedItems);
    }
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
      case OnDataChangedEventFieldTags.SPLIT_TAB:
        throw new Error('unimplemented type: splitTab');
      default:
        assertNotReachedCase(
            tag, `Received unknown OnDataChangedEvent tag: ${tag}`);
    }
  }

  onCollectionCreated(event: OnCollectionCreatedEvent) {
    this.tree_?.insertCollection(event.collection, event.position);
    this.refresh_();
  }

  onNodeMoved(event: OnNodeMovedEvent) {
    this.tree_?.move(event.id, event.to);
    this.refresh_();
  }

  // End TabStripObserver impl:

  private addTab(tab: Tab, position: Position) {
    this.tree_?.insertTab(tab, position);
    this.refresh_();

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
    const id = e.detail.id;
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

  private onPinnedTabs_(tabs: PinnedTabInfo[]) {
    const old = this.pinnedInfo_;
    this.pinnedInfo_ = new Map(tabs.map(tab => [tab.id, tab]));
    this.closing_.clear();
    this.tileOverride_.clear();
    if (!this.dragInProgress_) {
      this.refresh_();  // Tiles may have changed.
    }
    for (const tab of tabs) {
      if (tab.unloaded && !old.get(tab.id)?.unloaded) {
        const row = this.items_.find(r => tabHandle(r.id) === tab.id);
        if (row) {
          this.fire('tab-unloaded', row.id);
        }
      }
    }
  }

  private isPinned_(id: string): boolean {
    return this.items_.some(r => r.id === id && r.type === 'tab' && r.pinned);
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
    return this.items_.some(r => r.type === 'tab' && r.pinned);
  }

  protected hasTiles_(): boolean {
    return this.items_.some(r => r.type === 'tab' && r.tile);
  }

  private isTile_(id: string): boolean {
    const handle = tabHandle(id);
    return this.tileOverride_.get(handle) ??
        !!this.pinnedInfo_.get(handle)?.tile;
  }

  // As many columns as fit (Zen's rule), never more than there are tiles.
  protected tileColumns_(): number {
    const tiles = this.items_.filter(r => r.type === 'tab' && r.tile).length;
    const width = this.stripWidth_;
    const fit = Math.floor(
        (width + TILE_GAP) /
        (Math.max(width * TILE_MIN_SHARE, TILE_MIN_WIDTH) + TILE_GAP));
    return Math.max(1, Math.min(tiles, fit || 1));
  }

  protected activateTab(tabId: NodeId) {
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
    this.refresh_();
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

  // Only the fields the change's mask marks are new; the rest keep what the
  // tab had.
  private updateTab(change: Tab, mask?: object) {
    const old = this.tree_?.tab(change.id);
    const updated = !!old;
    const tab: Tab = old && mask ? mergeMasked(old, change, mask) : change;
    this.tree_?.updateTab(tab);
    this.refresh_();

    if (updated) {
      if (tab.isActive) {
        this.setActiveTab_(tab.id);
      }
      this.fire<TabUpdated>('tab-updated', tab);
    }
  }

  private removeItem(id: NodeId) {
    const wasTab = !!this.tree_?.tab(id);
    this.tree_?.remove(id);
    this.refresh_();
    if (wasTab) {
      this.fire<TabClosed>('tab-closed', id);
    }
  }

  // Rows from the tree, plus rows that just disappeared (a closed tab, the
  // tabs of a group that collapsed): those stay drawn for one animation,
  // fading out, while the rows around them slide into place.
  private refresh_() {
    if (!this.tree_) {
      return;
    }
    // Pinned tabs come first; of them the tiles, then the tiles' divider,
    // the pinned rows, the pinned divider, the rest.
    const tree: Row[] = this.tree_.rows().map(
        r => r.type === 'tab' && r.pinned ? {...r, tile: this.isTile_(r.id)} :
                                            r);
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
    if (duration > 0 && !this.dragInProgress_) {
      this.items_.forEach((row, index) => {
        if (!ids.has(row.id) && !this.leaving_.has(row.id) &&
            !this.left_.has(row.id)) {
          this.leaving_.set(row.id, {row, index});
        }
      });
      if (this.leaving_.size) {
        clearTimeout(this.leavingTimer_);
        this.leavingTimer_ = setTimeout(() => {
          // Done fading: drop them, rather than seeing them as newly gone.
          this.left_ = new Set(this.leaving_.keys());
          this.leaving_.clear();
          this.refresh_();
          this.left_.clear();
        }, duration);
      }
    }
    for (const [id, {row, index}] of this.leaving_) {
      if (ids.has(id)) {
        this.leaving_.delete(id);  // Back before it finished leaving.
      } else {
        rows.splice(Math.min(index, rows.length), 0, row);
      }
    }
    this.setItems_(rows);
  }

  protected isLeaving_(id: string): boolean {
    return this.leaving_.has(id);
  }

  // --koan-dur-base in ms; 0 with reduced motion.
  private motionDuration_(): number {
    return parseFloat(getComputedStyle(this).getPropertyValue('--koan-dur-base')) ||
        0;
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
    this.items_ = items;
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
    return this.items_ as TabStripItem[];
  }

  // The drop. Above the divider, the tab is pinned, at its place among the
  // pinned tabs (the pinned collection's path). Below, it goes right after
  // the unpinned tab row above it, as an index among the unpinned tabs (an
  // empty path), counting those hidden in collapsed groups. Chrome pins or
  // unpins a tab moved across (TabStripModelAdapterImpl::MoveTab).
  commitDrag(nodeId: NodeId, _finalIndex: number) {
    if (!this.tree_) {
      return;
    }
    const rows = this.items_.filter(
        (r): r is TabRow => r.type === 'tab' && !this.isLeaving_(r.id));
    const dragged = rows.find(r => r.id === nodeId);
    if (!dragged) {
      return;
    }
    // Onto the tiles, or from them to a pinned row: the core places it
    // (koan::PlacePinnedTab), at its index among its kind.
    const handle = tabHandle(nodeId);
    if (dragged.pinned &&
        (dragged.tile || !!this.pinnedInfo_.get(handle)?.tile)) {
      const kind = rows.filter(r => r.pinned && r.tile === dragged.tile);
      this.tileOverride_.set(handle, dragged.tile);
      // eslint-disable-next-line no-restricted-properties
      chrome.send(
          'koanPlacePinnedTab', [handle, dragged.tile, kind.indexOf(dragged)]);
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
    const unpinned = rows.filter(r => !r.pinned);
    const at = unpinned.indexOf(dragged);
    const anchor = at > 0 ? unpinned[at - 1]!.id : null;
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

  activateTabForDrag(id: string) {
    this.activateTab(id);
  }

  setDragInProgressForDrag(value: boolean) {
    this.dragInProgress_ = value;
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
    this.dragInProgress_ = true;
    const nodeId = sourceTabIds[0]!;
    this.dragDelegate_.onMojoDragEntered(nodeId, localPoint, mouseToTabXRatio);
  }

  onDrag(localPoint: Point) {
    this.dragDelegate_.onMojoDrag(localPoint);
  }

  onDragLeave() {
    this.dragInProgress_ = false;
    this.dragDelegate_.onMojoDragLeave();
  }

  onDrop(sourceTabIds: NodeId[], localPoint: Point) {
    this.dragInProgress_ = false;
    const nodeId = sourceTabIds[0]!;
    this.dragDelegate_.onMojoDrop(nodeId, localPoint);
  }

  onDragCancelled() {
    this.dragInProgress_ = false;
    this.dragDelegate_.onMojoDragCancelled();
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'webui-browser-tab-strip': TabStripElement;
  }
}

customElements.define(TabStripElement.is, TabStripElement);
