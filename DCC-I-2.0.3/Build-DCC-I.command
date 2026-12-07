#!/bin/bash
set -euo pipefail
cd -P "$(dirname "$0")"
build_only=0
case "${1:-}" in "") ;; --build-only) build_only=1 ;; *) echo "Usage: bash Build-DCC-I.command [--build-only]"; exit 2 ;; esac
if [[ "$(uname -s)" != Darwin ]]; then echo "Run this macOS build on a Mac."; exit 1; fi
cmake_bin="$(command -v cmake || true)"
if [[ -z "$cmake_bin" && -x /Applications/CMake.app/Contents/bin/cmake ]]; then cmake_bin=/Applications/CMake.app/Contents/bin/cmake; fi
if [[ -z "$cmake_bin" ]]; then echo "Install CMake 3.22+: https://cmake.org/download/"; exit 1; fi
if ! xcrun --find clang++ >/dev/null 2>&1; then echo "Install Apple's tools: xcode-select --install"; exit 1; fi
build_dir="$PWD/build-mac-dcci"
# CMake and JUCE's nested helper caches contain absolute paths. Preserve the
# entire generated tree before configuring from a moved/renamed source folder.
dcci_cache_directory() {
  if [[ -d "$1" ]]; then (cd -P "$1" && pwd -P); else printf '%s\n' "$1"; fi
}
cache_file="$build_dir/CMakeCache.txt"
if [[ -f "$cache_file" ]]; then
  cache_source="$(sed -n 's/^CMAKE_HOME_DIRECTORY:INTERNAL=//p' "$cache_file")"
  cache_build="$(sed -n 's/^CMAKE_CACHEFILE_DIR:INTERNAL=//p' "$cache_file")"
  cache_source="${cache_source%$'\r'}"
  cache_build="${cache_build%$'\r'}"
  if [[ "$(dcci_cache_directory "$cache_source")" != "$PWD" || "$(dcci_cache_directory "$cache_build")" != "$(dcci_cache_directory "$build_dir")" ]]; then
    previous_base="$build_dir.previous-$(date +%Y%m%d-%H%M%S)"
    previous_build="$previous_base"
    previous_index=1
    while [[ -e "$previous_build" || -L "$previous_build" ]]; do
      previous_build="$previous_base-$previous_index"
      previous_index=$((previous_index + 1))
    done
    mv "$build_dir" "$previous_build"
    echo "Source or build folder moved/renamed; preserved the previous build: $previous_build"
    echo "Configuring a fresh build for: $PWD"
  fi
fi
patched_juce="$build_dir/juce-dcci-src"
if [[ ! -f "$patched_juce/modules/juce_core/juce_core.h" ]]; then
  mkdir -p "$patched_juce"
  tar -xzf "$PWD/vendor/JUCE-9.0.2.tar.gz" --strip-components=1 -C "$patched_juce"
fi
for patch in PatchJUCETrackIndex PatchJUCEAUResize PatchJUCENativeClipping PatchJUCEHostedWheel PatchJUCEMacLegacy; do
  "$cmake_bin" "-DDCCI_JUCE_SOURCE=$patched_juce" -P "Source/$patch.cmake"
done
echo "Configuring a universal Mac build: Intel macOS Sierra 10.12+, Apple silicon macOS Big Sur 11.0+."
# Explicit arguments also replace a previous machine-only/newer-OS cache.
"$cmake_bin" -S . -B "$build_dir" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=10.12 '-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64' \
  "-DFETCHCONTENT_SOURCE_DIR_JUCE=$patched_juce" -DDCCI_BUILD_TESTS=OFF
source_sha="$("$cmake_bin" "-DDCCI_PROJECT_DIR=$PWD" "-DDCCI_BUILD_DIR=$build_dir" -DDCCI_MODE=signature -P Source/VerifyDCCIBuild.cmake)"
echo "Building Poise Audio DCC-I 2.0.3: VST3, AU, app, isolated scanner and REAPER bridge..."
if "$cmake_bin" "-DDCCI_PROJECT_DIR=$PWD" "-DDCCI_BUILD_DIR=$build_dir" -DDCCI_MODE=check -P Source/VerifyDCCIBuild.cmake >/dev/null 2>&1; then
  echo "Current source and build outputs match; using the verified incremental build."
  "$cmake_bin" --build "$build_dir" --target DCCI_VST3 DCCI_AU DCCI_Standalone DCCIScanWorker DCCIReaperBridge --config Release --parallel 4
else
  echo "Source changed or old build outputs were found; cleaning compiled targets and rebuilding all five outputs."
  "$cmake_bin" --build "$build_dir" --clean-first --target DCCI_VST3 DCCI_AU DCCI_Standalone DCCIScanWorker DCCIReaperBridge --config Release --parallel 4
fi
for item in "VST3/DCC-I.vst3" "AU/DCC-I.component" "Standalone/DCC-I.app"; do
  if [[ ! -d "$build_dir/DCCI_artefacts/Release/$item" ]]; then echo "Missing output: $item"; exit 1; fi
done
worker="$build_dir/DCCIScanWorker_artefacts/Release/DCCIScanWorker"
"$worker" --self-test
"$cmake_bin" "-DDCCI_PROJECT_DIR=$PWD" "-DDCCI_BUILD_DIR=$build_dir" "-DDCCI_EXPECTED_SOURCE=$source_sha" -DDCCI_MODE=record -P Source/VerifyDCCIBuild.cmake
if [[ "$build_only" -eq 1 ]]; then echo "Build complete: $build_dir"; exit 0; fi
bash ./Create-DCC-I-Installer.command --use-build --install
