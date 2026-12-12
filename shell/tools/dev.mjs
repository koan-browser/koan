// Builds the shell into out/ the way Chromium's build_webui() lays it out
// (one .js module per .ts file, one .css.js per .css file), so a Koan
// started with --koan-shell-source=<abs path to out> serves it instead of
// its own copy. --watch rebuilds a file when it changes; reload the shell to
// see it (Ctrl+R in its DevTools, or CDP Page.reload on the browser_ui
// target).
//
// out/ is never removed while it is rebuilt, so a Koan running from it never
// finds it missing: every file is written to a temporary name and renamed into
// place, and after a full build the files no source produced any more are
// deleted. Modes are 0755 for folders and 0644 for files whatever the umask:
// --koan-shell-source refuses a folder or file writable by its group or by
// other users.
import {execFileSync} from 'node:child_process';
import {chmodSync, existsSync, lstatSync, mkdirSync, readFileSync, readdirSync, renameSync, rmSync, rmdirSync, statSync, watch, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {dirname, join, relative} from 'node:path';
import {fileURLToPath} from 'node:url';
import {transformSync} from 'esbuild';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const src = join(root, 'src');
const out = join(root, 'out');
const wrapper = join(root, 'tools', 'css_to_wrapper.py');

// Every file a full build wrote, to delete what it no longer produces.
const written = new Set();

function makeDirs(dir) {
  if (existsSync(dir)) return;
  makeDirs(dirname(dir));
  mkdirSync(dir);
  chmodSync(dir, 0o755);
}

function write(file, code) {
  makeDirs(dirname(file));
  const tmp = `${file}.${process.pid}.tmp`;
  writeFileSync(tmp, code);
  chmodSync(tmp, 0o644);
  renameSync(tmp, file);
  written.add(file);
}

// Deletes what isn't in `written` under `dir`; true if `dir` is left empty.
// Uses lstatSync so symlinks (including dangling ones) are unlinked directly
// and never followed out of out/.
function prune(dir) {
  let empty = true;
  for (const name of readdirSync(dir)) {
    const path = join(dir, name);
    if (lstatSync(path).isDirectory()) {
      if (prune(path)) {
        rmdirSync(path);
      } else {
        chmodSync(path, 0o755);  // One an older build made under umask 002.
        empty = false;
      }
    } else if (!written.has(path)) {
      rmSync(path);
    } else {
      empty = false;
    }
  }
  return empty;
}

// Chromium's grit preprocessing (preprocess_if_expr.py), for the conditions
// the shell uses: <if expr="..."> ... </if> in templates and the same inside
// // comments in TS. KOAN_SHELL_PLATFORM picks the platform (default linux).
const platform = process.env.KOAN_SHELL_PLATFORM || 'linux';
const defines = {is_macosx: platform === 'mac', is_linux: platform === 'linux',
                 is_win: false, is_chromeos: false, is_android: false, is_ios: false};
function evalIf(expr) {
  const js = expr.replace(/\bnot\b/g, '!').replace(/\band\b/g, '&&').replace(/\bor\b/g, '||')
      .replace(/[a-z_]+/g, name => {
        if (!(name in defines)) throw new Error(`unknown <if> condition: ${name}`);
        return String(defines[name]);
      });
  return Function(`return (${js});`)();
}
function preprocessIf(code) {
  const open = /^[ \t]*(?:\/\/ ?)?<if expr="([^"]+)">[ \t]*\n/m;
  let m;
  while ((m = open.exec(code))) {
    const start = m.index;
    const close = /^[ \t]*(?:\/\/ ?)?<\/if>[ \t]*\n/m;
    close.lastIndex = 0;
    const rest = code.slice(start + m[0].length);
    const c = close.exec(rest);
    if (!c) throw new Error('<if> without </if>');
    const inner = rest.slice(0, c.index);
    code = code.slice(0, start) + (evalIf(m[1]) ? inner : '') + rest.slice(c.index + c[0].length);
  }
  return code;
}

// Same target as Chromium's tsconfig_base_lit.json (ES2024).
function compileTs(code, sourcefile) {
  return transformSync(code, {loader: 'ts', format: 'esm', target: 'es2024', sourcefile}).code;
}

function build(rel) {
  const from = join(src, rel);
  if (rel.endsWith('.d.ts')) return;
  if (rel.endsWith('.ts')) {
    write(join(out, rel.replace(/\.ts$/, '.js')), compileTs(preprocessIf(readFileSync(from, 'utf8')), rel));
  } else if (rel.endsWith('.css')) {
    const tmp = join(tmpdir(), 'koan-shell-css');
    execFileSync('python3', [wrapper, '--in_folder', src, '--out_folder', tmp, '--in_files', rel]);
    const ts = join(tmp, rel + '.ts');
    write(join(out, rel + '.js'), compileTs(readFileSync(ts, 'utf8'), rel));
  }
  // Anything else (the HTML document) stays the binary's.
}

function walk(dir) {
  return readdirSync(dir).flatMap(name => {
    const path = join(dir, name);
    return statSync(path).isDirectory() ? walk(path) : [relative(src, path)];
  });
}

// --preprocess=<dir>: write the sources as build_webui() hands them to its
// checks (tools/webui_lint.sh) instead of building: every .ts and .css with
// its <if> blocks resolved, and each .css's .css.ts wrapper next to it.
const preprocessArg = process.argv.find(a => a.startsWith('--preprocess='));
if (preprocessArg) {
  const dir = preprocessArg.slice('--preprocess='.length);
  const css = [];
  for (const rel of walk(src)) {
    if (rel.endsWith('.ts') || rel.endsWith('.css')) {
      write(join(dir, rel), preprocessIf(readFileSync(join(src, rel), 'utf8')));
      if (rel.endsWith('.css')) css.push(rel);
    }
  }
  execFileSync('python3', [wrapper, '--in_folder', dir, '--out_folder', dir, '--in_files', ...css]);
  process.exit(0);
}

makeDirs(out);
chmodSync(out, 0o755);
const files = walk(src);
const started = performance.now();
files.forEach(build);
prune(out);
console.log(`built ${files.length} files into ${out} in ${Math.round(performance.now() - started)} ms`);

if (process.argv.includes('--watch')) {
  console.log('watching src/ ...');
  watch(src, {recursive: true}, (_event, rel) => {
    if (!rel) return;
    try {
      statSync(join(src, rel));
      build(rel);
      console.log(`rebuilt ${rel}`);
    } catch (e) {
      if (e.code !== 'ENOENT') console.error(`${rel}: ${e.message}`);
    }
  });
}
