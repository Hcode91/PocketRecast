#!/usr/bin/env bash
# PocketRecast: what tools/android/macos/setup.sh does, for Ubuntu 24.04 (GitHub Actions).
# Android SDK pieces into BB_ANDROID_SDK, header-only packages into .local-deps/root/usr,
# ps4-pkg-tools into .local-deps/src. Nothing here comes from a game.
set -euo pipefail
cd -- "$(dirname -- "$0")/../../.."
root=$PWD

echo "== Ubuntu packages"
sudo apt-get update -q
sudo apt-get install -y -q ninja-build pkg-config glslang-tools robin-map-dev python3-pil ripgrep unzip \
    xz-utils >/dev/null

echo "== Android SDK in $BB_ANDROID_SDK"
sdkmanager=$(command -v sdkmanager || echo "$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager")
yes | "$sdkmanager" --sdk_root="$BB_ANDROID_SDK" --licenses >/dev/null 2>&1 || true
"$sdkmanager" --sdk_root="$BB_ANDROID_SDK" "ndk;29.0.14206865" "build-tools;35.0.0" "platforms;android-35" \
    | grep -v '^\[' || true
mkdir -p .local-deps/android
[[ -e .local-deps/android/sdk ]] || ln -s "$BB_ANDROID_SDK" .local-deps/android/sdk

echo "== Header-only packages in .local-deps/root/usr"
headers=$root/.local-deps/root/usr
mkdir -p "$headers/include" "$headers/share/cmake" "$headers/lib/cmake"
# Boost 1.92.0, as upstream: Ubuntu's 1.83 does not build with the NDK's newer libc++.
# Installed once into .local-deps/boost-1.92.0 (cached by the workflow) and linked in.
boost=$root/.local-deps/boost-1.92.0
if [[ ! -f $boost/include/boost/version.hpp ]]; then
    work=$(mktemp -d)
    curl -sfL --retry 3 -o "$work/boost.tar.xz" \
        https://github.com/boostorg/boost/releases/download/boost-1.92.0/boost-1.92.0-b2-nodocs.tar.xz
    tar -C "$work" -xJf "$work/boost.tar.xz"
    (cd "$work"/boost-1.92.0 && ./bootstrap.sh >/dev/null && ./b2 -q -d0 install --prefix="$boost" --with-system >/dev/null)
    rm -rf "$work"
fi
ln -sfn "$boost/include/boost" "$headers/include/boost"
for d in "$boost"/lib/cmake/*; do
    ln -sfn "$d" "$headers/lib/cmake/$(basename "$d")"
done
ln -sfn /usr/include/tsl "$headers/include/tsl"
robin=$(dirname "$(find /usr -name 'tsl-robin-mapConfig.cmake' -print -quit)")
ln -sfn "$robin" "$headers/share/cmake/tsl-robin-map"
src=$root/.local-deps/src
mkdir -p "$src"
# magic_enum 0.9.7, as upstream (newer versions reject enum_name(PM4ItOpcode)).
if [[ ! -f $headers/share/cmake/magic_enum/magic_enumConfigVersion.cmake ]]; then
    git -c advice.detachedHead=false clone -q --depth 1 --branch v0.9.7 \
        https://github.com/Neargye/magic_enum.git "$src/magic_enum"
    cmake -S "$src/magic_enum" -B "$src/magic_enum/build" -DCMAKE_INSTALL_PREFIX="$headers" \
        -DMAGIC_ENUM_OPT_BUILD_EXAMPLES=OFF -DMAGIC_ENUM_OPT_BUILD_TESTS=OFF >/dev/null
    cmake --install "$src/magic_enum/build" >/dev/null
fi
if [[ ! -d $headers/share/cmake/VulkanMemoryAllocator ]]; then
    git -c advice.detachedHead=false clone -q --depth 1 --branch v3.3.0 \
        https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git "$src/VulkanMemoryAllocator"
    cmake -S "$src/VulkanMemoryAllocator" -B "$src/VulkanMemoryAllocator/build" -DCMAKE_INSTALL_PREFIX="$headers" >/dev/null
    cmake --install "$src/VulkanMemoryAllocator/build" >/dev/null
fi

echo "== ps4-pkg-tools source (build_pkg_tool.sh)"
if [[ ! -f $src/ps4-pkg-tools/externals/cryptopp/cryptlib.h ]]; then
    [[ -d $src/ps4-pkg-tools/.git ]] || git clone -q https://github.com/xXJSONDeruloXx/ps4-pkg-tools.git "$src/ps4-pkg-tools"
    git -C "$src/ps4-pkg-tools" -c advice.detachedHead=false checkout -q 45baeda
    git -C "$src/ps4-pkg-tools" submodule update --init --recursive -q
fi
echo "Setup done."
