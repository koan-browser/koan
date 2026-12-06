// Copyright 2025 The Chromium Authors
// Copyright 2026 The Koan Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Koan: dragging tabs in the vertical sidebar. Chromium's TabDragService
// drives the drag natively (and tears a tab out into a new window when it
// leaves the strip); this side moves rows within the list: the dragged row
// lifts and follows the pointer, neighbours slide out of its way, and the drop
// moves the tab in Chrome to the place it was dropped.

import type {NodeId} from '/tab_strip_api/tab_strip_api_types.mojom-webui.js';

import type {TabStripItem} from './items.js';
import type {TabElement} from './tab.js';
import type {TabDragHost} from './tab_drag_host.js';
import {TILE_DIVIDER_ID} from './tab_tree.js';
import type {Row, TabRow} from './tab_tree.js';

// Most tiles (koan::kMaxPinnedTiles, src/browser/koan_pinned_tabs.h).
const MAX_TILES = 12;

interface DragSession {
  draggedTabId: string;
  initialItems: TabStripItem[];
  // Where in the row (or tile) the pointer holds it, from its top left.
  grabOffsetX: number;
  grabOffsetY: number;
  lastMouseX: number;
  lastMouseY: number;
  containerBounds: DOMRect;
  rowWidth: number;
  rowHeight: number;
  // The row's top left in its current slot, before any transform.
  originLeft: number;
  originTop: number;
  // Whether it is a tile now: a row and a tile differ in size, so the grab
  // point moves to the middle when it turns from one into the other.
  tile: boolean;
}

export class TabDragDelegate {
  private host_: TabDragHost;
  private session_: DragSession|null = null;

  constructor(host: TabDragHost) {
    this.host_ = host;
  }

  get dragInProgress() {
    return this.session_ !== null;
  }

  get draggedTabId(): string|null {
    return this.session_?.draggedTabId ?? null;
  }

  // After every render during a drag: re-measure the dragged row's slot and
  // keep it under the pointer.
  onUpdate() {
    const session = this.session_;
    if (!session) {
      return;
    }
    const element = this.host_.getTabElementForDrag(session.draggedTabId);
    if (!element) {
      return;
    }
    const transform = element.style.transform;
    element.style.transform = '';
    const rect = element.getBoundingClientRect();
    element.style.transform = transform;
    session.originLeft = rect.left;
    session.originTop = rect.top;
    const tile = element.hasAttribute('tile');
    if (tile !== session.tile) {
      session.tile = tile;
      session.rowWidth = rect.width;
      session.rowHeight = rect.height;
      session.grabOffsetX = rect.width / 2;
      session.grabOffsetY = rect.height / 2;
    }
    this.moveTo_(session.lastMouseX, session.lastMouseY);
  }

  onMouseDown(e: MouseEvent) {
    // Only the primary button selects a tab and starts a drag, like
    // Tab::OnMousePressed in the Views tab strip.
    if (e.button !== 0) {
      return;
    }
    const path = e.composedPath();
    // The row's own buttons (close, back to the pinned page, mute) don't
    // drag.
    if (path.some(
            el => el instanceof Element &&
                (el.classList.contains('close') ||
                 el.classList.contains('reset') ||
                 el.classList.contains('mute')))) {
      return;
    }
    const tabElement = this.findTabElement_(e);
    if (!tabElement) {
      return;
    }
    e.preventDefault();
    const rect = tabElement.getBoundingClientRect();
    // The native side places a torn-out tab by its horizontal grab point.
    this.host_.tabDragService.startDrag(
        [tabElement.tabData.id],
        {x: Math.round(e.screenX), y: Math.round(e.screenY)},
        Math.round(e.clientX - rect.left),
        (e.clientX - rect.left) / Math.max(1, rect.width));
  }

  private findTabElement_(e: MouseEvent): TabElement|null {
    return e.composedPath().find(
               el => el instanceof Element &&
                   el.localName === 'webui-browser-tab') as TabElement |
        null;
  }

  // Mojo drag callbacks ------------------------------------------------------

  onMojoDragEntered(
      nodeId: NodeId, localPoint: {x: number, y: number},
      _mouseToTabXRatio: number) {
    this.host_.setDragInProgressForDrag(true);
    this.host_.setTabStripNoDrag(true);
    this.host_.activateTabForDrag(nodeId);

    const element = this.host_.getTabElementForDrag(nodeId);
    const rect = element?.getBoundingClientRect();
    const rowWidth = rect?.width ?? 200;
    const rowHeight = rect?.height ?? 36;
    const originLeft = rect?.left ?? localPoint.x;
    const originTop = rect?.top ?? localPoint.y;
    const grabbed = localPoint.y >= originTop &&
        localPoint.y <= originTop + rowHeight &&
        localPoint.x >= originLeft && localPoint.x <= originLeft + rowWidth;
    this.session_ = {
      draggedTabId: nodeId,
      initialItems: [...this.host_.itemsForDrag],
      grabOffsetX: grabbed ? localPoint.x - originLeft : rowWidth / 2,
      grabOffsetY: grabbed ? localPoint.y - originTop : rowHeight / 2,
      lastMouseX: localPoint.x,
      lastMouseY: localPoint.y,
      containerBounds: this.host_.getDragContainerBounds(),
      rowWidth,
      rowHeight,
      originLeft,
      originTop,
      tile: !!element?.hasAttribute('tile'),
    };
    element?.setAttribute('dragging', '');
    this.onMojoDrag(localPoint);
  }

  onMojoDrag(localPoint: {x: number, y: number}) {
    const session = this.session_;
    if (!session) {
      return;
    }
    session.lastMouseX = localPoint.x;
    session.lastMouseY = localPoint.y;
    const top = session.originTop + this.moveTo_(localPoint.x, localPoint.y);
    const middle = top + session.rowHeight / 2;

    let items = this.host_.itemsForDrag as Row[];
    const dragged = items.find(item => item.id === session.draggedTabId);
    if (dragged?.type === 'tab' && dragged.tile) {
      // A tile goes to the tile under the pointer, or leaves the tiles below
      // them.
      const next = this.moveTile_(items, dragged, localPoint.x, localPoint.y);
      if (next) {
        this.host_.setItemsForDrag(next as TabStripItem[]);
      }
      return;
    }

    // Swap with the neighbour whose middle the dragged row's middle crossed,
    // as many times as it crossed. Only within the same section: pinned with
    // pinned, a group's tabs with that group (crossing a group header is for
    // later). An ungrouped tab also crosses the pinned divider, which pins or
    // unpins it, and a pinned one the tiles' divider, which makes it a tile.
    // The rows' rects are where they were before this move, so once it has
    // gone one way it only goes on that way.
    let steps = [-1, 1];
    for (let swaps = 0; swaps < items.length; ++swaps) {
      const next = this.swapOnce_(items, session.draggedTabId, middle, steps);
      if (!next) {
        break;
      }
      [items, steps] = [next.items, [next.step]];
    }
    if (items !== this.host_.itemsForDrag) {
      this.host_.setItemsForDrag(items as TabStripItem[]);
    }
  }

  // `items` with the dragged tile moved to the tile under (`x`, `y`), or out
  // of the tiles (the first pinned row) when the pointer is below them; null
  // when it stays.
  private moveTile_(items: Row[], dragged: TabRow, x: number, y: number):
      Row[]|null {
    const divider = this.host_.getRowElementForDrag(TILE_DIVIDER_ID);
    const index = items.indexOf(dragged);
    if (divider) {
      // Clear of the divider, so a row that just became a tile (its middle
      // crossed the divider's) doesn't turn straight back.
      const rect = divider.getBoundingClientRect();
      if (y > rect.bottom + 20) {
        const next = items.filter(item => item !== dragged);
        const at = next.findIndex(item => item.id === TILE_DIVIDER_ID);
        next.splice(at + 1, 0, {...dragged, tile: false});
        return next;
      }
    }
    for (let i = 0; i < items.length; ++i) {
      const row = items[i]!;
      if (row === dragged || row.type !== 'tab' || !row.tile) {
        continue;
      }
      const element = this.host_.getRowElementForDrag(row.id);
      const rect = element?.getBoundingClientRect();
      if (!rect || x < rect.left || x > rect.right || y < rect.top ||
          y > rect.bottom) {
        continue;
      }
      const next = [...items];
      next.splice(index, 1);
      next.splice(i, 0, dragged);
      return next;
    }
    return null;
  }

  // `items` with the dragged row moved one place toward `middle` (one of
  // `steps`), or null when it stays.
  private swapOnce_(
      items: Row[], draggedId: string, middle: number,
      steps: number[]): {items: Row[], step: number}|null {
    const index = items.findIndex(item => item.id === draggedId);
    const dragged = items[index];
    if (!dragged || dragged.type !== 'tab') {
      return null;
    }
    const tilesFull =
        items.filter(item => item.type === 'tab' && item.tile).length >=
        MAX_TILES;
    const canSwap = (row: Row|undefined) => !!row &&
        ((row.type === 'tab' && row.pinned === dragged.pinned &&
          row.tile === dragged.tile && row.groupId === dragged.groupId) ||
         (row.type === 'divider' && !dragged.groupId &&
          (row.id !== TILE_DIVIDER_ID || (dragged.pinned && !tilesFull))));
    for (const step of steps) {
      const neighbour = items[index + step];
      if (!canSwap(neighbour)) {
        continue;
      }
      const element = this.host_.getRowElementForDrag(neighbour!.id);
      if (!element) {
        continue;
      }
      // Where the neighbour sits once laid out, without its own slide.
      const rect = element.getBoundingClientRect();
      const neighbourMiddle = rect.top + rect.height / 2;
      // Level counts as crossed: at the strip's ends the row is clamped
      // exactly level with the end row.
      if ((step < 0 && middle <= neighbourMiddle + 1) ||
          (step > 0 && middle >= neighbourMiddle - 1)) {
        const next = [...items];
        next[index] = neighbour!;
        next[index + step] = neighbour!.id === TILE_DIVIDER_ID ?
            {...dragged, pinned: true, tile: step < 0} :
            neighbour!.type === 'divider' ? {...dragged, pinned: step < 0} :
                                            dragged;
        return {items: next, step};
      }
    }
    return null;
  }

  onMojoDragLeave() {
    this.clear_();
    this.host_.requestUpdate();
  }

  onMojoDrop(nodeId: NodeId, _localPoint: {x: number, y: number}) {
    if (!this.session_) {
      return;
    }
    const items = this.host_.itemsForDrag;
    const index = items.findIndex(item => item.id === nodeId);
    if (index !== -1) {
      this.host_.commitDrag(nodeId, index);
    }
    this.clear_();
    this.host_.requestUpdate();
  }

  onMojoDragCancelled() {
    const session = this.session_;
    if (session &&
        session.initialItems.some(item => item.id === session.draggedTabId)) {
      this.host_.setItemsForDrag(session.initialItems);
    }
    this.clear_();
    this.host_.requestUpdate();
  }

  onRecalculateBounds() {
    if (this.session_) {
      this.session_.containerBounds = this.host_.getDragContainerBounds();
    }
  }

  // Internals ----------------------------------------------------------------

  // Puts the dragged row under the pointer, kept inside the strip (a row
  // only moves up and down, a tile anywhere); returns its vertical offset
  // from its slot.
  private moveTo_(localX: number, localY: number): number {
    const session = this.session_;
    if (!session) {
      return 0;
    }
    const element = this.host_.getTabElementForDrag(session.draggedTabId);
    if (!element) {
      return 0;
    }
    const bounds = session.containerBounds;
    const clamp = (value: number, min: number, max: number) =>
        Math.min(Math.max(value, min), Math.max(min, max));
    const dy = clamp(
        localY - session.grabOffsetY - session.originTop,
        bounds.top - session.originTop,
        bounds.bottom - session.rowHeight - session.originTop);
    const dx = !session.tile ? 0 :
                               clamp(
                                   localX - session.grabOffsetX -
                                       session.originLeft,
                                   bounds.left - session.originLeft,
                                   bounds.right - session.rowWidth -
                                       session.originLeft);
    element.style.transform = `translate(${dx}px, ${dy}px)`;
    return dy;
  }

  private clear_() {
    if (this.session_) {
      const element =
          this.host_.getTabElementForDrag(this.session_.draggedTabId);
      if (element) {
        element.style.transform = '';
        element.removeAttribute('dragging');
      }
    }
    this.session_ = null;
    this.host_.setTabStripNoDrag(false);
    this.host_.setDragInProgressForDrag(false);
  }
}
