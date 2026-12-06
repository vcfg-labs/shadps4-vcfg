#!/bin/bash
# Run the fork's shadps4 under Xvfb in the image; all inputs mounted read-only.
#   run.sh --elf <eboot/elf> --prx <plugin.prx> --title CUSAxxxxx [--seconds N] [--out <dir>] [--game <dump dir>] [--image <tag>]
# Output default: ~/.cache/vcfg-l2-fork/runs/<title>-<time>. Logs are copied to <out>/<title>/.
set -euo pipefail
CACHE=${VCFG_L2_CACHE:-$HOME/.cache/vcfg-l2-fork}
IMAGE=vcfg-l2-fork:latest; SECS=60; OUT=""; ELF=""; PRX=""; TITLE=""; GAME=""
read -r -a LIMITS <<< "${DOCKER_LIMITS:---cpus=2 --memory=4g --memory-swap=4g}"
while [ $# -gt 0 ]; do
  case "$1" in
    --elf) ELF=$2; shift 2;; --prx) PRX=$2; shift 2;; --title) TITLE=$2; shift 2;;
    --seconds) SECS=$2; shift 2;; --out) OUT=$2; shift 2;; --game) GAME=$2; shift 2;; --image) IMAGE=$2; shift 2;;
    *) echo "unknown argument $1"; exit 2;;
  esac
done
[[ "$TITLE" =~ ^CUSA[0-9]{5}$ ]] || { echo "--title must be CUSA and five digits"; exit 2; }
for p in "$ELF" "$PRX"; do [ -f "$p" ] || { echo "missing input: '$p'"; exit 2; }; done
[ -z "$GAME" ] || [ -d "$GAME" ] || { echo "missing --game dir: $GAME"; exit 2; }
ELF=$(realpath "$ELF"); PRX=$(realpath "$PRX")
OUT=$(realpath -m "${OUT:-$CACHE/runs/$TITLE-$(date +%Y%m%d-%H%M%S)}")
mkdir -p "$OUT/user/custom_modules/$TITLE"
awk '/MemAvailable/ {exit !($2 >= 4*1048576)}' /proc/meminfo || { echo "less than 4 GB RAM available: stop"; exit 3; }

MOUNTS=(-v "$OUT/user:/work/user" -v "$ELF:/input/$(basename "$ELF"):ro"
        -v "$PRX:/work/user/custom_modules/$TITLE/$(basename "$PRX"):ro")
[ -z "$GAME" ] || MOUNTS+=(-v "$(realpath "$GAME"):/game:ro")
echo "run $TITLE: elf=$ELF prx=$PRX out=$OUT (${SECS}s)"
set +e
docker run --rm --init "${LIMITS[@]}" -u "$(id -u):$(id -g)" -e HOME=/tmp -w /work "${MOUNTS[@]}" \
  --entrypoint with-xvfb "$IMAGE" \
  timeout --signal=INT --kill-after=15 "$SECS" /opt/shadps4/shadps4 -g "/input/$(basename "$ELF")"
RC=$?
set -e
echo "emulator exit $RC (124 = stopped by --seconds timeout)"
mkdir -p "$OUT/$TITLE"
cp -f "$OUT"/user/log/*.txt "$OUT/$TITLE/" 2>/dev/null || true
ls -la "$OUT/$TITLE"
