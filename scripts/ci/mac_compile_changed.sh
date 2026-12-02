#!/usr/bin/env bash
# CI, every pull request that changes src/ or patches/ (mac-compile.yml,
# issue #707): compiles the C++ files it changes as the macOS build does, so
# that code only the Mac rejects fails the pull request, not develop's next
# nightly. #598 (-Wunreachable-code) and #705 (-Wunused-function,
# -Wunused-const-variable) were both helpers used only under
# BUILDFLAG(IS_LINUX): fine on Linux, fatal under the Mac's -Werror.
#
#   scripts/ci/mac_compile_changed.sh sources <base commit>
#     Prints the files to compile for the changes from <base commit> to
#     HEAD, relative to chromium/src, one per line. Runs anywhere (only git
#     and the Koan checkout):
#     - each changed Koan .cc/.mm/.cpp (src/X is koan/X);
#     - for a changed Koan header, its own .cc/.mm and the Koan files that
#       include it directly;
#     - for a changed patch (patches/P.patch), the upstream file P if it is
#       a source file, or P's own .cc/.mm if it is a header (whether those
#       exist is only known on the runner);
#     at most MAX_FILES (default 60) of them, in that order.
#
#   scripts/ci/mac_compile_changed.sh compile <list file> <log dir>
#     macOS CI only, after scripts/ci/incremental.sh brought the base run's
#     tree up to HEAD and the base's out/Koan is unpacked: gn gen, then
#     autoninja builds the object files of the listed sources that the Mac
#     build has (from the generated .ninja files) and nothing else, with
#     the build's own flags. Files the Mac doesn't build (*_linux.cc, say)
#     are listed as skipped, and so are objects of targets the nightly
#     doesn't build (koan_browsertests' browsertests_impl, koan_unittests:
#     targets outside `gn desc //chrome:chrome deps --all`, issue #716).
#     Exits non-zero when gn gen or a compile fails.
#
#   scripts/ci/mac_compile_changed.sh select <present> <obj dir> <deps file>
#     The step of compile that picks the objects, on its own for the tests:
#     for each listed source, its object files in <obj dir>/**/*.ninja and
#     whether their target is one of <deps file>'s gn labels. Prints
#     "<source> TAB <object> TAB <label> TAB build|skip" lines.
#
# Writes what it checked to $GITHUB_STEP_SUMMARY when set.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
MODE="${1:-}"
cd "$ROOT"

summary() { [[ -z ${GITHUB_STEP_SUMMARY:-} ]] || echo "$*" >> "$GITHUB_STEP_SUMMARY"; }

# Bash 3.2 (macOS's /bin/bash): no mapfile, no "${a[@]}" of an empty array
# under set -u.
sources() {
  local base="$1" changed f rel stem s
  changed="$(git diff --name-only --no-renames --diff-filter=d "$base" HEAD -- src patches)"
  {
    # Koan's changed sources first, then patched upstream ones, then
    # headers' own sources, then the Koan files that include them.
    while IFS= read -r f; do
      case "$f" in
        src/*.cc | src/*.mm | src/*.cpp) echo "koan/${f#src/}" ;;
      esac
    done <<<"$changed"
    while IFS= read -r f; do
      case "$f" in
        patches/*.cc.patch | patches/*.mm.patch | patches/*.cpp.patch)
          rel="${f#patches/}"; echo "${rel%.patch}" ;;
      esac
    done <<<"$changed"
    while IFS= read -r f; do
      case "$f" in
        src/*.h)
          stem="${f%.h}"
          for s in "$stem.cc" "$stem.mm"; do
            [[ ! -f $s ]] || echo "koan/${s#src/}"
          done
          ;;
        patches/*.h.patch)
          rel="${f#patches/}" rel="${rel%.h.patch}"
          echo "$rel.cc"; echo "$rel.mm"
          ;;
      esac
    done <<<"$changed"
    while IFS= read -r f; do
      case "$f" in
        src/*.h)
          git grep -lF "#include \"koan/${f#src/}\"" -- 'src/*.cc' 'src/*.mm' |
            sed 's#^src/#koan/#' || true
          ;;
      esac
    done <<<"$changed"
  } | awk -v max="${MAX_FILES:-60}" '!seen[$0]++ && n++ < max'  # no head: SIGPIPE
}

# The target the nightly builds (mac_build_slice.sh: scripts/build.sh chrome).
NIGHTLY_TARGET=//chrome:chrome

# select_objects <present> <obj dir> <deps file>: the object files of the
# sources in <present> in the default toolchain, from lines like
#   build obj/koan/.../koan_shortcuts.o: cxx ../../koan/.../koan_shortcuts.cc || ...
# in <obj dir>/**/*.ninja (a file in several targets has several), each
# with its target's label (obj/koan/test/browsertests_impl.ninja is
# //koan/test:browsertests_impl) and "build" when that label is a line of
# <deps file>, else "skip". Sorted, tab-separated.
select_objects() {
  local present="$1" objdir="$2" deps="$3"
  find "$objdir" -name '*.ninja' -print0 |
    xargs -0 awk -v objdir="${objdir%/}" '
      FILENAME == ARGV[1] { want["../../" $0] = 1; next }
      FILENAME == ARGV[2] { if ($1 ~ /^\/\//) built[$1] = 1; next }
      FNR == 1 {
        rel = substr(FILENAME, length(objdir) + 2); sub(/\.ninja$/, "", rel)
        n = split(rel, part, "/"); dir = part[1]
        for (i = 2; i < n; i++) dir = dir "/" part[i]
        label = (n == 1 ? "//:" part[1] : "//" dir ":" part[n])
      }
      $1 == "build" && $2 ~ /\.o:$/ && ($4 in want) {
        sub(/:$/, "", $2)
        print substr($4, 7) "\t" $2 "\t" label "\t" (label in built ? "build" : "skip")
      }' "$present" "$deps" |
    LC_ALL=C sort -u
}

compile() {
  local list="$1" logs="$2" f
  [[ $(uname -s) == Darwin ]] || { echo "compile runs on the macOS runner" >&2; exit 2; }
  # The plan job found sources to compile: an empty list is a bug here.
  [[ -s $list ]] || { echo "no sources listed in $list" >&2; exit 1; }
  mkdir -p "$logs"
  # shellcheck source=scripts/ci/mac_env.sh
  source "$ROOT/scripts/ci/mac_env.sh"

  echo "==> gn gen ($(date -u +%H:%M:%S))"
  JOBS=1 scripts/build.sh --gen

  # As mac_build_slice.sh does (issue #534): with the Xcode the base was
  # built with, one mtime for the whole SDK, so siso doesn't rebuild the
  # system modules for a runner image of another date. With another Xcode
  # it rebuilds them first, which takes minutes.
  local toolchain_now sdks
  toolchain_now="$(xcodebuild -version | paste -sd' ' -), SDK $(xcrun --show-sdk-version)"
  if [[ $toolchain_now == "$(cat .cache/ci-toolchain 2>/dev/null)" ]]; then
    sdks="$(dirname "$(cd "$(xcrun --show-sdk-path)" && pwd -P)")"
    sudo find "$sdks" -exec touch -h -d 2001-01-01T00:00:00Z {} +
  else
    echo "::notice::The base was built with $(cat .cache/ci-toolchain 2>/dev/null || echo '?'), this runner has $toolchain_now: the system modules are rebuilt first"
  fi

  cd chromium/src
  local present="$logs/present.txt"
  : > "$present"
  while IFS= read -r f; do
    [[ -z $f || ! -f $f ]] || echo "$f" >> "$present"
  done < "$list"
  if [[ ! -s $present ]]; then
    echo "none of the changed sources is in the tree"
    summary "No changed C++ source to compile."
    return 0
  fi

  # What the nightly builds: scripts/build.sh chrome (mac_build_slice.sh),
  # i.e. //chrome:chrome and everything it depends on, data deps included.
  # A test target's objects are in the .ninja files too, but the nightly
  # never builds them, and the base tree may lack their inputs: siso
  # couldn't schedule browsertests_impl's hard deps (no
  # chrome/test/data/webui) and stopped before compiling anything (#716).
  local deps="$logs/nightly_deps.txt"
  echo "==> The nightly's targets ($(date -u +%H:%M:%S))"
  { echo "$NIGHTLY_TARGET"; gn desc out/Koan "$NIGHTLY_TARGET" deps --all; } > "$deps"
  echo "$(wc -l < "$deps" | tr -d ' ') targets"

  local objs="$logs/objects.tsv"
  select_objects "$present" out/Koan/obj "$deps" > "$objs"

  local -a targets=()
  local o label what kind
  while IFS=$'\t' read -r _ o _ what; do
    [[ $what != build ]] || targets+=("$o")
  done < "$objs"
  summary "### Compiled with the macOS build's flags"
  summary ""
  while IFS= read -r f; do
    if awk -F '\t' -v f="$f" '$1 == f && $4 == "build" { found = 1 } END { exit !found }' "$objs"; then
      summary "- \`$f\`"
    elif label="$(awk -F '\t' -v f="$f" '$1 == f { print $3; exit }' "$objs")" && [[ -n $label ]]; then
      kind="target"
      [[ $label != *test* ]] || kind="test target"
      echo "skipped, $kind the Mac nightly doesn't build: $f ($label)"
      summary "- \`$f\`: skipped: $kind the Mac nightly doesn't build (\`$label\`)"
    else
      echo "not built on the Mac: $f"
      summary "- \`$f\`: not built on the Mac, skipped"
    fi
  done < "$present"
  if ((${#targets[@]} == 0)); then
    echo "no changed source is built on the Mac"
    return 0
  fi

  echo "==> Compiling ${#targets[@]} object files ($(date -u +%H:%M:%S))"
  printf '  %s\n' "${targets[@]}"
  local status=0
  autoninja -C out/Koan -j "${JOBS:-3}" "${targets[@]}" > "$logs/build.log" 2>&1 || status=$?
  echo "==> Done (exit $status, $(date -u +%H:%M:%S))"
  if ((status != 0)); then
    echo "the Mac build rejects this change:" >&2
    grep -A 40 '^FAILED:' "$logs/build.log" >&2 || tail -n 80 "$logs/build.log" >&2
    # One annotation per compiler error, on the PR's diff.
    grep -E '^\.\./\.\./[^:]+:[0-9]+:[0-9]+: error: ' "$logs/build.log" | sort -u | head -n 20 |
      while IFS= read -r line; do
        local file rest lineno msg
        file="${line%%:*}" rest="${line#*:}"
        lineno="${rest%%:*}" msg="${line#*: error: }"
        file="${file#../../}"
        [[ $file == koan/* ]] && file="src/${file#koan/}"
        echo "::error file=$file,line=$lineno::$msg"
      done
    summary ""
    summary "**Failed**: the macOS build rejects this change (the errors are in the job log)."
    return "$status"
  fi
  summary ""
  summary "All ${#targets[@]} object files compiled."
}

case "$MODE" in
  sources) sources "${2:?usage: $0 sources <base commit>}" ;;
  select) select_objects "${2:?usage: $0 select <present> <obj dir> <deps file>}" "${3:?}" "${4:?}" ;;
  compile) compile "${2:?usage: $0 compile <list file> <log dir>}" "${3:?usage: $0 compile <list file> <log dir>}" ;;
  *) echo "usage: $0 sources <base commit> | compile <list file> <log dir> | select <present> <obj dir> <deps file>" >&2; exit 2 ;;
esac
