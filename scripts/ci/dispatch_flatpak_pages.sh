#!/usr/bin/env bash
# Deploys Koan's Flatpak repositories to GitHub Pages as a run of its own
# (#814), and waits for it.
#
#   scripts/ci/dispatch_flatpak_pages.sh [<ref>]
#
# Starts flatpak-pages.yml on <ref> (default develop) with workflow_dispatch,
# then watches that run and fails when it fails. linux.yml (after a signed
# nightly) and release.yml (after a published release) use it instead of
# calling flatpak-pages.yml as a reusable workflow: called from their runs,
# actions/deploy-pages failed every time on GitHub's side ("Deployment
# failed, try again later", deployment_failed) while the same workflow
# started on its own deployed the same site.
#
# Needs GH_TOKEN with actions: write (a GITHUB_TOKEN's workflow_dispatch does
# start a run) and GH_REPO. The run's link goes to the step summary.
set -euo pipefail

REF="${1:-develop}"
WORKFLOW=flatpak-pages.yml
: "${GH_REPO:?GH_REPO must be set}"
summary="${GITHUB_STEP_SUMMARY:-/dev/null}"

# (A little earlier than now: the runner's clock against GitHub's.)
since="$(date -u -d "-30 seconds" +%Y-%m-%dT%H:%M:%SZ)"
if ! out="$(gh workflow run "$WORKFLOW" --ref "$REF" 2>&1)"; then
  printf '%s\n' "$out" >&2
  echo "::error title=Pages deploy not started::gh workflow run $WORKFLOW --ref $REF failed" >&2
  exit 1
fi
printf '%s\n' "$out"

# gh prints the new run's URL when GitHub returns it.
run_id="$(grep -oE "/actions/runs/[0-9]+" <<< "$out" | head -n1 | cut -d/ -f4 || true)"

# Otherwise: the newest dispatched run of it on <ref> created since then.
for ((try = 0; try < 24 && ${#run_id} == 0; try++)); do
  sleep 5
  run_id="$(gh run list --workflow "$WORKFLOW" --event workflow_dispatch --branch "$REF" \
    --limit 10 --json databaseId,createdAt \
    --jq "[.[] | select(.createdAt >= \"$since\")] | sort_by(.createdAt) | last | .databaseId // empty" || true)"
done
if [[ -z $run_id ]]; then
  echo "::error title=Pages deploy not found::started $WORKFLOW on $REF but found no run of it" >&2
  exit 1
fi

url="https://github.com/$GH_REPO/actions/runs/$run_id"
echo "Deploying the Flatpak repositories in $url"
echo "### Flatpak repositories: deployed by [$WORKFLOW run $run_id]($url)" >> "$summary"

# It may wait for an earlier deploy (its concurrency group). Exits non-zero
# when the run fails.
if ! gh run watch "$run_id" --exit-status --interval 30 > /dev/null; then
  echo "::error title=Pages deploy failed::$url" >&2
  echo "The deploy failed: $url" >> "$summary"
  exit 1
fi
echo "Deployed: $url"
