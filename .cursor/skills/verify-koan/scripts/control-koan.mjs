#!/usr/bin/env node
// Project verification harness for Koan (headless Chromium/Flatpak over CDP).
// Zero external npm dependencies; uses Node 20+ built-ins only.

import {execFileSync, spawn} from 'node:child_process';
import fs from 'node:fs';
import net from 'node:net';
import path from 'node:path';
import process from 'node:process';
import {fileURLToPath} from 'node:url';

const SCRIPT_DIR = path.dirname(fileURLToPath(import.meta.url));
const sleep = ms => new Promise(r => setTimeout(r, ms));

function die(message, code = 1) {
  process.stderr.write(`${message}\n`);
  process.exit(code);
}

function findRepoRoot() {
  for (const start of [process.cwd(), SCRIPT_DIR]) {
    let dir = path.resolve(start);
    while (true) {
      if (fs.existsSync(path.join(dir, 'CHROMIUM_VERSION')) &&
          fs.existsSync(path.join(dir, 'shell', 'src'))) {
        return dir;
      }
      const parent = path.dirname(dir);
      if (parent === dir) {
        break;
      }
      dir = parent;
    }
  }
  die('Could not locate Koan repository root (CHROMIUM_VERSION + shell/src).', 2);
}

function parseFlags(argv) {
  const flags = {};
  const positionals = [];
  for (let i = 0; i < argv.length; i++) {
    const arg = argv[i];
    if (arg === '--') {
      positionals.push(...argv.slice(i + 1));
      break;
    }
    if (!arg.startsWith('--')) {
      positionals.push(arg);
      continue;
    }
    const eq = arg.indexOf('=');
    if (eq !== -1) {
      flags[arg.slice(2, eq)] = arg.slice(eq + 1);
      continue;
    }
    const key = arg.slice(2);
    const next = argv[i + 1];
    if (next !== undefined && !next.startsWith('--')) {
      flags[key] = next;
      i++;
    } else {
      flags[key] = true;
    }
  }
  return {flags, positionals};
}

function defaultStateFile(repoRoot, flags) {
  if (typeof flags.state === 'string') {
    return path.resolve(flags.state);
  }
  if (process.env.KOAN_VERIFY_STATE) {
    return path.resolve(process.env.KOAN_VERIFY_STATE);
  }
  return path.join(repoRoot, '.test-profiles', 'verify-current.json');
}

function readExpectedMilestone(repoRoot) {
  const firstLine =
      fs.readFileSync(path.join(repoRoot, 'CHROMIUM_VERSION'), 'utf8')
          .split(/\r?\n/)[0]
          ?.trim() ??
      '';
  const match = firstLine.match(/^(\d+)\./);
  return {full: firstLine, major: match ? match[1] : null};
}

function execText(cmd, args) {
  try {
    return execFileSync(cmd, args, {
      encoding: 'utf8',
      stdio: ['ignore', 'pipe', 'pipe'],
      timeout: 5000,
    });
  } catch {
    return null;
  }
}

function resolveBinary(repoRoot, requestedBin) {
  const expected = readExpectedMilestone(repoRoot);
  if (requestedBin && requestedBin !== 'auto') {
    if (requestedBin === 'flatpak') {
      if (!execText('flatpak', ['info', 'dev.koan.Koan'])) {
        die('Flatpak app dev.koan.Koan is not installed.');
      }
      return {mode: 'flatpak', bin: 'flatpak'};
    }
    const resolved = path.resolve(requestedBin);
    if (!fs.existsSync(resolved)) {
      die(`Browser binary not found: ${resolved}`);
    }
    return {mode: 'chrome', bin: resolved};
  }

  for (const rel of [
    path.join('chromium', 'src', 'out', 'Koan', 'chrome'),
    path.join('chromium', 'src', 'out', 'Release', 'chrome'),
  ]) {
    const candidate = path.join(repoRoot, rel);
    if (fs.existsSync(candidate)) {
      const out = execText(candidate, ['--version']);
      const verMatch = out?.match(/\b(\d+)\.\d+\.\d+\.\d+\b/);
      if (verMatch && (!expected.major || verMatch[1] === expected.major)) {
        return {mode: 'chrome', bin: candidate};
      }
    }
  }

  if (execText('flatpak', ['info', 'dev.koan.Koan'])) {
    return {mode: 'flatpak', bin: 'flatpak'};
  }

  die(
      `No Koan binary matching Chromium ${expected.full} found ` +
      '(neither chromium/src/out/{Koan,Release}/chrome nor Flatpak dev.koan.Koan).');
}

function getFreePort() {
  return new Promise((resolve, reject) => {
    const srv = net.createServer();
    srv.unref();
    srv.on('error', reject);
    srv.listen(0, '127.0.0.1', () => {
      const addr = srv.address();
      const port = typeof addr === 'object' && addr ? addr.port : 0;
      srv.close(() => resolve(port));
    });
  });
}

async function fetchJson(url, timeoutMs = 3000) {
  const res = await fetch(url, {signal: AbortSignal.timeout(timeoutMs)});
  if (!res.ok) {
    throw new Error(`HTTP ${res.status} from ${url}`);
  }
  return res.json();
}

async function connectCdp(wsUrl, timeoutMs = 8000) {
  const ws = new WebSocket(wsUrl);
  let nextId = 0;
  const pending = new Map();

  await new Promise((resolve, reject) => {
    const timer = setTimeout(() => {
      try {
        ws.close();
      } catch {}
      reject(new Error(`Timed out connecting to ${wsUrl}`));
    }, timeoutMs);
    ws.onopen = () => {
      clearTimeout(timer);
      resolve();
    };
    ws.onerror = () => {
      clearTimeout(timer);
      reject(new Error(`WebSocket error on ${wsUrl}`));
    };
  });

  ws.onmessage = event => {
    const msg = JSON.parse(event.data);
    if (msg.id && pending.has(msg.id)) {
      const {resolve, timer} = pending.get(msg.id);
      clearTimeout(timer);
      pending.delete(msg.id);
      resolve(msg);
    }
  };

  ws.onclose = () => {
    for (const {resolve, timer} of pending.values()) {
      clearTimeout(timer);
      resolve({error: {message: 'CDP socket closed'}});
    }
    pending.clear();
  };

  const send = (method, params = {}) => new Promise(resolve => {
    const id = ++nextId;
    const timer = setTimeout(() => {
      pending.delete(id);
      resolve({error: {message: `CDP timeout in ${method}`}});
    }, timeoutMs);
    pending.set(id, {resolve, timer});
    ws.send(JSON.stringify({id, method, params}));
  });

  const evaluate = async expression => {
    const res = await send('Runtime.evaluate', {
      expression,
      awaitPromise: true,
      returnByValue: true,
      userGesture: true,
    });
    if (res.error) {
      throw new Error(res.error.message);
    }
    if (res.result?.exceptionDetails) {
      throw new Error(
          res.result.exceptionDetails.exception?.description ||
          res.result.exceptionDetails.text || 'JS exception');
    }
    return res.result?.result?.value;
  };

  return {
    send,
    evaluate,
    close: () => {
      try {
        ws.close();
      } catch {}
    },
  };
}

function isPidAlive(pid) {
  if (!pid || typeof pid !== 'number') {
    return false;
  }
  try {
    process.kill(pid, 0);
    return true;
  } catch (err) {
    return err?.code === 'EPERM';
  }
}

function readState(stateFile) {
  if (!fs.existsSync(stateFile)) {
    die(`No active verify state at ${stateFile}. Run launch first.`);
  }
  return JSON.parse(fs.readFileSync(stateFile, 'utf8'));
}

function resolveState(repoRoot, flags) {
  if (flags['cdp-port'] !== undefined) {
    const cdpPort = Number(flags['cdp-port']);
    if (!Number.isInteger(cdpPort) || cdpPort <= 0 || cdpPort > 65535) {
      die(`Invalid --cdp-port: ${flags['cdp-port']}`);
    }
    const evidenceDir = typeof flags['evidence-dir'] === 'string' ?
        path.resolve(flags['evidence-dir']) :
        path.join(repoRoot, '.tmp', 'verify-koan', 'remote');
    return {cdpPort, evidenceDir, external: true};
  }
  return readState(defaultStateFile(repoRoot, flags));
}

async function resolveTarget(state, flags) {
  const list = await fetchJson(`http://127.0.0.1:${state.cdpPort}/json/list`);
  const want = typeof flags.target === 'string' ? flags.target : 'shell';
  const urlSub = typeof flags['target-url'] === 'string' ? flags['target-url'] : null;

  let target = null;
  if (urlSub) {
    target = list.find(t => t.url.includes(urlSub));
  } else if (want === 'shell') {
    target = list.find(t => t.type === 'browser_ui');
  } else if (want === 'settings') {
    target = list.find(t => t.type === 'page' && t.url.startsWith('chrome://settings'));
  } else if (want === 'page') {
    const candidates = list.filter(
        t => t.type === 'page' && !t.url.startsWith('chrome://settings'));
    if (candidates.length > 1) {
      for (const cand of candidates) {
        if (!cand.webSocketDebuggerUrl) {
          continue;
        }
        try {
          const c = await connectCdp(cand.webSocketDebuggerUrl, 2000);
          try {
            if (await c.evaluate('document.visibilityState === "visible"')) {
              target = cand;
              break;
            }
          } finally {
            c.close();
          }
        } catch {}
      }
    }
    if (!target) {
      target = candidates[0] || list.find(t => t.type === 'page');
    }
  } else {
    target = list.find(t => t.id === want || t.type === want);
  }

  if (!target?.webSocketDebuggerUrl) {
    die(`No matching CDP target for '${urlSub || want}'. Available: ${
        list.map(t => `${t.type}:${t.url}`).join(', ')}`);
  }
  return {target, list};
}

async function terminateProcessGroup(pid, cdpPort) {
  if (cdpPort) {
    try {
      const ver = await fetchJson(`http://127.0.0.1:${cdpPort}/json/version`, 1500);
      if (ver.webSocketDebuggerUrl) {
        const browserCdp = await connectCdp(ver.webSocketDebuggerUrl, 2000);
        await browserCdp.send('Browser.close');
        browserCdp.close();
      }
    } catch {
      // Browser may already be closing or unreachable.
    }
  }

  const deadline = Date.now() + 3000;
  while (isPidAlive(pid) && Date.now() < deadline) {
    await sleep(100);
  }

  if (isPidAlive(pid)) {
    try {
      process.kill(-pid, 'SIGTERM');
    } catch {
      try {
        process.kill(pid, 'SIGTERM');
      } catch {}
    }
    const termDeadline = Date.now() + 2000;
    while (isPidAlive(pid) && Date.now() < termDeadline) {
      await sleep(100);
    }
  }

  if (isPidAlive(pid)) {
    try {
      process.kill(-pid, 'SIGKILL');
    } catch {
      try {
        process.kill(pid, 'SIGKILL');
      } catch {}
    }
  }
}

function removeRunDirSafe(runDir) {
  if (runDir && fs.existsSync(runDir)) {
    fs.rmSync(runDir, {recursive: true, force: true});
  }
}

async function cmdLaunch(repoRoot, flags) {
  const stateFile = defaultStateFile(repoRoot, flags);
  if (fs.existsSync(stateFile)) {
    const existing = JSON.parse(fs.readFileSync(stateFile, 'utf8'));
    if (isPidAlive(existing.pid)) {
      die(
          `Existing verification instance is still running (runId=${existing.runId}, ` +
          `pid=${existing.pid}). Run cleanup or pass --state.`);
    }
    removeRunDirSafe(existing.runDir);
    fs.rmSync(stateFile, {force: true});
  }

  const resolvedBin = resolveBinary(
      repoRoot, typeof flags.bin === 'string' ? flags.bin : 'auto');
  const shellSource =
      typeof flags['shell-source'] === 'string' ?
          path.resolve(flags['shell-source']) :
          null;
  if (shellSource && !fs.existsSync(path.join(shellSource, 'app.js'))) {
    die(`Shell folder has no app.js: ${shellSource} (build shell/ first).`);
  }

  const width = Number(flags.width || 1280);
  const height = Number(flags.height || 800);
  const screenWidth = Number(flags['screen-width'] || width);
  const screenHeight = Number(flags['screen-height'] || height);
  const url = typeof flags.url === 'string' ?
      flags.url :
      'data:text/html,%3Ctitle%3EKoan%20Verify%3C/title%3E%3Ch1%3EKoan%3C/h1%3E';

  const runId = `${Date.now()}-${process.pid}`;
  const runDir = path.join(repoRoot, '.test-profiles', `verify-${runId}`);
  const profileDir = path.join(runDir, 'profile');
  const logFile = path.join(runDir, 'stderr.log');
  const evidenceDir = typeof flags['evidence-dir'] === 'string' ?
      path.resolve(flags['evidence-dir']) :
      path.join(repoRoot, '.tmp', 'verify-koan', runId);

  fs.mkdirSync(profileDir, {recursive: true});
  fs.mkdirSync(evidenceDir, {recursive: true});
  fs.mkdirSync(path.dirname(stateFile), {recursive: true});

  const cdpPort = await getFreePort();
  const chromeFlags = [
    `--user-data-dir=${profileDir}`,
    `--remote-debugging-port=${cdpPort}`,
    '--remote-allow-origins=*',
    '--ozone-platform=headless',
    '--in-process-gpu',
    '--disable-gpu',
    '--no-first-run',
    '--no-default-browser-check',
    '--disable-component-update',
    '--password-store=basic',
    `--window-size=${width},${height}`,
    `--ozone-override-screen-size=${screenWidth},${screenHeight}`,
    '--disable-features=KoanUBlockStartupHold',
  ];
  if (shellSource) {
    chromeFlags.push(`--koan-shell-source=${shellSource}`);
  }
  chromeFlags.push(url);

  let cmd;
  let cmdArgs;
  if (resolvedBin.mode === 'flatpak') {
    cmd = 'flatpak';
    cmdArgs = ['run', `--filesystem=${runDir}:rw`];
    if (shellSource) {
      cmdArgs.push(`--filesystem=${shellSource}:ro`);
    }
    cmdArgs.push('dev.koan.Koan', ...chromeFlags);
  } else {
    cmd = resolvedBin.bin;
    cmdArgs = chromeFlags;
  }

  const logFd = fs.openSync(logFile, 'w');
  let exitedCode = null;
  const child = spawn(cmd, cmdArgs, {
    detached: true,
    stdio: ['ignore', logFd, logFd],
  });
  fs.closeSync(logFd);
  child.on('exit', code => {
    exitedCode = code ?? 1;
  });

  const deadline = Date.now() + 25000;
  let browserVersion = null;
  let ready = false;
  let lastError = 'Browser did not expose browser_ui target before timeout';

  while (Date.now() < deadline) {
    if (exitedCode !== null) {
      lastError = `Koan exited early with code ${exitedCode}`;
      break;
    }
    try {
      const ver = await fetchJson(`http://127.0.0.1:${cdpPort}/json/version`, 1500);
      browserVersion = ver.Browser || null;
      const list = await fetchJson(`http://127.0.0.1:${cdpPort}/json/list`, 1500);
      const shell = list.find(t => t.type === 'browser_ui');
      if (shell?.webSocketDebuggerUrl) {
        const cdp = await connectCdp(shell.webSocketDebuggerUrl, 3000);
        try {
          const ok = await cdp.evaluate(`(() => {
            const app = document.querySelector('webui-browser-app');
            const sb = app?.shadowRoot?.getElementById('sidebar');
            return Boolean(sb && sb.getBoundingClientRect().width > 0);
          })()`);
          if (ok) {
            ready = true;
            break;
          }
        } finally {
          cdp.close();
        }
      }
    } catch (err) {
      lastError = err.message;
    }
    await sleep(200);
  }

  const stderrText = fs.existsSync(logFile) ? fs.readFileSync(logFile, 'utf8') : '';
  const shellRefused = /--koan-shell-source=.*refused/i.test(stderrText);
  if (!ready || (shellSource && shellRefused)) {
    await terminateProcessGroup(child.pid, cdpPort);
    const reason = shellRefused ?
        '--koan-shell-source was refused (check logFile below)' :
        lastError;
    const excerpt = stderrText.trim().split('\n').slice(-15).join('\n');
    removeRunDirSafe(runDir);
    die(`Launch failed: ${reason}\n${excerpt}`);
  }

  child.unref();
  const state = {
    runId,
    pid: child.pid,
    mode: resolvedBin.mode,
    bin: resolvedBin.bin,
    cdpPort,
    runDir,
    profileDir,
    logFile,
    evidenceDir,
    shellSource,
    browserVersion,
    startedAt: new Date().toISOString(),
  };
  fs.writeFileSync(stateFile, JSON.stringify(state, null, 2) + '\n');
  process.stdout.write(JSON.stringify(state, null, 2) + '\n');
}

async function cmdDoctor(repoRoot, flags) {
  const state = resolveState(repoRoot, flags);
  const external = Boolean(state.external);
  const pidAlive = external ? null : isPidAlive(state.pid);
  const stderrText = !external && state.logFile && fs.existsSync(state.logFile) ?
      fs.readFileSync(state.logFile, 'utf8') :
      '';
  const shellSourceRefused =
      external ? false : /--koan-shell-source=.*refused/i.test(stderrText);

  let version = null;
  let targets = [];
  let hasSidebar = false;
  let error = null;

  try {
    const ver = await fetchJson(`http://127.0.0.1:${state.cdpPort}/json/version`, 2000);
    version = ver.Browser || null;
    const list = await fetchJson(`http://127.0.0.1:${state.cdpPort}/json/list`, 2000);
    targets = list.map(t => ({id: t.id, type: t.type, url: t.url}));
    const shell = list.find(t => t.type === 'browser_ui');
    if (shell?.webSocketDebuggerUrl) {
      const cdp = await connectCdp(shell.webSocketDebuggerUrl, 3000);
      try {
        hasSidebar = Boolean(await cdp.evaluate(
            `Boolean(document.querySelector('webui-browser-app')?.shadowRoot?.getElementById('sidebar'))`));
      } finally {
        cdp.close();
      }
    }
  } catch (err) {
    error = err.message;
  }

  const ok = Boolean(
      (external || pidAlive) && version && hasSidebar && !error &&
      (!state.shellSource || !shellSourceRefused));
  const report = {
    ok,
    runId: state.runId || null,
    mode: external ? 'cdp-port' : state.mode,
    pidAlive,
    browserVersion: version,
    cdpPort: state.cdpPort,
    profileDir: state.profileDir || null,
    shellSource: state.shellSource || null,
    shellSourceRefused,
    hasSidebar,
    targets,
    error,
  };
  process.stdout.write(JSON.stringify(report, null, 2) + '\n');
  if (!ok) {
    process.exit(1);
  }
}

async function withTargetCdp(repoRoot, flags, fn) {
  const state = resolveState(repoRoot, flags);
  const {target} = await resolveTarget(state, flags);
  const cdp = await connectCdp(target.webSocketDebuggerUrl);
  try {
    return await fn(cdp, state, target);
  } finally {
    cdp.close();
  }
}

async function locateElementBox(cdp, flags, {requirePointerEvents = false} = {}) {
  const query = {
    label: typeof flags.label === 'string' ? flags.label : null,
    role: typeof flags.role === 'string' ? flags.role : null,
    id: typeof flags.id === 'string' ? flags.id : null,
    selector: typeof flags.selector === 'string' ? flags.selector : null,
  };
  if (!query.label && !query.role && !query.id && !query.selector) {
    die('Specify one of --label, --id, or --selector.');
  }

  const box = await cdp.evaluate(`(() => {
    const q = ${JSON.stringify({
      ...query,
      allowOffscreen: Boolean(flags['allow-offscreen']),
      requirePointerEvents,
    })};
    const matches = [];
    const seen = new Set();

    function accessibleName(el) {
      const aria = el.getAttribute('aria-label');
      if (aria) return aria.trim();
      const labelledBy = el.getAttribute('aria-labelledby');
      if (labelledBy) {
        const root = el.getRootNode();
        const parts = labelledBy.split(/\\s+/)
            .map(id => root.getElementById?.(id)?.textContent?.trim() || '')
            .filter(Boolean);
        if (parts.length) return parts.join(' ');
      }
      const placeholder = el.getAttribute('placeholder') || el.getAttribute('placeholder-text');
      if (placeholder) return placeholder.trim();
      const title = el.getAttribute('title');
      if (title && (el.tagName === 'BUTTON' || el.tagName === 'CR-BUTTON' || el.tagName === 'CR-ICON-BUTTON')) {
        return title.trim();
      }
      return (el.innerText || el.textContent || '').trim();
    }

    function implicitRole(el) {
      const explicit = el.getAttribute('role');
      if (explicit) return explicit;
      const tag = el.tagName;
      if (tag === 'BUTTON' || tag === 'CR-BUTTON' || tag === 'CR-ICON-BUTTON') return 'button';
      if (tag === 'A' && el.hasAttribute('href')) return 'link';
      if (tag === 'INPUT') {
        const t = (el.getAttribute('type') || 'text').toLowerCase();
        if (t === 'search') return 'searchbox';
        if (t === 'checkbox') return 'checkbox';
        return 'textbox';
      }
      if (tag === 'SELECT') return 'combobox';
      return '';
    }

    function walk(root) {
      const children = root.querySelectorAll ? root.querySelectorAll('*') : [];
      for (const el of children) {
        if (seen.has(el)) continue;
        seen.add(el);
        const hiddenOrInert = el.closest('[hidden], [inert]');
        if (!hiddenOrInert) {
          let ok = true;
          if (q.id && el.id !== q.id) ok = false;
          if (q.selector && !el.matches(q.selector)) ok = false;
          if (q.role && implicitRole(el) !== q.role) ok = false;
          if (q.label && accessibleName(el) !== q.label) ok = false;
          if (ok) {
            const style = getComputedStyle(el);
            const rect = el.getBoundingClientRect();
            const inViewport = rect.right > 0 && rect.bottom > 0 &&
                rect.left < window.innerWidth && rect.top < window.innerHeight;
            if (style.display !== 'none' && style.visibility !== 'hidden' &&
                (!q.requirePointerEvents || style.pointerEvents !== 'none') &&
                rect.width > 0 && rect.height > 0 &&
                (q.allowOffscreen || inViewport)) {
              matches.push({
                tag: el.tagName.toLowerCase(),
                id: el.id || '',
                role: implicitRole(el),
                label: accessibleName(el),
                left: rect.left,
                top: rect.top,
                width: rect.width,
                height: rect.height,
                cx: Math.floor(rect.left + rect.width / 2),
                cy: Math.floor(rect.top + rect.height / 2),
              });
            }
          }
        }
        if (el.shadowRoot) walk(el.shadowRoot);
      }
    }
    walk(document);
    return matches[0] || null;
  })()`);

  if (!box) {
    die(`No visible element matched ${JSON.stringify(query)}.`);
  }
  return box;
}

async function cmdAria(repoRoot, flags) {
  await withTargetCdp(repoRoot, flags, async cdp => {
    await cdp.send('Accessibility.enable');
    const res = await cdp.send('Accessibility.getFullAXTree');
    if (res.error) {
      die(`Accessibility.getFullAXTree failed: ${res.error.message}`);
    }
    const nodes = res.result?.nodes || [];
    const byId = new Map(nodes.map(n => [n.nodeId, n]));
    const lines = [];

    function visit(nodeId, depth) {
      const node = byId.get(nodeId);
      if (!node) return;
      const role = node.role?.value || 'unknown';
      const name = node.name?.value;
      const value = node.value?.value;
      const props = [];
      for (const p of node.properties || []) {
        if (p.value?.value === true) {
          props.push(p.name);
        } else if (['valuenow', 'valuemin', 'valuemax', 'pressed', 'selected', 'expanded']
            .includes(p.name) && p.value?.value !== undefined) {
          props.push(`${p.name}=${p.value.value}`);
        }
      }
      const skip = node.ignored || role === 'StaticText' || role === 'InlineTextBox' ||
          role === 'generic' && !name && props.length === 0;
      if (!skip) {
        const indent = '  '.repeat(depth);
        const namePart = name ? ` ${JSON.stringify(name)}` : '';
        const valPart = value !== undefined && value !== '' ? ` val=${JSON.stringify(value)}` : '';
        const propPart = props.length ? ` [${props.join(', ')}]` : '';
        lines.push(`${indent}${role}${namePart}${valPart}${propPart}`);
      }
      const nextDepth = skip ? depth : depth + 1;
      for (const childId of node.childIds || []) {
        visit(childId, nextDepth);
      }
    }

    if (nodes.length > 0) {
      visit(nodes[0].nodeId, 0);
    }
    const text = lines.join('\n') + '\n';
    if (typeof flags.out === 'string') {
      const outPath = path.resolve(flags.out);
      fs.mkdirSync(path.dirname(outPath), {recursive: true});
      fs.writeFileSync(outPath, text);
    }
    process.stdout.write(text);
  });
}

async function cmdClick(repoRoot, flags, doubleClick = false) {
  const button = typeof flags.button === 'string' ? flags.button : 'left';
  const buttonsMask = {left: 1, right: 2, middle: 4}[button];
  if (!buttonsMask) {
    die(`Invalid --button '${button}'. Expected left, middle, or right.`);
  }
  await withTargetCdp(repoRoot, flags, async cdp => {
    const box = await locateElementBox(cdp, flags, {requirePointerEvents: true});
    await cdp.send('Input.dispatchMouseEvent', {type: 'mouseMoved', x: box.cx, y: box.cy});
    await cdp.send('Input.dispatchMouseEvent', {
      type: 'mousePressed',
      x: box.cx,
      y: box.cy,
      button,
      buttons: buttonsMask,
      clickCount: 1,
    });
    await cdp.send('Input.dispatchMouseEvent', {
      type: 'mouseReleased',
      x: box.cx,
      y: box.cy,
      button,
      buttons: 0,
      clickCount: 1,
    });
    if (doubleClick) {
      await cdp.send('Input.dispatchMouseEvent', {
        type: 'mousePressed',
        x: box.cx,
        y: box.cy,
        button,
        buttons: buttonsMask,
        clickCount: 2,
      });
      await cdp.send('Input.dispatchMouseEvent', {
        type: 'mouseReleased',
        x: box.cx,
        y: box.cy,
        button,
        buttons: 0,
        clickCount: 2,
      });
    }
    await sleep(80);
    process.stdout.write(JSON.stringify({clicked: box, button, doubleClick}) + '\n');
  });
}

async function cmdDrag(repoRoot, flags) {
  const dx = Number(flags.dx ?? 0);
  const dy = Number(flags.dy ?? 0);
  const steps = Math.max(1, Number(flags.steps ?? 8));
  await withTargetCdp(repoRoot, flags, async cdp => {
    const box = await locateElementBox(cdp, flags, {requirePointerEvents: true});
    await cdp.send('Input.dispatchMouseEvent', {type: 'mouseMoved', x: box.cx, y: box.cy});
    await cdp.send('Input.dispatchMouseEvent', {
      type: 'mousePressed',
      x: box.cx,
      y: box.cy,
      button: 'left',
      buttons: 1,
      clickCount: 1,
    });
    for (let i = 1; i <= steps; i++) {
      const x = Math.round(box.cx + (dx * i) / steps);
      const y = Math.round(box.cy + (dy * i) / steps);
      await cdp.send('Input.dispatchMouseEvent', {
        type: 'mouseMoved',
        x,
        y,
        button: 'left',
        buttons: 1,
      });
      await sleep(16);
    }
    await cdp.send('Input.dispatchMouseEvent', {
      type: 'mouseReleased',
      x: Math.round(box.cx + dx),
      y: Math.round(box.cy + dy),
      button: 'left',
      buttons: 0,
      clickCount: 1,
    });
    await sleep(100);
    process.stdout.write(JSON.stringify({
      dragged: box,
      from: {x: box.cx, y: box.cy},
      to: {x: Math.round(box.cx + dx), y: Math.round(box.cy + dy)},
    }) + '\n');
  });
}

async function cmdMove(repoRoot, flags) {
  if (flags.x === undefined || flags.y === undefined) {
    die('move requires --x <px> and --y <px>.');
  }
  const x = Math.round(Number(flags.x));
  const y = Math.round(Number(flags.y));
  await withTargetCdp(repoRoot, flags, async cdp => {
    await cdp.send('Input.dispatchMouseEvent', {type: 'mouseMoved', x, y});
    await sleep(80);
    process.stdout.write(JSON.stringify({movedTo: {x, y}}) + '\n');
  });
}

async function cmdFocus(repoRoot, flags) {
  const query = {
    label: typeof flags.label === 'string' ? flags.label : null,
    role: typeof flags.role === 'string' ? flags.role : null,
    id: typeof flags.id === 'string' ? flags.id : null,
    selector: typeof flags.selector === 'string' ? flags.selector : null,
  };
  await withTargetCdp(repoRoot, flags, async cdp => {
    const box = await locateElementBox(cdp, flags);
    const focused = await cdp.evaluate(`(() => {
      const q = ${JSON.stringify(query)};
      function find(root) {
        for (const el of root.querySelectorAll('*')) {
          let ok = true;
          if (q.id && el.id !== q.id) ok = false;
          if (q.selector && !el.matches(q.selector)) ok = false;
          if (q.label && (el.getAttribute('aria-label') || '').trim() !== q.label) ok = false;
          if (ok && !el.closest('[hidden], [inert]')) return el;
          if (el.shadowRoot) {
            const inner = find(el.shadowRoot);
            if (inner) return inner;
          }
        }
        return null;
      }
      const el = find(document);
      if (!el) return false;
      el.focus();
      let active = document.activeElement;
      while (active && active.shadowRoot?.activeElement) {
        active = active.shadowRoot.activeElement;
      }
      return active === el;
    })()`);
    process.stdout.write(JSON.stringify({focused, element: box}) + '\n');
    if (!focused) {
      process.exit(1);
    }
  });
}

// Windows VK -> macOS virtual key code (HIToolbox/Events.h) so CDP shortcuts
// reach Chromium's accelerator table through NSEvent synthesis on macOS.
const MAC_VK = {
  8: 51, 9: 48, 13: 36, 27: 53, 32: 49, 33: 116, 34: 121, 35: 119, 36: 115,
  37: 123, 38: 126, 39: 124, 40: 125, 46: 117,
};
'asdfhgzxcv_bqweryt'.split('').forEach((ch, i) => {
  if (ch !== '_') {
    MAC_VK[ch.toUpperCase().charCodeAt(0)] = i;
  }
});
Object.assign(MAC_VK, {79: 31, 85: 32, 73: 34, 80: 35, 76: 37, 74: 38, 75: 40, 78: 45, 77: 46});
[29, 18, 19, 20, 21, 23, 22, 26, 28, 25].forEach((mac, n) => {
  MAC_VK[48 + n] = mac;
});
const MAC_TEXT = {8: '\x7f', 9: '\t', 13: '\r', 27: '\x1b', 32: ' '};

function macKeyText(spec, modifiers) {
  if (/^Key/.test(spec.code)) {
    const unmodified = spec.code.slice(3).toLowerCase();
    return {
      text: modifiers & 8 ? unmodified.toUpperCase() : unmodified,
      unmodifiedText: unmodified,
    };
  }
  if (/^Digit/.test(spec.code)) {
    const unmodified = spec.code.slice(5);
    return {text: unmodified, unmodifiedText: unmodified};
  }
  const ch = MAC_TEXT[spec.windowsVirtualKeyCode];
  return ch !== undefined ? {text: ch, unmodifiedText: ch} : null;
}

async function detectMacTarget(cdpPort) {
  try {
    const ver = await fetchJson(`http://127.0.0.1:${cdpPort}/json/version`, 1500);
    const ua = ver['User-Agent'] || '';
    if (ua) {
      return /Macintosh|Mac OS X/i.test(ua);
    }
  } catch {
    // Fall back to local host platform if /json/version is unreachable.
  }
  return process.platform === 'darwin';
}

function keySpec(keyName) {
  const special = {
    ArrowLeft: {key: 'ArrowLeft', code: 'ArrowLeft', windowsVirtualKeyCode: 37},
    ArrowUp: {key: 'ArrowUp', code: 'ArrowUp', windowsVirtualKeyCode: 38},
    ArrowRight: {key: 'ArrowRight', code: 'ArrowRight', windowsVirtualKeyCode: 39},
    ArrowDown: {key: 'ArrowDown', code: 'ArrowDown', windowsVirtualKeyCode: 40},
    Home: {key: 'Home', code: 'Home', windowsVirtualKeyCode: 36},
    End: {key: 'End', code: 'End', windowsVirtualKeyCode: 35},
    Enter: {key: 'Enter', code: 'Enter', windowsVirtualKeyCode: 13, text: '\r'},
    Escape: {key: 'Escape', code: 'Escape', windowsVirtualKeyCode: 27},
    Tab: {key: 'Tab', code: 'Tab', windowsVirtualKeyCode: 9},
    Backspace: {key: 'Backspace', code: 'Backspace', windowsVirtualKeyCode: 8},
    Delete: {key: 'Delete', code: 'Delete', windowsVirtualKeyCode: 46},
    Space: {key: ' ', code: 'Space', windowsVirtualKeyCode: 32, text: ' '},
  };
  if (special[keyName]) {
    return special[keyName];
  }
  if (/^[a-zA-Z]$/.test(keyName)) {
    const upper = keyName.toUpperCase();
    return {
      key: keyName,
      code: `Key${upper}`,
      windowsVirtualKeyCode: upper.charCodeAt(0),
      text: keyName,
    };
  }
  if (/^[0-9]$/.test(keyName)) {
    return {
      key: keyName,
      code: `Digit${keyName}`,
      windowsVirtualKeyCode: keyName.charCodeAt(0),
      text: keyName,
    };
  }
  return {key: keyName, code: keyName, windowsVirtualKeyCode: keyName.charCodeAt(0)};
}

async function cmdKey(repoRoot, flags) {
  const keyName = typeof flags.key === 'string' ? flags.key : null;
  if (!keyName) {
    die('key requires --key <KeyName>.');
  }
  let modifiers = 0;
  if (typeof flags.modifiers === 'string') {
    for (const part of flags.modifiers.split(',').map(s => s.trim().toLowerCase())) {
      if (part === 'alt') modifiers |= 1;
      else if (part === 'ctrl' || part === 'control') modifiers |= 2;
      else if (part === 'meta' || part === 'cmd') modifiers |= 4;
      else if (part === 'shift') modifiers |= 8;
      else if (part) die(`Unknown modifier: ${part}`);
    }
  }
  const spec = keySpec(keyName);
  const useRaw = Boolean(modifiers) || !spec.text;
  await withTargetCdp(repoRoot, flags, async (cdp, state) => {
    const isMacTarget = await detectMacTarget(state.cdpPort);
    const nativeVirtualKeyCode = isMacTarget ?
        (MAC_VK[spec.windowsVirtualKeyCode] ?? spec.windowsVirtualKeyCode) :
        spec.windowsVirtualKeyCode;
    const textFields = isMacTarget ?
        (macKeyText(spec, modifiers) ?? {}) :
        (useRaw ? {} : {text: spec.text, unmodifiedText: spec.text});
    await cdp.send('Input.dispatchKeyEvent', {
      type: useRaw ? 'rawKeyDown' : 'keyDown',
      key: spec.key,
      code: spec.code,
      windowsVirtualKeyCode: spec.windowsVirtualKeyCode,
      nativeVirtualKeyCode,
      modifiers,
      ...textFields,
    });
    await cdp.send('Input.dispatchKeyEvent', {
      type: 'keyUp',
      key: spec.key,
      code: spec.code,
      windowsVirtualKeyCode: spec.windowsVirtualKeyCode,
      nativeVirtualKeyCode,
      modifiers,
      ...(isMacTarget ? textFields : {}),
    });
    await sleep(80);
    process.stdout.write(JSON.stringify({
      key: keyName,
      modifiers,
      nativeVirtualKeyCode,
      isMacTarget,
    }) + '\n');
  });
}

async function cmdType(repoRoot, flags) {
  const text = typeof flags.text === 'string' ? flags.text : null;
  if (text === null) {
    die('type requires --text <string>.');
  }
  await withTargetCdp(repoRoot, flags, async cdp => {
    await cdp.send('Input.insertText', {text});
    await sleep(80);
    process.stdout.write(JSON.stringify({typedLength: text.length}) + '\n');
  });
}

async function cmdOpen(repoRoot, flags) {
  const url = typeof flags.url === 'string' ? flags.url : null;
  if (!url) {
    die('open requires --url <url>.');
  }
  await withTargetCdp(repoRoot, flags, async cdp => {
    const res = await cdp.send('Target.createTarget', {url});
    if (res.error) {
      die(`Target.createTarget failed: ${res.error.message}`);
    }
    await sleep(400);
    process.stdout.write(JSON.stringify(res.result) + '\n');
  });
}

async function cmdScreenshot(repoRoot, flags) {
  const state = resolveState(repoRoot, flags);
  const outPath = typeof flags.out === 'string' ?
      path.resolve(flags.out) :
      path.join(state.evidenceDir, `shot-${Date.now()}.png`);
  await withTargetCdp(repoRoot, flags, async cdp => {
    const res = await cdp.send('Page.captureScreenshot', {format: 'png'});
    if (res.error || !res.result?.data) {
      die(`Page.captureScreenshot failed: ${res.error?.message || 'empty result'}`);
    }
    const buf = Buffer.from(res.result.data, 'base64');
    fs.mkdirSync(path.dirname(outPath), {recursive: true});
    fs.writeFileSync(outPath, buf);
    process.stdout.write(JSON.stringify({path: outPath, bytes: buf.length}) + '\n');
  });
}

async function cmdWindowState(repoRoot, flags) {
  const state = resolveState(repoRoot, flags);
  const ver = await fetchJson(`http://127.0.0.1:${state.cdpPort}/json/version`, 3000);
  if (!ver.webSocketDebuggerUrl) {
    die('Browser DevTools endpoint did not return webSocketDebuggerUrl.');
  }
  const list = await fetchJson(`http://127.0.0.1:${state.cdpPort}/json/list`, 3000);
  const target =
      list.find(t => t.type === 'page') ||
      list.find(t => t.type === 'browser_ui') ||
      list[0];
  if (!target?.id) {
    die('No target available to query window bounds.');
  }
  const cdp = await connectCdp(ver.webSocketDebuggerUrl, 5000);
  try {
    const winRes = await cdp.send('Browser.getWindowForTarget', {targetId: target.id});
    if (winRes.error || !winRes.result?.windowId) {
      die(`Browser.getWindowForTarget failed: ${winRes.error?.message || 'no windowId'}`);
    }
    const {windowId} = winRes.result;
    if (typeof flags.set === 'string') {
      const allowed = ['normal', 'maximized', 'minimized', 'fullscreen'];
      if (!allowed.includes(flags.set)) {
        die(`Invalid --set '${flags.set}'. Expected one of: ${allowed.join(', ')}`);
      }
      const setRes = await cdp.send(
          'Browser.setWindowBounds', {windowId, bounds: {windowState: flags.set}});
      if (setRes.error) {
        die(`Browser.setWindowBounds failed: ${setRes.error.message}`);
      }
      await sleep(Number(flags.wait ?? 500));
    }
    const boundsRes = await cdp.send('Browser.getWindowBounds', {windowId});
    if (boundsRes.error) {
      die(`Browser.getWindowBounds failed: ${boundsRes.error.message}`);
    }
    process.stdout.write(JSON.stringify({
      windowId,
      bounds: boundsRes.result?.bounds || null,
    }, null, 2) + '\n');
  } finally {
    cdp.close();
  }
}

async function cmdWait(flags) {
  const raw = flags.ms ?? 250;
  const ms = Number(raw);
  if (!Number.isFinite(ms) || ms < 0 || ms > 30000) {
    die(`Invalid --ms '${raw}'. Expected 0..30000.`);
  }
  await sleep(ms);
  process.stdout.write(JSON.stringify({waitedMs: ms}) + '\n');
}

async function cmdEval(repoRoot, flags, positionals) {
  const expr = positionals.join(' ');
  if (!expr) {
    die('eval requires a JavaScript expression.');
  }
  await withTargetCdp(repoRoot, flags, async cdp => {
    const value = await cdp.evaluate(expr);
    process.stdout.write(JSON.stringify(value, null, 2) + '\n');
  });
}

async function cmdCleanup(repoRoot, flags) {
  const stateFile = defaultStateFile(repoRoot, flags);
  if (!fs.existsSync(stateFile)) {
    process.stdout.write(JSON.stringify({cleaned: false, reason: 'no state file'}) + '\n');
    return;
  }
  const state = JSON.parse(fs.readFileSync(stateFile, 'utf8'));
  await terminateProcessGroup(state.pid, state.cdpPort);
  removeRunDirSafe(state.runDir);
  fs.rmSync(stateFile, {force: true});
  process.stdout.write(JSON.stringify({
    cleaned: true,
    runId: state.runId,
    pidAlive: isPidAlive(state.pid),
    runDirRemoved: !fs.existsSync(state.runDir),
    evidenceDir: state.evidenceDir,
  }, null, 2) + '\n');
}

const LEADING_VALUE_FLAGS = new Set(['cdp-port', 'state', 'evidence-dir', 'target', 'target-url']);

function splitSubcommandAndArgs(argv) {
  const leading = {};
  let i = 0;
  while (i < argv.length && argv[i].startsWith('--') && argv[i] !== '--') {
    const arg = argv[i];
    const eq = arg.indexOf('=');
    if (eq !== -1) {
      const k = arg.slice(2, eq);
      if (!LEADING_VALUE_FLAGS.has(k)) {
        break;
      }
      leading[k] = arg.slice(eq + 1);
      i++;
      continue;
    }
    const k = arg.slice(2);
    if (!LEADING_VALUE_FLAGS.has(k)) {
      break;
    }
    if (argv[i + 1] !== undefined && !argv[i + 1].startsWith('--')) {
      leading[k] = argv[i + 1];
      i += 2;
    } else {
      leading[k] = true;
      i++;
    }
  }
  const subcommand = argv[i];
  const rest = argv.slice(i + 1);
  const {flags, positionals} = parseFlags(rest);
  return {subcommand, flags: {...leading, ...flags}, positionals};
}

const repoRoot = findRepoRoot();
const {subcommand, flags, positionals} = splitSubcommandAndArgs(process.argv.slice(2));

switch (subcommand) {
  case 'launch':
    await cmdLaunch(repoRoot, flags);
    break;
  case 'doctor':
    await cmdDoctor(repoRoot, flags);
    break;
  case 'open':
    await cmdOpen(repoRoot, flags);
    break;
  case 'aria':
    await cmdAria(repoRoot, flags);
    break;
  case 'click':
    await cmdClick(repoRoot, flags, false);
    break;
  case 'dblclick':
    await cmdClick(repoRoot, flags, true);
    break;
  case 'drag':
    await cmdDrag(repoRoot, flags);
    break;
  case 'move':
    await cmdMove(repoRoot, flags);
    break;
  case 'focus':
    await cmdFocus(repoRoot, flags);
    break;
  case 'key':
    await cmdKey(repoRoot, flags);
    break;
  case 'type':
    await cmdType(repoRoot, flags);
    break;
  case 'screenshot':
    await cmdScreenshot(repoRoot, flags);
    break;
  case 'window-state':
    await cmdWindowState(repoRoot, flags);
    break;
  case 'wait':
    await cmdWait(flags);
    break;
  case 'eval':
    await cmdEval(repoRoot, flags, positionals);
    break;
  case 'cleanup':
    await cmdCleanup(repoRoot, flags);
    break;
  default:
    die(
        'Usage: control-koan.mjs <launch|doctor|open|aria|click|dblclick|drag|move|focus|key|type|screenshot|window-state|wait|eval|cleanup> [flags]',
        2);
}
