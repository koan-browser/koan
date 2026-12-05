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
import type {Row} from './tab_tree.js';

interface DragSession {
  draggedTabId: string;
  initialItems: TabStripItem[];
  // Where in the row the pointer holds it, from the row's top.
  grabOffsetY: number;
  lastMouseY: number;
  containerBounds: DOMRect;
  rowHeight: number;
  // The row's top in its current slot, before any transform.
  originTop: number;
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
    session.originTop = element.getBoundingClientRect().top;
    element.style.transform = transform;
    this.moveTo_(session.lastMouseY);
  }

  onMouseDown(e: MouseEvent) {
    // Only the primary button selects a tab and starts a drag, like
    // Tab::OnMousePressed in the Views tab strip.
    if (e.button !== 0) {
      return;
    }
    const path = e.composedPath();
    // The row's own buttons (close, back to the pinned page) don't drag.
    if (path.some(
            el => el instanceof Element &&
                (el.classList.contains('close') ||
                 el.classList.contains('reset')))) {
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
    const rowHeight = rect?.height ?? 36;
    const originTop = rect?.top ?? localPoint.y;
    const grabbed = localPoint.y >= originTop &&
        localPoint.y <= originTop + rowHeight;
    this.session_ = {
      draggedTabId: nodeId,
      initialItems: [...this.host_.itemsForDrag],
      grabOffsetY: grabbed ? localPoint.y - originTop : rowHeight / 2,
      lastMouseY: localPoint.y,
      containerBounds: this.host_.getDragContainerBounds(),
      rowHeight,
      originTop,
    };
    element?.setAttribute('dragging', '');
    this.onMojoDrag(localPoint);
  }

  onMojoDrag(localPoint: {x: number, y: number}) {
    const session = this.session_;
    if (!session) {
      return;
    }
    session.lastMouseY = localPoint.y;
    const top = session.originTop + this.moveTo_(localPoint.y);
    const middle = top + session.rowHeight / 2;

    // Swap with the neighbour whose middle the dragged row's middle crossed,
    // as many times as it crossed. Only within the same section: pinned with
    // pinned, a group's tabs with that group (crossing a group header is for
    // later). An ungrouped tab also crosses the pinned divider, which pins or
    // unpins it.
    // The rows' rects are where they were before this move, so once it has
    // gone one way it only goes on that way.
    let items = this.host_.itemsForDrag as Row[];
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
    const canSwap = (row: Row|undefined) => !!row &&
        ((row.type === 'tab' && row.pinned === dragged.pinned &&
          row.groupId === dragged.groupId) ||
         (row.type === 'divider' && !dragged.groupId));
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
        next[index + step] = neighbour!.type === 'divider' ?
            {...dragged, pinned: step < 0} :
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

  // Puts the dragged row under the pointer, kept inside the strip; returns
  // its offset from its slot.
  private moveTo_(localY: number): number {
    const session = this.session_;
    if (!session) {
      return 0;
    }
    const element = this.host_.getTabElementForDrag(session.draggedTabId);
    if (!element) {
      return 0;
    }
    const wanted = localY - session.grabOffsetY - session.originTop;
    const min = session.containerBounds.top - session.originTop;
    const max = session.containerBounds.bottom - session.rowHeight -
        session.originTop;
    const delta = Math.min(Math.max(wanted, min), Math.max(min, max));
    element.style.transform = `translateY(${delta}px)`;
    return delta;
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
