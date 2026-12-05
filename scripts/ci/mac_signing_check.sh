#!/usr/bin/env bash
# macOS CI: helpers of the signing checks (mac-signing-check.yml).
#
#   scripts/ci/mac_signing_check.sh dummy-app <dest dir>
#   scripts/ci/mac_signing_check.sh check-image <.dmg> [<signer SHA-1>]
#
# dummy-app: makes <dest dir>/Koan.app, a copy of /usr/bin/true with an
#   Info.plist that carries the version VERSION wants, so mac_package.sh
#   (KOAN_PACKAGE_APP) passes its version check on it, and a nested
#   "Koan Framework.framework" like the real app's. With KOAN_NIGHTLY=1 the
#   version is this commit's nightly version (koan_version.py --nightly), as
#   a develop nightly's. Prints app=<path> (and writes it to $GITHUB_OUTPUT
#   when set).
# check-image: mounts the .dmg read-only and runs the checks users' Macs
#   would: codesign --verify --deep --strict on the app in it. With a
#   SHA-1 it also requires the app, nested code included, to be signed by
#   that certificate (codesign -R 'certificate leaf = H"<sha1>"'), and its
#   designated requirement to name it, so every release is the same app to
#   macOS. codesign writes `certificate root = H"<sha1>"` for the release
#   certificate and `certificate leaf = H"<sha1>"` for the throwaway one
#   (both self-signed, so the root is the leaf): both pin the same
#   certificate.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"

dummy_app() {
  local dest="${1:?usage: $0 dummy-app <dest dir>}" app plist chromium nightly=()
  local version short bundle
  [[ ${KOAN_NIGHTLY:-0} != 1 ]] || nightly=(--nightly)
  chromium="$(sed -n 1p "$ROOT/CHROMIUM_VERSION")"
  # The versions first, each its own command, so that a failure stops here
  # (inside a plutil argument it would leave an empty string for
  # mac_package.sh to trip on). ${a[@]+"${a[@]}"}: macOS's bash 3.2 calls an
  # empty array unbound under set -u.
  version="$(python3 -I "$ROOT/src/version/koan_version.py" show full ${nightly[@]+"${nightly[@]}"})"
  short="$(python3 -I "$ROOT/src/version/koan_version.py" show short)"
  bundle="$(python3 -I "$ROOT/src/version/koan_version.py" show bundle --chromium "$chromium")"
  app="$dest/Koan.app"
  plist="$app/Contents/Info.plist"
  mkdir -p "$app/Contents/MacOS"
  cp /usr/bin/true "$app/Contents/MacOS/Koan"
  plutil -create xml1 "$plist"
  plutil -insert CFBundleExecutable -string Koan "$plist"
  plutil -insert CFBundleIdentifier -string dev.koan.Koan.ci-check "$plist"
  plutil -insert CFBundlePackageType -string APPL "$plist"
  plutil -insert KoanVersion -string "$version" "$plist"
  plutil -insert CFBundleShortVersionString -string "$short" "$plist"
  plutil -insert CFBundleVersion -string "$bundle" "$plist"
  # A nested framework laid out like the real one (Versions/A, Current and
  # the top-level links): the Widevine VMP step looks for its binary, and
  # codesign --deep has to sign it with the same identity.
  local fw="$app/Contents/Frameworks/Koan Framework.framework"
  mkdir -p "$fw/Versions/A/Resources"
  cp /usr/bin/true "$fw/Versions/A/Koan Framework"
  plutil -create xml1 "$fw/Versions/A/Resources/Info.plist"
  plutil -insert CFBundleExecutable -string "Koan Framework" "$fw/Versions/A/Resources/Info.plist"
  plutil -insert CFBundleIdentifier -string dev.koan.Koan.ci-check.framework "$fw/Versions/A/Resources/Info.plist"
  plutil -insert CFBundlePackageType -string FMWK "$fw/Versions/A/Resources/Info.plist"
  ln -s A "$fw/Versions/Current"
  ln -s "Versions/Current/Koan Framework" "$fw/Koan Framework"
  ln -s Versions/Current/Resources "$fw/Resources"
  echo "app=$app"
  [[ -z ${GITHUB_OUTPUT:-} ]] || echo "app=$app" >> "$GITHUB_OUTPUT"
}

check_image() {
  local dmg="${1:?usage: $0 check-image <.dmg> [<signer SHA-1>]}" want="${2:-}"
  local mnt app req rc=0
  mnt="$(mktemp -d)"
  hdiutil attach -nobrowse -readonly -mountpoint "$mnt" "$dmg" > /dev/null
  app="$(find "$mnt" -maxdepth 1 -name '*.app' | head -n 1)"
  codesign --verify --deep --strict --verbose=2 "$app" || rc=$?
  req="$(codesign -d -r- "$app" 2>&1)" || rc=$?
  printf '%s\n' "$req"
  if ((rc == 0)) && [[ -n $want ]]; then
    want="$(printf '%s' "$want" | tr '[:upper:]' '[:lower:]')"
    if ! codesign --verify --deep --strict -R="certificate leaf = H\"$want\"" "$app"; then
      echo "the app is not signed by the certificate $want" >&2
      rc=1
    elif ! printf '%s\n' "$req" | grep -Eq "certificate (leaf|root) = H\"$want\""; then
      echo "the app's designated requirement does not name the certificate $want" >&2
      rc=1
    fi
  fi
  hdiutil detach "$mnt" > /dev/null
  rmdir "$mnt"
  return "$rc"
}

case "${1:-}" in
  dummy-app) shift; dummy_app "$@" ;;
  check-image) shift; check_image "$@" ;;
  *) echo "usage: $0 dummy-app <dest dir> | check-image <.dmg> [<sha1>]" >&2; exit 2 ;;
esac
