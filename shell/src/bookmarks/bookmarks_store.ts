// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// The shell's view of the profile's bookmarks: one snapshot from upstream's
// bookmarks API (components/browser_apis/bookmarks), then its events. The
// core owns the bookmarks; this keeps no second copy of them, only the
// commands sent and not yet answered, so a row moves, renames or goes in the
// frame it is asked to and comes back if the core says no
// (shell/AGENTS.md). The service answers a command only after the events it
// caused (the event stream is associated with the service's pipe), so a
// pending command is dropped when its answer arrives.
// Note: .agents/notes/features/bookmarks.md

import {BookmarksEventFieldTags, BookmarksObserverReceiver, BookmarksService, PermanentFolderType, whichBookmarksEvent} from '../bookmarks_api.mojom-webui.js';
import type {BookmarkNode, BookmarksEvent, BookmarksObserverInterface, BookmarksServiceRemote} from '../bookmarks_api.mojom-webui.js';

export interface BookmarkItem {
  id: string;
  parentId: string;
  title: string;
  // Null for a folder.
  url: string|null;
  // A folder's children, in order; empty for a bookmark.
  children: string[];
  permanent: PermanentFolderType|null;
  // The model's own id, which the core opens bookmarks by (the API's UUIDs
  // are its own).
  modelId: string;
}

// Where the core opens a bookmark (src/browser/koan_shell_events.cc).
export type OpenDisposition = 'current'|'foreground'|'background'|'window';

interface PendingMove {
  parentId: string;
  // Index among the new parent's children once the row has left its old
  // place, which is what the user sees.
  index: number;
}

export class BookmarksStore implements BookmarksObserverInterface {
  private service_: BookmarksServiceRemote|null = null;
  private receiver_: BookmarksObserverReceiver|null = null;
  private loading_: Promise<void>|null = null;
  private items_ = new Map<string, BookmarkItem>();
  // The permanent folders (bookmarks bar, other, mobile, managed), in the
  // core's order.
  private roots_: string[] = [];
  // How many bookmarks have each URL, for the URL bar's star.
  private urls_ = new Map<string, number>();
  private listeners_ = new Set<() => void>();
  // Commands sent and not yet answered.
  private deleting_ = new Set<string>();
  private moving_ = new Map<string, PendingMove>();
  private renaming_ = new Map<string, string>();

  loaded = false;

  // Loads the bookmarks once; later calls wait for the same load.
  load(): Promise<void> {
    if (!this.loading_) {
      this.loading_ = this.fetch_();
    }
    return this.loading_;
  }

  private async fetch_() {
    this.service_ = BookmarksService.getRemote();
    const snapshot = await this.service_.getBookmarks();
    this.items_.clear();
    this.urls_.clear();
    this.roots_ = [];
    for (const folder of snapshot.root.children) {
      const id = this.addNode_({folder}, snapshot.root.id.value);
      this.roots_.push(id);
    }
    this.receiver_ = new BookmarksObserverReceiver(this);
    this.receiver_.$.bindHandle(snapshot.stream.handle);
    this.loaded = true;
    this.notify_();
  }

  // Calls `listener` after every change; returns a function that stops it.
  subscribe(listener: () => void): () => void {
    this.listeners_.add(listener);
    return () => this.listeners_.delete(listener);
  }

  private notify_() {
    for (const listener of this.listeners_) {
      listener();
    }
  }

  get(id: string): BookmarkItem|undefined {
    return this.items_.get(id);
  }

  roots(): BookmarkItem[] {
    return this.roots_.map(id => this.items_.get(id)!);
  }

  // A folder's children as the user should see them now: the core's order
  // with the commands still in flight applied.
  childrenOf(folderId: string): BookmarkItem[] {
    const folder = this.items_.get(folderId);
    if (!folder) {
      return [];
    }
    const ids = folder.children.filter(
        id => !this.deleting_.has(id) && !this.moving_.has(id));
    for (const [id, move] of this.moving_) {
      if (move.parentId === folderId) {
        ids.splice(Math.min(move.index, ids.length), 0, id);
      }
    }
    return ids.map(id => this.displayed_(this.items_.get(id)!));
  }

  private displayed_(item: BookmarkItem): BookmarkItem {
    const title = this.renaming_.get(item.id);
    return title === undefined ? item : {...item, title};
  }

  isBookmarked(url: string): boolean {
    return (this.urls_.get(url) ?? 0) > 0 && !!this.findByUrl(url);
  }

  // The newest visible bookmark of `url`.
  findByUrl(url: string): BookmarkItem|undefined {
    let found: BookmarkItem|undefined;
    for (const item of this.items_.values()) {
      if (item.url === url && !this.isGone_(item.id)) {
        found = item;
      }
    }
    return found && this.displayed_(found);
  }

  private isGone_(id: string): boolean {
    for (let at = this.items_.get(id); at; at = this.items_.get(at.parentId)) {
      if (this.deleting_.has(at.id)) {
        return true;
      }
    }
    return false;
  }

  // Whether `id` is `ancestorId` or inside it.
  isWithin(id: string, ancestorId: string): boolean {
    for (let at = this.items_.get(id); at; at = this.items_.get(at.parentId)) {
      if (at.id === ancestorId) {
        return true;
      }
    }
    return false;
  }

  // Every bookmark, in tree order, for search.
  *allBookmarks(): Generator<BookmarkItem> {
    const stack = [...this.roots_].reverse();
    while (stack.length) {
      const item = this.items_.get(stack.pop()!);
      if (!item || this.deleting_.has(item.id)) {
        continue;
      }
      if (item.url !== null) {
        yield this.displayed_(item);
      } else {
        stack.push(...[...item.children].reverse());
      }
    }
  }

  // Commands ----------------------------------------------------------------

  open(id: string, disposition: OpenDisposition) {
    const item = this.items_.get(id);
    if (item?.url && item.modelId) {
      // eslint-disable-next-line no-restricted-properties
      chrome.send('koanOpenBookmark', [item.modelId, disposition]);
    }
  }

  // `index` as the user sees it (see PendingMove).
  move(id: string, parentId: string, index: number) {
    const item = this.items_.get(id);
    const parent = this.items_.get(parentId);
    if (!item || !parent || !this.service_ || this.isWithin(parentId, id)) {
      return;
    }
    // The core takes the index before the row leaves its old place.
    let coreIndex = index;
    const oldIndex = parent.children.indexOf(id);
    if (oldIndex !== -1 && index >= oldIndex) {
      coreIndex = index + 1;
    }
    coreIndex = Math.min(coreIndex, parent.children.length);
    this.moving_.set(id, {parentId, index});
    this.notify_();
    this.settle_(
        this.service_.moveBookmarkNode({value: id}, {value: parentId},
                                       coreIndex),
        () => this.moving_.delete(id));
  }

  rename(id: string, title: string) {
    const item = this.items_.get(id);
    if (!item || !this.service_ || item.permanent !== null ||
        item.title === title) {
      return;
    }
    this.renaming_.set(id, title);
    this.notify_();
    const node: BookmarkNode = item.url !== null ?
        {
          url: {
            id: {value: id},
            legacy: null,
            title,
            url: item.url,
            faviconUrl: null,
            isSynced: false,
          },
        } :
        {
          folder: {
            id: {value: id},
            legacy: null,
            title,
            children: [],
            permanentFolderType: null,
            isSynced: false,
          },
        };
    this.settle_(
        this.service_.updateBookmarkNode(node), () => this.renaming_.delete(id));
  }

  // Deletes `id` and returns what brings it back (with its folder's contents).
  delete(id: string): (() => void)|null {
    const item = this.items_.get(id);
    const parent = item && this.items_.get(item.parentId);
    if (!item || !parent || !this.service_ || item.permanent !== null) {
      return null;
    }
    const index = parent.children.indexOf(id);
    const copy = this.toNode_(id);
    this.deleting_.add(id);
    this.notify_();
    this.settle_(
        this.service_.deleteBookmarkNodes([{value: id}]),
        () => this.deleting_.delete(id));
    return () => {
      if (this.items_.has(parent.id)) {
        this.service_?.createBookmarkNode(
            {value: parent.id},
            Math.min(index, this.items_.get(parent.id)!.children.length), copy);
      }
    };
  }

  // Deletes every bookmark of `url`, as Chrome's bookmark bubble does: the
  // star goes out.
  deleteUrl(url: string) {
    for (const item of [...this.items_.values()]) {
      if (item.url === url && !this.isGone_(item.id)) {
        this.delete(item.id);
      }
    }
  }

  // Creates a folder and resolves to its id.
  async createFolder(parentId: string, index: number|null, title: string):
      Promise<string|null> {
    if (!this.service_) {
      return null;
    }
    try {
      const node = await this.service_.createBookmarkNode(
          {value: parentId}, index, {
            folder: {
              id: null,
              legacy: null,
              title,
              children: [],
              permanentFolderType: null,
              isSynced: false,
            },
          });
      return node.folder?.id?.value ?? null;
    } catch {
      return null;
    }
  }

  // A node to recreate `id` from, with its contents.
  private toNode_(id: string): BookmarkNode {
    const item = this.items_.get(id)!;
    if (item.url !== null) {
      return {
        url: {
          id: null,
          legacy: null,
          title: item.title,
          url: item.url,
          faviconUrl: null,
          isSynced: false,
        },
      };
    }
    return {
      folder: {
        id: null,
        legacy: null,
        title: item.title,
        children: item.children.map(child => this.toNode_(child)),
        permanentFolderType: null,
        isSynced: false,
      },
    };
  }

  // Drops a pending command when the core answers; a refusal shows the
  // core's state again.
  private settle_(answer: Promise<unknown>, done: () => void) {
    answer
        .catch(() => {})
        .then(() => {
          done();
          this.notify_();
        });
  }

  // The tree --------------------------------------------------------------

  private addNode_(node: BookmarkNode, parentId: string): string {
    if (node.url) {
      const id = node.url.id!.value;
      this.items_.set(id, {
        id,
        parentId,
        title: node.url.title,
        url: node.url.url,
        children: [],
        permanent: null,
        modelId: String(node.url.legacy?.id ?? ''),
      });
      this.urls_.set(node.url.url, (this.urls_.get(node.url.url) ?? 0) + 1);
      return id;
    }
    const folder = node.folder!;
    const id = folder.id!.value;
    this.items_.set(id, {
      id,
      parentId,
      title: folder.title,
      url: null,
      children: folder.children.map(child => this.addNode_(child, id)),
      permanent: folder.permanentFolderType ?? null,
      modelId: String(folder.legacy?.id ?? ''),
    });
    return id;
  }

  private removeNode_(id: string) {
    const item = this.items_.get(id);
    if (!item) {
      return;
    }
    for (const child of item.children) {
      this.removeNode_(child);
    }
    if (item.url !== null) {
      const count = (this.urls_.get(item.url) ?? 1) - 1;
      if (count > 0) {
        this.urls_.set(item.url, count);
      } else {
        this.urls_.delete(item.url);
      }
    }
    this.items_.delete(id);
  }

  private setChildren_(folderId: string, update: (ids: string[]) => void) {
    const folder = this.items_.get(folderId);
    if (!folder) {
      return;
    }
    const children = [...folder.children];
    update(children);
    this.items_.set(folderId, {...folder, children});
  }

  // BookmarksObserverInterface:
  onBookmarksEvents(events: BookmarksEvent[]) {
    for (const event of events) {
      const which = whichBookmarksEvent(event);
      switch (which) {
        case BookmarksEventFieldTags.ADDED: {
          const {parentId, index, node} = event.added!;
          const id = this.addNode_(node, parentId.value);
          this.setChildren_(parentId.value, ids => ids.splice(index, 0, id));
          break;
        }
        case BookmarksEventFieldTags.REMOVED: {
          const id = event.removed!.id.value;
          const item = this.items_.get(id);
          if (item) {
            this.setChildren_(
                item.parentId, ids => ids.splice(ids.indexOf(id), 1));
            this.removeNode_(id);
          }
          break;
        }
        case BookmarksEventFieldTags.MOVED: {
          const {oldParentId, oldIndex, newParentId, newIndex} = event.moved!;
          const oldParent = this.items_.get(oldParentId.value);
          const id = oldParent?.children[oldIndex];
          if (!id) {
            break;
          }
          this.setChildren_(oldParentId.value, ids => ids.splice(oldIndex, 1));
          this.setChildren_(
              newParentId.value, ids => ids.splice(newIndex, 0, id));
          this.items_.set(
              id, {...this.items_.get(id)!, parentId: newParentId.value});
          break;
        }
        case BookmarksEventFieldTags.CHANGED: {
          const node = event.changed!.node;
          const id = (node.url?.id ?? node.folder?.id)?.value;
          const item = id && this.items_.get(id);
          if (!item) {
            break;
          }
          if (node.url && item.url !== node.url.url) {
            this.removeNode_(item.id);
            this.addNode_(node, item.parentId);
          } else {
            this.items_.set(item.id, {
              ...item,
              title: node.url?.title ?? node.folder?.title ?? item.title,
            });
          }
          break;
        }
        default:
          break;
      }
    }
    this.notify_();
  }
}

// One per shell document: the URL bar's star, the editor and the panel share
// it.
export const bookmarksStore = new BookmarksStore();
