// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';
import {repeat} from '//resources/lit/v3_0/lit.rollup.js';

import type {DownloadsButtonElement} from './downloads_button.js';

export function getHtml(this: DownloadsButtonElement) {
  return html`<!--_html_template_start_-->
<button id="button" type="button"
    aria-label="${this.buttonLabel_()}" aria-haspopup="dialog"
    aria-expanded="${this.open_}" ?hidden="${!this.shown}"
    @mousedown="${this.onButtonMousedown_}"
    @pointerdown="${this.onButtonPointerdown_}"
    @click="${this.onButtonClick_}">
  <span id="halo" aria-hidden="true"></span>
  <svg id="ring" viewBox="0 0 30 30" aria-hidden="true">
    <circle class="track" cx="15" cy="15" r="13"></circle>
    <circle class="fill" cx="15" cy="15" r="13" pathLength="1"
        stroke-dasharray="1"
        stroke-dashoffset="${this.ringOffset_()}"></circle>
  </svg>
  <cr-icon id="glyph" icon="koan:download"></cr-icon>
  <cr-icon id="checkGlyph" icon="koan:check" aria-hidden="true"></cr-icon>
  <span id="badge"></span>
</button>
<div id="card" popover="auto" role="dialog" aria-labelledby="heading"
    @beforetoggle="${this.onBeforetoggle_}"
    @toggle="${this.onToggle_}" @keydown="${this.onListKeydown_}">
  <div id="header">
    <span id="heading">Downloads</span>
    <button id="showAll" type="button" @click="${this.onShowAllClick_}">
      All downloads
    </button>
  </div>
  <div id="list" role="list">
    ${repeat(this.downloads.items, row => row.id, row => html`
      <div class="row" role="listitem" tabindex="0" data-id="${row.id}"
          data-state="${this.stateOf_(row)}" ?data-warning="${row.warning}"
          ?data-clickable="${row.open || row.review}"
          title="${row.name}"
          @click="${this.onRowClick_}" @keydown="${this.onRowKeydown_}">
        <cr-icon class="file" icon="${this.iconOf_(row)}"></cr-icon>
        <div class="text">
          <span class="name">${row.name}</span>
          <span class="status">${row.status}</span>
          ${this.showBar_(row) ? html`
            <span class="bar" ?data-uncertain="${row.percent < 0}"
                ?data-paused="${this.pausedOf_(row)}">
              <span class="barFill" style="${this.barStyle_(row)}"></span>
            </span>
          ` : html``}
        </div>
        <div class="actions">
          ${this.actionsOf_(row).map(action => html`
            <button class="action" type="button" title="${action.label}"
                aria-label="${action.label}" data-command="${action.command}"
                @click="${this.onActionClick_}">
              <cr-icon icon="${this.actionIcon_(action)}"></cr-icon>
            </button>
          `)}
          ${row.primary ? html`
            <button class="primary" type="button"
                data-command="${row.primary.command}"
                @click="${this.onActionClick_}">${row.primary.label}</button>
          ` : html``}
          ${row.review ? html`
            <button class="primary" type="button" data-command="review"
                @click="${this.onActionClick_}">Review</button>
          ` : html``}
        </div>
      </div>
    `)}
  </div>
</div>
<!--_html_template_end_-->`;
}
