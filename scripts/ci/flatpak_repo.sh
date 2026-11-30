#!/usr/bin/env bash
# Linux: adds a release's Flatpak to Koan's Flatpak repository (#638), and
# makes the release's .flatpak from it.
#
#   scripts/ci/flatpak_repo.sh <the build's .flatpak> <dest dir>
#
# The repository is an OSTree repository served by this repository's GitHub
# Pages (.github/workflows/flatpak-pages.yml). Each release is one commit of
# app/dev.koan.Koan/x86_64/<branch>, on top of the one before it (its
# parent), GPG-signed, with static deltas from the release before, and only
# KOAN_FLATPAK_KEEP releases before it kept. Koan in the Flatpak updates
# itself from it through Flatpak's portal, and only to the commit the
# release's signed koan-update.json names (koan_flatpak_update_logic.h).
#
# Writes, in <dest dir>:
#   Koan-<version>-x86_64.flatpak  the release's bundle: the new commit,
#       signed, naming the repository as its origin (--repo-url) with its
#       key (--gpg-keys), so installing it makes `flatpak update` and Koan
#       update from the repository.
#   koan-flatpak-repo.tar  the whole site for GitHub Pages: repo/ (the
#       OSTree repository, its summary signed), koan.flatpakrepo,
#       dev.koan.Koan.flatpakref, koan-flatpak-repo.asc (the public key),
#       index.html and release.txt.
# and prints commit=<the new commit> (also to $GITHUB_OUTPUT when set).
#
# Environment:
#   KOAN_FLATPAK_REPO_URL     the repository's URL, ending in /repo/
#       (https://koan-browser.github.io/koan/repo/; a local
#       http://127.0.0.1:<port>/repo/ to test).
#   KOAN_FLATPAK_PUBLIC_KEY   the repository's public key, ASCII-armored
#       (default scripts/ci/flatpak_repo_key.asc).
#   KOAN_FLATPAK_GPG_KEY_ID   the fingerprint of the signing key, which must
#       be the public key's, in GNUPGHOME (release.yml imports it there from
#       the KOAN_FLATPAK_GPG_KEY secret; a throwaway key to test).
#   KOAN_FLATPAK_PREVIOUS     optional: the previous release's
#       koan-flatpak-repo.tar. Without it the repository starts empty (the
#       first release that has one, or a test).
#   KOAN_FLATPAK_KEEP         releases kept before the new one (default 1).
#   KOAN_VERSION              the release's version (default: VERSION).
#   KOAN_FLATPAK_TAG          what release.txt says (default v<version>).
#
# Needs flatpak, ostree, gpg and tar. Nothing here needs a network.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
usage="usage: $0 <the build .flatpak> <dest dir>"
BUNDLE="${1:?$usage}"
DEST="${2:?$usage}"
APP_ID=dev.koan.Koan
for tool in flatpak ostree gpg tar; do
  command -v "$tool" >/dev/null || { echo "needs $tool" >&2; exit 1; }
done

url="${KOAN_FLATPAK_REPO_URL:?set KOAN_FLATPAK_REPO_URL}"
if [[ ! $url =~ ^https?://[^[:space:]]+/repo/$ ]]; then
  echo "KOAN_FLATPAK_REPO_URL must be an http(s) URL ending in /repo/: $url" >&2
  exit 1
fi
# The site's root, where the .flatpakrepo and .flatpakref are.
site_url="${url%repo/}"
key_id="${KOAN_FLATPAK_GPG_KEY_ID:?set KOAN_FLATPAK_GPG_KEY_ID}"
public_key="${KOAN_FLATPAK_PUBLIC_KEY:-$ROOT/scripts/ci/flatpak_repo_key.asc}"
keep="${KOAN_FLATPAK_KEEP:-1}"
[[ $keep =~ ^[0-9]+$ ]] || { echo "KOAN_FLATPAK_KEEP must be a number" >&2; exit 1; }
version="${KOAN_VERSION:-$(tr -d '[:space:]' < "$ROOT/VERSION")}"
tag="${KOAN_FLATPAK_TAG:-v$version}"
[[ -s $BUNDLE ]] || { echo "no bundle at $BUNDLE" >&2; exit 1; }
[[ -s $public_key ]] || {
  echo "no public key at $public_key (docs/RELEASING.md, \"Koan's Flatpak repository\")" >&2
  exit 1
}

work="$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/koan-flatpak-repo.XXXXXX")"
trap 'rm -rf "$work"' EXIT
site="$work/site"
repo="$site/repo"
mkdir -p "$site" "$DEST"

# The key: binary for Flatpak, and the signing key must be the published one
# (a secret that was replaced but not the committed key, or the reverse,
# would sign commits nobody's Flatpak accepts).
gpg --batch --yes --dearmor --output "$work/key.gpg" "$public_key"
fingerprints="$(gpg --batch --with-colons --show-keys "$work/key.gpg" |
  awk -F: '$1 == "fpr" { print $10 }')"
if [[ $(wc -l <<< "$fingerprints") != 1 ]]; then
  echo "$public_key must hold exactly one key" >&2
  exit 1
fi
primary="$(head -n 1 <<< "$fingerprints")"
if [[ ${key_id^^} != "$primary" ]]; then
  echo "KOAN_FLATPAK_GPG_KEY_ID ($key_id) isn't the key in $public_key ($primary)" >&2
  exit 1
fi
gpg --batch --list-secret-keys "$primary" > /dev/null || {
  echo "no secret key $primary in ${GNUPGHOME:-~/.gnupg}" >&2
  exit 1
}
sign=(--gpg-sign="$primary")
[[ -z ${GNUPGHOME:-} ]] || sign+=(--gpg-homedir="$GNUPGHOME")

echo "==> The repository"
if [[ -n ${KOAN_FLATPAK_PREVIOUS:-} ]]; then
  # Only its repo/: the rest of the site is made again below.
  mkdir "$work/previous"
  tar -xf "$KOAN_FLATPAK_PREVIOUS" -C "$work/previous"
  [[ -f $work/previous/repo/config ]] || {
    echo "no repo/ in $KOAN_FLATPAK_PREVIOUS" >&2
    exit 1
  }
  mv "$work/previous/repo" "$repo"
else
  ostree init --repo="$repo" --mode=archive-z2
fi

echo "==> The build"
ostree init --repo="$work/import" --mode=archive-z2
flatpak build-import-bundle --no-update-summary "$work/import" "$BUNDLE"
mapfile -t refs < <(cd "$work/import/refs/heads" && find app -type f)
if [[ ${#refs[@]} != 1 || ${refs[0]} != app/$APP_ID/x86_64/* ]]; then
  echo "expected one app/$APP_ID/x86_64 ref in $BUNDLE, found: ${refs[*]}" >&2
  exit 1
fi
ref="${refs[0]}"
branch="${ref##*/}"

echo "==> The release's commit of $ref"
previous="$(ostree --repo="$repo" rev-parse "$ref" 2>/dev/null || true)"
# On top of the previous release (its parent), so deltas and pruning follow
# the releases. Now, not the build's time: Flatpak refuses an update older
# than what is installed.
flatpak build-commit-from --no-update-summary "${sign[@]}" \
  --src-repo="$work/import" --src-ref="$ref" --timestamp=NOW \
  --subject="Koan $version" --body="$tag" "$repo" "$ref"
commit="$(ostree --repo="$repo" rev-parse "$ref")"
if [[ $commit == "$previous" ]]; then
  echo "no new commit: the repository has this build already" >&2
  exit 1
fi
parent="$(ostree --repo="$repo" rev-parse "$commit^" 2>/dev/null || true)"
[[ $parent == "$previous" ]] || {
  echo "the new commit's parent is '$parent', not '$previous'" >&2
  exit 1
}

echo "==> Deltas, pruning (keep $keep before it) and the signed summary"
flatpak build-update-repo "${sign[@]}" --generate-static-deltas --prune \
  --prune-depth="$keep" --title=Koan --default-branch="$branch" \
  --gpg-import="$work/key.gpg" "$repo"
# Signed with the published key: what Flatpak checks before it installs
# (OSTree reads the keys from trustedkeys.gpg).
mkdir -m 700 "$work/verify"
cp "$work/key.gpg" "$work/verify/trustedkeys.gpg"
if ! ostree --repo="$repo" show --gpg-homedir="$work/verify" "$commit" |
    grep -q 'Good signature'; then
  echo "the new commit's signature doesn't verify" >&2
  exit 1
fi

echo "==> The release's bundle"
name="Koan-$version-x86_64.flatpak"
flatpak build-bundle --repo-url="$url" --gpg-keys="$work/key.gpg" \
  --runtime-repo=https://dl.flathub.org/repo/flathub.flatpakrepo \
  "$repo" "$DEST/$name" "$APP_ID" "$branch"

echo "==> The site"
key_base64="$(base64 -w 0 "$work/key.gpg")"
cp "$public_key" "$site/koan-flatpak-repo.asc"
cat > "$site/koan.flatpakrepo" <<EOF
[Flatpak Repo]
Title=Koan
Url=$url
Homepage=https://github.com/koan-browser/koan
Comment=Koan, the browser, from its releases
GPGKey=$key_base64
EOF
cat > "$site/$APP_ID.flatpakref" <<EOF
[Flatpak Ref]
Title=Koan
Name=$APP_ID
Branch=$branch
Url=$url
SuggestRemoteName=koan
Homepage=https://github.com/koan-browser/koan
IsRuntime=false
RuntimeRepo=https://dl.flathub.org/repo/flathub.flatpakrepo
GPGKey=$key_base64
EOF
printf '%s\n' "$tag" > "$site/release.txt"
cat > "$site/index.html" <<EOF
<!doctype html>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width">
<title>Koan's Flatpak repository</title>
<h1>Koan's Flatpak repository</h1>
<p>Koan $version ($tag). Install it, with updates from here:</p>
<pre>flatpak install --user ${site_url}$APP_ID.flatpakref</pre>
<p>Or add the repository, then install Koan from it:</p>
<pre>flatpak remote-add --user --if-not-exists koan ${site_url}koan.flatpakrepo
flatpak install --user koan $APP_ID</pre>
<p><a href="https://github.com/koan-browser/koan/blob/develop/docs/USAGE.md#installing-the-linux-build">More</a>,
and the repository's <a href="koan-flatpak-repo.asc">key</a>.</p>
EOF
# GitHub Pages: at most 1 GB a site.
size="$(du -sb "$site" | cut -f1)"
echo "site: $((size / 1048576)) MB"
if (( size > 950 * 1048576 )); then
  echo "the site is over 950 MB; keep fewer releases (KOAN_FLATPAK_KEEP)" >&2
  exit 1
fi
tar -cf "$DEST/koan-flatpak-repo.tar" -C "$site" repo koan.flatpakrepo \
  "$APP_ID.flatpakref" koan-flatpak-repo.asc index.html release.txt

echo "commit=$commit"
[[ -z ${GITHUB_OUTPUT:-} ]] || {
  echo "commit=$commit"
  echo "file_name=$name"
} >> "$GITHUB_OUTPUT"
