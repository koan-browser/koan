#!/usr/bin/env bash
# CI: finds the run an incremental build starts from: the newest successful
# trusted run in this repository, other than this one, of the same Chromium
# (CHROMIUM_VERSION), that still has its source and its finished build
# (<prefix>-source.tar.zst and <prefix>-out-final.tar.zst).
#
#   GH_TOKEN=... GH_REPO=owner/repo RUN=<this run id> \
#     [BRANCHES="<trusted lines>"] [LINE=<this run's line> SHA=<its commit>] \
#     [CHROMIUM=<CHROMIUM_VERSION's content>] \
#     [RELEASE_WORKFLOW=<release workflow file>] \
#     scripts/ci/find_base.sh <workflow file> <artifact prefix>
#   e.g. scripts/ci/find_base.sh macos.yml koan-mac
#
# Trusted runs (scripts/ci/trusted_base.sh) are of two kinds: the platform's
# nightly workflow (<workflow file>) on a trusted line (BRANCHES, default
# all of KOAN_TRUSTED_LINES: develop, and ci/rethink-v1 until the new base
# is merged) as a schedule or workflow_dispatch event, and the release
# workflow's (RELEASE_WORKFLOW, default none: the new base has no release
# workflow) for a v* tag. The newest of them wins (created_at), so the
# first build after a full one builds on it, and so does every later one.
# Pull-request runs and other branches never are, and the chains only
# upload <prefix>-out-final.tar.zst for trusted runs (keep_base), so objects
# built from unmerged code never get linked into what users install. The
# prefix keeps the platforms apart: a release run has both koan-mac-* and
# koan-linux-* archives.
#
# Which line: a run's CHROMIUM_VERSION (the file's content at the run's
# commit) must be this commit's (CHROMIUM, default ../../CHROMIUM_VERSION):
# a base of another Chromium is a full build anyway (incremental.sh), so
# develop's Chromium 158 bases are passed over for the new base's 159 and
# the other way round, with no list of which branch is stacked on which.
# A trusted run (keep_base) passes LINE, its own branch, and SHA, its
# commit: a nightly-workflow run of another line is then its base only
# when that run's commit is in SHA's history (the compare API: ahead or
# identical), so a develop nightly never builds on a ci/rethink-v1 base
# before #741 is merged (with a merge commit) into develop, and does after.
# Untrusted runs (pull requests, manual runs of other branches) leave no
# base, so any trusted line of their Chromium will do.
#
# Prints base_run=<id>, or base_run= when there is none, also to
# $GITHUB_OUTPUT when set, after the runs it passed over and why. When
# GitHub's API fails a lookup even after gh_api's retries (gh_api.sh), it
# fails instead (exit 1, an ::error:: line naming the call): a re-run costs
# minutes, a needless full build hours (#589). Whether that run can really be built on (same
# Chromium, fetch inputs and toolchain) is scripts/ci/incremental.sh's call.
set -euo pipefail

WORKFLOW="${1:?usage: $0 <workflow file> <artifact prefix>}"
PREFIX="${2:?usage: $0 <workflow file> <artifact prefix>}"
: "${GH_REPO:?set GH_REPO}" "${RUN:?set RUN}"
RELEASE_WORKFLOW="${RELEASE_WORKFLOW:-}"
# shellcheck source=scripts/ci/trusted_base.sh
source "$(dirname "$0")/trusted_base.sh"
BRANCHES="${BRANCHES:-$KOAN_TRUSTED_LINES}"
LINE="${LINE:-}"
if [[ -n $LINE ]]; then
  : "${SHA:?set SHA, the commit this trusted run builds, with LINE}"
fi
if [[ -z ${CHROMIUM:-} ]]; then
  CHROMIUM="$(cat "$(dirname "$0")/../../CHROMIUM_VERSION")"
fi
# Without trailing newlines, as the lookups below give it.
CHROMIUM="$(printf '%s\n' "$CHROMIUM")"

output() { echo "base_run=$1"; [[ -z ${GITHUB_OUTPUT:-} ]] || echo "base_run=$1" >> "$GITHUB_OUTPUT"; }

# Only runs that can be a base are asked for, one request per workflow,
# line and event, newest first: each line's schedule and workflow_dispatch runs of
# WORKFLOW (branch= and event=), and RELEASE_WORKFLOW's push and
# workflow_dispatch runs (event= only: a tag push's head_branch is the tag).
# Every label added to any pull request starts a run of the nightly
# workflows (most are skipped at once), so the newest 50 runs of any kind
# pushed the last develop run off the page (2026-11-27: full Linux builds
# for #469, #470 and #519 although develop's base was there; #537). event=
# keeps develop's other runs from doing the same. Up to PAGES pages of 100
# per request; a base is kept 14 days, so the first page is nearly always
# enough.
# The conclusion is still filtered here, not with ?status=success: that
# filter has left out a successful run (tnfssc/koan 45281812693) for hours
# after it finished. The branch and event are checked again too
# (trusted_base_run).
PAGES="${PAGES:-3}"

# A lookup GitHub didn't answer (gh_api retried it and said why) fails the
# step, so the job can be re-run in minutes; reading it as "no runs" or "no
# archives" made a full build of hours, silently (#589). This is checked
# newest first, so a base is never taken while a newer run is unknown.
# To fd 3, the step's stdout: list's own goes to a file.
exec 3>&1
api_failed() {
  local msg="could not look up $1 on GitHub (the error is above): failing instead of a needless full build; re-run this job"
  echo "::error::$msg" >&3
  [[ -z ${GITHUB_STEP_SUMMARY:-} ]] || echo "Base lookup: $msg (#589)" >> "$GITHUB_STEP_SUMMARY"
  exit 1
}

list() {
  local workflow="$1" query="$2" page got
  for ((page = 1; page <= PAGES; page++)); do
    got="$(gh_api "repos/$GH_REPO/actions/workflows/$workflow/runs?${query}per_page=100&page=$page" \
      --jq ".workflow_runs[] | [.created_at, .id, (.conclusion // \"none\"), .event, (.head_branch // \"-\"), (.head_sha // \"-\"), \"$workflow\"] | @tsv")" ||
      api_failed "the runs of $workflow (${query%&}, page $page)"
    [[ -n $got ]] || break
    echo "$got"
    (( $(wc -l <<<"$got") == 100 )) || break
  done
}
candidates() {
  local event branch
  for branch in $BRANCHES; do
    for event in schedule workflow_dispatch; do
      list "$WORKFLOW" "branch=$branch&event=$event&"
    done
  done
  if [[ -n $RELEASE_WORKFLOW ]]; then
    for event in push workflow_dispatch; do
      list "$RELEASE_WORKFLOW" "event=$event&"
    done
  fi
}
# In this shell, not a pipeline, so a failed list ends the script.
runs="$(mktemp)"
trap 'rm -f "$runs"' EXIT
candidates > "$runs"

# All of them merged, newest first (created_at is ISO 8601 UTC). No field
# is ever empty (read would merge two tabs and shift the rest). Each run
# passed over is logged with why, so a full build can be explained from
# its log.
looked=0
while IFS=$'\t' read -r _ id conclusion event branch sha workflow; do
  looked=$((looked + 1))
  what="run $id ($workflow, $event, $branch)"
  if [[ $id == "$RUN" ]]; then
    echo "$what: this run"
    continue
  fi
  if [[ $conclusion == none ]]; then
    echo "$what: not finished"
    continue
  elif [[ $conclusion != success ]]; then
    echo "$what: not successful ($conclusion)"
    continue
  fi
  trusted_base_run "$workflow" "$event" "$branch" "$sha" && rc=0 || rc=$?
  if ((rc == 2)); then
    api_failed "the tag of $what"
  elif ((rc != 0)); then
    echo "$what: not trusted (no tag $branch at $sha, or not a nightly or release)"
    continue
  fi
  names="$(gh_api "repos/$GH_REPO/actions/runs/$id/artifacts?per_page=100" \
    --jq '.artifacts[] | select(.expired | not) | .name')" ||
    api_failed "the archives of $what"
  if ! grep -qx "$PREFIX-source.tar.zst" <<<"$names" ||
      ! grep -qx "$PREFIX-out-final.tar.zst" <<<"$names"; then
    have="$(grep -x "$PREFIX-\(source\|out-final\)\.tar\.zst" <<<"$names" | paste -sd' ' || true)"
    echo "$what: archives missing or expired (unexpired: ${have:-neither})"
    continue
  fi
  # After the archives, which rule out most old runs in one call each.
  # Its Chromium: the file at its commit. None there (404): not this one.
  chromium="$(gh_api "repos/$GH_REPO/contents/CHROMIUM_VERSION?ref=$sha" \
    --jq '.content | gsub("\n"; "") | @base64d')" && rc=0 || rc=$?
  if ((rc == GH_API_NOT_FOUND)); then
    echo "$what: no CHROMIUM_VERSION at ${sha:0:12}"
    continue
  elif ((rc != 0)); then
    api_failed "the CHROMIUM_VERSION of $what"
  elif [[ $chromium != "$CHROMIUM" ]]; then
    echo "$what: Chromium ${chromium%%$'\n'*}, not ${CHROMIUM%%$'\n'*}"
    continue
  fi
  # A trusted run takes another line's nightly only from its own history.
  if [[ -n $LINE && $workflow == "$WORKFLOW" && $branch != "$LINE" ]]; then
    status="$(gh_api "repos/$GH_REPO/compare/$sha...$SHA?per_page=1" --jq .status)" && rc=0 || rc=$?
    if ((rc != 0 && rc != GH_API_NOT_FOUND)); then
      api_failed "whether $what is in the history of ${SHA:0:12}"
    elif [[ $rc != 0 || ($status != ahead && $status != identical) ]]; then
      echo "$what: another line than $LINE, and ${sha:0:12} is not in the history of ${SHA:0:12} (${status:-not found})"
      continue
    fi
  fi
  echo "$what is the base"
  output "$id"
  exit 0
done < <(sort -r "$runs" | awk -F '\t' '!seen[$2]++')
echo "no earlier trusted run of Chromium ${CHROMIUM%%$'\n'*} with a source and a finished build among $looked candidates: a full build"
output ""
