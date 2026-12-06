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
import type {TabWebviewElement} from './webview.js';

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
    this.activeTab_ = tabId;
    this.createWebView_(tabId);
    const webview = this.webviews.get(tabId);
    assert(webview);
    if (this.activeWebview === webview) {
      return;
    }

    if (this.activeWebview) {
      this.activeWebview.setActive(false);
    }
    this.activeWebview = webview;
    webview.setActive(true);
  }

  addTab(tabId: string, isActive: boolean) {
    this.tabIds_.set(handleOf(tabId), tabId);
    if (isActive) {
      this.activateTab(tabId);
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
      }
    }
  }

  private createWebView_(tabId: string) {
    if (this.webviews.has(tabId)) {
      return;
    }
    const webview = document.createElement('cr-tab-webview');
    webview.attachTabContents(tabId);
    this.webviews.set(tabId, webview);
    this.shadowRoot.appendChild(webview);
  }

  private removeWebView_(tabId: string) {
    const webview = this.webviews.get(tabId);
    if (!webview) {
      return;
    }
    if (this.activeWebview === webview) {
      this.activeWebview = undefined;
    }
    this.webviews.delete(tabId);
    webview.remove();
  }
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
