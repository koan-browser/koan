// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// The bookmarks panel: the sidebar's second view, in place of the tab list.
// One list of rows over the profile's bookmarks, with folders, search, open,
// rename, delete (with undo) and drag or Alt+arrow to reorder.
// Note: .agents/notes/features/bookmarks.md

import '//resources/cr_elements/cr_icon/cr_icon.js';
import '../icons.html.js';

import {getFaviconForPageURL} from '//resources/js/icon.js';
import {CrLitElement, nothing} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import {PermanentFolderType} from '../bookmarks_api.mojom-webui.js';
import {placePopover, pointAnchor, readDurationMs} from '../popover_place.js';
import type {PopoverAnchor} from '../popover_place.js';

import {getCss} from './bookmarks_panel.css.js';
import {getHtml} from './bookmarks_panel.html.js';
import {bookmarksStore} from './bookmarks_store.js';
import type {BookmarkItem, OpenDisposition} from './bookmarks_store.js';

// Rows have one height, so only the rows on screen exist and each sits at
// index * ROW_HEIGHT (a transform, so a move or an opened folder slides).
export const ROW_HEIGHT = 32;
// Rows built above and below the visible ones.
const OVERSCAN = 8;
// Search shows at most this many matches.
const SEARCH_LIMIT = 200;
// Pointer travel before a press becomes a drag.
const DRAG_SLOP = 4;
const UNDO_MS = 6000;

export interface BookmarkRow {
  item: BookmarkItem;
  depth: number;
  // Where the row sits in the core's tree (search rows too).
  parentId: string;
  index: number;
  expanded: boolean;
  // Folder path, for search results.
  hint: string;
}

interface Drop {
  // The other rows open a gap at this index (counted without the dragged
  // row), where the row lands.
  gap: number;
  // Insert into `parentId` at `index` (as the user sees it), the dragged row
  // taking `depth`; or into the folder row `intoId`, which lights up. An
  // empty `parentId`: nowhere to drop here.
  parentId: string;
  index: number;
  depth: number;
  intoId: string;
}

interface Drag {
  row: BookmarkRow;
  pointerId: number;
  startY: number;
  // Pointer offset inside the row.
  grabY: number;
  started: boolean;
}

const isMac = navigator.userAgent.includes('Mac');

export class BookmarksPanelElement extends CrLitElement {
  static get is() {
    return 'koan-bookmarks-panel';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      rows_: {state: true, type: Array},
      first_: {state: true, type: Number},
      last_: {state: true, type: Number},
      focusedId_: {state: true, type: String},
      query_: {state: true, type: String},
      renamingId_: {state: true, type: String},
      menuRow_: {state: true, type: Object},
      undo_: {state: true, type: Object},
      dropTarget_: {state: true, type: Object},
      draggingId_: {state: true, type: String},
      dragY_: {state: true, type: Number},
      loaded_: {state: true, type: Boolean},
      leavingRows_: {state: true, type: Array},
    };
  }

  protected accessor rows_: BookmarkRow[] = [];
  protected accessor leavingRows_:
      Array<{row: BookmarkRow, y: number, expiresAt: number}> = [];
  protected accessor first_: number = 0;
  protected accessor last_: number = 0;
  protected accessor focusedId_: string = '';
  protected accessor query_: string = '';
  protected accessor renamingId_: string = '';
  protected accessor menuRow_: BookmarkRow|null = null;
  protected accessor undo_: {title: string, restore: () => void}|null = null;
  protected accessor dropTarget_: Drop|null = null;
  protected accessor draggingId_: string = '';
  protected accessor dragY_: number = 0;
  protected accessor loaded_: boolean = false;

  // Open folders. Lost with the shell, like a scroll position.
  private expanded_ = new Set<string>();
  private unsubscribe_: (() => void)|null = null;
  private resizeObserver_: ResizeObserver|null = null;
  private viewportHeight_ = 0;
  private scrollTop_ = 0;
  private drag_: Drag|null = null;
  // A drag just ended: the click that follows it opens nothing.
  private suppressClick_ = false;
  private undoTimer_ = 0;
  // A folder just created, to rename once the core reports it.
  private renameWhenShown_ = '';
  // Each row's index in `rows_`.
  private rowIndices_ = new Map<string, number>();
  // Rows that just appeared because a folder opened.
  private entering_ = new Set<string>();
  private leavingTimer_ = 0;

  override connectedCallback() {
    super.connectedCallback();
    this.unsubscribe_ = bookmarksStore.subscribe(() => this.refresh_());
    bookmarksStore.load().then(() => this.refresh_());
    this.refresh_();
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    this.unsubscribe_?.();
    this.unsubscribe_ = null;
    this.resizeObserver_?.disconnect();
    this.resizeObserver_ = null;
    clearTimeout(this.leavingTimer_);
    this.leavingTimer_ = 0;
  }

  override firstUpdated() {
    const list = this.list_;
    this.resizeObserver_ = new ResizeObserver(entries => {
      this.viewportHeight_ = entries[0]!.contentRect.height;
      this.updateRange_();
    });
    this.resizeObserver_.observe(list);
  }

  override updated(changed: PropertyValues<this>) {
    super.updated(changed);
    if (this.renameWhenShown_ && this.rowIndex_(this.renameWhenShown_) !== -1) {
      const id = this.renameWhenShown_;
      this.renameWhenShown_ = '';
      this.focusedId_ = id;
      this.startRename_(id);
    }
  }

  // Focus the search field (opening the panel).
  focusSearch() {
    const search = this.shadowRoot.querySelector<HTMLInputElement>('#search');
    search?.focus();
    search?.select();
  }

  private get list_(): HTMLElement {
    return this.shadowRoot.querySelector<HTMLElement>('#list')!;
  }

  // Rows ------------------------------------------------------------------

  private refresh_() {
    this.loaded_ = bookmarksStore.loaded;
    this.rows_ = this.query_ ? this.searchRows_() : this.treeRows_();
    this.rowIndices_ = new Map(this.rows_.map((row, i) => [row.item.id, i]));
    if (this.focusedId_ && this.rowIndex_(this.focusedId_) === -1) {
      this.focusedId_ = '';
    }
    this.updateRange_();
  }

  // The bookmarks bar and Other bookmarks show as one list: Koan has no
  // bookmarks bar, and Ctrl+D files into whichever folder was used last.
  // Mobile and managed bookmarks keep their folder.
  private treeRows_(): BookmarkRow[] {
    const rows: BookmarkRow[] = [];
    const extra: BookmarkItem[] = [];
    for (const root of bookmarksStore.roots()) {
      if (root.permanent === PermanentFolderType.kBookmarkBar ||
          root.permanent === PermanentFolderType.kOther) {
        this.addChildren_(rows, root.id, 0);
      } else if (bookmarksStore.childrenOf(root.id).length) {
        extra.push(root);
      }
    }
    for (const root of extra) {
      const expanded = this.expanded_.has(root.id);
      rows.push({
        item: root,
        depth: 0,
        parentId: root.parentId,
        index: 0,
        expanded,
        hint: '',
      });
      if (expanded) {
        this.addChildren_(rows, root.id, 1);
      }
    }
    return rows;
  }

  private addChildren_(rows: BookmarkRow[], folderId: string, depth: number) {
    bookmarksStore.childrenOf(folderId).forEach((item, index) => {
      const expanded = item.url === null && this.expanded_.has(item.id);
      rows.push({item, depth, parentId: folderId, index, expanded, hint: ''});
      if (expanded) {
        this.addChildren_(rows, item.id, depth + 1);
      }
    });
  }

  private searchRows_(): BookmarkRow[] {
    const query = this.query_.toLowerCase();
    const rows: BookmarkRow[] = [];
    for (const item of bookmarksStore.allBookmarks()) {
      if (item.title.toLowerCase().includes(query) ||
          item.url!.toLowerCase().includes(query)) {
        rows.push({
          item,
          depth: 0,
          parentId: item.parentId,
          index: 0,
          expanded: false,
          hint: this.folderPath_(item),
        });
        if (rows.length === SEARCH_LIMIT) {
          break;
        }
      }
    }
    return rows;
  }

  // "Work / Docs" for a bookmark in a folder; empty at the top level.
  private folderPath_(item: BookmarkItem): string {
    const names: string[] = [];
    for (let at = bookmarksStore.get(item.parentId);
         at && at.permanent === null; at = bookmarksStore.get(at.parentId)) {
      names.unshift(at.title);
    }
    return names.join(' / ');
  }

  private rowIndex_(id: string): number {
    return this.rowIndices_.get(id) ?? -1;
  }

  // Virtualizing ------------------------------------------------------------

  protected onListScroll_(e: Event) {
    this.scrollTop_ = (e.target as HTMLElement).scrollTop;
    this.entering_.clear();
    this.updateRange_();
  }

  private updateRange_() {
    const count = this.rows_.length;
    this.first_ = Math.max(0, Math.floor(this.scrollTop_ / ROW_HEIGHT) - OVERSCAN);
    this.last_ = Math.min(
        count,
        Math.ceil((this.scrollTop_ + this.viewportHeight_) / ROW_HEIGHT) +
            OVERSCAN);
  }

  protected visibleRows_(): BookmarkRow[] {
    const rows = this.rows_.slice(this.first_, this.last_);
    // The focused row stays in the DOM so focus isn't lost while scrolling.
    const focused = this.rowIndex_(this.focusedId_);
    if (focused !== -1 && (focused < this.first_ || focused >= this.last_)) {
      rows.push(this.rows_[focused]!);
    }
    return rows;
  }

  protected rowStyle_(row: BookmarkRow): string {
    let index = this.rowIndex_(row.item.id);
    let depth = row.depth;
    let y = index * ROW_HEIGHT;
    const drop = this.dropTarget_;
    if (this.draggingId_ && drop) {
      if (row.item.id === this.draggingId_) {
        // It follows the pointer and takes the depth it would land at.
        y = this.dragY_;
        depth = drop.parentId && !drop.intoId ? drop.depth : depth;
      } else {
        // The others close up behind it and open a gap where it would land.
        if (index > this.rowIndex_(this.draggingId_)) {
          index -= 1;
        }
        y = (index >= drop.gap ? index + 1 : index) * ROW_HEIGHT;
      }
    }
    return `transform: translateY(${y}px); --depth: ${depth}`;
  }

  protected faviconStyle_(row: BookmarkRow): string {
    return `background-image: ${getFaviconForPageURL(row.item.url!, false)}`;
  }

  protected listHeight_(): string {
    return `height: ${this.rows_.length * ROW_HEIGHT}px`;
  }

  protected rowTitle_(row: BookmarkRow): string {
    return row.item.title || row.item.url || 'Untitled folder';
  }

  protected ariaExpanded_(row: BookmarkRow): string|typeof nothing {
    return row.item.url === null ? String(row.expanded) : nothing;
  }

  protected isPermanent_(row: BookmarkRow): boolean {
    return row.item.permanent !== null;
  }

  protected emptyHint_(): string {
    return isMac ? '⌘D' : 'Ctrl+D';
  }

  protected rowTabIndex_(row: BookmarkRow): number {
    const focused = this.focusedId_ || this.rows_[0]?.item.id;
    return row.item.id === focused ? 0 : -1;
  }

  // Keyboard -----------------------------------------------------------------

  protected onSearchInput_(e: Event) {
    this.query_ = (e.target as HTMLInputElement).value.trim();
    this.list_.scrollTop = 0;
    this.scrollTop_ = 0;
    this.focusedId_ = '';
    this.refresh_();
  }

  protected onSearchKeydown_(e: KeyboardEvent) {
    if (e.key === 'ArrowDown' && this.rows_.length) {
      e.preventDefault();
      this.focusRow_(0);
    } else if (e.key === 'Enter' && this.rows_.length) {
      e.preventDefault();
      this.activate_(this.rows_[0]!, this.dispositionFor_(e));
    } else if (e.key === 'Escape') {
      e.preventDefault();
      e.stopPropagation();
      if (this.query_) {
        (e.target as HTMLInputElement).value = '';
        this.query_ = '';
        this.refresh_();
      } else {
        this.close_();
      }
    }
  }

  protected onListKeydown_(e: KeyboardEvent) {
    if (this.renamingId_ || !(e.target as HTMLElement).matches('.row')) {
      return;
    }
    const index = this.rowIndex_(this.focusedId_);
    const row = this.rows_[index];
    if (!row) {
      return;
    }
    const mod = isMac ? e.metaKey : e.ctrlKey;
    let handled = true;
    switch (e.key) {
      case 'ArrowDown':
        if (e.altKey) {
          this.moveBy_(row, 1);
        } else {
          this.focusRow_(Math.min(index + 1, this.rows_.length - 1));
        }
        break;
      case 'ArrowUp':
        if (e.altKey) {
          this.moveBy_(row, -1);
        } else if (index === 0) {
          this.focusSearch();
        } else {
          this.focusRow_(index - 1);
        }
        break;
      case 'Home':
        this.focusRow_(0);
        break;
      case 'End':
        this.focusRow_(this.rows_.length - 1);
        break;
      case 'ArrowRight':
        if (row.item.url === null && !row.expanded) {
          this.toggle_(row);
        } else if (row.expanded) {
          this.focusRow_(index + 1);
        }
        break;
      case 'ArrowLeft':
        if (row.expanded) {
          this.toggle_(row);
        } else {
          const parent = this.rowIndex_(row.parentId);
          if (parent !== -1) {
            this.focusRow_(parent);
          }
        }
        break;
      case 'Enter':
        this.activate_(row, this.dispositionFor_(e));
        break;
      case 'F2':
        this.startRename_(row.item.id);
        break;
      case 'Delete':
      case 'Backspace':
        this.delete_(row);
        break;
      case 'ContextMenu':
        this.openMenu_(row, null);
        break;
      case 'F10':
        handled = e.shiftKey;
        if (handled) {
          this.openMenu_(row, null);
        }
        break;
      case 'Escape':
        this.close_();
        break;
      case 'z':
        handled = mod && !!this.undo_;
        if (handled) {
          this.onUndoClick_();
        }
        break;
      default:
        handled = false;
        // Typing searches: the key lands in the search field.
        if (e.key.length === 1 && !mod && !e.altKey) {
          this.focusSearch();
        }
    }
    if (handled) {
      e.preventDefault();
      e.stopPropagation();
    }
  }

  private focusRow_(index: number) {
    const row = this.rows_[index];
    if (!row) {
      return;
    }
    this.focusedId_ = row.item.id;
    // Scroll it into view; reads before writes.
    const list = this.list_;
    const top = index * ROW_HEIGHT;
    if (top < list.scrollTop) {
      list.scrollTop = top;
    } else if (top + ROW_HEIGHT > list.scrollTop + list.clientHeight) {
      list.scrollTop = top + ROW_HEIGHT - list.clientHeight;
    }
    this.updateComplete.then(() => {
      this.shadowRoot
          .querySelector<HTMLElement>(`.row[data-id="${CSS.escape(row.item.id)}"]`)
          ?.focus({preventScroll: true});
    });
  }

  protected onRowFocus_(e: FocusEvent) {
    this.focusedId_ = (e.currentTarget as HTMLElement).dataset['id']!;
  }

  // Alt+Up/Down: one place up or down among the row's siblings.
  private moveBy_(row: BookmarkRow, delta: number) {
    if (this.query_ || this.isPermanent_(row)) {
      return;
    }
    const siblings = bookmarksStore.childrenOf(row.parentId).length;
    const index = row.index + delta;
    if (index < 0 || index >= siblings) {
      return;
    }
    bookmarksStore.move(row.item.id, row.parentId, index);
    this.focusRow_(this.rowIndex_(row.item.id));
  }

  // Opening ---------------------------------------------------------------

  // Chrome's bookmark conventions: Ctrl (Cmd) for a background tab, with
  // Shift for a foreground one, Shift alone for a window.
  private dispositionFor_(e: KeyboardEvent|MouseEvent): OpenDisposition {
    const mod = isMac ? e.metaKey : e.ctrlKey;
    if (mod || (e instanceof MouseEvent && e.button === 1)) {
      return e.shiftKey ? 'foreground' : 'background';
    }
    return e.shiftKey ? 'window' : 'current';
  }

  private activate_(row: BookmarkRow, disposition: OpenDisposition) {
    if (row.item.url === null) {
      this.toggle_(row);
      return;
    }
    bookmarksStore.open(row.item.id, disposition);
  }

  private fadeOut_(rows: Array<{row: BookmarkRow, y: number}>) {
    if (!rows.length) {
      return;
    }
    const duration = readDurationMs(this, '--koan-dur-fast');
    if (!duration) {
      return;
    }
    const now = performance.now();
    const currentIds = new Set(this.rows_.map(r => r.item.id));
    const incomingIds = new Set(rows.map(r => r.row.item.id));
    const merged: Array<{row: BookmarkRow, y: number, expiresAt: number}> = [];
    for (const entry of this.leavingRows_) {
      if (entry.expiresAt > now && !currentIds.has(entry.row.item.id) &&
          !incomingIds.has(entry.row.item.id) && merged.length < 12) {
        merged.push(entry);
      }
    }
    for (const entry of rows) {
      if (merged.length >= 12) {
        break;
      }
      merged.push({...entry, expiresAt: now + duration});
    }
    this.leavingRows_ = merged;
    this.scheduleLeavingPrune_();
  }

  private scheduleLeavingPrune_() {
    clearTimeout(this.leavingTimer_);
    this.leavingTimer_ = 0;
    if (!this.leavingRows_.length) {
      return;
    }
    let nextExpiry = Infinity;
    for (const entry of this.leavingRows_) {
      if (entry.expiresAt < nextExpiry) {
        nextExpiry = entry.expiresAt;
      }
    }
    const delay = Math.max(0, nextExpiry - performance.now());
    this.leavingTimer_ = setTimeout(() => {
      this.leavingTimer_ = 0;
      const now = performance.now();
      this.leavingRows_ = this.leavingRows_.filter(e => e.expiresAt > now);
      this.scheduleLeavingPrune_();
    }, delay);
  }

  private toggle_(row: BookmarkRow) {
    const prevRows = this.rows_;
    const prevFirst = this.first_;
    const prevLast = this.last_;
    const before = new Set(prevRows.map(r => r.item.id));
    const collapsing = this.expanded_.has(row.item.id);
    if (collapsing) {
      this.expanded_.delete(row.item.id);
    } else {
      this.expanded_.add(row.item.id);
    }
    this.refresh_();
    if (collapsing) {
      const after = new Set(this.rows_.map(r => r.item.id));
      const removed: Array<{row: BookmarkRow, y: number}> = [];
      for (let i = prevFirst; i < Math.min(prevLast, prevRows.length); ++i) {
        const r = prevRows[i]!;
        if (!after.has(r.item.id)) {
          removed.push({row: r, y: i * ROW_HEIGHT});
        }
      }
      this.fadeOut_(removed);
    }
    // The rows an opened folder shows drop in under it.
    this.entering_ =
        new Set(this.rows_.map(r => r.item.id).filter(id => !before.has(id)));
  }

  protected isEntering_(row: BookmarkRow): boolean {
    return this.entering_.has(row.item.id);
  }

  protected onRowClick_(e: MouseEvent) {
    if (this.suppressClick_) {
      this.suppressClick_ = false;
      return;
    }
    const row = this.rowFromEvent_(e);
    if (row && !this.renamingId_) {
      this.focusedId_ = row.item.id;
      this.activate_(row, this.dispositionFor_(e));
    }
  }

  protected onRowAuxclick_(e: MouseEvent) {
    const row = this.rowFromEvent_(e);
    if (e.button === 1 && row && row.item.url !== null) {
      e.preventDefault();
      this.activate_(row, this.dispositionFor_(e));
    }
  }

  private rowFromEvent_(e: Event): BookmarkRow|undefined {
    const el = (e.currentTarget as HTMLElement).closest<HTMLElement>('.row');
    const id = el?.dataset['id'];
    return id ? this.rows_[this.rowIndex_(id)] : undefined;
  }

  // Menu --------------------------------------------------------------------

  protected onRowContextmenu_(e: MouseEvent) {
    e.preventDefault();
    const row = this.rowFromEvent_(e);
    if (row) {
      this.focusedId_ = row.item.id;
      this.openMenu_(row, pointAnchor(e.clientX, e.clientY));
    }
  }

  protected onMoreClick_(e: MouseEvent) {
    e.stopPropagation();
    const row = this.rowFromEvent_(e);
    if (row) {
      const rect = (e.currentTarget as HTMLElement).getBoundingClientRect();
      this.focusedId_ = row.item.id;
      this.openMenu_(row, rect, 4);
    }
  }

  protected onMorePointerdown_(e: PointerEvent) {
    // Not a drag.
    e.stopPropagation();
  }

  private async openMenu_(
      row: BookmarkRow, anchor: PopoverAnchor|null, gap = 0) {
    this.menuRow_ = row;
    await this.updateComplete;
    const menu = this.shadowRoot.querySelector<HTMLElement>('#menu')!;
    if (!anchor) {
      // From the keyboard: under the row's start, a little in.
      const el = this.shadowRoot.querySelector<HTMLElement>(
          `.row[data-id="${CSS.escape(row.item.id)}"]`);
      const rect = el?.getBoundingClientRect();
      anchor = pointAnchor((rect?.left ?? 0) + 24, rect?.bottom ?? 0);
      gap = 2;
    }
    menu.showPopover();
    placePopover(menu, anchor, {gap});
    menu.querySelector<HTMLElement>('button')?.focus();
  }

  protected onMenuToggle_(e: ToggleEvent) {
    if (e.newState === 'closed') {
      const row = this.menuRow_;
      this.menuRow_ = null;
      if (row && !this.renamingId_ &&
          this.shadowRoot.activeElement?.closest('#menu') !== null) {
        this.focusRow_(this.rowIndex_(row.item.id));
      }
      this.fire('koan-popover-closed');
    }
  }

  protected onMenuKeydown_(e: KeyboardEvent) {
    const buttons = [...this.shadowRoot.querySelectorAll<HTMLElement>(
        '#menu button')];
    const at = buttons.indexOf(this.shadowRoot.activeElement as HTMLElement);
    let next = -1;
    if (e.key === 'ArrowDown') {
      next = (at + 1) % buttons.length;
    } else if (e.key === 'ArrowUp') {
      next = (at - 1 + buttons.length) % buttons.length;
    } else if (e.key === 'Home') {
      next = 0;
    } else if (e.key === 'End') {
      next = buttons.length - 1;
    }
    if (next !== -1) {
      e.preventDefault();
      buttons[next]!.focus();
    }
  }

  protected onMenuItemClick_(e: Event) {
    const action = (e.currentTarget as HTMLElement).dataset['action'];
    const row = this.menuRow_;
    this.shadowRoot.querySelector<HTMLElement>('#menu')!.hidePopover();
    if (!row) {
      return;
    }
    switch (action) {
      case 'current':
      case 'foreground':
      case 'window':
        bookmarksStore.open(row.item.id, action);
        break;
      case 'rename':
        this.startRename_(row.item.id);
        break;
      case 'delete':
        this.delete_(row);
        break;
      case 'new-folder':
        this.newFolder_(row.item.id);
        break;
    }
  }

  // Rename, delete, new folder -------------------------------------------------

  private async startRename_(id: string) {
    const item = bookmarksStore.get(id);
    if (!item || item.permanent !== null || this.query_) {
      return;
    }
    this.renamingId_ = id;
    await this.updateComplete;
    const input = this.shadowRoot.querySelector<HTMLInputElement>('.rename');
    input?.focus();
    input?.select();
  }

  protected onRenameKeydown_(e: KeyboardEvent) {
    e.stopPropagation();
    if (e.key === 'Enter') {
      e.preventDefault();
      this.finishRename_(true);
    } else if (e.key === 'Escape') {
      e.preventDefault();
      this.finishRename_(false);
    }
  }

  protected onRenameBlur_() {
    this.finishRename_(true);
  }

  private finishRename_(commit: boolean) {
    const id = this.renamingId_;
    if (!id) {
      return;
    }
    const input = this.shadowRoot.querySelector<HTMLInputElement>('.rename');
    const title = input?.value.trim() ?? '';
    this.renamingId_ = '';
    if (commit && title) {
      bookmarksStore.rename(id, title);
    }
    this.focusRow_(this.rowIndex_(id));
  }

  private delete_(row: BookmarkRow) {
    if (this.isPermanent_(row)) {
      return;
    }
    const index = this.rowIndex_(row.item.id);
    const prevRows = this.rows_;
    const prevFirst = this.first_;
    const prevLast = this.last_;
    const restore = bookmarksStore.delete(row.item.id);
    if (!restore) {
      return;
    }
    const after = new Set(this.rows_.map(r => r.item.id));
    const removed: Array<{row: BookmarkRow, y: number}> = [];
    for (let i = prevFirst; i < Math.min(prevLast, prevRows.length); ++i) {
      const r = prevRows[i]!;
      if (!after.has(r.item.id)) {
        removed.push({row: r, y: i * ROW_HEIGHT});
      }
    }
    this.fadeOut_(removed);
    this.undo_ = {title: this.rowTitle_(row), restore};
    clearTimeout(this.undoTimer_);
    this.undoTimer_ = setTimeout(() => this.undo_ = null, UNDO_MS);
    // Focus moves to the row that took its place.
    if (this.rows_.length) {
      this.focusRow_(Math.min(index, this.rows_.length - 1));
    } else {
      this.focusSearch();
    }
  }

  protected onUndoClick_() {
    clearTimeout(this.undoTimer_);
    this.undo_?.restore();
    this.undo_ = null;
  }

  protected onNewFolderClick_() {
    const focused = this.rows_[this.rowIndex_(this.focusedId_)];
    this.newFolder_(focused?.item.url === null ? focused.item.id : null);
  }

  // A new folder inside `parentId`, or at the end of the list.
  private async newFolder_(parentId: string|null) {
    if (this.query_) {
      return;
    }
    if (!parentId) {
      parentId = bookmarksStore.roots()
                     .find(root => root.permanent === PermanentFolderType.kOther)
                     ?.id ??
          null;
    } else {
      this.expanded_.add(parentId);
    }
    if (!parentId) {
      return;
    }
    const id =
        await bookmarksStore.createFolder(parentId, null, 'New folder');
    if (id) {
      this.renameWhenShown_ = id;
      this.refresh_();
      const index = this.rowIndex_(id);
      if (index !== -1) {
        this.focusRow_(index);
      }
    }
  }

  private close_() {
    this.fire('close');
  }

  protected onCloseClick_() {
    this.close_();
  }

  // Drag to reorder ----------------------------------------------------------

  protected onRowPointerdown_(e: PointerEvent) {
    // A press starts a new click: the one a drop was to eat never reached a
    // row when the list held the pointer (the click went to the list), and
    // must not eat this one.
    this.suppressClick_ = false;
    const row = this.rowFromEvent_(e);
    if (e.button !== 0 || !row || this.query_ || this.isPermanent_(row) ||
        this.renamingId_) {
      return;
    }
    const rect = (e.currentTarget as HTMLElement).getBoundingClientRect();
    this.drag_ = {
      row,
      pointerId: e.pointerId,
      startY: e.clientY,
      grabY: e.clientY - rect.top,
      started: false,
    };
  }

  protected onListPointermove_(e: PointerEvent) {
    const drag = this.drag_;
    if (!drag || e.pointerId !== drag.pointerId) {
      return;
    }
    if (!drag.started) {
      if (Math.abs(e.clientY - drag.startY) < DRAG_SLOP) {
        return;
      }
      drag.started = true;
      this.list_.setPointerCapture(e.pointerId);
      // Folders close while dragged, so they can't be dropped into themselves.
      if (this.expanded_.delete(drag.row.item.id)) {
        this.refresh_();
      }
      this.draggingId_ = drag.row.item.id;
      this.dropTarget_ = {
        gap: this.rowIndex_(drag.row.item.id),
        parentId: '',
        index: 0,
        depth: drag.row.depth,
        intoId: '',
      };
    }
    // Reads first.
    const list = this.list_;
    const rect = list.getBoundingClientRect();
    const scrollTop = list.scrollTop;
    // Near an edge, the list scrolls.
    if (e.clientY < rect.top + ROW_HEIGHT) {
      list.scrollTop = scrollTop - ROW_HEIGHT / 2;
    } else if (e.clientY > rect.bottom - ROW_HEIGHT) {
      list.scrollTop = scrollTop + ROW_HEIGHT / 2;
    }
    const y = e.clientY - rect.top + list.scrollTop;
    this.dragY_ = Math.max(
        0, Math.min(y - drag.grabY, (this.rows_.length - 1) * ROW_HEIGHT));
    this.dropTarget_ = this.dropAt_(this.dragY_, drag.row);
  }

  // Where the dragged row, its top at `top`, lands. The gap follows the
  // row; the middle of a folder takes it in instead, and then the gap stays
  // put, so the rows don't slide out from under the pointer.
  private dropAt_(top: number, dragged: BookmarkRow): Drop {
    const rows = this.rows_.filter(row => row.item.id !== dragged.item.id);
    const previousGap = this.dropTarget_?.gap ?? 0;
    const center = top + ROW_HEIGHT / 2;
    const under = Math.floor(center / ROW_HEIGHT);
    const folderIndex = under > previousGap ? under - 1 : under;
    const folder = under === previousGap ? undefined : rows[folderIndex];
    const fraction = center / ROW_HEIGHT - under;
    if (folder && folder.item.url === null && fraction > 0.25 &&
        fraction < 0.75 &&
        !bookmarksStore.isWithin(folder.item.id, dragged.item.id)) {
      return {
        gap: previousGap,
        parentId: folder.item.id,
        index: bookmarksStore.childrenOf(folder.item.id).length,
        depth: folder.depth + 1,
        intoId: folder.item.id,
      };
    }
    const gap = Math.max(0, Math.min(Math.round(top / ROW_HEIGHT), rows.length));
    const above = rows[gap - 1];
    const below = rows[gap];
    // Indices count the dragged row where it shares the parent.
    const at = (parentId: string, index: number) =>
        parentId === dragged.parentId && dragged.index < index ? index - 1 :
                                                                 index;
    let drop = {gap, parentId: '', index: 0, depth: 0, intoId: ''};
    if (above && above.expanded) {
      // Just under an open folder: first inside it.
      drop = {...drop, parentId: above.item.id, index: 0, depth: above.depth + 1};
    } else if (below && (!above || below.parentId === above.parentId)) {
      drop = {
        ...drop,
        parentId: below.parentId,
        index: at(below.parentId, below.index),
        depth: below.depth,
      };
    } else if (above) {
      // The end of the folder above.
      drop = {
        ...drop,
        parentId: above.parentId,
        index: at(above.parentId, above.index + 1),
        depth: above.depth,
      };
    }
    // Mobile and managed bookmarks' folders stay where the core keeps them.
    const parent = bookmarksStore.get(drop.parentId);
    if (!parent || this.rowIndex_(drop.parentId) === -1 &&
            parent.permanent !== PermanentFolderType.kBookmarkBar &&
            parent.permanent !== PermanentFolderType.kOther) {
      drop.parentId = '';
    }
    return drop;
  }

  protected onListPointercancel_(e: PointerEvent) {
    this.onListPointerup_(e);
  }

  protected onListPointerup_(e: PointerEvent) {
    const drag = this.drag_;
    if (!drag || e.pointerId !== drag.pointerId) {
      return;
    }
    this.drag_ = null;
    if (!drag.started) {
      return;
    }
    this.suppressClick_ = true;
    const drop = this.dropTarget_;
    this.dropTarget_ = null;
    this.draggingId_ = '';
    if (drop?.parentId && e.type === 'pointerup') {
      bookmarksStore.move(drag.row.item.id, drop.parentId, drop.index);
      if (drop.intoId) {
        this.expanded_.add(drop.intoId);
        this.refresh_();
      }
    }
    this.focusedId_ = drag.row.item.id;
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'koan-bookmarks-panel': BookmarksPanelElement;
  }
}

customElements.define(BookmarksPanelElement.is, BookmarksPanelElement);
