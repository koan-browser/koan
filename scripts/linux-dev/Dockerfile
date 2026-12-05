# Koan's Linux build and test environment, for building on a Mac (Apple
# Silicon) in an x86-64 container under Rosetta: Chromium's Linux toolchain is
# x86-64 only. The base is LinuxServer's webtop: a real XFCE desktop streamed
# to the browser with Selkies (WebRTC) on http://localhost:3000, where Koan
# runs. See scripts/linux-dev/koan-dev.sh.
FROM ghcr.io/linuxserver/webtop:ubuntu-xfce

ENV DEBIAN_FRONTEND=noninteractive
# Building: depot_tools and Chromium bring their own compilers and sysroot, so
# little is needed here. Branding calls ImageMagick 7's `magick`; Ubuntu ships
# 6, whose `convert` does the same here (as scripts/ci/linux_runner_setup.sh
# does).
RUN apt-get update && apt-get install -y --no-install-recommends \
      ca-certificates curl file git gnupg imagemagick librsvg2-bin locales \
      lsb-release pkg-config python3 python3-venv sudo xz-utils zstd \
    && rm -rf /var/lib/apt/lists/* \
    && printf '#!/bin/sh\nexec convert "$@"\n' > /usr/local/bin/magick \
    && chmod +x /usr/local/bin/magick
# Running Koan: Chromium's runtime libraries (most come with the desktop).
RUN apt-get update && apt-get install -y --no-install-recommends \
      libasound2t64 libatk-bridge2.0-0t64 libgbm1 libgtk-3-0t64 libnss3 \
      libxkbcommon0 libxshmfence1 libxss1 fonts-noto-core fonts-noto-color-emoji \
    && rm -rf /var/lib/apt/lists/*
# The repo is bind-mounted from the Mac and owned by another uid.
RUN git config --system --add safe.directory '*'
