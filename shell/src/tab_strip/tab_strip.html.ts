// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing, repeat} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {groupColorName} from './tab_group.js';
import type {DrawnRow, LeavingRow, TabStripElement} from './tab_strip.js';
import {DIVIDER_ID, TILE_DIVIDER_ID} from './tab_tree.js';

export function getHtml(this: TabStripElement) {
  // Essentials + Pinned stay fixed at top above a separately scrolling
  // virtualized unpinned list, with #pinnedDivider anchoring the split.
  return html`<!--_html_template_start_-->
<div id="tabstrip" style="--tile-columns: ${this.tileColumns_()}"
    role="tablist" aria-orientation="vertical" aria-label="Tabs"
    @keydown="${this.onTabstripKeydown_}"
    @focusin="${this.onTabstripFocusin_}"
    @focusout="${this.onTabstripFocusout_}">
  <div id="pinnedSection">
    ${repeat(this.pinnedRows_(), r => r.id, (row: DrawnRow) => html`${
      row.type === 'tab' ? html`
      <webui-browser-tab id="${this.tabIdToDomId(row.id)}"
          data-row="${row.id}" .tabData="${row.tabData}"
          role="tab" aria-selected="${row.tabData.isActive}"
          aria-posinset="${this.tabNumber_(row.id)}"
          aria-setsize="${this.tabTotal_()}"
          tabindex="${this.tabIndexFor_(row.id)}"
          .dragInProgress="${this.dragInProgress_}"
          ?inactive-frame="${this.inactiveFrame}" ?pinned="${row.pinned}"
          ?tile="${row.tile}"
          ?unloaded="${this.isUnloaded_(row)}" ?away="${this.isAway_(row)}"
          ?closable="${this.isClosable_(row)}" ?agent="${this.isAgent_(row)}"
          ?entering="${this.isEntering_(row.id)}"
          split="${row.split ?? nothing}"
          @tab-close-click="${this.onTabCloseClick}"
          @tab-reset-click="${this.onTabResetClick_}"
          @tab-mute-click="${this.onTabMuteClick_}">
      </webui-browser-tab>` : html`${row.id === TILE_DIVIDER_ID ? html`
      <div id="tileDivider" class="divider" data-row="${row.id}"
          role="separator" ?empty="${!this.hasTiles_()}">
        <div class="hint">
          <cr-icon icon="koan:star-outline"></cr-icon>
          <span>Drop here for Essentials</span>
        </div>
      </div>` : nothing}`}`)}
    ${repeat(this.leavingPinnedRows_(), item => item.row.id,
        (item: LeavingRow) => html`
      <webui-browser-tab aria-hidden="true" leaving
          .tabData="${item.row.tabData}"
          ?inactive-frame="${this.inactiveFrame}" ?pinned="${item.row.pinned}"
          ?tile="${item.row.tile}"
          split="${item.row.split ?? nothing}"
          style="${this.leavingStyle_(item)}">
      </webui-browser-tab>`)}
  </div>
  <div id="pinnedDivider" class="divider" data-row="${DIVIDER_ID}"
      role="separator" ?empty="${!this.hasPinned_()}">
    <div class="line"></div>
    <div class="hint">
      <cr-icon icon="koan:pin"></cr-icon>
      <span>Drop here to pin</span>
    </div>
  </div>
  <div id="tabScroll">
    <div id="unpinnedList">
      ${repeat(this.unpinnedDrawnRows_(), r => r.id, (row: DrawnRow) => html`${
        row.type === 'tab' ? html`
        <webui-browser-tab id="${this.tabIdToDomId(row.id)}"
            data-row="${row.id}" .tabData="${row.tabData}"
            role="tab" aria-selected="${row.tabData.isActive}"
            aria-posinset="${this.tabNumber_(row.id)}"
            aria-setsize="${this.tabTotal_()}"
            tabindex="${this.tabIndexFor_(row.id)}"
            .dragInProgress="${this.dragInProgress_}"
            ?inactive-frame="${this.inactiveFrame}" ?pinned="${row.pinned}"
            ?tile="${row.tile}"
            ?unloaded="${this.isUnloaded_(row)}" ?away="${this.isAway_(row)}"
            ?closable="${this.isClosable_(row)}" ?agent="${this.isAgent_(row)}"
            ?in-group="${!!row.groupId}"
            group-pos="${row.groupPos ?? nothing}"
            ?entering="${this.isEntering_(row.id)}"
            ?group-entering="${this.isGroupEntering_(row.id)}"
            group-enter-rank="${this.groupEnterRank_(row.id) || nothing}"
            split="${row.split ?? nothing}"
            group-color="${row.groupId ? groupColorName(row.groupColor!) : nothing}"
            @tab-close-click="${this.onTabCloseClick}"
            @tab-reset-click="${this.onTabResetClick_}"
            @tab-mute-click="${this.onTabMuteClick_}">
        </webui-browser-tab>` : html`${row.type === 'spacer' ? html`
        <div class="spacer" style="height: ${row.height}px"></div>` : html`${
        row.type === 'group' ? html`
        <webui-browser-tab-group data-row="${row.id}" .collectionId="${row.id}"
            .groupData="${row.groupData}" .tabCount="${row.tabCount}"
            .focusable="${this.tabIndexFor_(row.id) === 0}"
            ?agent="${this.isAgentGroup_(row)}"
            ?menu-open="${row.id === this.openGroupMenuId_}"
            @group-toggle="${this.onGroupToggle_}"
            @group-menu="${this.onGroupMenu_}">
        </webui-browser-tab-group>` : nothing}`}`}`)}
      ${repeat(this.leavingUnpinnedRows_(), item => item.row.id,
          (item: LeavingRow) => html`
        <webui-browser-tab aria-hidden="true" leaving
            .tabData="${item.row.tabData}"
            ?inactive-frame="${this.inactiveFrame}" ?pinned="${item.row.pinned}"
            ?tile="${item.row.tile}" ?in-group="${!!item.row.groupId}"
            group-pos="${item.row.groupPos ?? nothing}"
            split="${item.row.split ?? nothing}"
            group-color="${item.row.groupId ? groupColorName(item.row.groupColor!) : nothing}"
            style="${this.leavingStyle_(item)}">
        </webui-browser-tab>`)}
      <button id="newTabButton" title="$i18n{tooltipNewTab}"
          @click="${this.onNewTabButtonClick_}">
        <cr-icon icon="cr:add"></cr-icon>
        <span>New Tab</span>
      </button>
    </div>
  </div>
</div>
<koan-tab-group-menu id="groupMenu"
    @group-update-title="${this.onGroupUpdateTitle_}"
    @group-update-color="${this.onGroupUpdateColor_}"
    @group-new-tab="${this.onGroupNewTab_}"
    @group-toggle="${this.onGroupToggle_}"
    @group-ungroup="${this.onGroupUngroup_}"
    @group-close="${this.onGroupClose_}"
    @koan-popover-closed="${this.onGroupMenuKoanPopoverClosed_}">
</koan-tab-group-menu>
<!--_html_template_end_-->`;
}
