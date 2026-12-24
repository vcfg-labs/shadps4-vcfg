#!/bin/bash
# SPDX-FileCopyrightText: 2026 VCFG contributors
# SPDX-License-Identifier: GPL-2.0-or-later

# Run the fork's shadps4 under Xvfb in the image; all inputs mounted read-only.
#   run.sh (--elf <eboot/elf> | --game <dir with eboot.bin>) --title CUSAxxxxx [--prx <plugin.prx>]...
#          [--seconds N] [--out <dir>] [--image <tag>] [--no-goldhen] [--gpu] [--window] [--netpool [MB]]
# --gpu: use the host AMD GPU through /dev/dri with Mesa RADV only (forces radeon_icd.json; not for NVIDIA/Intel) instead of llvmpipe (default). RADV's X11 WSI needs DRI3,
# which Xvfb lacks (no present queue, the emulator then dies with "XIO: fatal IO error ... :99"), so the software
# WSI path is forced with MESA_VK_WSI_DEBUG=sw.
# --window: no Xvfb; the emulator window opens on the host X server ($DISPLAY, default :0) through
# /tmp/.X11-unix and $XAUTHORITY (default ~/.Xauthority). With --gpu the host server has DRI3, so the
# software WSI path is not forced.
# Each --prx is deployed as custom_modules/<title>/NN-<name>.prx (10, 20, ... in argument order), and
# SHADPS4_GOLDHEN=1 + SHADPS4_GOLDHEN_TITLE_ID=<title> are set (unless --no-goldhen).
# --netpool [MB]: the fork's built-in physhm creator makes a pool of MB (4/8/16/24/32, default 32) for the
# plugin's netpool service (SHADPS4_PHYSHM_POOL_MB), and <out>/user/data/bb_probe/netpool lists the title, as on the
# console. Needs GoldHEN mode. Without it the fork has no pool.
# Output default: ~/.cache/vcfg-l2-fork/runs/<title>-<time>. Logs are copied to <out>/<title>/.
set -euo pipefail
CACHE=${VCFG_L2_CACHE:-$HOME/.cache/vcfg-l2-fork}
IMAGE=vcfg-l2-fork:latest; SECS=60; OUT=""; ELF=""; PRX=(); TITLE=""; GAME=""; GOLDHEN=1; GPU=0; WINDOW=0; NETPOOL=""
read -r -a LIMITS <<< "${DOCKER_LIMITS:---cpus=2 --memory=4g --memory-swap=4g}"
while [ $# -gt 0 ]; do
  case "$1" in
    --elf) ELF=$2; shift 2;; --prx) PRX+=("$2"); shift 2;; --title) TITLE=$2; shift 2;;
    --seconds) SECS=$2; shift 2;; --out) OUT=$2; shift 2;; --game) GAME=$2; shift 2;; --image) IMAGE=$2; shift 2;;
    --no-goldhen) GOLDHEN=0; shift;; --gpu) GPU=1; shift;; --window) WINDOW=1; shift;;
    --netpool) if [[ "${2:-}" =~ ^[0-9]+$ ]]; then NETPOOL=$2; shift 2; else NETPOOL=32; shift; fi;;
    *) echo "unknown argument $1"; exit 2;;
  esac
done
[[ "$TITLE" =~ ^CUSA[0-9]{5}$ ]] || { echo "--title must be CUSA and five digits"; exit 2; }
[ -n "$ELF" ] || [ -n "$GAME" ] || { echo "need --elf or --game"; exit 2; }
[ -z "$ELF" ] || [ -f "$ELF" ] || { echo "missing --elf: $ELF"; exit 2; }
[ -z "$GAME" ] || [ -f "$GAME/eboot.bin" ] || { echo "missing $GAME/eboot.bin"; exit 2; }
for p in "${PRX[@]}"; do [ -f "$p" ] || { echo "missing --prx: '$p'"; exit 2; }; done
if [ -n "$NETPOOL" ]; then
  [[ "$NETPOOL" =~ ^(4|8|16|24|32)$ ]] || { echo "--netpool MB must be 4, 8, 16, 24 or 32"; exit 2; }
  [ "$GOLDHEN" = 1 ] || { echo "--netpool needs GoldHEN mode (drop --no-goldhen)"; exit 2; }
fi
OUT=$(realpath -m "${OUT:-$CACHE/runs/$TITLE-$(date +%Y%m%d-%H%M%S)}")
mkdir -p "$OUT/user/custom_modules/$TITLE"
# Pre-create the default users: a fresh home dir triggers a blocking save-migration message box.
for u in 1000 1001 1002 1003; do mkdir -p "$OUT/user/home/$u/savedata" "$OUT/user/home/$u/trophy" "$OUT/user/home/$u/inputs"; done
if [ -n "$NETPOOL" ]; then
  mkdir -p "$OUT/user/data/bb_probe"; printf '%s\n' "$TITLE" > "$OUT/user/data/bb_probe/netpool"
fi
awk '/MemAvailable/ {exit !($2 >= 4*1048576)}' /proc/meminfo || { echo "less than 4 GB RAM available: stop"; exit 3; }

MOUNTS=(-v "$OUT/user:/work/user")
if [ -n "$GAME" ]; then
  MOUNTS+=(-v "$(realpath "$GAME"):/game:ro"); TARGET=/game/eboot.bin
else
  ELF=$(realpath "$ELF"); MOUNTS+=(-v "$ELF:/input/$(basename "$ELF"):ro"); TARGET=/input/$(basename "$ELF")
fi
i=10
for p in "${PRX[@]}"; do
  MOUNTS+=(-v "$(realpath "$p"):/work/user/custom_modules/$TITLE/$i-$(basename "$p"):ro"); i=$((i + 10))
done
ENVS=()
[ "$GOLDHEN" = 0 ] || ENVS=(-e SHADPS4_GOLDHEN=1 -e "SHADPS4_GOLDHEN_TITLE_ID=$TITLE")
[ -z "$NETPOOL" ] || ENVS+=(-e "SHADPS4_PHYSHM_POOL_MB=$NETPOOL")
GPUARGS=()
if [ "$GPU" = 1 ]; then
  [ -d /dev/dri ] || { echo "--gpu: no /dev/dri on this host"; exit 2; }
  GPUARGS=(--device /dev/dri -e VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/radeon_icd.json -e VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json)
  [ "$WINDOW" = 1 ] || GPUARGS+=(-e MESA_VK_WSI_DEBUG=sw)
  for g in $(stat -c %g /dev/dri/card* /dev/dri/renderD* 2>/dev/null | sort -u); do GPUARGS+=(--group-add "$g"); done
fi
ENTRY=(--entrypoint with-xvfb "$IMAGE" timeout)
if [ "$WINDOW" = 1 ]; then
  XDISP=${DISPLAY:-:0}; XAUTH=${XAUTHORITY:-$HOME/.Xauthority}
  [ -S "/tmp/.X11-unix/X${XDISP#*:}" ] || { echo "--window: no X socket for $XDISP"; exit 2; }
  [ -f "$XAUTH" ] || { echo "--window: missing Xauthority $XAUTH"; exit 2; }
  MOUNTS+=(-v /tmp/.X11-unix:/tmp/.X11-unix:ro -v "$XAUTH:/tmp/.Xauthority:ro")
  ENVS+=(-e "DISPLAY=$XDISP" -e XAUTHORITY=/tmp/.Xauthority)
  ENTRY=(--hostname "$(hostname)" --entrypoint timeout "$IMAGE")
fi
echo "run $TITLE: target=${GAME:-$ELF} prx=[${PRX[*]}] goldhen=$GOLDHEN gpu=$GPU window=$WINDOW netpool=${NETPOOL:-off} out=$OUT (${SECS}s)"
# No core dumps: the emulator maps so much memory that one dump can fill the disk and outlast --kill-after.
set +e
docker run --rm --init --ulimit core=0 "${LIMITS[@]}" -u "$(id -u):$(id -g)" -e HOME=/tmp "${ENVS[@]}" "${GPUARGS[@]}" -w /work "${MOUNTS[@]}" \
  "${ENTRY[@]}" --signal=INT --kill-after=15 "$SECS" /opt/shadps4/shadps4 -g "$TARGET"
RC=$?
set -e
echo "emulator exit $RC (124 = stopped by --seconds timeout)"
mkdir -p "$OUT/$TITLE"
cp -f "$OUT"/user/log/* "$OUT/$TITLE/" 2>/dev/null || true
ls -la "$OUT/$TITLE"
