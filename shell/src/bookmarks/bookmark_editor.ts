// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// The card under the URL bar's star after Ctrl+D or a click on the star, in
// place of Chrome's bookmark bubble: the page is already bookmarked (the core
// did it); here it gets a name and a folder, or is removed (every bookmark of
// the page, so the star goes out). Closing it in any
// way but Remove keeps the bookmark with what was typed, as Chrome's bubble
// does.
// Note: .agents/notes/features/bookmarks.md

import '//resources/cr_elements/cr_icon/cr_icon.js';

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {PermanentFolderType} from '../bookmarks_api.mojom-webui.js';
import {placePopover, pointAnchor} from '../popover_place.js';

import {getCss} from './bookmark_editor.css.js';
import {getHtml} from './bookmark_editor.html.js';
import {bookmarksStore} from './bookmarks_store.js';
import type {BookmarkItem} from './bookmarks_store.js';

export interface FolderOption {
  // Empty: the top of the list (the bookmarks bar or Other bookmarks).
  id: string;
  label: string;
}

const TOP_LEVEL = '';

export class BookmarkEditorElement extends CrLitElement {
  static get is() {
    return 'koan-bookmark-editor';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      item_: {state: true, type: Object},
      folders_: {state: true, type: Array},
      folderId_: {state: true, type: String},
      alreadyBookmarked_: {state: true, type: Boolean},
      title_: {state: true, type: String},
      centered: {type: Boolean, reflect: true},
    };
  }

  protected accessor item_: BookmarkItem|null = null;
  protected accessor folders_: FolderOption[] = [];
  protected accessor folderId_: string = TOP_LEVEL;
  protected accessor alreadyBookmarked_: boolean = false;
  protected accessor title_: string = '';
  // No URL bar to sit under (compact mode): the card shows at the top of the
  // window, where the floating URL bar would.
  accessor centered: boolean = false;

  private url_ = '';
  private removed_ = false;
  private unsubscribe_: (() => void)|null = null;

  // Opens for `url`, under the point (x, y) unless `centered`.
  async show(
      url: string, alreadyBookmarked: boolean, fallbackTitle: string,
      at: {x: number, y: number, align?: 'start'|'end'}|null) {
    this.url_ = url;
    this.removed_ = false;
    this.alreadyBookmarked_ = alreadyBookmarked;
    this.centered = !at;
    this.item_ = null;
    this.title_ = fallbackTitle;
    this.unsubscribe_?.();
    this.unsubscribe_ = bookmarksStore.subscribe(() => this.resolve_());
    await bookmarksStore.load();
    this.resolve_();
    await this.updateComplete;
    const card = this.card_;
    if (!at) {
      card.removeAttribute('style');
      delete card.dataset['side'];
    }
    if (!card.matches(':popover-open')) {
      card.showPopover();
    }
    if (at) {
      placePopover(
          card, pointAnchor(at.x, at.y),
          at.align ? {align: at.align} : undefined);
    }
    const name = this.shadowRoot.querySelector<HTMLInputElement>('#name')!;
    name.focus();
    name.select();
  }

  private get card_(): HTMLElement {
    return this.shadowRoot.querySelector<HTMLElement>('#card')!;
  }

  // The bookmark may reach the shell just after the request to edit it (two
  // channels), so it is looked up again until it is there.
  private resolve_() {
    if (this.item_ && bookmarksStore.get(this.item_.id)) {
      return;
    }
    const item = bookmarksStore.findByUrl(this.url_) ?? null;
    if (!item) {
      return;
    }
    this.item_ = item;
    this.title_ = item.title;
    this.folders_ = this.folderOptions_();
    const parent = bookmarksStore.get(item.parentId);
    this.folderId_ = parent && parent.permanent === null ? parent.id : TOP_LEVEL;
  }

  // "Bookmarks" for the top of the list, then every folder, indented.
  private folderOptions_(): FolderOption[] {
    const options: FolderOption[] = [{id: TOP_LEVEL, label: 'Bookmarks'}];
    const add = (folderId: string, depth: number) => {
      for (const child of bookmarksStore.childrenOf(folderId)) {
        if (child.url === null) {
          options.push(
              {id: child.id, label: `${' '.repeat(depth)}${child.title}`});
          add(child.id, depth + 1);
        }
      }
    };
    for (const root of bookmarksStore.roots()) {
      if (root.permanent === PermanentFolderType.kBookmarkBar ||
          root.permanent === PermanentFolderType.kOther) {
        add(root.id, 1);
      }
    }
    return options;
  }

  protected heading_(): string {
    return this.alreadyBookmarked_ ? 'Edit bookmark' : 'Bookmark added';
  }

  protected onNameInput_(e: Event) {
    this.title_ = (e.target as HTMLInputElement).value;
  }

  protected onFolderChange_(e: Event) {
    this.folderId_ = (e.target as HTMLSelectElement).value;
  }

  protected onKeydown_(e: KeyboardEvent) {
    if (e.key === 'Enter' && (e.target as HTMLElement).id === 'name') {
      e.preventDefault();
      this.card_.hidePopover();
    }
  }

  protected onDoneClick_() {
    this.card_.hidePopover();
  }

  protected onRemoveClick_() {
    this.removed_ = true;
    bookmarksStore.deleteUrl(this.url_);
    this.card_.hidePopover();
  }

  protected onToggle_(e: ToggleEvent) {
    if (e.newState !== 'closed') {
      return;
    }
    this.unsubscribe_?.();
    this.unsubscribe_ = null;
    if (!this.removed_) {
      this.save_();
    }
    this.fire('editor-closed');
  }

  private save_() {
    const item = this.item_ && bookmarksStore.get(this.item_.id);
    if (!item) {
      return;
    }
    const title = this.title_.trim();
    if (title && title !== item.title) {
      bookmarksStore.rename(item.id, title);
    }
    const parent = bookmarksStore.get(item.parentId);
    const current = parent && parent.permanent === null ? parent.id : TOP_LEVEL;
    if (this.folderId_ === current) {
      return;
    }
    let target = this.folderId_;
    if (target === TOP_LEVEL) {
      target = bookmarksStore.roots()
                   .find(root => root.permanent === PermanentFolderType.kOther)
                   ?.id ??
          '';
    }
    if (target) {
      bookmarksStore.move(
          item.id, target, bookmarksStore.childrenOf(target).length);
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'koan-bookmark-editor': BookmarkEditorElement;
  }
}

customElements.define(BookmarkEditorElement.is, BookmarkEditorElement);
