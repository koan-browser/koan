// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

import {html, repeat} from '//resources/lit/v3_0/lit.rollup.js';

import type {BookmarksPanelElement} from './bookmarks_panel.js';

export function getHtml(this: BookmarksPanelElement) {
  return html`<!--_html_template_start_-->
<div id="header">
  <span id="heading">Bookmarks</span>
  <button class="icon-button" title="New folder" aria-label="New folder"
      ?disabled="${!!this.query_}" @click="${this.onNewFolderClick_}">
    <cr-icon icon="koan:create-new-folder"></cr-icon>
  </button>
  <button class="icon-button" title="Back to tabs" aria-label="Back to tabs"
      @click="${this.onCloseClick_}">
    <cr-icon icon="cr:close"></cr-icon>
  </button>
</div>
<div id="searchBox">
  <cr-icon icon="cr:search"></cr-icon>
  <input id="search" type="search" placeholder="Search bookmarks"
      aria-label="Search bookmarks" aria-controls="list" spellcheck="false"
      autocomplete="off" @input="${this.onSearchInput_}"
      @keydown="${this.onSearchKeydown_}">
</div>
<div id="list" role="tree" aria-label="Bookmarks"
    ?searching="${!!this.query_}" ?dragging="${!!this.draggingId_}"
    ?dropping-into="${!!this.dropTarget_?.intoId}"
    @scroll="${this.onListScroll_}" @keydown="${this.onListKeydown_}"
    @pointermove="${this.onListPointermove_}"
    @pointerup="${this.onListPointerup_}"
    @pointercancel="${this.onListPointercancel_}">
  <div id="rows" style="${this.listHeight_()}">
    ${repeat(this.visibleRows_(), row => row.item.id, row => html`
      <div class="row" role="treeitem" data-id="${row.item.id}"
          tabindex="${this.rowTabIndex_(row)}"
          aria-level="${row.depth + 1}"
          aria-expanded="${this.ariaExpanded_(row)}"
          ?folder="${row.item.url === null}" ?expanded="${row.expanded}"
          ?focused="${row.item.id === this.focusedId_}"
          ?entering="${this.isEntering_(row)}"
          ?drag-source="${row.item.id === this.draggingId_}"
          ?drop-into="${row.item.id === this.dropTarget_?.intoId}"
          ?menu-open="${row.item.id === this.menuRow_?.item.id}"
          style="${this.rowStyle_(row)}" title="${row.item.url || ''}"
          @click="${this.onRowClick_}" @auxclick="${this.onRowAuxclick_}"
          @contextmenu="${this.onRowContextmenu_}"
          @pointerdown="${this.onRowPointerdown_}"
          @focus="${this.onRowFocus_}">
        ${row.item.url === null ? html`
          <cr-icon class="folder-icon" icon="webui-browser:folder"></cr-icon>
        ` : html`
          <span class="favicon" style="${this.faviconStyle_(row)}"></span>
        `}
        ${row.item.id === this.renamingId_ ? html`
          <input class="rename" .value="${row.item.title}"
              aria-label="Name" spellcheck="false"
              @keydown="${this.onRenameKeydown_}"
              @blur="${this.onRenameBlur_}">
        ` : html`
          <span class="title">${this.rowTitle_(row)}</span>
          <span class="hint">${row.hint}</span>
        `}
        ${row.item.url === null ? html`
          <cr-icon class="chevron" icon="cr:chevron-right"></cr-icon>
        ` : html``}
        <button class="more" tabindex="-1" title="More" aria-label="More"
            @click="${this.onMoreClick_}"
            @pointerdown="${this.onMorePointerdown_}">
          <cr-icon icon="cr:more-vert"></cr-icon>
        </button>
      </div>
    `)}
    ${repeat(this.leavingRows_, item => item.row.item.id, item => html`
      <div class="row" aria-hidden="true" leaving
          ?folder="${item.row.item.url === null}"
          style="transform: translateY(${item.y}px); --depth: ${item.row.depth}">
        ${item.row.item.url === null ? html`
          <cr-icon class="folder-icon" icon="webui-browser:folder"></cr-icon>
        ` : html`
          <span class="favicon" style="${this.faviconStyle_(item.row)}"></span>
        `}
        <span class="title">${this.rowTitle_(item.row)}</span>
      </div>
    `)}
  </div>
  ${this.loaded_ && !this.rows_.length ? html`
    <div id="empty">
      ${this.query_ ? html`
        <span class="empty-title">No matches</span>
        <span class="empty-body">Nothing in your bookmarks matches
            “${this.query_}”.</span>
      ` : html`
        <span class="empty-icon">
          <cr-icon icon="koan:star-outline"></cr-icon>
        </span>
        <span class="empty-title">No bookmarks yet</span>
        <span class="empty-body">Press <kbd>${this.emptyHint_()}</kbd> or the
            star in the address bar to keep a page here.</span>
      `}
    </div>
  ` : html``}
</div>
<div id="toast" role="status" ?shown="${!!this.undo_}">
  <span class="toast-text">Deleted “${this.undo_?.title ?? ''}”</span>
  <button id="undo" @click="${this.onUndoClick_}">Undo</button>
</div>
<div id="menu" popover="auto" role="menu" @toggle="${this.onMenuToggle_}"
    @keydown="${this.onMenuKeydown_}">
  ${this.menuRow_?.item.url ? html`
    <button role="menuitem" data-action="current"
        @click="${this.onMenuItemClick_}">Open</button>
    <button role="menuitem" data-action="foreground"
        @click="${this.onMenuItemClick_}">Open in new tab</button>
    <button role="menuitem" data-action="window"
        @click="${this.onMenuItemClick_}">Open in new window</button>
    <hr>
  ` : html`
    <button role="menuitem" data-action="new-folder"
        @click="${this.onMenuItemClick_}">New folder inside</button>
  `}
  ${this.menuRow_ && this.menuRow_.item.permanent === null ? html`
    <button role="menuitem" data-action="rename"
        ?disabled="${!!this.query_}"
        @click="${this.onMenuItemClick_}">Rename</button>
    <button role="menuitem" data-action="delete" class="danger"
        @click="${this.onMenuItemClick_}">Delete</button>
  ` : html``}
</div>
<!--_html_template_end_-->`;
}
