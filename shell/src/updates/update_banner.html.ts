// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {KoanUpdateBannerElement} from './update_banner.js';

export function getHtml(this: KoanUpdateBannerElement) {
  return html`<!--_html_template_start_-->
<div id="banner" role="status" data-kind="${this.state.kind}">
  <div id="head">
    <cr-icon id="glyph" icon="${this.iconOf_()}"></cr-icon>
    <div class="text">
      <span id="title">${this.titleOf_()}</span>
      ${this.metaOf_() ? html`
        <span id="meta" title="${this.state.version}">${this.metaOf_()}</span>
      ` : html``}
    </div>
    <button id="dismiss" type="button"
        aria-label="Dismiss update notification"
        @click="${this.onDismissClick_}">
      <cr-icon icon="cr:close"></cr-icon>
    </button>
  </div>
  ${this.showProgress_() ? html`
    <span class="bar"
        ?data-uncertain="${this.state.kind === 'preparing' ||
            this.state.percent < 0}">
      <span class="barFill" style="${this.barStyle_()}"></span>
    </span>
  ` : html``}
  ${this.state.error ? html`
    <div id="error" role="alert">${this.state.error}</div>
  ` : html``}
  ${this.confirmRestart_ ? html`
    <div id="confirm">
      <span id="confirmText">An agent is active in a tab</span>
      <div class="confirmRow">
        <button class="chip" type="button"
            @click="${this.onCancelRestartClick_}">Cancel</button>
        <button class="accent" type="button"
            @click="${this.onRestartAnywayClick_}">Restart anyway</button>
      </div>
    </div>
  ` : html``}
  ${this.showActions_() ? html`
    <div id="actions">
      ${this.primaryLabel_() ? html`
        <button id="primary" type="button"
            class="${this.primaryClass_()}" title="${this.primaryTitle_()}"
            @click="${this.onPrimaryClick_}">${this.primaryLabel_()}</button>
      ` : html``}
      ${this.showNotes_() ? html`
        <button id="notes" class="chip" type="button"
            @click="${this.onNotesClick_}">What’s new</button>
      ` : html``}
    </div>
  ` : html``}
</div>
<!--_html_template_end_-->`;
}
