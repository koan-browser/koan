// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// Pure state machine deriving transient download activity (footer pulses and
// the calm spatial indicator pill) from the core's "koan-downloads" snapshots.
// Zero DOM or Lit imports so Node unit tests run it directly.

export interface DownloadAction {
  command: string;
  label: string;
}

export interface DownloadRow {
  id: string;
  name: string;
  status: string;
  // 'progress' | 'complete' | 'failed' | 'cancelled'
  state: string;
  // -1 while the size is unknown.
  percent: number;
  progress: boolean;
  paused: boolean;
  warning: boolean;
  // Chrome's bubble would open a page about it: chrome://downloads here.
  review: boolean;
  // A click opens the file.
  open: boolean;
  actions: DownloadAction[];
  primary: DownloadAction|null;
}

export interface Downloads {
  // Downloads in progress, their combined percent, and whether every size is
  // known.
  count: number;
  percent: number;
  certain: boolean;
  // A download is held back until someone decides.
  warning: boolean;
  items: DownloadRow[];
}

export const NO_DOWNLOADS: Downloads =
    {count: 0, percent: 0, certain: true, warning: false, items: []};

export type DownloadPulseKind =
    'none'|'started'|'completed'|'warning'|'failed';

export interface DownloadPulse {
  seq: number;
  kind: DownloadPulseKind;
}

export const NO_DOWNLOAD_PULSE: DownloadPulse = {
  seq: 0,
  kind: 'none',
};

export type DownloadIndicatorPhase =
    'idle'|'downloading'|'completed'|'warning'|'failed';

export interface DownloadIndicatorState {
  phase: DownloadIndicatorPhase;
  item: DownloadRow|null;
  activeCount: number;
  completedCount: number;
  percent: number;
  certain: boolean;
  paused: boolean;
  // 0 for idle/downloading, >0 for transient states.
  autoDismissMs: number;
}

export const IDLE_DOWNLOAD_INDICATOR: DownloadIndicatorState = {
  phase: 'idle',
  item: null,
  activeCount: 0,
  completedCount: 0,
  percent: 0,
  certain: true,
  paused: false,
  autoDismissMs: 0,
};

export interface DownloadTrackerState {
  hydrated: boolean;
  snapshot: Downloads;
  indicator: DownloadIndicatorState;
  pulse: DownloadPulse;
  completedWaveIds: string[];
  suppressed: boolean;
}

const COMPLETED_DISMISS_MS = 3600;
const FAILED_DISMISS_MS = 4800;
const WARNING_DISMISS_MS = 5200;

export function createDownloadTrackerState(): DownloadTrackerState {
  return {
    hydrated: false,
    snapshot: NO_DOWNLOADS,
    indicator: IDLE_DOWNLOAD_INDICATOR,
    pulse: NO_DOWNLOAD_PULSE,
    completedWaveIds: [],
    suppressed: false,
  };
}

function buildDownloadingIndicator(next: Downloads): DownloadIndicatorState {
  const activeItems = next.items.filter(item => item.state === 'progress');
  const featured = activeItems.find(item => !item.paused) ?? activeItems[0] ??
      next.items[0] ?? null;
  const paused =
      activeItems.length > 0 && activeItems.every(item => item.paused);
  return {
    phase: 'downloading',
    item: featured,
    activeCount: next.count,
    completedCount: 0,
    percent: next.percent,
    certain: next.certain,
    paused,
    autoDismissMs: 0,
  };
}

function buildCompletedIndicator(
    item: DownloadRow, completedCount: number): DownloadIndicatorState {
  return {
    phase: 'completed',
    item,
    activeCount: 0,
    completedCount: Math.max(1, completedCount),
    percent: 100,
    certain: true,
    paused: false,
    autoDismissMs: COMPLETED_DISMISS_MS,
  };
}

function buildWarningIndicator(item: DownloadRow): DownloadIndicatorState {
  return {
    phase: 'warning',
    item,
    activeCount: 0,
    completedCount: 0,
    percent: 0,
    certain: true,
    paused: false,
    autoDismissMs: WARNING_DISMISS_MS,
  };
}

function buildFailedIndicator(item: DownloadRow): DownloadIndicatorState {
  return {
    phase: 'failed',
    item,
    activeCount: 0,
    completedCount: 0,
    percent: 0,
    certain: true,
    paused: false,
    autoDismissMs: FAILED_DISMISS_MS,
  };
}

function matchesTransientPhase(
    phase: DownloadIndicatorPhase, row: DownloadRow): boolean {
  switch (phase) {
    case 'completed':
      return row.state === 'complete';
    case 'warning':
      return row.warning;
    case 'failed':
      return row.state === 'failed';
    default:
      return false;
  }
}

export function reduceDownloadSnapshot(
    state: DownloadTrackerState, next: Downloads,
    popoverOpen: boolean): DownloadTrackerState {
  // First snapshot from the core hydrates historical 24h rows silently. If a
  // download is already in progress on startup or shell reload, surface it
  // without emitting a false start pulse.
  if (!state.hydrated) {
    const indicator = !popoverOpen && next.count > 0 ?
        buildDownloadingIndicator(next) :
        IDLE_DOWNLOAD_INDICATOR;
    return {
      hydrated: true,
      snapshot: next,
      indicator,
      pulse: {seq: 0, kind: 'none'},
      completedWaveIds: [],
      suppressed: false,
    };
  }

  const prevById = new Map<string, DownloadRow>();
  for (const item of state.snapshot.items) {
    prevById.set(item.id, item);
  }
  const nextById = new Map<string, DownloadRow>();
  for (const item of next.items) {
    nextById.set(item.id, item);
  }

  const newlyStarted: DownloadRow[] = [];
  const newlyCompleted: DownloadRow[] = [];
  const newlyWarning: DownloadRow[] = [];
  const newlyFailed: DownloadRow[] = [];

  for (const item of next.items) {
    const prev = prevById.get(item.id);
    if (item.state === 'progress' && (!prev || prev.state !== 'progress')) {
      newlyStarted.push(item);
    }
    // Also catches fast (<50ms) downloads whose first snapshot arrives already
    // in 'complete' state.
    if (item.state === 'complete' && (!prev || prev.state !== 'complete')) {
      newlyCompleted.push(item);
    }
    if (item.warning && (!prev || !prev.warning)) {
      newlyWarning.push(item);
    }
    if (item.state === 'failed' && (!prev || prev.state !== 'failed')) {
      newlyFailed.push(item);
    }
  }

  let pulseKind: DownloadPulseKind = 'none';
  if (newlyWarning.length > 0) {
    pulseKind = 'warning';
  } else if (newlyFailed.length > 0) {
    pulseKind = 'failed';
  } else if (newlyCompleted.length > 0) {
    pulseKind = 'completed';
  } else if (newlyStarted.length > 0) {
    pulseKind = 'started';
  }

  const pulse: DownloadPulse = pulseKind !== 'none' ?
      {seq: state.pulse.seq + 1, kind: pulseKind} :
      {seq: state.pulse.seq, kind: 'none'};

  const waveActive = next.count > 0 || newlyCompleted.length > 0 ||
      state.indicator.phase === 'completed' ||
      state.indicator.phase === 'downloading';
  const startingFreshWave = state.snapshot.count === 0 &&
      newlyStarted.length > 0 && newlyCompleted.length === 0;
  let completedWaveIds: string[];
  if (!waveActive || startingFreshWave) {
    completedWaveIds = [];
  } else {
    completedWaveIds = state.completedWaveIds.filter(id => nextById.has(id));
    for (const item of newlyCompleted) {
      if (!completedWaveIds.includes(item.id)) {
        completedWaveIds.push(item.id);
      }
    }
  }

  const hasTransition = newlyStarted.length > 0 || newlyCompleted.length > 0 ||
      newlyWarning.length > 0 || newlyFailed.length > 0;
  const suppressed =
      next.count === 0 ? false : (hasTransition ? false : state.suppressed);

  if (popoverOpen) {
    return {
      hydrated: true,
      snapshot: next,
      indicator: IDLE_DOWNLOAD_INDICATOR,
      pulse,
      completedWaveIds: next.count > 0 ? completedWaveIds : [],
      suppressed,
    };
  }

  let indicator: DownloadIndicatorState = IDLE_DOWNLOAD_INDICATOR;

  if (next.count > 0 && !suppressed) {
    indicator = buildDownloadingIndicator(next);
  } else if (newlyWarning.length > 0) {
    indicator = buildWarningIndicator(newlyWarning[0]!);
  } else if (newlyFailed.length > 0) {
    indicator = buildFailedIndicator(newlyFailed[0]!);
  } else if (newlyCompleted.length > 0) {
    indicator =
        buildCompletedIndicator(newlyCompleted[0]!, completedWaveIds.length);
  } else if (state.indicator.phase === 'downloading' && next.count === 0) {
    let latestCompleted: DownloadRow|null = null;
    for (let i = completedWaveIds.length - 1; i >= 0; --i) {
      const candidate = nextById.get(completedWaveIds[i]!);
      if (candidate && candidate.state === 'complete') {
        latestCompleted = candidate;
        break;
      }
    }
    indicator = latestCompleted ?
        buildCompletedIndicator(latestCompleted, completedWaveIds.length) :
        IDLE_DOWNLOAD_INDICATOR;
  } else if (
      state.indicator.phase === 'completed' ||
      state.indicator.phase === 'warning' ||
      state.indicator.phase === 'failed') {
    const currentId = state.indicator.item?.id;
    const refreshed = currentId ? nextById.get(currentId) : undefined;
    indicator =
        refreshed && matchesTransientPhase(state.indicator.phase, refreshed) ?
        {...state.indicator, item: refreshed} :
        IDLE_DOWNLOAD_INDICATOR;
  }

  if (indicator.phase === 'idle' && next.count === 0) {
    completedWaveIds = [];
  }

  return {
    hydrated: true,
    snapshot: next,
    indicator,
    pulse,
    completedWaveIds,
    suppressed,
  };
}

export function dismissDownloadIndicator(
    state: DownloadTrackerState): DownloadTrackerState {
  return {
    ...state,
    indicator: IDLE_DOWNLOAD_INDICATOR,
    completedWaveIds: [],
    suppressed: state.snapshot.count > 0,
  };
}

export function setDownloadsPopoverOpen(
    state: DownloadTrackerState, open: boolean): DownloadTrackerState {
  if (!open) {
    return state;
  }
  if (state.indicator.phase === 'idle' &&
      state.completedWaveIds.length === 0) {
    return state;
  }
  return {
    ...state,
    indicator: IDLE_DOWNLOAD_INDICATOR,
    completedWaveIds: [],
  };
}
