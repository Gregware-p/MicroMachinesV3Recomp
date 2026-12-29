#!/usr/bin/env bash
# Self-compile kit (setup host, no game code) for Micro Machines V3 Recompiled.
# The zip holds the runtime setup host, the framework sources/emitters and
# OpenBIOS; the player's first start generates the game C from their own disc
# and builds it locally. Nothing disc-derived is packaged.
#
# The setup also compiles the boot loader and the five race programs listed in
# aot/overlays.json, so that the first race is ready. The intro and the front
# ends are not in that list (RetroPortingToolKit/psxrecomp#1130): the kit's
# runtime compiles them in the background and caches them.
#
# Usage (repo root, fresh clone with submodules, no generated/):
#   scripts/package_setup_kit.sh [linux-x64|windows-x64|macos-arm64]
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "${ROOT}"
ARTIFACT="${1:-linux-x64}"
# Two programs in one kit, one per disc (CMakeLists.txt). The framework's packager takes one; the second is added to its zip below.
EXE=Micro_Machines_V3
EXE2=Micro_Machines_V3_USA
if [[ -d generated || -d generated-usa ]]; then
  echo "error: generated/ or generated-usa/ exists; package the kit from a clean checkout" >&2
  exit 1
fi
host_cmake_args=()
if [[ "$(uname -s)" == Darwin ]]; then
  # The framework packaging scripts need bash 4+; macOS ships bash 3.2.
  if (( BASH_VERSINFO[0] < 4 )); then
    echo "error: bash 4+ needed (macOS ships 3.2): brew install bash, then run" >&2
    echo "  \"\$(brew --prefix)/bin/bash\" $0 $*" >&2
    exit 1
  fi
  # The kit must start on a Mac without Homebrew: link SDL3 in from the
  # pinned source, and leave out the optional Homebrew OpenSSL (a portable
  # SHA-256 is used instead) and FreeType/HarfBuzz (colour emoji only).
  export MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-13.0}"
  host_cmake_args+=(
    -DCMAKE_OSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET}"
    -DCMAKE_DISABLE_FIND_PACKAGE_SDL3=ON
    -DCMAKE_DISABLE_FIND_PACKAGE_OpenSSL=ON
    -DCMAKE_DISABLE_FIND_PACKAGE_Freetype=ON
  )
fi
# SKIP_BUILD=1: package an existing build-recompiler/ + build-ci/ (CI builds
# them in its own steps, e.g. llvm-mingw emitters on Windows).
if [[ "${SKIP_BUILD:-0}" != 1 ]]; then
  psxrecomp/tools/ci/build_emitters.sh --build-dir build-recompiler
  cmake -S . -B build-ci -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DPSX_SETUP_WIZARD=ON -DPSXRECOMP_FORCE_SETUP_HOST=ON -DPSX_SDL_BACKEND=SDL3 \
    ${host_cmake_args[@]+"${host_cmake_args[@]}"}
  cmake --build build-ci
fi
if [[ "$(uname -s)" == Darwin ]]; then
  # Refuse a kit that would only start where Homebrew libraries are installed.
  if otool -L "build-ci/${EXE}" "build-ci/${EXE2}" build-recompiler/psxrecomp-game \
       build-recompiler/psxrecomp-bios 2>/dev/null | grep -E '/opt/homebrew/|/usr/local/'; then
    echo "error: the kit links Homebrew libraries (listed above)" >&2
    exit 1
  fi
fi
args=()
for f in CMakeLists.txt game.toml "${EXE2}.game.toml" game_options.toml VERSION codegen_setup.c codegen_setup_usa.c \
         codegen_setup.h psx_symbols.h symbols.toml catalog_identity.json \
         disc_probe.json README.md LICENSE .recomp.json assets/psxrecomp.ico \
         assets/psxrecomp.png aot/overlays.json aot/overlays-usa.json; do
  args+=(--project-file "$f")
done
# tools/hfr prepares the High Frame Rate sources when the player's build is configured.
# tools/assets makes an HD texture pack from the player's disc (mmv3_hdpack.py).
# aot/hfr is the High Frame Rate package that aot/overlays.json names: without
# it the setup stops at "generate".
args+=(--project-dir seeds --project-dir tools/hfr --project-dir tools/assets --project-dir aot/hfr)
MMV3_RELEASE_VERSION="$(cat VERSION)" psxrecomp/tools/package_setup_host.sh \
  --build-dir build-ci --artifact "${ARTIFACT}" \
  --zip-prefix MicroMachinesV3Recomp --exe-name "${EXE}" \
  --display-name "Micro Machines V3 Recompiled" \
  --recompiler-build build-recompiler --version-env MMV3_RELEASE_VERSION \
  --exclude-dev-mods \
  --disc-hint "your legally owned Micro Machines V3 (Europe) disc, SLES-00016, CUE/BIN" \
  "${args[@]}"
ZIP="dist/MicroMachinesV3Recomp-$(cat VERSION)-${ARTIFACT}.zip"
SECOND="build-ci/${EXE2}"; [[ -f "${SECOND}.exe" ]] && SECOND="${SECOND}.exe"
zip -q -j "${ZIP}" "${SECOND}"
# The framework base tracks a stale staged overlay toolchain under
# psxrecomp/overlay_toolchain/, with an MSYS2-built psxrecomp-game.exe and
# psxrecomp-bios.exe whose libstdc++/libgcc DLLs are not shipped. Nothing in
# the kit uses them: rebuild stages the overlay toolchain beside the product
# from psxrecomp/recompiler/build. Drop them from every kit.
STRAY=(psxrecomp/overlay_toolchain/psxrecomp-game.exe psxrecomp/overlay_toolchain/psxrecomp-bios.exe)
present=()
for f in "${STRAY[@]}"; do
  if unzip -Z1 "${ZIP}" "${f}" >/dev/null 2>&1; then present+=("${f}"); fi
done
if (( ${#present[@]} )); then
  zip -q -d "${ZIP}" "${present[@]}"
  echo "removed from the kit: ${present[*]}"
fi
# The setup reads these from the player's folder, and no disc is there to test it in CI.
for f in "${EXE2}" "${EXE2}.game.toml" seeds/usa_funcs.txt aot/overlays.json aot/overlays-usa.json aot/hfr/*; do
  if [[ "$f" == "${EXE2}" ]] && ! unzip -Z1 "${ZIP}" "$f" >/dev/null 2>&1; then f="${EXE2}.exe"; fi
  unzip -Z1 "${ZIP}" "${f}" >/dev/null 2>&1 || { echo "error: ${f} is not in the kit" >&2; exit 1; }
done
# The European setup program's mods. A second program built into the same folder once wiped them (mods/bundled is staged per program).
for f in mods/preloaded/packages/mmv3.*/ ; do id="$(basename "$f")"
  unzip -Z1 "${ZIP}" "mods/bundled/${id}/*" >/dev/null 2>&1 || { echo "error: mods/bundled/${id} is not in the kit" >&2; exit 1; }
done
unzip -Z1 "${ZIP}" "mods/bundled/mmv3.high-frame-rate/*" >/dev/null 2>&1 || { echo "error: mods/bundled/mmv3.high-frame-rate is not in the kit" >&2; exit 1; }
