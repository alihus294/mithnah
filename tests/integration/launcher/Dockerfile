# mithnah-launcher-wine: the mithnah-wine image (Wine 6.0.3, 32-bit prefix set to Windows 7) plus the Ubuntu 22.04 i686 MinGW-w64
# cross compiler, so the launcher and a fake app can be built and run under Wine on a Linux box with no Windows toolchain.
# Source of the compiler: the Ubuntu 22.04 archive (package g++-mingw-w64-i686, GCC 10-win32, mingw-w64 8.0), installed with apt from
# the image's configured official Ubuntu mirrors. This is NOT the shipping toolchain (official Qt MinGW 8.1.0); the shipping build of the
# launcher runs on the Windows CI runner. Build:
#   docker build -f tests/integration/launcher/Dockerfile -t mithnah-launcher-wine tests/integration/launcher
FROM mithnah-wine:latest
ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends g++-mingw-w64-i686 binutils-mingw-w64-i686 \
    && rm -rf /var/lib/apt/lists/* \
    && i686-w64-mingw32-g++ --version | head -1 \
    && dpkg-query -W g++-mingw-w64-i686 binutils-mingw-w64-i686 mingw-w64-i686-dev
WORKDIR /work
