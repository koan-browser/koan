// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing, repeat} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {groupColorName} from './tab_group.js';
import type {TabStripElement} from './tab_strip.js';
import type {Row} from './tab_tree.js';

export function getHtml(this: TabStripElement) {
  // The tab markup appears twice (pinned grid, list): the lint allows no
  // helpers in a template file.
  return html`<!--_html_template_start_-->
<div id="tabstrip">
  ${this.pinnedRows_().length ? html`
    <div id="pinnedGrid">
      ${repeat(this.pinnedRows_(), r => r.id, r => html`
    <webui-browser-tab id="${this.tabIdToDomId(r.id)}"
        data-row="${r.id}" .tabData="${r.tabData}"
        .dragInProgress="${this.dragInProgress_}"
        ?inactive-frame="${this.inactiveFrame}" ?pinned="${r.pinned}"
        ?in-group="${!!r.groupId}" ?leaving="${this.isLeaving_(r.id)}"
        group-color="${r.groupId ? groupColorName(r.groupColor!) : nothing}"
        @tab-close-click="${this.onTabCloseClick}">
    </webui-browser-tab>`)}
    </div>` : nothing}
  ${repeat(this.listRows_(), r => r.id, (row: Row) => html`${
    row.type === 'tab' ? html`
    <webui-browser-tab id="${this.tabIdToDomId(row.id)}"
        data-row="${row.id}" .tabData="${row.tabData}"
        .dragInProgress="${this.dragInProgress_}"
        ?inactive-frame="${this.inactiveFrame}" ?pinned="${row.pinned}"
        ?in-group="${!!row.groupId}" ?leaving="${this.isLeaving_(row.id)}"
        group-color="${row.groupId ? groupColorName(row.groupColor!) : nothing}"
        @tab-close-click="${this.onTabCloseClick}">
    </webui-browser-tab>` : html`
    <webui-browser-tab-group data-row="${row.id}" .collectionId="${row.id}"
        .groupData="${row.groupData}" .tabCount="${row.tabCount}"
        @group-toggle="${this.onGroupToggle_}">
    </webui-browser-tab-group>`}`)}
  <button id="newTabButton" title="$i18n{tooltipNewTab}"
      @click="${this.onNewTabButtonClick_}">
    <cr-icon icon="cr:add"></cr-icon>
    <span>New Tab</span>
  </button>
</div>
<!--_html_template_end_-->`;
}
