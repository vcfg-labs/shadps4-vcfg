#!/bin/bash
# SPDX-FileCopyrightText: 2026 VCFG contributors
# SPDX-License-Identifier: GPL-2.0-or-later

# Build the fork (bind-mounted, not cloned) in a limited container, then build the runtime image.
#   build.sh [--smoke-only]
# Env: VCFG_L2_CACHE (default ~/.cache/vcfg-l2-fork), L2_JOBS (default 2), DOCKER_LIMITS.
# Incremental: the build dir persists in $CACHE/build, so a re-run only recompiles changed files.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=$(cd "$HERE/.." && pwd)
CACHE=${VCFG_L2_CACHE:-$HOME/.cache/vcfg-l2-fork}
JOBS=${L2_JOBS:-2}
read -r -a LIMITS <<< "${DOCKER_LIMITS:---cpus=2 --memory=4g --memory-swap=4g}"
DEPS=vcfg-l2-fork-deps
IMAGE=vcfg-l2-fork:latest

need_ram() { local a; a=$(awk '/MemAvailable/ {print int($2/1048576)}' /proc/meminfo); free -g | sed -n 2p
  if [ "$a" -lt 4 ]; then echo "only ${a} GB RAM available (< 4 GB): stop"; exit 3; fi; }
U=(-u "$(id -u):$(id -g)" -e HOME=/tmp)

smoke() {
  echo "== smoke: $IMAGE"
  docker run --rm "${LIMITS[@]}" "${U[@]}" --entrypoint cat "$IMAGE" /opt/shadps4/REVISION
  docker run --rm "${LIMITS[@]}" "${U[@]}" --entrypoint sh "$IMAGE" \
    -c 'mkdir -p /tmp/user && cd /tmp && exec /opt/shadps4/shadps4 --help' | head -n 30
}
if [ "${1:-}" = "--smoke-only" ]; then smoke; exit 0; fi

mkdir -p "$CACHE/build" "$CACHE/ctx" "$CACHE/runs"
need_ram
echo "== deps image $DEPS"
docker build -q --memory=4g --memory-swap=4g -f "$HERE/Dockerfile" --target deps -t "$DEPS" "$HERE" >/dev/null

echo "== compile fork (jobs=$JOBS, build dir $CACHE/build)"
need_ram
docker run --rm "${LIMITS[@]}" "${U[@]}" -v "$SRC:/src:ro" -v "$CACHE/build:/build" "$DEPS" bash -euo pipefail -c "
  git config --global --add safe.directory '*'
  if [ ! -f /build/build.ninja ]; then
    cmake -S /src -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_C_COMPILER=clang-19 -DCMAKE_CXX_COMPILER=clang++-19 -DCMAKE_CXX_COMPILER_CLANG_SCAN_DEPS=/usr/bin/clang-scan-deps-19 \
      -DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld-19 -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF >/build/configure.log 2>&1 \
      || { tail -n 40 /build/configure.log; exit 1; }
  fi
  cmake --build /build --parallel $JOBS 2>&1 | tail -n 8
  test -x /build/shadps4
"
cp "$CACHE/build/shadps4" "$CACHE/ctx/shadps4"
{ git -C "$SRC" rev-parse HEAD; git -C "$SRC" status --short | head -n 20; } > "$CACHE/ctx/REVISION"
echo "== runtime image $IMAGE"
docker build -q --memory=4g --memory-swap=4g -f "$HERE/Dockerfile" --target runtime -t "$IMAGE" "$CACHE/ctx" >/dev/null
smoke
