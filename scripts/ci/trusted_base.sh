# shellcheck shell=bash
# CI: which runs may be a base for incremental builds, shared by
# scripts/ci/find_base.sh (which picks one) and scripts/ci/prune_bases.sh
# (which deletes old ones). Source, don't run.
#
# A base is a trusted build: one whose code is merged, so its objects may be
# linked into what users install. Two kinds of run are, and nothing else
# (no pull request, no other branch, no ref input):
#   - WORKFLOW's runs on a trusted line itself (a branch in BRANCHES), from
#     a schedule or workflow_dispatch (macos.yml or linux.yml): develop's
#     nightlies, and the dispatched builds of ci/rethink-v1, the new base's
#     integration branch until PR #741 is merged (KOAN_TRUSTED_LINES below);
#   - RELEASE_WORKFLOW's runs (none on the new base; the old build's
#     release.yml), from a pushed
#     v* tag or a workflow_dispatch, either from BRANCH or from that tag.
#     A release builds the tag's commit, and only org admins may create v*
#     tags (the "release tags (v*)" ruleset); release.yml checks that it is
#     on develop or a release/* branch. But a dispatch runs the workflow
#     files of the ref it is started from, and a *branch* may be called
#     v-something too: so a run whose head_branch is a v* name only counts
#     when that tag exists and points at the run's head_sha, i.e. the
#     workflow files that ran are the tag's own.
# Only such runs upload <prefix>-out-final.tar.zst (keep_base), which is the
# second lock: both have to fail before unmerged code becomes a base.
#
# Needs WORKFLOW, BRANCHES (space-separated), RELEASE_WORKFLOW and GH_REPO.

# The trusted lines: branches only maintainers can push to whose builds are
# bases. find_base.sh searches them all (BRANCHES defaults to this);
# prune_bases.sh one at a time (its BRANCH). ci/rethink-v1 is the new base's
# integration branch (Chromium 159) while develop still holds the old build
# (158): its runs keep a base but publish nothing (linux.yml, macos.yml).
# Once PR #741 is merged into develop and a develop nightly has kept a base,
# drop it here and from the `trusted` conditions of linux.yml and macos.yml
# (.agents/notes/decisions/2026-12-10-new-base-trusted-line.md).
# shellcheck disable=SC2034 # Read by find_base.sh, which sources this.
KOAN_TRUSTED_LINES="develop ci/rethink-v1"

# on_line <branch>: whether it is one of BRANCHES.
on_line() { [[ " $BRANCHES " == *" $1 "* ]]; }

# shellcheck source=scripts/ci/gh_api.sh
source "$(dirname "${BASH_SOURCE[0]}")/gh_api.sh"

# trusted_base_run <workflow file> <event> <head_branch> <head_sha>
# Succeeds when a run with these is a trusted build (above). Returns 1 when
# it is not, and 2 when GitHub couldn't be asked about the run's tag
# (gh_api has said why): that is neither yes nor no (#589).
trusted_base_run() {
  local workflow="$1" event="$2" branch="$3" sha="$4" ref type target rc
  if [[ $workflow == "$WORKFLOW" ]]; then
    on_line "$branch" && [[ $event == schedule || $event == workflow_dispatch ]]
    return
  fi
  [[ -n $RELEASE_WORKFLOW && $workflow == "$RELEASE_WORKFLOW" ]] || return 1
  [[ $event == push || $event == workflow_dispatch ]] || return 1
  if [[ $event == workflow_dispatch ]] && on_line "$branch"; then
    return 0
  fi
  # A tag name as release.yml accepts it; then the tag's commit (an
  # annotated tag's too) must be the run's. git/ref/ matches the name
  # exactly (git/refs/ would take a prefix).
  [[ $branch =~ ^v[0-9A-Za-z.-]+$ && $sha =~ ^[0-9a-f]{40}$ ]] || return 1
  # No such tag (404): not trusted.
  ref="$(gh_api "repos/$GH_REPO/git/ref/tags/$branch" \
    --jq '.object.type + " " + .object.sha')" || {
    rc=$?
    ((rc == GH_API_NOT_FOUND)) && return 1
    return 2
  }
  read -r type target <<<"$ref"
  if [[ $type == tag ]]; then
    ref="$(gh_api "repos/$GH_REPO/git/tags/$target" \
      --jq '.object.type + " " + .object.sha')" || {
      rc=$?
      ((rc == GH_API_NOT_FOUND)) && return 1
      return 2
    }
    read -r type target <<<"$ref"
  fi
  [[ $type == commit && $target == "$sha" ]]
}
