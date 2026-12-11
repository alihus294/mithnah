# mithnah-qt-dev: Linux build/test image with official Qt 5.15.2 (gcc_64) from download.qt.io via aqtinstall. Used for local builds,
# the ASan+UBSan run and the PE audit. Same toolchain content as the Phase 0 spikes/env image (Docker reuses its layers).
# Build:  docker build -t mithnah-qt-dev tools/env
# Use:    docker run --rm --user "$(id -u):$(id -g)" -v "$PWD":/src mithnah-qt-dev bash -c \
#           'cmake -S /src -B /tmp/b -G Ninja && cmake --build /tmp/b && ctest --test-dir /tmp/b --output-on-failure'
# Sanitizers: add -DMITHNAH_SANITIZE=ON to the cmake configure step.
FROM ubuntu:22.04
ARG DEBIAN_FRONTEND=noninteractive
ARG AQT_VERSION=3.3.0
ARG QT_VERSION=5.15.2
RUN apt-get update && apt-get install -y --no-install-recommends \
      ca-certificates python3 python3-pip git curl p7zip-full \
      build-essential cmake ninja-build pkg-config \
      libgl1-mesa-dev libglu1-mesa-dev libxkbcommon-x11-0 libxkbcommon0 \
      libfontconfig1 libfreetype6 libdbus-1-3 libxcb1 libxcb-xinerama0 \
      libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-render-util0 libxcb-shape0 \
      libxcb-xkb1 libx11-xcb1 libglib2.0-0 \
      fonts-dejavu-core \
    && rm -rf /var/lib/apt/lists/*
RUN pip3 install --no-cache-dir "aqtinstall==${AQT_VERSION}" "pefile==2024.8.26" \
    && aqt install-qt linux desktop ${QT_VERSION} gcc_64 -O /opt/Qt \
    && ls /opt/Qt/${QT_VERSION}/gcc_64/lib/cmake | head -50
ENV QTDIR=/opt/Qt/${QT_VERSION}/gcc_64
ENV CMAKE_PREFIX_PATH=${QTDIR}
ENV PATH=${QTDIR}/bin:${PATH}
ENV LD_LIBRARY_PATH=${QTDIR}/lib
ENV QT_QPA_PLATFORM=offscreen
WORKDIR /src
