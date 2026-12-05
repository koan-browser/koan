// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing, repeat} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {groupColorName} from './tab_group.js';
import type {TabStripElement} from './tab_strip.js';
import type {Row, TabRow} from './tab_tree.js';

export function getHtml(this: TabStripElement) {
  const rows = this.items_;
  const pinned = rows.filter((r): r is TabRow => r.type === 'tab' && r.pinned);
  const list = rows.filter(r => !(r.type === 'tab' && r.pinned));

  const tab = (row: TabRow) => html`
    <webui-browser-tab id="${this.tabIdToDomId(row.id)}" data-row="${row.id}"
        .tabData="${row.tabData}" .dragInProgress="${this.dragInProgress_}"
        ?inactive-frame="${this.inactiveFrame}" ?pinned="${row.pinned}"
        ?in-group="${!!row.groupId}" ?leaving="${this.isLeaving_(row.id)}"
        group-color="${row.groupId ? groupColorName(row.groupColor!) : nothing}"
        @tab-close-click="${this.onTabCloseClick}">
    </webui-browser-tab>`;

  return html`<!--_html_template_start_-->
<div id="tabstrip">
  ${pinned.length ? html`
    <div id="pinnedGrid">
      ${repeat(pinned, r => r.id, tab)}
    </div>` : nothing}
  ${repeat(list, r => r.id, (row: Row) => row.type === 'tab' ? tab(row) : html`
    <webui-browser-tab-group data-row="${row.id}" .collectionId="${row.id}"
        .groupData="${row.groupData}" .tabCount="${row.tabCount}"
        @group-toggle="${this.onGroupToggle_}">
    </webui-browser-tab-group>`)}
  <button id="newTabButton" title="$i18n{tooltipNewTab}"
      @click="${this.onNewTabButtonClick_}">
    <cr-icon icon="cr:add"></cr-icon>
    <span>New Tab</span>
  </button>
</div>
<!--_html_template_end_-->`;
}
