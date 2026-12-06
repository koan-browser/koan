// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing, repeat} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {groupColorName} from './tab_group.js';
import type {TabStripElement} from './tab_strip.js';
import {TILE_DIVIDER_ID} from './tab_tree.js';
import type {Row} from './tab_tree.js';

export function getHtml(this: TabStripElement) {
  // One keyed list in one grid: tiles, their divider, pinned rows, the pinned
  // divider, then the rest, so a tab dragged across a divider stays the same
  // element and slides (or grows) to its place. Rows span the grid; tiles
  // take a cell each.
  return html`<!--_html_template_start_-->
<div id="tabstrip" style="--tile-columns: ${this.tileColumns_()}">
  ${repeat(this.items_, r => r.id, (row: Row) => html`${
    row.type === 'tab' ? html`
    <webui-browser-tab id="${this.tabIdToDomId(row.id)}"
        data-row="${row.id}" .tabData="${row.tabData}"
        .dragInProgress="${this.dragInProgress_}"
        ?inactive-frame="${this.inactiveFrame}" ?pinned="${row.pinned}"
        ?tile="${row.tile}"
        ?unloaded="${this.isUnloaded_(row)}" ?away="${this.isAway_(row)}"
        ?closable="${this.isClosable_(row)}" ?agent="${this.isAgent_(row)}"
        ?in-group="${!!row.groupId}" ?leaving="${this.isLeaving_(row.id)}"
        group-color="${row.groupId ? groupColorName(row.groupColor!) : nothing}"
        @tab-close-click="${this.onTabCloseClick}"
        @tab-reset-click="${this.onTabResetClick_}">
    </webui-browser-tab>` : html`${row.type === 'group' ? html`
    <webui-browser-tab-group data-row="${row.id}" .collectionId="${row.id}"
        .groupData="${row.groupData}" .tabCount="${row.tabCount}"
        ?agent="${this.isAgentGroup_(row)}"
        @group-toggle="${this.onGroupToggle_}">
    </webui-browser-tab-group>` : html`${row.id === TILE_DIVIDER_ID ? html`
    <div id="tileDivider" class="divider" data-row="${row.id}"
        role="separator" ?empty="${!this.hasTiles_()}">
      <div class="hint">
        <cr-icon icon="koan:star-outline"></cr-icon>
        <span>Drop here for Essentials</span>
      </div>
    </div>` : html`
    <div id="pinnedDivider" class="divider" data-row="${row.id}"
        role="separator" ?empty="${!this.hasPinned_()}">
      <div class="line"></div>
      <div class="hint">
        <cr-icon icon="koan:pin"></cr-icon>
        <span>Drop here to pin</span>
      </div>
    </div>`}`}`}`)}
  <button id="newTabButton" title="$i18n{tooltipNewTab}"
      @click="${this.onNewTabButtonClick_}">
    <cr-icon icon="cr:add"></cr-icon>
    <span>New Tab</span>
  </button>
</div>
<!--_html_template_end_-->`;
}
