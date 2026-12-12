// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {RemoteDotElement} from './remote_dot.js';

export function getHtml(this: RemoteDotElement) {
  return html`<!--_html_template_start_-->
<button id="dot" type="button" title="${this.tooltip_()}"
    aria-label="${this.tooltip_()}" aria-haspopup="menu"
    aria-expanded="${this.open_}" @pointerdown="${this.onDotPointerdown_}"
    @click="${this.onDotClick_}">
  <span id="light"></span>
</button>
<div id="menu" popover="auto" role="menu" aria-labelledby="host"
    @toggle="${this.onToggle_}" @keydown="${this.onMenuKeydown_}">
  <div id="header">
    <span id="light2" aria-hidden="true"></span>
    <div class="text">
      <span id="host">${this.host_()}</span>
      <span id="stateLine">${this.stateLine_()}</span>
    </div>
  </div>
  ${this.detail_() ? html`
    <div id="detail" class="quote">${this.detail_()}</div>
  ` : html``}
  ${this.overrideLine_() ? html`
    <div class="note">${this.overrideLine_()}</div>
  ` : html``}
  ${this.removedLine_() ? html`
    <div id="removed" class="note">${this.removedLine_()}</div>
  ` : html``}
  <div class="separator"></div>
  <button id="reconnect" class="item" type="button" role="menuitem"
      ?disabled="${!this.canReconnect_()}"
      @click="${this.onReconnectClick_}">Reconnect</button>
  ${this.canForgetHostKey_() ? html`
    <button id="forgetKey" class="item" type="button" role="menuitem"
        @click="${this.onForgetHostKeyClick_}">Forget the saved key for
      ${this.host_()}</button>
  ` : html``}
  <button id="stop" class="item" type="button" role="menuitem"
      @click="${this.onStopClick_}">Stop using ${this.host_()}</button>
</div>
<!--_html_template_end_-->`;
}
