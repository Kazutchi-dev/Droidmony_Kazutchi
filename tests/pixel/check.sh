#!/bin/sh
# Linux host tests, with an optional check against the exact Pixel APK assets.
set -eu
cd "$(dirname "$0")/../.."
case ${1:-} in ''|--payload) ;; *) echo "usage: sh tests/pixel/check.sh [--payload]" >&2; exit 2 ;; esac
out=build/tests/pixel-host
mkdir -p "$out"
python3 tests/pixel/frames.py --test
python3 -B tests/pixel/present.py --test
python3 -B tests/pixel/gestures.py --test
python3 -B tests/pixel/report_test.py
"${CXX:-clang++}" -std=c++17 -O2 -Wall -Wextra tests/pixel/spots.cc -o "$out/spots"
"$out/spots" --check
"${CXX:-clang++}" -std=c++17 -O2 -Wall -Wextra tests/pixel/scroll_test.cc -o "$out/scroll"
"$out/scroll"
for test in gpu_backend present fence_copies metadata kv_retry bytes transport cadence handles performance_regression buffer_pool powervr_spirv display_lock wait_word vib_queue vib_wire listener_slot pcm_ring disp_packet; do
    "${CXX:-clang++}" -std=c++17 -pthread -Wall -Wextra -O2 "tests/${test}_test.cc" -o "$out/$test"
    "$out/$test"
done
vkheaders=${SYSROOT:-build/sysroot}/vulkan
if [ -f "$vkheaders/vulkan/vulkan.h" ]; then
    "${CXX:-clang++}" -std=c++17 -O2 -Wall -Wextra -I"$vkheaders" tests/recycle_test.cc -o "$out/recycle"
    "$out/recycle"
    if [ -f build/bridge/args.inc ]; then
        "${CXX:-clang++}" -std=c++20 -pthread -O2 -fno-exceptions -fno-rtti \
            -Ibuild/bridge -I"$vkheaders" -Idrivers/vkbridge -Idrivers -Iprotocol \
            -Wno-unused -Wno-missing-field-initializers -Wno-parentheses \
            tests/command_record_test.cc -o "$out/record"
        "$out/record"
    elif [ "${1:-}" = --payload ]; then
        echo 'Generate the Android Vulkan bridge before running --payload' >&2
        exit 1
    fi
elif [ "${1:-}" = --payload ]; then
    echo 'Prepare Vulkan headers for the renderer pool tests' >&2
    exit 1
fi
if [ "${1:-}" = --payload ]; then
    d=vendor/lib64
    # Use a fresh directory so that omitted drivers cannot pass from an older build.
    scratch=$(mktemp -d "$out/payload.XXXXXXXX")
    trap 'rm -rf "$scratch"' EXIT
    tar -xzf build/assets/msh.bin -C "$scratch" \
        root/$d/libdisplay_composer_vdi_impl.z.so \
        root/$d/passthrough/indirect/libdisplay_buffer_vdi_impl.z.so \
        root/$d/passthrough/vulkan.msh.so root/$d/passthrough/vulkan.lvp.so root/$d/passthrough/vulkan.g4.so
    javac -d "$scratch" tests/pixel/HelperReadyTest.java app/src/main/java/moe/n4tsu/ash/HelperReady.java
    java -cp "$scratch" moe.n4tsu.ash.HelperReadyTest
    javac -d "$scratch" tests/pixel/GuestLivenessTest.java app/src/main/java/moe/n4tsu/ash/GuestLiveness.java
    java -cp "$scratch" moe.n4tsu.ash.GuestLivenessTest "$scratch"
    javac -d "$scratch" tests/pixel/PixelPanelTest.java app/src/main/java/moe/n4tsu/ash/PixelPanel.java
    java -cp "$scratch" moe.n4tsu.ash.PixelPanelTest
    javac -d "$scratch" tests/pixel/PixelTouchTest.java app/src/main/java/moe/n4tsu/ash/PixelTouch.java
    java -cp "$scratch" moe.n4tsu.ash.PixelTouchTest
    javac -d "$scratch" tests/pixel/PixelGraphicsTest.java app/src/main/java/moe/n4tsu/ash/PixelGraphics.java
    java -cp "$scratch" moe.n4tsu.ash.PixelGraphicsTest "$scratch/root" build/assets/msh.bin.pixel
fi
