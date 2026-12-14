#!/usr/bin/env bash
# Cross-compiles the mod for arm64-v8a using the Android NDK.
# Usage: NDK=/path/to/android-ndk ./build.sh
set -euo pipefail
NDK=${NDK:?set NDK to your android-ndk directory}
HERE=$(cd "$(dirname "$0")" && pwd)
command -v "${NDK}/toolchains/llvm/prebuilt/linux-x86_64/bin/clang++" >/dev/null || {
  echo "clang++ not found under $NDK" >&2; exit 1; }

CC=${NDK}/toolchains/llvm/prebuilt/linux-x86_64/bin/clang++
SYSROOT=${NDK}/toolchains/llvm/prebuilt/linux-x86_64/sysroot

# Optional: point at a preloader-android checkout's include/ to compile the
# Testing module. Without it the mod builds unchanged and skips the menu.
MENU_FLAGS=()
STDLIB=(-static-libstdc++)
if [ -n "${MODMENU_INCLUDE:-}" ]; then
  MENU_FLAGS=(-DTOAST_HAS_MODMENU=1 -I "$MODMENU_INCLUDE")
  # Match the preloader's runtime so std::string/std::function cross the DSO
  # boundary on one libc++.
  STDLIB=()
fi

"$CC" --target=aarch64-linux-android24 --sysroot="$SYSROOT" \
  -std=c++20 -O2 -fPIC -shared -fvisibility=hidden -fvisibility-inlines-hidden \
  -I "$HERE/src" ${MENU_FLAGS[@]+"${MENU_FLAGS[@]}"} \
  "$HERE/src/main.cpp" "$HERE/src/detour.S" \
  -o "$HERE/libToastMessage.so" \
  -llog ${STDLIB[@]+"${STDLIB[@]}"} \
  -Wl,-soname,libToastMessage.so -Wl,-z,max-page-size=16384
echo "built $HERE/libToastMessage.so"
