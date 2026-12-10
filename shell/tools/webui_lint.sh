#!/usr/bin/env bash
# Runs the shell through Chromium's WebUI checks the full build runs on it
# (//koan/shell:lint_ts, ESLint with the @webui-eslint plugin, and
# //koan/shell:lint_css, Stylelint), in minutes and without a Chromium
# checkout. `pnpm build` runs neither.
#
#   shell/tools/webui_lint.sh                 # the pin (CHROMIUM_VERSION)
#   shell/tools/webui_lint.sh 159.0.8154.59   # another Chromium revision
#   KOAN_SHELL_PLATFORM=mac shell/tools/webui_lint.sh
#
# Needs node, npm, python3 and curl, and `pnpm install` done in shell/.
#
# How it matches the build: the lint plugin, its ESLint and Stylelint
# configurations, Chromium's eslint_ts.py and stylelint.py drivers and the
# TypeScript base configurations are fetched at the revision from
# chromium.googlesource.com, and ESLint, typescript-eslint, eslint-plugin-lit,
# TypeScript, Stylelint and Lit are installed from npm at the exact versions
# of that revision's third_party/node/package.json. They are laid out as a
# small Chromium source tree, so the upstream drivers and custom_loader.mjs
# run unchanged. The sources are preprocessed as build_webui() does (<if>
# blocks, .css.ts wrappers; tools/dev.mjs --preprocess).
#
# What differs: the build type-checks against the generated declarations of
# its dependencies (cr_elements, the mojo bindings, webui_toolbar_shared).
# They don't exist without building Chromium; here imports of them have the
# type `any`, and the type-aware rules then report errors the build doesn't
# (and miss some it does). So those rules are turned off: every
# typescript-eslint rule that requires type information, and every
# @webui-eslint rule whose code asks for the type checker (found in the
# fetched sources, and listed when the script runs). The rules that read only
# the source run exactly as in the build: the template rules (event listener
# names, logic in templates, inline handlers), eslint-plugin-lit's rules,
# no-explicit-any, no chrome.send, mixed type and value imports, re-exports;
# and so does Stylelint. With KOAN_WEBUI_LINT_GEN=<a Chromium out dir>/gen
# the declarations of that local build are used and every rule runs (the
# declarations are of that build's Chromium version, so an older one can
# report errors that are only version differences).

# Files at a commit never change, so with KOAN_CHROMIUM_FILE_CACHE set the
# fetched files are kept there, as scripts/ci/check_patches.sh does.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=scripts/koan_chromium.sh
source "$ROOT/scripts/koan_chromium.sh"
WORK="$(mktemp -d)"
# KOAN_WEBUI_LINT_KEEP=1 keeps the tree (with gen/koan/shell's tsconfig) to
# look at or run tsc on.
if [[ -n ${KOAN_WEBUI_LINT_KEEP:-} ]]; then
  echo "keeping $WORK"
else
  trap 'rm -rf "$WORK"' EXIT
fi

TARGET="${1:-$(koan_pin_commit)}"
COMMIT="$(koan_resolve_commit "$TARGET")" || {
  echo "cannot resolve Chromium revision '$TARGET'" >&2
  exit 2
}
echo "Chromium's WebUI lint for the shell, at $TARGET ($COMMIT)"

CACHE="${KOAN_CHROMIUM_FILE_CACHE:+$KOAN_CHROMIUM_FILE_CACHE/$COMMIT}"
SRC="$WORK/src"
# fetch <file>: puts the revision's <file> at $SRC/<file> (as
# scripts/ci/check_patches.sh fetches the files it patches).
fetch() {
  local to="$SRC/$1"
  mkdir -p "$(dirname "$to")"
  if [[ -n $CACHE && -f $CACHE/$1 ]]; then
    cp "$CACHE/$1" "$to"
    return
  fi
  local http
  # ?format=TEXT serves the file base64-encoded.
  http="$(curl -sSL --retry 6 --retry-delay 10 --retry-max-time 180 \
    -o "$to.b64" -w '%{http_code}' \
    "$KOAN_GITILES/+/$COMMIT/$1?format=TEXT")" || http=000
  if [[ $http != 200 ]]; then
    echo "cannot fetch $1 at $COMMIT (HTTP $http)" >&2
    exit 3
  fi
  base64 -d <"$to.b64" >"$to"
  rm -f "$to.b64"
  if [[ -n $CACHE ]]; then
    # Via a temporary name: a killed run must not leave a truncated file.
    mkdir -p "$(dirname "$CACHE/$1")"
    cp "$to" "$CACHE/$1.tmp.$$" && mv "$CACHE/$1.tmp.$$" "$CACHE/$1" || true
  fi
}

TOOLS=ui/webui/resources/tools
fetch "$TOOLS/eslint/BUILD.gn"
mapfile -t plugin < <(sed -n '/in_files = \[/,/\]/s/^ *"\([a-z_.]*\.ts\)",$/\1/p' \
  "$SRC/$TOOLS/eslint/BUILD.gn")
if [[ ${#plugin[@]} -lt 5 ]]; then
  echo "cannot read the lint plugin's files from $TOOLS/eslint/BUILD.gn" >&2
  exit 1
fi
for f in "${plugin[@]}"; do fetch "$TOOLS/eslint/$f"; done
for f in "$TOOLS/eslint/custom_loader.mjs" "$TOOLS/eslint_ts.py" \
  "$TOOLS/stylelint.py" "$TOOLS/stylelint.config_base.mjs" \
  tools/typescript/tsconfig_base.json tools/typescript/tsconfig_base_lit.json \
  tools/typescript/definitions/chrome_send.d.ts \
  third_party/lit/v3_0/lit.ts third_party/lit/v3_0/cr_lit_element.ts \
  third_party/lit/v3_0/deduping_mixin.ts third_party/node/package.json; do
  fetch "$f"
done

# The node tools at that revision's versions, where Chromium keeps them.
NODE_DIR="$SRC/third_party/node"
mapfile -t packages < <(node -e '
  const json = require(process.argv[1]);
  const deps = {...json.dependencies, ...json.devDependencies};
  for (const name of ["eslint", "@typescript-eslint/eslint-plugin",
      "@typescript-eslint/parser", "@typescript-eslint/types",
      "@typescript-eslint/utils", "eslint-plugin-lit", "typescript",
      "stylelint", "@stylistic/stylelint-plugin", "lit",
      "@types/trusted-types"]) {
    if (!deps[name]) throw new Error(`no ${name} in third_party/node/package.json`);
    console.log(`${name}@${deps[name]}`);
  }' "$NODE_DIR/package.json")
if [[ ${#packages[@]} != 11 ]]; then
  echo "cannot read the node tools' versions from third_party/node/package.json" >&2
  exit 1
fi
echo "installing ${packages[*]}"
# Out of the way, or npm installs every package Chromium lists there.
mv "$NODE_DIR/package.json" "$WORK/chromium-node-package.json"
(cd "$NODE_DIR" && npm install --no-save --no-package-lock --no-audit --no-fund \
  --loglevel=error "${packages[@]}" >/dev/null)

# Chromium's third_party/node helpers, for the two drivers: run the node on
# PATH instead of Chromium's own.
cat >"$NODE_DIR/node.py" <<'PY'
import json, os, subprocess, sys
def RunNode(cmd_parts, stdout=None):
  # KOAN_LINT_OFF: rules turned off on ESLint's command line, which
  # overrides the configuration eslint_ts.py wrote.
  for rule in filter(None, os.environ.get('KOAN_LINT_OFF', '').split(',')
                     if '--loader' in cmd_parts else []):
    i = cmd_parts.index('--config')
    cmd_parts = cmd_parts[:i] + ['--rule', json.dumps({rule: 'off'})] + cmd_parts[i:]
  p = subprocess.run(['node'] + cmd_parts, capture_output=True, text=True)
  if p.returncode != 0:
    sys.stdout.write(p.stdout)
    sys.stderr.write(p.stderr)
    sys.exit(1)
  return p.stdout
PY
cat >"$NODE_DIR/node_modules.py" <<'PY'
from os import path
NODE_MODULES = path.join(path.dirname(__file__), 'node_modules')
def PathToEsLint():
  return path.join(NODE_MODULES, 'eslint', 'bin', 'eslint.js')
def PathToStylelint():
  return path.join(NODE_MODULES, 'stylelint', 'bin', 'stylelint.mjs')
PY

OUT="$SRC/out/Lint"
GEN="$OUT/gen"
# The plugin, compiled as //ui/webui/resources/tools/eslint:build_ts emits it
# (types only stripped, so a file-by-file transpile is the same JavaScript).
node --input-type=module -e '
  import {readFileSync, writeFileSync, mkdirSync} from "node:fs";
  import {join} from "node:path";
  const [, nodeDir, from, to, ...files] = process.argv;
  const ts = (await import(join(nodeDir, "node_modules/typescript/lib/typescript.js"))).default;
  mkdirSync(to, {recursive: true});
  for (const f of files) {
    const out = ts.transpileModule(readFileSync(join(from, f), "utf8"), {
      fileName: f,
      compilerOptions: {module: ts.ModuleKind.ESNext, target: ts.ScriptTarget.ESNext,
                        verbatimModuleSyntax: false},
    });
    writeFileSync(join(to, f.replace(/\.ts$/, ".js")), out.outputText);
  }' "$NODE_DIR" "$SRC/$TOOLS/eslint" "$GEN/$TOOLS/eslint" "${plugin[@]}"

# Without the declarations, turn off the rules that read types (see above).
if [[ -z ${KOAN_WEBUI_LINT_GEN:-} ]]; then
  KOAN_LINT_OFF="$(node --input-type=module -e '
    import {readFileSync} from "node:fs";
    import {join} from "node:path";
    const [, nodeDir, eslintDir] = process.argv;
    const read = f => readFileSync(join(eslintDir, f), "utf8");
    const typed = code => /getParserServices|getTypeChecker/.test(code);
    // query_utils.ts helpers that ask for types.
    const utils = read("query_utils.ts");
    const typedUtils = new Set();
    for (const m of utils.matchAll(/^export function (\w+)[^]*?^}/gm)) {
      if (typed(m[0])) typedUtils.add(m[1]);
    }
    // Rule name -> its file, from webui_eslint_plugin.ts.
    const plugin = read("webui_eslint_plugin.ts");
    const fileOf = {};
    for (const m of plugin.matchAll(/import \{(\w+)\} from "\.\/(\w+)\.js"/g)) fileOf[m[1]] = m[2];
    for (const m of plugin.matchAll(/import \{(\w+)\} from \x27\.\/(\w+)\.js\x27/g)) fileOf[m[1]] = m[2];
    const off = [];
    let rules = 0;
    for (const m of plugin.matchAll(/\x27([a-z-]+)\x27: (\w+),/g)) {
      rules++;
      if (!fileOf[m[2]]) throw new Error(`no file for the rule ${m[1]}`);
      const code = read(fileOf[m[2]] + ".ts");
      const imports = [...code.matchAll(/import \{([^}]*)\} from \x27\.\/query_utils\.js\x27/g)]
          .flatMap(i => i[1].split(",").map(n => n.trim()));
      if (typed(code) || imports.some(n => typedUtils.has(n))) off.push(`@webui-eslint/${m[1]}`);
    }
    if (rules < 5) throw new Error("cannot read the rules of webui_eslint_plugin.ts");
    const ts = (await import(join(nodeDir, "node_modules/@typescript-eslint/eslint-plugin/dist/index.js"))).default;
    for (const [name, rule] of Object.entries(ts.rules)) {
      if (rule.meta?.docs?.requiresTypeChecking) off.push(`@typescript-eslint/${name}`);
    }
    console.log(off.join(","));
  ' "$NODE_DIR" "$SRC/$TOOLS/eslint")"
  export KOAN_LINT_OFF
  echo "no Chromium declarations (KOAN_WEBUI_LINT_GEN): these type-aware rules are off:"
  tr ',' '\n' <<<"$KOAN_LINT_OFF" | grep -v '^@typescript-eslint/' | sed 's/^/  /'
  echo "  and typescript-eslint's rules that require type information"
fi

# The shell as build_webui() hands it to lint_ts and lint_css.
SHELL_GEN="$GEN/koan/shell"
PRE="$SHELL_GEN/preprocessed"
node "$ROOT/shell/tools/dev.mjs" --preprocess="$PRE"

mapfile -t ts_files < <(cd "$PRE" && find . -name '*.ts' ! -name '*.d.ts' ! -name '*.css.ts' |
  sed 's|^\./||' | sort)
mapfile -t css_files < <(cd "$PRE" && find . -name '*.css' | sed 's|^\./||' | sort)

# The project ESLint's type-aware rules read: the build's
# tsconfig_build_ts.json, with the dependencies' declarations it can find.
python3 -I - "$SRC" "$PRE" "$SHELL_GEN/tsconfig_build_ts.json" "${KOAN_WEBUI_LINT_GEN:-}" <<'PY'
import glob, json, os, sys
src, pre, out, gen = sys.argv[1:5]
nm = os.path.join(src, 'third_party/node/node_modules')
paths = {}
for scheme in ['//', 'chrome://']:
  if gen:
    paths[scheme + 'resources/lit/v3_0/lit.rollup.js'] = [gen + '/third_party/lit/v3_0/lit.d.ts']
    paths[scheme + 'resources/*'] = [gen + '/ui/webui/resources/tsc/*']
  else:
    paths[scheme + 'resources/lit/v3_0/lit.rollup.js'] = [src + '/third_party/lit/v3_0/lit.ts']
for name in ['lit', 'lit-html', 'lit-element', '@lit/reactive-element']:
  paths[name + '/*'] = [nm + '/' + name + '/*']
if gen:
  paths['/tab_strip_api/*'] = [gen + '/components/browser_apis/tab_strip/resources/tsc/*']
  paths['/shared/*'] = [gen + '/chrome/browser/resources/webui_toolbar_shared/tsc/*']
if gen:
  # The generated mojo bindings, which build_webui() copies next to the
  # shell's files (mojo_files). They aren't linted, only read for types.
  import shutil
  for d in ['chrome/browser/ui/webui_browser', 'components/browser_apis',
            'components/tabs', 'components/tab_groups']:
    for f in glob.glob(gen + '/' + d + '/**/*.ts', recursive=True):
      to = os.path.join(pre, os.path.basename(f))
      if (f.endswith(('.mojom-webui.ts', '-converters.ts', 'node_id_converter.ts'))
          and '/preprocessed/' not in f and not os.path.exists(to)):
        shutil.copy(f, to)
files = sorted(glob.glob(pre + '/**/*.ts', recursive=True))
files.append(src + '/tools/typescript/definitions/chrome_send.d.ts')
json.dump({
  'extends': src + '/tools/typescript/tsconfig_base_lit.json',
  'compilerOptions': {
    # As in the build: the lit_reactive_properties rule finds the shell's
    # own files by it.
    'rootDir': pre, 'noEmit': True, 'skipLibCheck': True, 'paths': paths,
    'typeRoots': [nm + '/@types'],
  },
  'files': files,
}, open(out, 'w'), indent=1)
PY

cd "$OUT"
status=0
echo "ESLint (lint_ts) over ${#ts_files[@]} files"
python3 "$SRC/$TOOLS/eslint_ts.py" \
  --in_folder gen/koan/shell/preprocessed \
  --out_folder gen/koan/shell \
  --config_base ../../ui/webui/resources/tools/eslint/eslint_ts.config_base.js \
  --tsconfig gen/koan/shell/tsconfig_build_ts.json \
  --custom_loader_script "../../$TOOLS/eslint/custom_loader.mjs" \
  --enable_web_component_missing_deps --enable_no_chrome_send \
  --enable_no_explicit_any \
  --in_files "${ts_files[@]}" || status=1
echo "Stylelint (lint_css) over ${#css_files[@]} files"
python3 "$SRC/$TOOLS/stylelint.py" \
  --config "../../$TOOLS/stylelint.config_base.mjs" \
  --in_folder gen/koan/shell/preprocessed \
  --out_file gen/koan/shell/lint_css_result.txt \
  --in_files "${css_files[@]}" || status=1
if [[ $status == 0 ]]; then
  echo "ok: no ESLint or Stylelint error"
fi
exit "$status"
