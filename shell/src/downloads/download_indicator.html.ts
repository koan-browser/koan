// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {DownloadIndicatorElement} from './download_indicator.js';

export function getHtml(this: DownloadIndicatorElement) {
  return html`<!--_html_template_start_-->
<div id="card" role="group" tabindex="${this.shown ? '0' : '-1'}"
    aria-label="${this.cardLabel_()}"
    data-phase="${this.rendered_.phase}"
    @mousedown="${this.onCardMousedown_}"
    @mouseenter="${this.onCardMouseenter_}"
    @mouseleave="${this.onCardMouseleave_}"
    @focusin="${this.onCardFocusin_}"
    @focusout="${this.onCardFocusout_}"
    @click="${this.onCardClick_}"
    @keydown="${this.onCardKeydown_}">
  <div id="well" data-phase="${this.rendered_.phase}"
      ?data-uncertain="${!this.rendered_.certain}"
      ?data-paused="${this.rendered_.paused}">
    ${this.rendered_.phase === 'downloading' ? html`
      <svg id="ring" viewBox="0 0 28 28" aria-hidden="true">
        <circle class="track" cx="14" cy="14" r="11.5"></circle>
        <circle class="fill" cx="14" cy="14" r="11.5" pathLength="1"
            stroke-dasharray="1"
            stroke-dashoffset="${this.ringOffset_()}"></circle>
      </svg>
    ` : html``}
    <cr-icon class="wellIcon" icon="${this.wellIcon_()}"></cr-icon>
  </div>
  <div id="body">
    <span id="title">${this.title_()}</span>
    <span id="subtitle">${this.subtitle_()}</span>
    ${this.rendered_.phase === 'downloading' ? html`
      <span id="bar" ?data-uncertain="${!this.rendered_.certain}"
          ?data-paused="${this.rendered_.paused}">
        <span id="barFill" style="${this.barStyle_()}"></span>
      </span>
    ` : html``}
  </div>
  <div id="actions">
    ${this.rendered_.phase === 'downloading' &&
          (this.rendered_.certain || this.canCancel_()) ? html`
      <span class="progressSlot">
        ${this.rendered_.certain ? html`
          <span id="percent">${this.rendered_.percent}%</span>
        ` : html``}
        ${this.canCancel_() ? html`
          <button class="iconBtn cancelBtn" type="button" title="Cancel"
              aria-label="Cancel download" data-command="cancel"
              @click="${this.onActionClick_}">
            <cr-icon icon="cr:close"></cr-icon>
          </button>
        ` : html``}
      </span>
    ` : html``}
    ${this.rendered_.phase === 'completed' && this.canShowInFolder_() ? html`
      <button class="iconBtn" type="button" title="Show in folder"
          aria-label="Show in folder" data-command="show"
          @click="${this.onActionClick_}">
        <cr-icon icon="webui-browser:folder"></cr-icon>
      </button>
    ` : html``}
    ${this.rendered_.phase === 'failed' && this.recoveryAction_() ? html`
      <button class="chip" type="button"
          data-command="${this.recoveryAction_()!.command}"
          @click="${this.onActionClick_}">${
          this.recoveryAction_()!.label}</button>
    ` : html``}
    ${this.rendered_.phase === 'warning' ? html`
      <button class="chip" type="button"
          @click="${this.onReviewClick_}">Review</button>
    ` : html``}
    ${this.rendered_.phase !== 'downloading' &&
          this.rendered_.phase !== 'idle' ? html`
      <button class="iconBtn" type="button" title="Dismiss"
          aria-label="Dismiss" @click="${this.onDismissClick_}">
        <cr-icon icon="cr:close"></cr-icon>
      </button>
    ` : html``}
  </div>
</div>
<span class="announce" role="status">${this.announcement_()}</span>
<!--_html_template_end_-->`;
}
