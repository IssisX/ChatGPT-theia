#!/usr/bin/env bash
# Keep the NDK's compiler for established shader bytes. Its old glslang
# exhausts memory on spatial.comp; compile that source using the verified,
# pinned shaderc 2025.2 package instead.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
ndk="${ANDROID_NDK_HOME:-${ANDROID_HOME:?Set ANDROID_HOME or ANDROID_NDK_HOME}/ndk/27.2.12479018}"
ndk_glslc="$ndk/shader-tools/linux-x86_64/glslc"
test -x "$ndk_glslc"
out="$root/app/src/main/assets/shaders"
mkdir -p "$out"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mirror=https://deb.debian.org/debian/pool/main/s/shaderc
curl -fLsS --retry 2 "$mirror/glslc_2025.2-1_amd64.deb" -o "$work/glslc.deb"
curl -fLsS --retry 2 "$mirror/libshaderc1_2025.2-1_amd64.deb" -o "$work/libshaderc1.deb"
(
  cd "$work"
  printf '%s\n' \
    'e05374965709159303041b104d4a26022d6ac5eb8296450364d66ae864a20367  glslc.deb' \
    '2a67c8f784c65e1aa0d251819c020917405b490fbb543c6a73a52a631e476463  libshaderc1.deb' | sha256sum -c -
  dpkg-deb -x glslc.deb compiler
  dpkg-deb -x libshaderc1.deb compiler
)
cd "$root/app/src/main/shaders"
for source in *.vert *.frag *.comp; do
  if [[ "$source" == spatial.comp ]]; then
    LD_LIBRARY_PATH="$work/compiler/usr/lib/x86_64-linux-gnu" "$work/compiler/usr/bin/glslc" -c "$source" -o "$out/$source.spv"
  else
    "$ndk_glslc" -c "$source" -o "$out/$source.spv"
  fi
done
sha256sum "$out/"*.spv
