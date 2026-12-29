# Use the modern official Microsoft C++ Ubuntu 26.04 C++ base image.
#
# Keep this on the same Ubuntu release as the CI runners. The workflow uses
# `runs-on: ubuntu-latest`, which GitHub repoints to each new LTS, and the
# compilers come from that release's apt archive: 26.04 gives gcc 15 and
# clang 21, where 24.04 gave gcc 13 and clang 18. A container on an older
# release cannot reproduce the warnings a newer compiler adds, and several of
# those are fatal here (-Werror on the ratchet set in code/CMakeLists.txt).
FROM mcr.microsoft.com/devcontainers/cpp:dev-ubuntu26.04

# This line is for ARM64, specifically on MacOS. If you don't need it, just comment it out (though it likely doesn't hurt you).
RUN if [ "$(uname -m)" = "aarch64" ]; then \
	echo "Executing ARM64 uid/gid modification"; \
	groupmod --gid 501 vscode && usermod --uid 501 --gid 501 vscode && chown -R 501:501 /home/vscode; \
	fi

RUN apt-get update && export DEBIAN_FRONTEND=noninteractive \
    && apt-get -y install --no-install-recommends \
    gcc \
    g++ \
    git \
    gdb \
    clang \
    clang-tools \
	clangd \
	clang-format \
    mariadb-server \
    libmariadb-dev \
    libmariadb-dev-compat \
    cmake \
    ninja-build \
    valgrind