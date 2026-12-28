#!/usr/bin/env bash
# Sign a verified unsigned APK with the original owner-controlled key.
# Never use a fallback or debug signer.
set -euo pipefail
umask 077
if [[ $# != 2 ]]; then echo "Usage: sign-apk.sh UNSIGNED_APK OUTPUT_APK" >&2; exit 2; fi
: "${ANDROID_BUILD_TOOLS:?Set to an Android build-tools directory}"
: "${THEIA_KEYSTORE:?Supply the original private signing key}"
: "${THEIA_PASSWORD_FILE:?Supply the matching private password file}"
EXPECTED=2e595453085a0c4f9338606f67be265dc64f64513b733285d8aa250d43b6b1f6
input=$1
output=$2
[[ -f "$input" && ! -e "$output" ]] || { echo "Input missing or output already exists" >&2; exit 2; }
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
"$ANDROID_BUILD_TOOLS/zipalign" -p -f 4 "$input" "$work/aligned.apk"
"$ANDROID_BUILD_TOOLS/apksigner" sign --ks "$THEIA_KEYSTORE" --ks-key-alias theia --ks-pass "file:$THEIA_PASSWORD_FILE" --out "$work/signed.apk" "$work/aligned.apk"
verified=$("$ANDROID_BUILD_TOOLS/apksigner" verify --verbose --print-certs "$work/signed.apk")
actual=$(printf '%s\n' "$verified" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p')
[[ "$actual" == "$EXPECTED" ]] || { echo "Wrong signer; refusing to release" >&2; exit 1; }
"$ANDROID_BUILD_TOOLS/zipalign" -c -p 4 "$work/signed.apk"
"$ANDROID_BUILD_TOOLS/aapt2" dump badging "$work/signed.apk" | grep -E '^package: name=.com.issisx.theiadot.'
mv -- "$work/signed.apk" "$output"
echo "Verified original signer: $actual"
sha256sum "$output"
