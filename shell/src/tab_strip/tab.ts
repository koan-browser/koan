// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';
import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {Tab as TabData} from '/tab_strip_api/tab_strip_api_data_model.mojom-webui.js';
import {TabStripUIController} from '/tab_strip_api/tab_strip_ui_controller.mojom-webui.js';
import type {TabStripUIControllerRemote} from '/tab_strip_api/tab_strip_ui_controller.mojom-webui.js';

import {TabNetworkState} from '../tabs.mojom-webui.js';

import {getCss} from './tab.css.js';
import {getHtml} from './tab.html.js';

// One connection for every row, made when first needed: rows come and go
// as the list scrolls.
let uiControllerRemote: TabStripUIControllerRemote|null = null;

function uiController(): TabStripUIControllerRemote {
  uiControllerRemote ??= TabStripUIController.getRemote();
  return uiControllerRemote;
}

export class TabElement extends CrLitElement {
  static get is() {
    return 'webui-browser-tab';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      tabData: {type: Object},
      dragInProgress: {
        type: Boolean,
        reflect: true,
      },
      active: {
        type: Boolean,
        reflect: true,
      },
      inactiveFrame: {
        type: Boolean,
        reflect: true,
        attribute: 'inactive-frame',
      },
      // A pinned tab (pinned tabs: koan_pinned_tabs.h). Its close button
      // unloads it instead, and away from its pinned page it offers the way
      // back.
      pinned: {
        type: Boolean,
        reflect: true,
      },
      away: {
        type: Boolean,
        reflect: true,
      },
      // A pinned tab shown as a tile (Essentials): its favicon alone, the
      // title in its tooltip.
      tile: {
        type: Boolean,
        reflect: true,
      },
      // An agent drives this tab (koan_agent_tabs.h): a dot on its favicon.
      agent: {
        type: Boolean,
        reflect: true,
      },
    };
  }

  accessor tabData: TabData = {
    alertStates: [],
    favicon: {dataUrl: 'chrome://favicon2/'},
    id: '',
    isActive: false,
    isBlocked: false,
    isSelected: false,
    lastActive: {internalValue: 0n},
    networkState: TabNetworkState.kNone,
    title: '',
    url: '',
  };

  protected accessor dragInProgress = false;
  protected accessor active = false;
  protected accessor inactiveFrame = false;
  protected accessor pinned = false;
  protected accessor away = false;
  protected accessor tile = false;
  protected accessor agent = false;

  // Listeners go on once, in the constructor: a row moved in the list is
  // disconnected and connected again.
  constructor() {
    super();

    this.addEventListener('contextmenu', this.onContextMenu_.bind(this));
    // Middle click closes, as in Chrome's tab strip (no autoscroll).
    this.addEventListener('mousedown', (e: MouseEvent) => {
      if (e.button === 1) {
        e.preventDefault();
      }
    });
    this.addEventListener('auxclick', (e: MouseEvent) => {
      if (e.button === 1) {
        e.preventDefault();
        this.onCloseClick();
      }
    });
  }

  private onContextMenu_(e: MouseEvent) {
    e.stopPropagation();
    e.preventDefault();

    uiController().showTabContextMenu(this.tabData.id, {
      x: e.screenX,
      y: e.screenY,
    });
  }

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties);

    if (changedProperties.has('tabData' as keyof TabElement)) {
      this.active = this.tabData.isActive;
    }
  }

  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties);

    if (changedProperties.has('tabData' as keyof TabElement)) {
      if (this.tabData.favicon.dataUrl) {
        this.style.setProperty(
            '--favicon-url', `url(${this.tabData.favicon.dataUrl})`);
      }
      this.style.setProperty('z-index', this.tabData.isActive ? '1' : '0');
    }
  }

  // Calculating the dom matrix value could be expensive.
  // This potentially could just be stored in the Tab and then updated manually
  // by the tabstrip during animation.
  getTransformX() {
    const matrix = new DOMMatrixReadOnly(this.style.transform);
    return matrix.m41;
  }

  // A blank tab reads "New Tab", not its address: Koan has no new tab page,
  // so chrome://newtab is about:blank and has no title of its own.
  protected title_(): string {
    const {title, url} = this.tabData;
    const blank = url.startsWith('chrome://newtab') || url === 'about:blank';
    return blank && (!title || url.startsWith(title)) ? 'New Tab' : title;
  }

  // A tile shows no title, so its tooltip does.
  protected tooltip_(): string {
    return this.tile ? this.title_() : '';
  }

  protected onCloseClick() {
    this.fire('tab-close-click', {id: this.tabData.id});
  }

  protected onResetClick_(e: Event) {
    e.stopPropagation();
    this.fire('tab-reset-click', {id: this.tabData.id});
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'webui-browser-tab': TabElement;
  }
}

customElements.define(TabElement.is, TabElement);
