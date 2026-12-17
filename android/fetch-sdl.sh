#!/bin/sh
# Fetches the SDL3 source used for both the Java glue and the native build, at the release the
# shared engine pins for Android (engine/gt3r/android/fetch-sdl.sh), into android/third_party/SDL.
#   android/fetch-sdl.sh        SDL 3.4 for the phone/tablet APK (third_party/SDL)
#   android/fetch-sdl.sh --xr   SDL's development branch with SDL_GPU's OpenXR support (third_party/SDL-xr),
#                               for a Meta Quest VR app (android/README.md "Meta Quest")
set -e
cd "$(dirname "$0")"
engine=../engine/gt3r/android/fetch-sdl.sh
TAG=$(sed -n 's/^TAG=//p' "$engine")
XR_COMMIT=$(sed -n 's/^XR_COMMIT=//p' "$engine")
if [ -z "$TAG" ] || [ -z "$XR_COMMIT" ]; then
  echo "Could not read SDL's version from $engine (git submodule update --init?)" >&2
  exit 1
fi
if [ "$1" = "--xr" ]; then
  if [ ! -d third_party/SDL-xr ]; then
    git init -q third_party/SDL-xr
    git -C third_party/SDL-xr fetch -q --depth 1 https://github.com/libsdl-org/SDL.git "$XR_COMMIT"
    git -C third_party/SDL-xr checkout -q FETCH_HEAD
  fi
  exit 0
fi
if [ ! -d third_party/SDL ]; then
  git clone --depth 1 --branch "$TAG" https://github.com/libsdl-org/SDL.git third_party/SDL
fi
# The shared engine's change to SDL: the Vulkan device keeps its pipelines in a file between runs (GpuOptions::pipeline_cache).
# Then the Vulkan objects behind SDL's (sdl-gt3r-vulkan-interop.patch), for the GPU time per pass and Arm ASR. The app's
# build.gradle applies both as well when they are missing.
# Last, a fragment shading rate per pipeline (sdl-gt3r-shading-rate.patch: the engine's GT3R_VRS=1).
# (A later patch changes lines next to an earlier one's: the last one found in the tree counts for those before it.)
todo=""
for patch in ../../../engine/gt3r/cmake/patches/sdl-gt3r-shading-rate.patch ../../../engine/gt3r/cmake/patches/sdl-gt3r-vulkan-interop.patch \
             ../../../engine/gt3r/android/sdl-pipeline-cache.patch; do # (last first)
  git -C third_party/SDL apply --reverse --check --ignore-whitespace "$patch" 2>/dev/null && break
  todo="$patch $todo"
done
for patch in $todo; do
  git -C third_party/SDL apply --ignore-whitespace "$patch"
done
