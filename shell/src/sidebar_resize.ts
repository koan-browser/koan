// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// Pure sidebar resizing math shared by app.ts and unit tests. Keep DOM-free.

export const SIDEBAR_MIN_WIDTH = 212;
export const SIDEBAR_MAX_WIDTH = 480;
export const SIDEBAR_MIN_CONTENT_WIDTH = 320;
export const SIDEBAR_KEY_STEP = 16;

// Clamps a persisted or core-provided custom width. Non-positive values mean
// "use the responsive default" (0).
export function clampPersistedSidebarWidth(width: number): number {
  if (!Number.isFinite(width) || width <= 0) {
    return 0;
  }
  return Math.min(
      SIDEBAR_MAX_WIDTH, Math.max(SIDEBAR_MIN_WIDTH, Math.round(width)));
}

// Effective maximum sidebar width so the main page card keeps at least
// SIDEBAR_MIN_CONTENT_WIDTH when the viewport is narrow, never dropping below
// SIDEBAR_MIN_WIDTH.
export function maxSidebarWidthForViewport(viewportWidth: number): number {
  if (!Number.isFinite(viewportWidth) || viewportWidth <= 0) {
    return SIDEBAR_MAX_WIDTH;
  }
  return Math.max(
      SIDEBAR_MIN_WIDTH,
      Math.min(
          SIDEBAR_MAX_WIDTH,
          Math.floor(viewportWidth - SIDEBAR_MIN_CONTENT_WIDTH)));
}

export function computeDraggedSidebarWidth(
    startWidth: number, startX: number, currentX: number, sidebarRight: boolean,
    viewportWidth: number): number {
  const delta = sidebarRight ? startX - currentX : currentX - startX;
  const max = maxSidebarWidthForViewport(viewportWidth);
  return Math.min(max, Math.max(SIDEBAR_MIN_WIDTH, Math.round(startWidth + delta)));
}

export function computeKeyboardSidebarWidth(
    key: string, currentWidth: number, sidebarRight: boolean,
    viewportWidth: number): number|null {
  const max = maxSidebarWidthForViewport(viewportWidth);
  let delta = 0;
  if (key === 'ArrowLeft') {
    delta = sidebarRight ? SIDEBAR_KEY_STEP : -SIDEBAR_KEY_STEP;
  } else if (key === 'ArrowRight') {
    delta = sidebarRight ? -SIDEBAR_KEY_STEP : SIDEBAR_KEY_STEP;
  } else if (key === 'Home') {
    return SIDEBAR_MIN_WIDTH;
  } else if (key === 'End') {
    return max;
  } else {
    return null;
  }
  return Math.min(
      max, Math.max(SIDEBAR_MIN_WIDTH, Math.round(currentWidth + delta)));
}
