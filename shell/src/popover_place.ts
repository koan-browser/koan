// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// Places an open fixed-position popover next to an anchor so it stays inside
// the window: on the preferred side of the anchor, flipped to the other side
// when it doesn't fit there and that side has more room, clamped to the
// window's edges, and capped to the room it got so a long one scrolls instead
// of running off screen. Native menus get this from the window system; shell
// popovers get it here, so every one of them behaves the same.
//
// Measures with offsetWidth/offsetHeight, which ignore transforms, so the
// open animation's scale doesn't skew the result. Reads layout once, then
// writes.

export interface PopoverAnchor {
  left: number;
  top: number;
  right: number;
  bottom: number;
}

export interface PlaceOptions {
  // Side of the anchor tried first.
  prefer?: 'below'|'above';
  // Which anchor edge the popover lines up with horizontally.
  align?: 'start'|'end';
  // Space between anchor and popover.
  gap?: number;
}

// Kept clear between a popover and the window's edges.
const MARGIN = 6;

// A point (cursor) as a zero-size anchor.
export function pointAnchor(x: number, y: number): PopoverAnchor {
  return {left: x, top: y, right: x, bottom: y};
}

// Reads a CSS duration custom property (`--koan-dur-*`) in milliseconds,
// handling both `ms` and `s` units (0 when empty, invalid, or reduced motion).
export function readDurationMs(el: Element, token: string): number {
  const raw = getComputedStyle(el).getPropertyValue(token).trim();
  if (!raw) {
    return 0;
  }
  const value = parseFloat(raw);
  if (!Number.isFinite(value) || value <= 0) {
    return 0;
  }
  return raw.endsWith('ms') ? value : raw.endsWith('s') ? value * 1000 : value;
}

// `el` must already be open (showPopover), so it has a size.
export function placePopover(
    el: HTMLElement, anchor: PopoverAnchor, options: PlaceOptions = {}) {
  const {prefer = 'below', align = 'start', gap = 0} = options;
  const style = el.style;
  // Drop the cap from an earlier placement before measuring.
  style.maxHeight = '';
  style.right = '';
  style.bottom = '';
  const width = el.offsetWidth;
  const height = el.offsetHeight;
  const viewWidth = window.innerWidth;
  const viewHeight = window.innerHeight;

  const roomBelow = viewHeight - MARGIN - (anchor.bottom + gap);
  const roomAbove = anchor.top - gap - MARGIN;
  let side = prefer;
  if (side === 'below' && height > roomBelow && roomAbove > roomBelow) {
    side = 'above';
  } else if (side === 'above' && height > roomAbove && roomBelow > roomAbove) {
    side = 'below';
  }
  const room = Math.max(0, side === 'below' ? roomBelow : roomAbove);
  const placedHeight = Math.min(height, room);
  if (placedHeight < height) {
    style.maxHeight = `${room}px`;
  }
  const top = side === 'below' ? anchor.bottom + gap :
                                 anchor.top - gap - placedHeight;
  const wanted = align === 'end' ? anchor.right - width : anchor.left;
  const left =
      Math.max(MARGIN, Math.min(wanted, viewWidth - MARGIN - width));

  style.left = `${left}px`;
  style.top = `${top}px`;
  // Grows from the corner nearest the anchor, whichever side it landed on.
  style.transformOrigin = `${align === 'end' ? 'right' : 'left'} ${
      side === 'below' ? 'top' : 'bottom'}`;
  el.dataset['side'] = side;
}
