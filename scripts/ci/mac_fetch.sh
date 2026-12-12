#!/usr/bin/env bash
# macOS CI: gets the Chromium tree Koan builds from, ready to build.
#
#   scripts/ci/mac_fetch.sh
#
# 1. scripts/bootstrap.sh with a .gclient for target_os mac,
#    checkout_configuration "small" (no benchmark or GPU test data) and
#    without the deps the build doesn't need and that failed to fetch: a
#    shallow (--no-history) checkout of the pinned revision
#    (CHROMIUM_VERSION, line 2, whatever it is: a main commit or a release
#    tag's commit) and its hooks (clang, Rust, node, ...). Nothing here
#    names a Chromium version; changing CHROMIUM_VERSION is enough.
#    scripts/ci/mac_check_deps.py then checks that every git dependency is
#    there, and takes any that googlesource can't serve from Chromium's
#    source tarball of the same version (if it pins the same commit).
# 2. scripts/ci/prune_chromium_source.py: drops what the "lite" tarball
#    drops (test data, web tests, other platforms), so the source archive
#    every build job downloads stays small.
# 3. scripts/apply_patches.sh and scripts/apply_branding.sh.
# 4. Deletes Chromium's .git directories (several GB), as the tarballs do:
#    the build doesn't need them once the hooks (LASTCHANGE) have run. This
#    comes before gn gen, because some build files check for .git at gen
#    time (ANGLE's commit id) and would otherwise expect it in every job.
# 5. scripts/build.sh --gen: gn gen, so a broken build file fails here and
#    not hours into the build.
#
# With KOAN_BASE_RUN=<run id> (scripts/ci/find_base.sh), it first tries
# scripts/ci/incremental.sh: that run's tree, brought up to this commit
# with only the changed files touched, so the build jobs rebuild only those
# on top of that run's out/Koan. If that can't be done (new Chromium, a
# changed fetch input, a new Xcode, an expired archive), the workspace is
# wiped and the full fetch below runs. Writes based_on=<run id or empty> to $GITHUB_OUTPUT.
#
# Either way, .cache/ci-toolchain records the Xcode and SDK, which a later
# incremental build checks.
#
# Runs with scripts/ci/mac_env.sh sourced. Prints disk use as it goes.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=scripts/ci/mac_env.sh
source "$ROOT/scripts/ci/mac_env.sh"
cd "$ROOT"

step() { echo "==> $* ($(date -u +%H:%M:%S), $(df -h / | awk 'NR == 2 { print $4 }') free)"; }
output() { echo "$1=$2"; [[ -z ${GITHUB_OUTPUT:-} ]] || echo "$1=$2" >> "$GITHUB_OUTPUT"; }

KOAN_TOOLCHAIN="$(xcodebuild -version | paste -sd' ' -), SDK $(koan_mac_sdk_version)"
export KOAN_TOOLCHAIN
echo "Toolchain: $KOAN_TOOLCHAIN"

if [[ -n ${KOAN_BASE_RUN:-} ]]; then
  step "Building on run $KOAN_BASE_RUN"
  status=0
  # What the fetch below bakes into the tree: if any of these changed since
  # the base, the base's tree is wrong and the build is a full one.
  # mac_fetch.sh itself is in the list: it holds the .gclient, and decides
  # what is pruned and fetched.
  KOAN_FULL_BUILD_INPUTS="CHROMIUM_VERSION branding scripts/branding.py scripts/apply_branding.sh scripts/apply_patches.sh scripts/bootstrap.sh scripts/ci/mac_fetch.sh scripts/ci/mac_check_deps.py scripts/ci/prune_chromium_source.py" \
    scripts/ci/incremental.sh "$KOAN_BASE_RUN" koan-mac "${RUNNER_TEMP:-$KOAN_MAC/tmp}/incremental" ||
    status=$?
  if ((status == 0)); then
    # shellcheck source=scripts/ci/mac_env.sh
    source "$ROOT/scripts/ci/mac_env.sh"
    step "gn gen"
    JOBS=1 scripts/build.sh --gen
    printf '%s\n' "$KOAN_TOOLCHAIN" > .cache/ci-toolchain
    output based_on "$KOAN_BASE_RUN"
    step "Done (incremental)"
    exit 0
  fi
  step "Can't build on run $KOAN_BASE_RUN (exit $status): a full fetch"
  rm -rf chromium depot_tools .cache
  git clean -ffdxq
  git reset -q --hard
  # shellcheck source=scripts/ci/mac_env.sh
  source "$ROOT/scripts/ci/mac_env.sh"
fi
output based_on ""

mkdir -p chromium
cat > chromium/.gclient <<'EOF'
solutions = [{
  "name": "src",
  "url": "https://chromium.googlesource.com/chromium/src.git",
  "managed": False,
  "custom_deps": {
    # clang-format's scripts (git cl format), not used by the build. Since
    # 2026-11-03 googlesource answers fetches of the pinned commit
    # (9f796802, also pinned by main and 158.0.8127.2) with HTTP 500.
    "src/third_party/clang-format/script": None,
    "src/third_party/webpagereplay/third_party/clang-format/script": None,
  },
  "custom_vars": {
    "checkout_configuration": "small",
  },
}]
target_os = ["mac"]
EOF

step "Fetching Chromium (scripts/bootstrap.sh)"
scripts/bootstrap.sh

step "Checking the dependencies"
python3 -I scripts/ci/mac_check_deps.py chromium "$(sed -n 1p CHROMIUM_VERSION)"

step "Pruning test data"
du -sh chromium/src
python3 -I scripts/ci/prune_chromium_source.py chromium/src
du -sh chromium/src

step "Applying patches and branding"
scripts/apply_patches.sh
scripts/apply_branding.sh

step "Deleting Chromium's .git directories"
du -sh chromium/src/.git
find chromium -name .git -prune -exec rm -rf {} +

step "gn gen"
JOBS=1 scripts/build.sh --gen

printf '%s\n' "$KOAN_TOOLCHAIN" > .cache/ci-toolchain

step "Done"
du -sh chromium/src depot_tools "$KOAN_MAC" 2>/dev/null || true
