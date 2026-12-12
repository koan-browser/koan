// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import './webview.js';

import {assert} from '//resources/js/assert.js';
// Koan's own core events (koan_shell_events.h).
// eslint-disable-next-line no-restricted-imports
import {addWebUiListener, removeWebUiListener} from '//resources/js/cr.js';
// eslint-disable-next-line no-restricted-imports
import type {WebUiListener} from '//resources/js/cr.js';
import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import {getCss} from './content_region.css.js';
import {readDurationMs} from './popover_place.js';
import type {Split} from './tab_strip/tab_tree.js';
import type {TabWebviewElement} from './webview.js';

// The divider's keyboard step, and how far it may go toward either edge.
const RATIO_STEP = 0.05;
const RATIO_MIN = 0.1;
const RATIO_MAX = 0.9;

export class ContentRegionElement extends CrLitElement {
  static get is() {
    return 'content-region';
  }

  static override get styles() {
    return getCss();
  }

  // Please DO NOT trigger Lit's reactive update. The DOM tree of this component
  // must be manipulated manually.
  // A <cr-webview>'s render frame is connected to its parent frame by
  // RenderFrameProxyHost at the browser side. This proxy is disconnected as
  // soon as the <cr-webview> element is detached from its parent. Re-attaching
  // the element does not re-estabilish the proxy.
  override render() {
    return '';
  }
  override shouldUpdate(_changedProperties: PropertyValues<this>) {
    return false;
  }

  // A tab's webview (a Surface Embed of its page) exists only while the tab
  // holds a page or is the active tab. A webview shows its tab, and a shown
  // tab that isn't loaded loads: one per tab would load every restored tab
  // and override Chromium's restore policy (at most 20, by recency and
  // memory). And after a discard Surface Embed doesn't follow the tab to its
  // next page (it shows a sad face), so a discarded tab's webview goes and a
  // new one is made when the tab is shown. The core says which tabs hold a
  // page ("koan-tab-pages", koan_shell_events.h).
  // Note: .agents/notes/features/session-restore.md
  private webviews: Map<string, TabWebviewElement> = new Map();
  // Every tab of the window, by its core handle ("<handle>:<type>" ids).
  private tabIds_: Map<string, string> = new Map();
  // Handles of the tabs that hold a page, as the core last said.
  private loaded_: Set<string> = new Set();
  private pagesListener_: WebUiListener|null = null;
  activeWebview?: TabWebviewElement;
  private activeTab_ = '';

  // Split view: a split's two tabs fill the page card side by side (or
  // stacked) while either is active, each a card of its own, with a divider
  // between them. The split itself is Chromium's (koan_split_view.h); this
  // only draws it. Note: .agents/notes/features/split-view.md
  private splits_: Split[] = [];
  // The split shown now, and its panes' webviews.
  private shownSplit_: Split|null = null;
  private panes_: TabWebviewElement[] = [];
  private divider_: HTMLElement|null = null;
  // The divider's drag: where it started, and the ratio it shows now (sent
  // to the core when let go).
  private drag_: {
    start: number,
    size: number,
    base: number,
    shown: number,
    ratio: number,
  }|null = null;
  private dragFrame_ = 0;

  override connectedCallback() {
    super.connectedCallback();
    this.pagesListener_ = addWebUiListener(
        'koan-tab-pages',
        (pages: {loaded: string[], unloaded: string[]}) =>
            this.onTabPages_(pages.loaded, pages.unloaded));
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    if (this.pagesListener_) {
      removeWebUiListener(this.pagesListener_);
      this.pagesListener_ = null;
    }
  }

  activateTab(tabId: string) {
    // A tab the tree no longer has (it closed while its event was on the
    // way) is not shown: asking the core for its page would kill the shell.
    if (!this.createWebView_(tabId)) {
      return;
    }
    const switched = this.activeTab_ !== tabId;
    this.activeTab_ = tabId;
    const webview = this.webviews.get(tabId);
    assert(webview);
    // A pane sliding out that turns out to be the tab shown next (the other
    // pane was closed) stops sliding and fills the card.
    if (webview.classList.contains('leaving')) {
      webview.getAnimations().forEach(animation => animation.cancel());
    }
    this.layoutSplit_(switched);
    if (this.activeWebview === webview) {
      return;
    }

    if (this.activeWebview) {
      this.activeWebview.setActive(false);
    }
    this.activeWebview = webview;
    webview.setActive(true);
  }

  // The window's splits, whenever they change (tab_strip.ts).
  setSplits(splits: Split[]) {
    this.splits_ = splits.filter(split => split.tabIds.length === 2);
    if (this.activeTab_) {
      this.layoutSplit_(false);
    }
  }

  // Shows the active tab's split, or none. A split that comes or goes while
  // its tab stays active moves: the new pane slides in from its side, a
  // leaving one slides out. A tab switch shows the other split at once.
  private layoutSplit_(switched: boolean) {
    // A split whose other tab the tree no longer has is not drawn.
    const split = this.splits_.find(
                      s => s.tabIds.includes(this.activeTab_) &&
                          s.tabIds.every(id => this.isKnownTab_(id))) ??
        null;
    const old = this.shownSplit_;
    const oldPanes = this.panes_;
    this.shownSplit_ = split;
    // A divider drag belongs to the split it started on: it ends, with
    // nothing committed, when that split goes away or another one is shown
    // (a tab switch mid-drag), so its ratio never lands on another split.
    if (split?.id !== old?.id) {
      this.endDividerDrag_();
    }
    this.panes_ = [];
    if (split) {
      for (const id of split.tabIds) {
        if (this.createWebView_(id)) {
          this.panes_.push(this.webviews.get(id)!);
        }
      }
    }
    for (const pane of oldPanes) {
      if (!this.panes_.includes(pane)) {
        if (!switched && !split && pane !== this.webviews.get(this.activeTab_)) {
          this.slideOut_(pane, old!);
        }
        pane.classList.remove('pane', 'pane-start', 'pane-end', 'focused');
      }
    }
    const ready = !!split && this.panes_.length === 2;
    this.toggleAttribute('split', ready);
    this.toggleAttribute('stacked', ready && !!split.stacked);
    if (!ready) {
      if (split) {
        this.shownSplit_ = null;
      }
      this.divider_?.remove();
      this.divider_ = null;
      return;
    }
    if (!this.drag_) {
      this.style.setProperty('--split', String(split.ratio));
    }
    if (this.panes_.length !== 2) {
      return;
    }
    const [start, end] = this.panes_ as [TabWebviewElement, TabWebviewElement];
    start.classList.add('pane', 'pane-start');
    start.classList.remove('pane-end');
    end.classList.add('pane', 'pane-end');
    end.classList.remove('pane-start');
    for (const pane of this.panes_) {
      pane.classList.toggle('focused', pane.tabId === this.activeTab_);
    }
    this.ensureDivider_(split);
    if (!switched && old?.id !== split.id) {
      const entering = this.panes_.find(
          pane => !oldPanes.includes(pane) && pane.tabId !== this.activeTab_);
      if (entering) {
        this.slideIn_(entering, split);
      }
    }
  }

  private motion_(): {duration: number, easing: string} {
    const style = getComputedStyle(this);
    const duration = readDurationMs(this, '--koan-dur-base');
    const easing = style.getPropertyValue('--koan-ease-out').trim() ||
        'cubic-bezier(0.22, 1, 0.36, 1)';
    return {duration, easing};
  }

  // Compositor-only: transform and opacity.
  private offEdge_(pane: TabWebviewElement, split: Split): string {
    const sign = pane.classList.contains('pane-start') ? -1 : 1;
    return split.stacked ? `translateY(${sign * 24}px)` :
                           `translateX(${sign * 24}px)`;
  }

  private slideIn_(pane: TabWebviewElement, split: Split) {
    const {duration, easing} = this.motion_();
    if (!duration) {
      return;
    }
    pane.animate(
        [
          {transform: this.offEdge_(pane, split), opacity: 0},
          {transform: 'none', opacity: 1},
        ],
        // One frame for the page to paint at its new size so Surface Embed
        // does not stretch its old frame, without a noticeable stall.
        {
          duration,
          delay: 16,
          fill: 'backwards',
          easing,
        });
    this.divider_?.animate(
        [{opacity: 0}, {opacity: 1}], {duration, easing});
  }

  // A pane leaving a split stays where it was, above the page now filling
  // the card, while it slides out; then it hides as any background tab.
  private slideOut_(pane: TabWebviewElement, split: Split) {
    const {duration, easing} = this.motion_();
    if (!duration) {
      return;
    }
    const wasStart = pane.classList.contains('pane-start');
    pane.classList.add('leaving', wasStart ? 'leaving-start' : 'leaving-end');
    pane.classList.toggle('leaving-stacked', split.stacked);
    pane.style.setProperty('--leaving-split', String(split.ratio));
    const animation = pane.animate(
        [
          {transform: 'none', opacity: 1},
          {transform: this.offEdge_(pane, split), opacity: 0},
        ],
        {duration: Math.round(duration * 0.75), easing});
    animation.onfinish = animation.oncancel = () =>
        pane.classList.remove(
        'leaving', 'leaving-start', 'leaving-end', 'leaving-stacked');
  }

  // The divider: drag it, or focus it and use the arrow keys. It moves on
  // the compositor while dragged; the panes follow once per frame, and the
  // core keeps the ratio when it is let go (it comes back with the split).
  private ensureDivider_(split: Split) {
    if (!this.divider_) {
      const divider = document.createElement('div');
      divider.id = 'divider';
      divider.tabIndex = 0;
      divider.setAttribute('role', 'separator');
      divider.setAttribute('aria-label', 'Resize split view');
      divider.setAttribute('aria-valuemin', String(RATIO_MIN * 100));
      divider.setAttribute('aria-valuemax', String(RATIO_MAX * 100));
      divider.appendChild(document.createElement('div')).className = 'grip';
      divider.addEventListener('pointerdown', this.onDividerPointerdown_);
      divider.addEventListener('pointermove', this.onDividerPointermove_);
      divider.addEventListener('pointerup', this.onDividerPointerup_);
      divider.addEventListener('pointercancel', this.onDividerPointerup_);
      divider.addEventListener('keydown', this.onDividerKeydown_);
      divider.addEventListener('dblclick', () => this.commitRatio_(0.5));
      this.shadowRoot.appendChild(divider);
      this.divider_ = divider;
    }
    this.divider_.setAttribute(
        'aria-orientation', split.stacked ? 'horizontal' : 'vertical');
    this.divider_.setAttribute(
        'aria-valuenow', String(Math.round(split.ratio * 100)));
  }

  private onDividerPointerdown_ = (e: PointerEvent) => {
    if (e.button !== 0 || !this.shownSplit_) {
      return;
    }
    e.preventDefault();
    const rect = this.getBoundingClientRect();
    const stacked = this.shownSplit_.stacked;
    this.drag_ = {
      start: stacked ? e.clientY : e.clientX,
      size: stacked ? rect.height : rect.width,
      base: this.shownSplit_.ratio,
      shown: this.shownSplit_.ratio,
      ratio: this.shownSplit_.ratio,
    };
    this.divider_!.setPointerCapture(e.pointerId);
    this.toggleAttribute('resizing', true);
  };

  private onDividerPointermove_ = (e: PointerEvent) => {
    const drag = this.drag_;
    if (!drag || !this.shownSplit_) {
      return;
    }
    const stacked = this.shownSplit_.stacked;
    const delta = (stacked ? e.clientY : e.clientX) - drag.start;
    drag.ratio = clampRatio(drag.base + delta / drag.size);
    // The divider follows the pointer in this frame, on the compositor; the
    // panes (a relayout of both pages) catch up once per frame.
    const moved = (drag.ratio - drag.shown) * drag.size;
    this.divider_!.style.transform =
        stacked ? `translateY(${moved}px)` : `translateX(${moved}px)`;
    if (!this.dragFrame_) {
      this.dragFrame_ = requestAnimationFrame(() => {
        this.dragFrame_ = 0;
        if (this.drag_) {
          this.drag_.shown = this.drag_.ratio;
          this.style.setProperty('--split', String(this.drag_.ratio));
          this.divider_!.style.transform = '';
        }
      });
    }
  };

  private onDividerPointerup_ = (e: PointerEvent) => {
    if (!this.drag_) {
      return;
    }
    this.divider_!.releasePointerCapture(e.pointerId);
    const ratio = this.drag_.ratio;
    this.drag_ = null;
    cancelAnimationFrame(this.dragFrame_);
    this.dragFrame_ = 0;
    this.divider_!.style.transform = '';
    this.removeAttribute('resizing');
    this.commitRatio_(ratio);
  };

  // The split went away or changed mid-drag (its other tab closed, a switch
  // to a tab in another split): the drag ends here, with nothing to commit.
  // Otherwise `drag_` stayed set, the next split took the old drag's ratio
  // and the region stayed in `resizing`.
  private endDividerDrag_() {
    if (!this.drag_) {
      return;
    }
    this.drag_ = null;
    cancelAnimationFrame(this.dragFrame_);
    this.dragFrame_ = 0;
    // A divider kept for the next split drops the drag's offset; its pointer
    // capture ends with the pointerup, which then finds no drag.
    if (this.divider_) {
      this.divider_.style.transform = '';
    }
    this.removeAttribute('resizing');
  }

  private onDividerKeydown_ = (e: KeyboardEvent) => {
    if (!this.shownSplit_) {
      return;
    }
    const back = this.shownSplit_.stacked ? 'ArrowUp' : 'ArrowLeft';
    const forward = this.shownSplit_.stacked ? 'ArrowDown' : 'ArrowRight';
    if (e.key !== back && e.key !== forward && e.key !== 'Home' &&
        e.key !== 'End') {
      return;
    }
    e.preventDefault();
    const ratio = e.key === 'Home' ? RATIO_MIN :
        e.key === 'End'            ? RATIO_MAX :
                                     this.shownSplit_.ratio +
            (e.key === back ? -RATIO_STEP : RATIO_STEP);
    this.commitRatio_(ratio);
  };

  // Shown at once; the core's split confirms it.
  private commitRatio_(ratio: number) {
    if (!this.shownSplit_) {
      return;
    }
    ratio = clampRatio(ratio);
    this.shownSplit_.ratio = ratio;
    this.style.setProperty('--split', String(ratio));
    this.divider_?.setAttribute('aria-valuenow', String(Math.round(ratio * 100)));
    // eslint-disable-next-line no-restricted-properties
    chrome.send(
        'koanSetSplitRatio', [handleOf(this.shownSplit_.tabIds[0]!), ratio]);
  }

  // A click in the other pane focuses its page: that pane's tab becomes the
  // active one, as Chrome's split view does.
  private onWebviewFocus_ = (e: FocusEvent) => {
    const webview = e.currentTarget as TabWebviewElement;
    if (webview.tabId !== this.activeTab_ && this.panes_.includes(webview)) {
      this.fire('koan-pane-focus', webview.tabId);
    }
  };

  addTab(tabId: string, isActive: boolean) {
    this.tabIds_.set(handleOf(tabId), tabId);
    if (isActive) {
      this.activateTab(tabId);
    } else if (this.splits_.some(s => s.tabIds.includes(tabId) &&
                                    s.tabIds.includes(this.activeTab_))) {
      // The tab strip reports a split ("splits-changed") before the
      // "tab-added" of a tab inserted straight into it, so the split of the
      // active tab was skipped then: both of its tabs are known now.
      this.layoutSplit_(false);
    } else if (this.loaded_.has(handleOf(tabId))) {
      this.createWebView_(tabId);
    }
  }

  removeTab(tabId: string) {
    this.tabIds_.delete(handleOf(tabId));
    if (this.activeTab_ === tabId) {
      this.activeTab_ = '';
    }
    this.removeWebView_(tabId);
  }

  private onTabPages_(loaded: string[], unloaded: string[]) {
    for (const handle of loaded) {
      this.loaded_.add(handle);
      const tabId = this.tabIds_.get(handle);
      if (tabId) {
        this.createWebView_(tabId);
      }
    }
    for (const handle of unloaded) {
      this.loaded_.delete(handle);
      const tabId = this.tabIds_.get(handle);
      if (!tabId || !this.webviews.has(tabId)) {
        continue;
      }
      this.removeWebView_(tabId);
      if (tabId === this.activeTab_) {
        this.activateTab(tabId);
      } else if (this.shownSplit_?.tabIds.includes(tabId)) {
        this.layoutSplit_(false);
      }
    }
  }

  // Whether the tab tree still has this tab, as its last "tab-added" and
  // "tab-closed" events said (app.ts).
  private isKnownTab_(tabId: string): boolean {
    return this.tabIds_.get(handleOf(tabId)) === tabId;
  }

  // Makes the tab's webview, which asks the core for the tab's page
  // (getGuestIdForTabId). Upstream answers an id that no longer resolves with
  // mojo::ReportBadMessage, which kills the shell's renderer, so a tab the
  // tree no longer has gets none. Returns whether the tab has a webview now.
  private createWebView_(tabId: string): boolean {
    if (this.webviews.has(tabId)) {
      return true;
    }
    if (!this.isKnownTab_(tabId)) {
      return false;
    }
    const webview = document.createElement('cr-tab-webview');
    webview.addEventListener('focus', this.onWebviewFocus_);
    webview.attachTabContents(tabId);
    this.webviews.set(tabId, webview);
    this.shadowRoot.appendChild(webview);
    return true;
  }

  private removeWebView_(tabId: string) {
    const webview = this.webviews.get(tabId);
    if (!webview) {
      return;
    }
    if (this.activeWebview === webview) {
      this.activeWebview = undefined;
    }
    this.panes_ = this.panes_.filter(pane => pane !== webview);
    this.webviews.delete(tabId);
    webview.remove();
  }
}

function clampRatio(ratio: number): number {
  return Math.min(RATIO_MAX, Math.max(RATIO_MIN, ratio));
}

// A tab strip API node id is "<handle>:<type>"; the core names tabs by
// their handle.
function handleOf(tabId: string): string {
  return tabId.split(':')[0]!;
}

declare global {
  interface HTMLElementTagNameMap {
    'content-region': ContentRegionElement;
  }
}

customElements.define(ContentRegionElement.is, ContentRegionElement);
