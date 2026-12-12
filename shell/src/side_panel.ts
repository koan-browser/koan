// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import '//resources/cr_elements/cr_icon_button/cr_icon_button.js';
import './webview.js';

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {browserProxyFactory} from './browser.mojom-webui.js';
import {readDurationMs} from './popover_place.js';
import {getCss} from './side_panel.css.js';
import {getHtml} from './side_panel.html.js';
import type {WebviewElement} from './webview.js';

export class SidePanelElement extends CrLitElement {
  static get is() {
    return 'side-panel';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      mounted_: {type: Boolean, reflect: true, attribute: 'mounted'},
      showing_: {type: Boolean, reflect: true, attribute: 'showing'},
      title_: {state: true, type: String},
      webView: {state: true, type: Object},
    };
  }

  accessor webView: WebviewElement|null = null;
  protected accessor title_: string = '';
  protected accessor mounted_: boolean = false;
  protected accessor showing_: boolean = false;
  private hideTimer_: number = 0;

  override disconnectedCallback() {
    super.disconnectedCallback();
    clearTimeout(this.hideTimer_);
    this.hideTimer_ = 0;
  }

  show(guestContentsId: string, title: string) {
    clearTimeout(this.hideTimer_);
    this.hideTimer_ = 0;
    this.webView = document.createElement('cr-webview');
    this.webView.guestId = guestContentsId;
    this.title_ = title;
    this.mounted_ = true;
    this.showing_ = true;
  }

  protected onCloseClick_(_e: Event) {
    this.close();
  }

  async close() {
    if (!this.mounted_ || !this.showing_) {
      return;
    }
    clearTimeout(this.hideTimer_);
    this.showing_ = false;
    const duration = readDurationMs(this, '--koan-dur-base');
    const finish = async () => {
      this.hideTimer_ = 0;
      this.mounted_ = false;
      this.webView = null;
      await this.updateComplete;
      this.dispatchEvent(new Event('side-panel-closed', {bubbles: true}));
      browserProxyFactory.getInstance().handler.onSidePanelClosed();
    };
    if (duration > 0) {
      this.hideTimer_ = setTimeout(() => {
        finish();
      }, duration);
    } else {
      await finish();
    }
  }

  hide() {
    clearTimeout(this.hideTimer_);
    this.hideTimer_ = 0;
    this.showing_ = false;
    this.mounted_ = false;
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'side-panel': SidePanelElement;
  }
}

customElements.define(SidePanelElement.is, SidePanelElement);
