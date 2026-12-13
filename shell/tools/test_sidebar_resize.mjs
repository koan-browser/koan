// Unit test of sidebar resize clamping and pointer/keyboard math
// (src/sidebar_resize.ts), run by CI's "Shell builds" job:
//
//   node tools/test_sidebar_resize.mjs
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {dirname, join} from 'node:path';
import {test} from 'node:test';
import {fileURLToPath} from 'node:url';
import {transformSync} from 'esbuild';

const file = join(dirname(fileURLToPath(import.meta.url)), '..', 'src',
                  'sidebar_resize.ts');
const {code} = transformSync(readFileSync(file, 'utf8'),
                             {loader: 'ts', format: 'esm', target: 'es2024'});
const {
  SIDEBAR_MIN_WIDTH,
  SIDEBAR_MAX_WIDTH,
  SIDEBAR_KEY_STEP,
  clampPersistedSidebarWidth,
  maxSidebarWidthForViewport,
  computeDraggedSidebarWidth,
  computeKeyboardSidebarWidth,
} = await import(
    'data:text/javascript;base64,' + Buffer.from(code).toString('base64'));

test('clampPersistedSidebarWidth treats non-positive as responsive default 0', () => {
  assert.equal(clampPersistedSidebarWidth(0), 0);
  assert.equal(clampPersistedSidebarWidth(-10), 0);
  assert.equal(clampPersistedSidebarWidth(Number.NaN), 0);
  assert.equal(clampPersistedSidebarWidth(Number.POSITIVE_INFINITY), 0);
});

test('clampPersistedSidebarWidth clamps positive values to [min, max]', () => {
  assert.equal(clampPersistedSidebarWidth(100), SIDEBAR_MIN_WIDTH);
  assert.equal(clampPersistedSidebarWidth(SIDEBAR_MIN_WIDTH), SIDEBAR_MIN_WIDTH);
  assert.equal(clampPersistedSidebarWidth(312.6), 313);
  assert.equal(clampPersistedSidebarWidth(SIDEBAR_MAX_WIDTH), SIDEBAR_MAX_WIDTH);
  assert.equal(clampPersistedSidebarWidth(900), SIDEBAR_MAX_WIDTH);
});

test('maxSidebarWidthForViewport preserves minimum content area', () => {
  assert.equal(maxSidebarWidthForViewport(1400), SIDEBAR_MAX_WIDTH);
  assert.equal(maxSidebarWidthForViewport(700), 380);
  assert.equal(maxSidebarWidthForViewport(500), SIDEBAR_MIN_WIDTH);
  assert.equal(maxSidebarWidthForViewport(0), SIDEBAR_MAX_WIDTH);
});

test('computeDraggedSidebarWidth handles left and right sidebars', () => {
  // Left sidebar: dragging right widens, dragging left narrows.
  assert.equal(computeDraggedSidebarWidth(248, 248, 348, false, 1280), 348);
  assert.equal(computeDraggedSidebarWidth(248, 248, 100, false, 1280),
               SIDEBAR_MIN_WIDTH);
  assert.equal(computeDraggedSidebarWidth(248, 248, 900, false, 1280),
               SIDEBAR_MAX_WIDTH);

  // Right sidebar: dragging left widens, dragging right narrows.
  assert.equal(computeDraggedSidebarWidth(248, 1032, 932, true, 1280), 348);
  assert.equal(computeDraggedSidebarWidth(248, 1032, 1200, true, 1280),
               SIDEBAR_MIN_WIDTH);
  assert.equal(computeDraggedSidebarWidth(248, 1032, 200, true, 1280),
               SIDEBAR_MAX_WIDTH);

  // Narrow viewport caps drag width without dropping below min.
  assert.equal(computeDraggedSidebarWidth(248, 248, 600, false, 680), 360);
});

test('computeKeyboardSidebarWidth steps and clamps by side', () => {
  assert.equal(computeKeyboardSidebarWidth('ArrowRight', 240, false, 1280),
               240 + SIDEBAR_KEY_STEP);
  assert.equal(computeKeyboardSidebarWidth('ArrowLeft', 240, false, 1280),
               240 - SIDEBAR_KEY_STEP);
  assert.equal(computeKeyboardSidebarWidth('ArrowLeft', 240, true, 1280),
               240 + SIDEBAR_KEY_STEP);
  assert.equal(computeKeyboardSidebarWidth('ArrowRight', 240, true, 1280),
               240 - SIDEBAR_KEY_STEP);
  assert.equal(computeKeyboardSidebarWidth('Home', 300, true, 1280),
               SIDEBAR_MIN_WIDTH);
  assert.equal(computeKeyboardSidebarWidth('End', 300, false, 1280),
               SIDEBAR_MAX_WIDTH);
  assert.equal(computeKeyboardSidebarWidth('End', 300, false, 700), 380);
  assert.equal(computeKeyboardSidebarWidth('Enter', 300, false, 1280), null);
});
