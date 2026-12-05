// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {BookmarkEditorElement} from './bookmark_editor.js';

export function getHtml(this: BookmarkEditorElement) {
  return html`<!--_html_template_start_-->
<div id="card" popover="auto" role="dialog" aria-labelledby="heading"
    @toggle="${this.onToggle_}" @keydown="${this.onKeydown_}">
  <div id="heading">
    <cr-icon icon="cr:star-filled"></cr-icon>
    <span>${this.heading_()}</span>
  </div>
  <label class="field">
    <span class="label">Name</span>
    <input id="name" .value="${this.title_}" spellcheck="false"
        @input="${this.onNameInput_}">
  </label>
  <label class="field">
    <span class="label">Folder</span>
    <select id="folder" .value="${this.folderId_}" ?disabled="${!this.item_}"
        @change="${this.onFolderChange_}">
      ${this.folders_.map(folder => html`
        <option value="${folder.id}" ?selected="${folder.id === this.folderId_}">
          ${folder.label}
        </option>
      `)}
    </select>
  </label>
  <div id="buttons">
    <button id="remove" ?disabled="${!this.item_}"
        @click="${this.onRemoveClick_}">Remove</button>
    <button id="done" @click="${this.onDoneClick_}">Done</button>
  </div>
</div>
<!--_html_template_end_-->`;
}
