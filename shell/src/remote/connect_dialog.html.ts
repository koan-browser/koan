// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {ConnectDialogElement} from './connect_dialog.js';

export function getHtml(this: ConnectDialogElement) {
  return html`<!--_html_template_start_-->
<dialog aria-labelledby="heading" @close="${this.onClose_}">
  <div id="heading">Connect over SSH</div>
  ${this.state_.available ? html`
    <label class="field">
      <span class="label">Host</span>
      <input id="host" .value="${this.typed_}" spellcheck="false"
          autocomplete="off" autocapitalize="off"
          placeholder="box, me@203.0.113.5:2222, or a Host from ~/.ssh/config"
          role="combobox" aria-autocomplete="list" aria-controls="hosts"
          aria-expanded="${this.matches_().length > 0}"
          aria-activedescendant="${this.activeId_()}"
          @input="${this.onInput_}" @keydown="${this.onFieldKeydown_}">
    </label>
    <div id="hosts" role="listbox" aria-label="Hosts in your ssh config"
        ?hidden="${this.matches_().length === 0}">
      ${this.matches_().map((host, index) => html`
        <div class="option" role="option" id="${this.optionId_(index)}"
            data-host="${host}" aria-selected="${index === this.active_}"
            @mousedown="${this.onOptionMousedown_}"
            @click="${this.onOptionClick_}">${host}</div>
      `)}
    </div>
    <p id="what">${this.whatText_()}</p>
    <p class="note">While the tunnel is down, nothing in this profile loads.
      ssh uses your own config, keys and agent.</p>
    ${this.replacesText_() ? html`
      <p class="note">${this.replacesText_()}</p>
    ` : html``}
    ${this.error_ ? html`
      <p id="error" role="alert">${this.error_}</p>
    ` : html``}
  ` : html`
    <p id="unavailable">SSH isn’t available in the Flatpak yet: its
      sandbox can’t use your ssh config, keys or agent.</p>
  `}
  <div id="buttons">
    ${this.state_.available ? html`
      <button id="cancel" type="button" @click="${this.onCancelClick_}">
        Cancel
      </button>
      <button id="connect" class="primary" type="button"
          ?disabled="${!this.canConnect_()}" @click="${this.onConnectClick_}">
        Connect
      </button>
    ` : html`
      <button id="cancel" type="button" @click="${this.onCancelClick_}">
        Close
      </button>
    `}
  </div>
</dialog>
<!--_html_template_end_-->`;
}
