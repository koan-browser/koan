#!/usr/bin/env bash
# Linux CI: runs Koan's C++ tests from a finished out/Release, built with the
# browser by linux_build_slice.sh (issue #558):
#
#   - koan_unittests, all of them;
#   - koan_browsertests, every Koan* suite but the tests in EXCLUDED (issue
#     #708), or only the ones in KOAN_CI_BROWSER_TESTS (a gtest filter) when
#     set, off screen with headless Ozone as scripts/test_browser.sh runs
#     them.
#
#   scripts/ci/linux_run_tests.sh <log dir>
#
# Each binary's output goes to <log dir>/<binary>.log and the launcher's
# JSON results to <log dir>/<binary>.json; scripts/ci/test_results.py turns
# them into a section of $GITHUB_STEP_SUMMARY (when set) that names every
# failed test. Exits 1 when any test failed, crashed or timed out, when a
# binary exited non-zero, or when no test ran.
set -uo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
LOGS="${1:?usage: $0 <log dir>}"
OUT="${KOAN_CI_OUT:-$ROOT/chromium/src/out/Release}"
# Browser tests that fail under headless Ozone or in CI, each with its
# follow-up issue. A new test runs as soon as it is written; leave one out
# here only with an issue that brings it back. "Suite.*Name" also leaves out
# the test's PRE_ steps.
EXCLUDED=(
  # No real window frame headless (caption buttons, window hit test, window
  # fullscreen): #717.
  'KoanCaptionButtonsBrowserTest.*'
  'KoanFullscreenBrowserTest.PageFullscreenInsideWindowFullscreenHidesAll'
  'KoanSplitViewBrowserTest.TheHeaderIsClientAreaInTheWindowsHitTest'
  'KoanTopEdgeHitTestBrowserTest.AboveTheWindowIsNotClientWithToolbarAway'
  # Space profiles: push CHECK crash, notifications, extensions, history: #718.
  'KoanContainerPushBrowserTest.*'
  'KoanQuickWindowBrowserTest.TakesTheSpacesProfile'
  'KoanSpaceExtensionsBrowserTest.ChangeRestartsTheProfilesTabs'
  'KoanSpaceExtensionsBrowserTest.NavigationsTabsAndMenusOnlyOutsideTheProfile'
  'KoanSpaceExtensionsBrowserTest.SharedStoresLeaveOutTheProfile'
  'KoanSpaceExtensionsBrowserTest.SharedStoresWithNoExtension'
  'KoanSpaceHistoryBrowserTest.SuggestionsComeFromTheSpacesProfile'
  'KoanSpaceNotificationsBrowserTest.ClickShowsTheTabInItsSpace'
  'KoanSpaceNotificationsBrowserTest.DefaultTabStillNotifiesAndSharesTheAnswer'
  'KoanSpaceNotificationsBrowserTest.PageInSpaceProfileAsksAndNotifies'
  'KoanSpaceNotificationsBrowserTest.PushStaysRefused'
  'KoanSpaceProfilesBrowserTest.*CrashKeptVisitsGoAtTheNextStart'
  'KoanSpaceProfilesBrowserTest.DeleteClosesItsNotifications'
  # Failing or flaky elsewhere: #719.
  'KoanAgentAutofillBrowserTest.ACardToVerify'
  'KoanBookmarkBarOverflowBrowserTest.RemoveBarBookmarksAfterOverflowMenuShown'
  'KoanCrashRestoreHttpUrlBrowserTest.*CrashSelectsTheLaunchUrl'
  'KoanGlanceSettingsBrowserTest.TriggerChangeReachesAnOpenPage'
  'KoanSidebarTransitionsBrowserTest.EmptySpaceIsWhereNoRowIsWhateverGetsThePress'
  'KoanSplitViewBrowserTest.APaneDroppedOnTheSidebarLeavesTheSplitThere'
)
BROWSER_TESTS="${KOAN_CI_BROWSER_TESTS:-Koan*:-$(IFS=:; echo "${EXCLUDED[*]}")}"
mkdir -p "$LOGS"
cd "$ROOT/chromium/src" || exit 1

summary() {
  if [[ -n ${GITHUB_STEP_SUMMARY:-} ]]; then cat >> "$GITHUB_STEP_SUMMARY"; else cat; fi
}

failed=0
# run <title> <binary> [args...]
run() {
  local title="$1" bin="$2" start code secs
  shift 2
  rm -f "$LOGS/$bin.json"
  echo "==> $bin $*"
  start=$(date +%s)
  "$OUT/$bin" --test-launcher-summary-output="$LOGS/$bin.json" "$@" \
    > "$LOGS/$bin.log" 2>&1
  code=$?
  secs=$(($(date +%s) - start))
  echo "$bin exited $code after $secs s (log: $bin.log)"
  # The launcher's per-test lines, so the job log shows what ran.
  grep -E '^\[[0-9]+/[0-9]+\] ' "$LOGS/$bin.log" | tail -n 200 || true
  if ! python3 -I "$ROOT/scripts/ci/test_results.py" \
      "$title, $secs s" "$LOGS/$bin.json" "$code" | summary; then
    failed=1
  fi
}

run "C++ unit tests (koan_unittests)" koan_unittests \
  --test-launcher-jobs="$(nproc)"

# --no-sandbox: Ubuntu 24.04's AppArmor denies the unprivileged user
# namespaces Chromium's sandbox needs on this runner (the headless check of
# linux-build.yml passes it too). The rest is scripts/test_browser.sh's.
run "Browser tests (koan_browsertests: ${KOAN_CI_BROWSER_TESTS:-Koan* but ${#EXCLUDED[@]} left out})" \
  koan_browsertests \
  --gtest_filter="$BROWSER_TESTS" --test-launcher-jobs=2 \
  --no-sandbox --ozone-platform=headless --in-process-gpu --disable-gpu \
  --password-store=basic --window-size=1280,800 \
  --ozone-override-screen-size=1280,800

if ((failed)); then
  echo "::error title=C++ tests failed::see the job summary and the logs artifact"
fi
exit "$failed"
