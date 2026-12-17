// Unit test of the download activity state machine
// (src/downloads/download_activity.ts):
//
//   node tools/test_download_activity.mjs
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {dirname, join} from 'node:path';
import {test} from 'node:test';
import {fileURLToPath} from 'node:url';
import {transformSync} from 'esbuild';

const file = join(dirname(fileURLToPath(import.meta.url)), '..', 'src',
                  'downloads', 'download_activity.ts');
const {code} = transformSync(readFileSync(file, 'utf8'),
                             {loader: 'ts', format: 'esm', target: 'es2024'});
const {
  NO_DOWNLOADS,
  createDownloadTrackerState,
  reduceDownloadSnapshot,
  dismissDownloadIndicator,
  setDownloadsPopoverOpen,
} = await import(
    'data:text/javascript;base64,' + Buffer.from(code).toString('base64'));

function makeRow(overrides = {}) {
  return {
    id: 'dl-1',
    name: 'archive.tar.gz',
    status: '1.2 MB / 4.0 MB',
    state: 'progress',
    percent: 30,
    progress: true,
    paused: false,
    warning: false,
    review: false,
    open: false,
    actions: [{command: 'cancel', label: 'Cancel'}],
    primary: null,
    ...overrides,
  };
}

function makeSnapshot(items, overrides = {}) {
  const active = items.filter(item => item.state === 'progress');
  const certain = active.every(item => item.percent >= 0);
  const percent = active.length > 0 && certain ?
      Math.round(active.reduce((sum, i) => sum + i.percent, 0) / active.length) :
      0;
  return {
    count: active.length,
    percent,
    certain,
    warning: items.some(item => item.warning),
    items,
    ...overrides,
  };
}

test('initial hydration stays silent for historical 24h rows', () => {
  const old = makeRow({
    id: 'old-1',
    name: 'yesterday.pdf',
    state: 'complete',
    percent: 100,
    progress: false,
    open: true,
    status: '1.4 MB',
    actions: [{command: 'show', label: 'Show in folder'}],
  });
  let state = createDownloadTrackerState();
  state = reduceDownloadSnapshot(state, makeSnapshot([old]), false);

  assert.equal(state.hydrated, true);
  assert.equal(state.pulse.kind, 'none');
  assert.equal(state.pulse.seq, 0);
  assert.equal(state.indicator.phase, 'idle');
  assert.equal(state.indicator.autoDismissMs, 0);
});

test('initial hydration surfaces already-active download without false pulse', () => {
  const active = makeRow({id: 'live-1', percent: 45});
  let state = createDownloadTrackerState();
  state = reduceDownloadSnapshot(state, makeSnapshot([active]), false);

  assert.equal(state.hydrated, true);
  assert.equal(state.pulse.kind, 'none');
  assert.equal(state.pulse.seq, 0);
  assert.equal(state.indicator.phase, 'downloading');
  assert.equal(state.indicator.item.id, 'live-1');
  assert.equal(state.indicator.percent, 45);
  assert.equal(state.indicator.activeCount, 1);
  assert.equal(state.indicator.autoDismissMs, 0);
});

test('normal lifecycle: start -> progress -> complete', () => {
  let state = reduceDownloadSnapshot(
      createDownloadTrackerState(), NO_DOWNLOADS, false);

  // Start.
  const started = makeRow({id: 'a', percent: 5});
  state = reduceDownloadSnapshot(state, makeSnapshot([started]), false);
  assert.equal(state.pulse.kind, 'started');
  assert.equal(state.pulse.seq, 1);
  assert.equal(state.indicator.phase, 'downloading');
  assert.equal(state.indicator.percent, 5);
  assert.equal(state.indicator.autoDismissMs, 0);

  // Progress update: no duplicate start pulse.
  const progressing = makeRow({id: 'a', percent: 62});
  state = reduceDownloadSnapshot(state, makeSnapshot([progressing]), false);
  assert.equal(state.pulse.kind, 'none');
  assert.equal(state.pulse.seq, 1);
  assert.equal(state.indicator.phase, 'downloading');
  assert.equal(state.indicator.percent, 62);

  // Completion.
  const done = makeRow({
    id: 'a',
    state: 'complete',
    percent: 100,
    progress: false,
    open: true,
    status: '4.0 MB',
    actions: [{command: 'show', label: 'Show in folder'}],
  });
  state = reduceDownloadSnapshot(state, makeSnapshot([done]), false);
  assert.equal(state.pulse.kind, 'completed');
  assert.equal(state.pulse.seq, 2);
  assert.equal(state.indicator.phase, 'completed');
  assert.equal(state.indicator.item.id, 'a');
  assert.equal(state.indicator.completedCount, 1);
  assert.equal(state.indicator.autoDismissMs, 3600);
});

test('fast <50ms download arriving already complete triggers completion', () => {
  let state = reduceDownloadSnapshot(
      createDownloadTrackerState(), NO_DOWNLOADS, false);

  const instant = makeRow({
    id: 'fast-1',
    name: 'icon.svg',
    state: 'complete',
    percent: 100,
    progress: false,
    open: true,
    status: '2 KB',
    actions: [{command: 'show', label: 'Show in folder'}],
  });
  state = reduceDownloadSnapshot(state, makeSnapshot([instant]), false);

  assert.equal(state.pulse.kind, 'completed');
  assert.equal(state.pulse.seq, 1);
  assert.equal(state.indicator.phase, 'completed');
  assert.equal(state.indicator.item.id, 'fast-1');
  assert.equal(state.indicator.completedCount, 1);
  assert.equal(state.indicator.autoDismissMs, 3600);
});

test('multiple simultaneous downloads track wave count cleanly', () => {
  let state = reduceDownloadSnapshot(
      createDownloadTrackerState(), NO_DOWNLOADS, false);

  const a1 = makeRow({id: 'a', name: 'one.zip', percent: 20});
  const b1 = makeRow({id: 'b', name: 'two.zip', percent: 40});
  state = reduceDownloadSnapshot(state, makeSnapshot([a1, b1]), false);
  assert.equal(state.indicator.phase, 'downloading');
  assert.equal(state.indicator.activeCount, 2);
  assert.equal(state.indicator.percent, 30);

  // First finishes while second keeps downloading.
  const aDone = makeRow({
    id: 'a',
    name: 'one.zip',
    state: 'complete',
    percent: 100,
    progress: false,
    open: true,
  });
  const b2 = makeRow({id: 'b', name: 'two.zip', percent: 80});
  state = reduceDownloadSnapshot(state, makeSnapshot([b2, aDone]), false);
  assert.equal(state.pulse.kind, 'completed');
  assert.equal(state.indicator.phase, 'downloading');
  assert.equal(state.indicator.activeCount, 1);
  assert.equal(state.indicator.item.id, 'b');
  assert.deepEqual(state.completedWaveIds, ['a']);

  // Second finishes: wave completes with combined count 2.
  const bDone = makeRow({
    id: 'b',
    name: 'two.zip',
    state: 'complete',
    percent: 100,
    progress: false,
    open: true,
  });
  state = reduceDownloadSnapshot(state, makeSnapshot([bDone, aDone]), false);
  assert.equal(state.pulse.kind, 'completed');
  assert.equal(state.indicator.phase, 'completed');
  assert.equal(state.indicator.completedCount, 2);
  assert.equal(state.indicator.item.id, 'b');
  assert.equal(state.indicator.autoDismissMs, 3600);
});

test('paused flag reflects whether all active downloads are paused', () => {
  let state = reduceDownloadSnapshot(
      createDownloadTrackerState(), NO_DOWNLOADS, false);

  const aPaused = makeRow({id: 'a', paused: true, percent: 25});
  const bRunning = makeRow({id: 'b', paused: false, percent: 55});
  state = reduceDownloadSnapshot(
      state, makeSnapshot([aPaused, bRunning]), false);
  assert.equal(state.indicator.phase, 'downloading');
  assert.equal(state.indicator.paused, false);
  // Featured item prefers the unpaused download.
  assert.equal(state.indicator.item.id, 'b');

  const bPaused = makeRow({id: 'b', paused: true, percent: 55});
  state = reduceDownloadSnapshot(
      state, makeSnapshot([aPaused, bPaused]), false);
  assert.equal(state.indicator.phase, 'downloading');
  assert.equal(state.indicator.paused, true);
});

test('cancelling active download returns to idle without completion', () => {
  let state = reduceDownloadSnapshot(
      createDownloadTrackerState(), NO_DOWNLOADS, false);

  const active = makeRow({id: 'c1', percent: 50});
  state = reduceDownloadSnapshot(state, makeSnapshot([active]), false);
  assert.equal(state.indicator.phase, 'downloading');

  const cancelled = makeRow({
    id: 'c1',
    state: 'cancelled',
    progress: false,
    status: 'Cancelled',
  });
  state = reduceDownloadSnapshot(state, makeSnapshot([cancelled]), false);
  assert.equal(state.pulse.kind, 'none');
  assert.equal(state.indicator.phase, 'idle');
  assert.deepEqual(state.completedWaveIds, []);
});

test('warning and failed transitions respect priority and autoDismissMs', () => {
  let state = reduceDownloadSnapshot(
      createDownloadTrackerState(), NO_DOWNLOADS, false);

  const warnRow = makeRow({
    id: 'w1',
    name: 'installer.dmg',
    state: 'failed',
    warning: true,
    review: true,
    progress: false,
    status: 'Unverified download',
  });
  const failRow = makeRow({
    id: 'f1',
    name: 'broken.zip',
    state: 'failed',
    warning: false,
    progress: false,
    status: 'Network failed',
    primary: {command: 'retry', label: 'Retry'},
  });

  // Warning takes priority over failed when both arrive together.
  state = reduceDownloadSnapshot(state, makeSnapshot([failRow, warnRow]), false);
  assert.equal(state.pulse.kind, 'warning');
  assert.equal(state.indicator.phase, 'warning');
  assert.equal(state.indicator.item.id, 'w1');
  assert.equal(state.indicator.autoDismissMs, 5200);

  // Separate failure transition emits failed pulse and 4800ms dismiss.
  const failRow2 = makeRow({
    id: 'f2',
    name: 'other.zip',
    state: 'failed',
    warning: false,
    progress: false,
    status: 'Disk full',
    primary: {command: 'retry', label: 'Retry'},
  });
  state = reduceDownloadSnapshot(
      state, makeSnapshot([failRow2, failRow, warnRow]), false);
  assert.equal(state.pulse.kind, 'failed');
  assert.equal(state.indicator.phase, 'failed');
  assert.equal(state.indicator.item.id, 'f2');
  assert.equal(state.indicator.autoDismissMs, 4800);
});

test('popover open hides indicator while still pulsing footer; manual dismiss suppresses until next event', () => {
  let state = reduceDownloadSnapshot(
      createDownloadTrackerState(), NO_DOWNLOADS, false);

  // Popover open: download starts -> pulse fires, indicator stays idle.
  const dl1 = makeRow({id: 'p1', percent: 10});
  state = reduceDownloadSnapshot(state, makeSnapshot([dl1]), true);
  assert.equal(state.pulse.kind, 'started');
  assert.equal(state.pulse.seq, 1);
  assert.equal(state.indicator.phase, 'idle');

  // Opening popover while an indicator is shown hides it cleanly.
  state = reduceDownloadSnapshot(
      state, makeSnapshot([makeRow({id: 'p1', percent: 40})]), false);
  assert.equal(state.indicator.phase, 'downloading');
  state = setDownloadsPopoverOpen(state, true);
  assert.equal(state.indicator.phase, 'idle');

  // Manual dismiss during active download suppresses subsequent progress ticks.
  state = reduceDownloadSnapshot(
      state, makeSnapshot([makeRow({id: 'p1', percent: 50})]), false);
  assert.equal(state.indicator.phase, 'downloading');
  state = dismissDownloadIndicator(state);
  assert.equal(state.indicator.phase, 'idle');
  assert.equal(state.suppressed, true);

  state = reduceDownloadSnapshot(
      state, makeSnapshot([makeRow({id: 'p1', percent: 75})]), false);
  assert.equal(state.indicator.phase, 'idle');
  assert.equal(state.suppressed, true);

  // Next new event (completion) clears suppression and shows completed pill.
  const done = makeRow({
    id: 'p1',
    state: 'complete',
    percent: 100,
    progress: false,
    open: true,
  });
  state = reduceDownloadSnapshot(state, makeSnapshot([done]), false);
  assert.equal(state.suppressed, false);
  assert.equal(state.pulse.kind, 'completed');
  assert.equal(state.indicator.phase, 'completed');
});
