# SPDX-FileCopyrightText: 2026 VCFG contributors
# SPDX-License-Identifier: GPL-2.0-or-later AND MIT

# Local build/runtime image for this shadPS4 fork (GPL-2.0-or-later).
# Adapted from the MIT-licensed vcfg pipeline L2 Dockerfile.
#   stage deps     compilers and -dev packages (source is bind-mounted by build.sh, nothing copied in)
#   stage runtime  shared libs + Xvfb + Mesa lavapipe (software Vulkan) + the compiled binary from the context
ARG UBUNTU=ubuntu:24.04

FROM ${UBUNTU} AS deps
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      ca-certificates git cmake ninja-build build-essential clang-19 clang-tools-19 lld-19 libstdc++-14-dev python3 pkg-config \
      libx11-dev libxext-dev libwayland-dev libdecor-0-dev libxkbcommon-dev libxcursor-dev libxi-dev libxss-dev \
      libxtst-dev libxrandr-dev libxfixes-dev libasound2-dev libpulse-dev libopenal-dev libudev-dev libevdev-dev \
      libssl-dev zlib1g-dev libedit-dev libjack-dev libsndio-dev libvulkan-dev libpng-dev uuid-dev \
 && rm -rf /var/lib/apt/lists/*

FROM ${UBUNTU} AS runtime
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      xvfb xauth mesa-vulkan-drivers libvulkan1 vulkan-tools \
      libx11-6 libxext6 libwayland-client0 libwayland-cursor0 libwayland-egl1 libdecor-0-0 libxkbcommon0 \
      libxcursor1 libxi6 libxss1 libxtst6 libxrandr2 libxfixes3 libasound2t64 libpulse0 libopenal1 libudev1 \
      libevdev2 libssl3t64 zlib1g libedit2 libjack-jackd2-0 libsndio7.0 libpng16-16t64 libuuid1 \
 && rm -rf /var/lib/apt/lists/*
ENV VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json \
    VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json
# with-xvfb CMD...: start Xvfb on :99 and run CMD with DISPLAY set.
RUN printf '%s\n' '#!/bin/sh' \
      'Xvfb :99 -screen 0 1920x1080x24 -nolisten tcp >/tmp/xvfb.log 2>&1 &' \
      'i=0; while [ ! -e /tmp/.X11-unix/X99 ] && [ $i -lt 50 ]; do sleep 0.2; i=$((i+1)); done' \
      'export DISPLAY=:99' 'exec "$@"' > /usr/local/bin/with-xvfb \
 && chmod +x /usr/local/bin/with-xvfb
COPY shadps4 /opt/shadps4/shadps4
COPY REVISION /opt/shadps4/REVISION
WORKDIR /work
ENTRYPOINT ["/opt/shadps4/shadps4"]
