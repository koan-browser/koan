#!/usr/bin/env bash
# Checks a published nightly the way an installed nightly will see it (#763).
#
#   scripts/ci/check_published_nightly.sh <owner/repo> <tag> <platform>
#       [<the previous nightly's koan-update.json>]
#
# Fetches https://github.com/<repo>/releases/download/<tag>/koan-update.json,
# the rolling tag's address that the nightly channel reads (macos.yml: tag
# nightly, mac-arm64; linux.yml: nightly-linux, linux-x86_64), checks that it
# is that nightly's (update_manifest.py check-nightly), downloads the file
# its URL names, and verifies the file and the signatures with the committed
# nightly public key (src/browser/updates/koan_update_nightly_public_key.txt).
# So the URL in the manifest resolves to the file it signs, after the tag was
# deleted and made again.
#
# With the previous nightly's manifest (the one this nightly replaced), it
# also says, as a warning in the step summary, when the new nightly's version
# is not newer than that one's: installed nightlies would not update to it.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
usage="usage: $0 <owner/repo> <tag> <platform> [<previous koan-update.json>]"
REPO="${1:?$usage}"
TAG="${2:?$usage}"
PLATFORM="${3:?$usage}"
PREVIOUS="${4:-}"
PUBLIC_KEY="${KOAN_NIGHTLY_PUBLIC_KEY_FILE:-$ROOT/src/browser/updates/koan_update_nightly_public_key.txt}"
manifest_tool=(python3 -I "$ROOT/scripts/ci/update_manifest.py")

work="$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/koan-nightly-check.XXXXXX")"
trap 'rm -rf "$work"' EXIT
fetch() {
  curl -fsSL --retry 5 --retry-delay 10 --retry-all-errors -o "$2" "$1"
}
# A string in a JSON file, by its keys: jget <file> <key>... ("" if missing).
jget() {
  python3 -I -c 'import json, sys
value = json.load(open(sys.argv[1]))
for key in sys.argv[2:]:
  value = value.get(key, "") if isinstance(value, dict) else ""
print(value if isinstance(value, str) else "")' "$@"
}

fetch "https://github.com/$REPO/releases/download/$TAG/koan-update.json" "$work/koan-update.json"
"${manifest_tool[@]}" check-nightly --manifest "$work/koan-update.json" \
  --repo "$REPO" --tag "$TAG" --platform "$PLATFORM"
version="$(jget "$work/koan-update.json" version)"
url="$(jget "$work/koan-update.json" platforms "$PLATFORM" url)"
commit="$(jget "$work/koan-update.json" platforms "$PLATFORM" flatpak_commit)"
fetch "$url" "$work/file"
# ${a[@]+"${a[@]}"}: bash 3.2 (macOS) calls an empty array unbound under set -u.
commit_args=()
[[ -z $commit ]] || commit_args=(--flatpak-commit "$commit")
"${manifest_tool[@]}" verify --channel nightly --manifest "$work/koan-update.json" \
  --file "$work/file" --platform "$PLATFORM" --public-key-file "$PUBLIC_KEY" \
  ${commit_args[@]+"${commit_args[@]}"}
echo "$TAG: $version, $url"

if [[ -s $PREVIOUS ]]; then
  previous="$(jget "$PREVIOUS" version 2>/dev/null || true)"
  if [[ -n $previous ]] && ! "${manifest_tool[@]}" newer --version "$version" --than "$previous"; then
    message="The new nightly ($version) is not newer than the one it replaced ($previous): installed nightlies won't update to it."
    echo "::warning title=Nightly not newer::$message"
    [[ -z ${GITHUB_STEP_SUMMARY:-} ]] || echo "$message" >> "$GITHUB_STEP_SUMMARY"
  fi
fi
