#!/bin/bash
# Run the fork's shadps4 under Xvfb in the image; all inputs mounted read-only.
#   run.sh (--elf <eboot/elf> | --game <dir with eboot.bin>) --title CUSAxxxxx [--prx <plugin.prx>]...
#          [--seconds N] [--out <dir>] [--image <tag>] [--no-goldhen] [--gpu]
# --gpu: use the host AMD GPU through /dev/dri with Mesa RADV only (forces radeon_icd.json; not for NVIDIA/Intel) instead of llvmpipe (default). RADV's X11 WSI needs DRI3,
# which Xvfb lacks (no present queue, the emulator then dies with "XIO: fatal IO error ... :99"), so the software
# WSI path is forced with MESA_VK_WSI_DEBUG=sw.
# Each --prx is deployed as custom_modules/<title>/NN-<name>.prx (10, 20, ... in argument order), and
# SHADPS4_GOLDHEN=1 + SHADPS4_GOLDHEN_TITLE_ID=<title> are set (unless --no-goldhen).
# Output default: ~/.cache/vcfg-l2-fork/runs/<title>-<time>. Logs are copied to <out>/<title>/.
set -euo pipefail
CACHE=${VCFG_L2_CACHE:-$HOME/.cache/vcfg-l2-fork}
IMAGE=vcfg-l2-fork:latest; SECS=60; OUT=""; ELF=""; PRX=(); TITLE=""; GAME=""; GOLDHEN=1; GPU=0
read -r -a LIMITS <<< "${DOCKER_LIMITS:---cpus=2 --memory=4g --memory-swap=4g}"
while [ $# -gt 0 ]; do
  case "$1" in
    --elf) ELF=$2; shift 2;; --prx) PRX+=("$2"); shift 2;; --title) TITLE=$2; shift 2;;
    --seconds) SECS=$2; shift 2;; --out) OUT=$2; shift 2;; --game) GAME=$2; shift 2;; --image) IMAGE=$2; shift 2;;
    --no-goldhen) GOLDHEN=0; shift;; --gpu) GPU=1; shift;;
    *) echo "unknown argument $1"; exit 2;;
  esac
done
[[ "$TITLE" =~ ^CUSA[0-9]{5}$ ]] || { echo "--title must be CUSA and five digits"; exit 2; }
[ -n "$ELF" ] || [ -n "$GAME" ] || { echo "need --elf or --game"; exit 2; }
[ -z "$ELF" ] || [ -f "$ELF" ] || { echo "missing --elf: $ELF"; exit 2; }
[ -z "$GAME" ] || [ -f "$GAME/eboot.bin" ] || { echo "missing $GAME/eboot.bin"; exit 2; }
for p in "${PRX[@]}"; do [ -f "$p" ] || { echo "missing --prx: '$p'"; exit 2; }; done
OUT=$(realpath -m "${OUT:-$CACHE/runs/$TITLE-$(date +%Y%m%d-%H%M%S)}")
mkdir -p "$OUT/user/custom_modules/$TITLE"
# Pre-create the default users: a fresh home dir triggers a blocking save-migration message box.
for u in 1000 1001 1002 1003; do mkdir -p "$OUT/user/home/$u/savedata" "$OUT/user/home/$u/trophy" "$OUT/user/home/$u/inputs"; done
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
GPUARGS=()
if [ "$GPU" = 1 ]; then
  [ -d /dev/dri ] || { echo "--gpu: no /dev/dri on this host"; exit 2; }
  GPUARGS=(--device /dev/dri -e MESA_VK_WSI_DEBUG=sw
           -e VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/radeon_icd.json -e VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json)
  for g in $(stat -c %g /dev/dri/card* /dev/dri/renderD* 2>/dev/null | sort -u); do GPUARGS+=(--group-add "$g"); done
fi
echo "run $TITLE: target=${GAME:-$ELF} prx=[${PRX[*]}] goldhen=$GOLDHEN gpu=$GPU out=$OUT (${SECS}s)"
set +e
docker run --rm --init "${LIMITS[@]}" -u "$(id -u):$(id -g)" -e HOME=/tmp "${ENVS[@]}" "${GPUARGS[@]}" -w /work "${MOUNTS[@]}" \
  --entrypoint with-xvfb "$IMAGE" \
  timeout --signal=INT --kill-after=15 "$SECS" /opt/shadps4/shadps4 -g "$TARGET"
RC=$?
set -e
echo "emulator exit $RC (124 = stopped by --seconds timeout)"
mkdir -p "$OUT/$TITLE"
cp -f "$OUT"/user/log/* "$OUT/$TITLE/" 2>/dev/null || true
ls -la "$OUT/$TITLE"
