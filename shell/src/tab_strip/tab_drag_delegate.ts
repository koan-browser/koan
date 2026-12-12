// Copyright 2025 The Chromium Authors
// Copyright 2026 The Koan Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Koan: dragging tabs in the vertical sidebar. Chromium's TabDragService
// drives the drag natively; this side moves rows within the list: the dragged
// row lifts and follows the pointer, neighbours slide out of its way, and the
// drop moves the tab in Chrome to the place it was dropped.
//
// A tab never tears off into a new window (kKoanTabsTearOff, Koan's patch of
// upstream's tab_drag_session.cc), so the drag goes on over the page and out
// of the window. There the rows go back to the tab tree's order and the
// dragged row to its slot, and a drop there changes nothing: like Escape, it
// puts the tab back where it was.

import type {NodeId} from '/tab_strip_api/tab_strip_api_types.mojom-webui.js';

import {readDurationMs} from '../popover_place.js';

import type {TabStripItem} from './items.js';
import type {TabElement} from './tab.js';
import type {TabDragHost} from './tab_drag_host.js';
import {TILE_DIVIDER_ID} from './tab_tree.js';
import type {Row, TabRow} from './tab_tree.js';

// Most tiles (koan::kMaxPinnedTiles, src/browser/koan_pinned_tabs.h).
const MAX_TILES = 12;

// How far outside the sidebar the pointer still counts as over it (upstream's
// tear-off threshold, kTearThreshold in tab_drag_session.cc).
const DROP_MARGIN = 15;

interface DragSession {
  draggedTabId: string;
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
  // The pointer is outside the sidebar: the rows are the tree's and the
  // dragged row sits in its slot.
  outside: boolean;
}

export class TabDragDelegate {
  private host_: TabDragHost;
  private session_: DragSession|null = null;
  private settlingTabId_: string|null = null;

  constructor(host: TabDragHost) {
    this.host_ = host;
  }

  get dragInProgress() {
    return this.session_ !== null;
  }

  get draggedTabId(): string|null {
    return this.session_?.draggedTabId ?? null;
  }

  get settlingTabId(): string|null {
    return this.settlingTabId_;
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
    element.setAttribute('dragging', '');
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
    this.settlingTabId_ = null;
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
      outside: false,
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
    const outside = !this.isOverSidebar_(localPoint);
    if (outside !== session.outside) {
      session.outside = outside;
      if (outside) {
        this.host_.restoreItemsForDrag();
      }
    }
    if (outside) {
      this.moveTo_(localPoint.x, localPoint.y);
      return;
    }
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
    const isGroupCollapsed = (groupId: string) =>
        items.some(
            item => item.type === 'group' && item.id === groupId &&
                item.groupData.isCollapsed);
    const blockMiddle = (from: number, to: number): number|null => {
      let top = Infinity;
      let bottom = -Infinity;
      for (let i = from; i <= to; ++i) {
        const el = this.host_.getRowElementForDrag(items[i]!.id);
        if (!el) {
          continue;
        }
        const rect = el.getBoundingClientRect();
        if (rect.height > 0) {
          top = Math.min(top, rect.top);
          bottom = Math.max(bottom, rect.bottom);
        }
      }
      return top < bottom ? (top + bottom) / 2 : null;
    };
    const movePastBlock =
        (blockStart: number, blockEnd: number, step: number,
         updated: TabRow): Row[] => {
          if (step > 0) {
            return [
              ...items.slice(0, index),
              ...items.slice(index + 1, blockEnd + 1),
              updated,
              ...items.slice(blockEnd + 1),
            ];
          }
          return [
            ...items.slice(0, blockStart),
            updated,
            ...items.slice(blockStart, index),
            ...items.slice(index + 1),
          ];
        };
    const canSwap = (row: Row|undefined) => {
      if (!row) {
        return false;
      }
      if (row.type === 'divider') {
        return !dragged.groupId &&
            (row.id !== TILE_DIVIDER_ID || (dragged.pinned && !tilesFull));
      }
      if (row.type === 'group') {
        return !dragged.pinned;
      }
      if (row.type === 'tab') {
        return row.pinned === dragged.pinned && row.tile === dragged.tile;
      }
      return false;
    };
    for (const step of steps) {
      const neighbour = items[index + step];
      if (!neighbour) {
        continue;
      }
      // Split pair protection: a split tab can only swap with its immediate
      // split partner and never across dividers or into/out of groups.
      if (dragged.split) {
        const isPartner = neighbour.type === 'tab' &&
            neighbour.pinned === dragged.pinned &&
            neighbour.tile === dragged.tile &&
            neighbour.groupId === dragged.groupId &&
            ((dragged.split === 'start' && step === 1 &&
              neighbour.split === 'end') ||
             (dragged.split === 'end' && step === -1 &&
              neighbour.split === 'start'));
        if (!isPartner) {
          continue;
        }
        const element = this.host_.getRowElementForDrag(neighbour.id);
        if (!element) {
          continue;
        }
        const rect = element.getBoundingClientRect();
        const neighbourMiddle = rect.top + rect.height / 2;
        if ((step < 0 && middle <= neighbourMiddle + 1) ||
            (step > 0 && middle >= neighbourMiddle - 1)) {
          const next = [...items];
          next[index] = {...neighbour, split: dragged.split};
          next[index + step] = {...dragged, split: neighbour.split};
          return {items: next, step};
        }
        continue;
      }
      // Collapsed group with a visible active tab: treat [GroupHeader,
      // ...visible tabs of that collapsed group] as one atomic unit so an
      // ungrouped tab never lands between the collapsed header and its active
      // tab.
      if (!dragged.pinned &&
          ((step > 0 && neighbour.type === 'group' &&
            neighbour.groupData.isCollapsed) ||
           (step < 0 && neighbour.type === 'tab' && !!neighbour.groupId &&
            isGroupCollapsed(neighbour.groupId) &&
            neighbour.groupId !== dragged.groupId))) {
        let blockStart: number;
        let blockEnd: number;
        if (step > 0) {
          const groupId = neighbour.id;
          blockStart = index + 1;
          blockEnd = blockStart;
          while (items[blockEnd + 1]?.type === 'tab' &&
                 (items[blockEnd + 1] as TabRow).groupId === groupId) {
            blockEnd++;
          }
        } else {
          const groupId = (neighbour as TabRow).groupId!;
          blockEnd = index - 1;
          blockStart = blockEnd;
          while (blockStart > 0 && items[blockStart - 1]?.type === 'tab' &&
                 (items[blockStart - 1] as TabRow).groupId === groupId) {
            blockStart--;
          }
          if (blockStart > 0 && items[blockStart - 1]?.type === 'group' &&
              items[blockStart - 1]!.id === groupId) {
            blockStart--;
          }
        }
        const unitMiddle = blockMiddle(blockStart, blockEnd);
        if (unitMiddle === null) {
          continue;
        }
        if ((step < 0 && middle <= unitMiddle + 1) ||
            (step > 0 && middle >= unitMiddle - 1)) {
          const updated: TabRow = {
            ...dragged,
            groupId: undefined,
            groupColor: undefined,
          };
          return {
            items: movePastBlock(blockStart, blockEnd, step, updated),
            step,
          };
        }
        continue;
      }
      // Unsplit tab crossing a split pair: jump over both rows atomically so
      // no tab lands between a split pair's rows.
      if (neighbour.type === 'tab' && neighbour.split) {
        if (neighbour.pinned !== dragged.pinned ||
            neighbour.tile !== dragged.tile) {
          continue;
        }
        let blockStart: number;
        let blockEnd: number;
        if (step > 0) {
          blockStart = index + 1;
          const after = items[blockStart + 1];
          blockEnd = neighbour.split === 'start' && after?.type === 'tab' &&
                  after.split === 'end' ?
              blockStart + 1 :
              blockStart;
        } else {
          blockEnd = index - 1;
          const before = items[blockEnd - 1];
          blockStart = neighbour.split === 'end' && before?.type === 'tab' &&
                  before.split === 'start' ?
              blockEnd - 1 :
              blockEnd;
        }
        const unitMiddle = blockMiddle(blockStart, blockEnd);
        if (unitMiddle === null) {
          continue;
        }
        if ((step < 0 && middle <= unitMiddle + 1) ||
            (step > 0 && middle >= unitMiddle - 1)) {
          let updated: TabRow = dragged;
          if (!dragged.pinned) {
            if (!dragged.groupId && neighbour.groupId &&
                !isGroupCollapsed(neighbour.groupId)) {
              updated = {
                ...dragged,
                groupId: neighbour.groupId,
                groupColor: neighbour.groupColor,
              };
            } else if (dragged.groupId && !neighbour.groupId) {
              updated = {
                ...dragged,
                groupId: undefined,
                groupColor: undefined,
              };
            }
          }
          return {
            items: movePastBlock(blockStart, blockEnd, step, updated),
            step,
          };
        }
        continue;
      }
      if (!canSwap(neighbour)) {
        continue;
      }
      const element = this.host_.getRowElementForDrag(neighbour.id);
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
        next[index] = neighbour;
        let updated: TabRow = dragged;
        if (neighbour.id === TILE_DIVIDER_ID) {
          updated = {
            ...dragged,
            pinned: true,
            tile: step < 0,
            groupId: undefined,
            groupColor: undefined,
          };
        } else if (neighbour.type === 'divider') {
          updated = {
            ...dragged,
            pinned: step < 0,
            groupId: undefined,
            groupColor: undefined,
          };
        } else if (neighbour.type === 'group') {
          if (step > 0 && !neighbour.groupData.isCollapsed) {
            // Dragging down across an expanded group header enters the group.
            updated = {
              ...dragged,
              groupId: neighbour.id,
              groupColor: neighbour.groupData.color,
            };
          } else {
            // Crossing upward past a group header, or jumping across a
            // collapsed group, leaves the tab ungrouped.
            updated = {
              ...dragged,
              groupId: undefined,
              groupColor: undefined,
            };
          }
        } else if (neighbour.type === 'tab' && !dragged.pinned) {
          if (!dragged.groupId && neighbour.groupId &&
              !isGroupCollapsed(neighbour.groupId)) {
            // Dragging upward into the bottom of an expanded group enters it.
            updated = {
              ...dragged,
              groupId: neighbour.groupId,
              groupColor: neighbour.groupColor,
            };
          } else if (dragged.groupId && !neighbour.groupId) {
            // Dragging downward past the last tab of a group leaves it.
            updated = {
              ...dragged,
              groupId: undefined,
              groupColor: undefined,
            };
          }
        }
        next[index + step] = updated;
        return {items: next, step};
      }
    }
    return null;
  }

  onMojoDragLeave() {
    this.cancel_();
  }

  // A drop outside the sidebar is a cancel.
  onMojoDrop(nodeId: NodeId, localPoint: {x: number, y: number}) {
    if (!this.session_) {
      return;
    }
    if (!this.isOverSidebar_(localPoint)) {
      this.cancel_();
      return;
    }
    const items = this.host_.itemsForDrag;
    const index = items.findIndex(item => item.id === nodeId);
    if (index !== -1) {
      this.host_.commitDrag(nodeId, index);
    }
    this.clear_(/*settle=*/ true);
    this.host_.requestUpdate();
  }

  // Escape, a lost capture, or the window closing.
  onMojoDragCancelled() {
    this.cancel_();
  }

  onRecalculateBounds() {
    if (this.session_) {
      this.session_.containerBounds = this.host_.getDragContainerBounds();
    }
  }

  // Internals ----------------------------------------------------------------

  // Ends the drag with nothing moved. The rows are rebuilt from the tab tree,
  // not from a copy taken when the drag started: tabs may have closed, opened
  // or changed their titles meanwhile.
  private cancel_() {
    const session = this.session_;
    if (!session) {
      this.clear_(false);
      this.host_.requestUpdate();
      return;
    }
    const draggedId = session.draggedTabId;
    let fromRect: DOMRect|null = null;
    if (!session.outside) {
      const element = this.host_.getTabElementForDrag(draggedId);
      if (element && element.hasAttribute('dragging')) {
        fromRect = element.getBoundingClientRect();
      }
    }
    this.settlingTabId_ = fromRect ? draggedId : null;
    this.clear_(/*settle=*/ false);
    this.host_.restoreItemsForDrag();
    this.host_.requestUpdate();
    if (fromRect) {
      this.host_.updateComplete.then(() => {
        if (this.settlingTabId_ === draggedId) {
          this.settlingTabId_ = null;
        }
        if (this.session_) {
          return;
        }
        const element = this.host_.getTabElementForDrag(draggedId);
        if (element) {
          this.animateSettle_(element, fromRect);
        }
      });
    }
  }

  private isOverSidebar_(point: {x: number, y: number}): boolean {
    const rect = this.host_.getBoundingClientRect();
    return point.x >= rect.left - DROP_MARGIN &&
        point.x <= rect.right + DROP_MARGIN &&
        point.y >= rect.top - DROP_MARGIN &&
        point.y <= rect.bottom + DROP_MARGIN;
  }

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
    if (session.outside) {
      element.style.transform = '';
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

  private clear_(settle = false) {
    let element: TabElement|null = null;
    let fromRect: DOMRect|null = null;
    if (this.session_) {
      element = this.host_.getTabElementForDrag(this.session_.draggedTabId);
      if (element) {
        if (settle && element.hasAttribute('dragging')) {
          fromRect = element.getBoundingClientRect();
        }
        element.style.transform = '';
        element.removeAttribute('dragging');
      }
    }
    this.session_ = null;
    this.host_.setTabStripNoDrag(false);
    this.host_.setDragInProgressForDrag(false);
    if (element && fromRect) {
      this.animateSettle_(element, fromRect);
    }
  }

  private animateSettle_(element: TabElement, fromRect: DOMRect) {
    const fast = readDurationMs(element, '--koan-dur-fast');
    if (fast <= 0) {
      return;
    }
    const toRect = element.getBoundingClientRect();
    const dx = fromRect.left - toRect.left;
    const dy = fromRect.top - toRect.top;
    const easing =
        getComputedStyle(element).getPropertyValue('--koan-ease-out').trim() ||
        'cubic-bezier(0.22, 1, 0.36, 1)';
    element.animate(
        [
          {transform: `translate(${dx}px, ${dy}px) scale(1.02)`},
          {transform: 'none'},
        ],
        {duration: Math.max(fast, 150), easing});
  }
}
