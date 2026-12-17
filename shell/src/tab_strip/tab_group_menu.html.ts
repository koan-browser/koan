// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import {GROUP_COLORS} from './tab_group.js';
import type {TabGroupMenuElement} from './tab_group_menu.js';

export function getHtml(this: TabGroupMenuElement) {
  return html`<!--_html_template_start_-->
<div id="card" popover="auto" role="dialog" aria-label="Tab group options"
    @toggle="${this.onCardToggle_}">
  <input id="name" type="text" placeholder="Name this group"
      aria-label="Group name" spellcheck="false" autocomplete="off"
      .value="${this.name_}" @input="${this.onNameInput_}"
      @keydown="${this.onNameKeydown_}">
  <div id="colors" role="radiogroup" aria-label="Group color"
      @keydown="${this.onColorsKeydown_}">
    ${GROUP_COLORS.map(c => html`
      <button class="swatch" type="button" role="radio"
          title="${c.label}" aria-label="${c.label}"
          aria-checked="${this.isColorSelected_(c.color)}"
          tabindex="${this.colorTabIndex_(c.color)}"
          data-color="${c.color}"
          style="--swatch: var(--koan-group-${c.cssName})"
          @click="${this.onSwatchClick_}">
      </button>
    `)}
  </div>
  <hr>
  <div id="actions" role="menu" aria-label="Group actions"
      @keydown="${this.onActionsKeydown_}">
    <button class="action" type="button" role="menuitem"
        data-action="new-tab" @click="${this.onActionClick_}">
      <cr-icon icon="cr:add"></cr-icon>
      <span>New tab in group</span>
    </button>
    <button class="action" type="button" role="menuitem"
        data-action="toggle" @click="${this.onActionClick_}">
      <cr-icon class="toggle-icon" ?collapsed="${!!this.group_?.isCollapsed}"
          icon="cr:chevron-right"></cr-icon>
      <span>${this.toggleLabel_()}</span>
    </button>
    <button class="action" type="button" role="menuitem"
        data-action="ungroup" @click="${this.onActionClick_}">
      <span class="icon-spacer" aria-hidden="true"></span>
      <span>Ungroup</span>
    </button>
    <hr>
    <button class="action danger" type="button" role="menuitem"
        data-action="close" @click="${this.onActionClick_}">
      <cr-icon icon="cr:close"></cr-icon>
      <span>Close group</span>
    </button>
  </div>
</div>
<!--_html_template_end_-->`;
}
