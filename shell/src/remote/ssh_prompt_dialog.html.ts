// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {SshPromptDialogElement} from './ssh_prompt_dialog.js';

export function getHtml(this: SshPromptDialogElement) {
  return html`<!--_html_template_start_-->
<dialog aria-labelledby="heading" aria-describedby="lead"
    data-kind="${this.kind_()}"
    @keydown="${this.onDialogKeydown_}" @cancel="${this.onCancel_}"
    @click="${this.onDialogClick_}" @pointermove="${this.onDialogPointermove_}"
    @pointerleave="${this.onDialogPointerleave_}"
    @close="${this.onClose_}">
  ${this.current_ ? html`
    <div id="heading">${this.title_()}</div>
    ${this.destinationLine_() ? html`
      <p id="destination">${this.destinationLine_()}</p>
    ` : html``}
    ${this.lead_() ? html`<p id="lead" class="note">${this.lead_()}</p>` :
                     html``}
    ${this.fingerprint_() ? html`
      <div class="label">Fingerprint</div>
      <div id="fingerprint" class="quote">${this.fingerprint_()}</div>
    ` : html``}
    <div class="label">ssh says</div>
    <div id="text" class="quote">${this.text_()}</div>
    ${this.keychainNote_() ? html`
      <p class="note">${this.keychainNote_()}</p>
    ` : html``}
    ${this.retry_ ? html`
      <p id="retry" role="alert">That didn’t work. Try again.</p>
    ` : html``}
    ${this.isSecret_() ? html`
      <input id="secret" type="password" autocomplete="off"
          spellcheck="false" autofocus
          aria-label="${this.fieldLabel_()}"
          placeholder="${this.fieldLabel_()}"
          @input="${this.onSecretInput_}"
          @keydown="${this.onSecretKeydown_}">
    ` : html``}
    ${this.error_ ? html`
      <p id="error" role="alert">${this.error_}</p>
    ` : html``}
    ${this.queuedText_() ? html`
      <p id="queued" class="note">${this.queuedText_()}</p>
    ` : html``}
    <div id="buttons">
      ${this.isSecret_() ? html`
        <button id="cancel" type="button" @click="${this.onCancelClick_}">
          Cancel
        </button>
        <button id="continue" class="primary" type="button"
            ?disabled="${this.empty_}" @click="${this.onContinueClick_}">
          Continue
        </button>
      ` : html``}
      ${this.kind_() === 'hostKey' ? html`
        <button id="yes" type="button" @click="${this.onYesClick_}">
          Trust
        </button>
        <button id="no" class="primary" type="button" autofocus
            @click="${this.onNoClick_}">Don’t Trust</button>
      ` : html``}
      ${this.kind_() === 'confirm' ? html`
        <button id="no" type="button" autofocus @click="${this.onNoClick_}">
          No
        </button>
        <button id="yes" type="button" @click="${this.onYesClick_}">
          Yes
        </button>
      ` : html``}
      ${this.kind_() === 'notice' ? html`
        <button id="hide" type="button" autofocus
            @click="${this.onHideClick_}">Hide</button>
      ` : html``}
    </div>
  ` : html``}
</dialog>
<!--_html_template_end_-->`;
}
