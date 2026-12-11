# The compiler: GCC 16.2.0 built from its released sources, since the toolchain PPA holds only a March 2026
# snapshot for Jammy and publishes 16.2 for newer series alone. The archive is checked against a SHA-256 measured on
# the file ftp.gnu.org serves on 2026-12-10 and against its detached signature, which the GNU keyring must vouch for
# and which must come from the key GCC_SIGNER names (the release manager that signed 16.2.0).
FROM ubuntu:22.04@sha256:b000e69a50ff940390233025e7a337fb8469b509e2334fa4d018ac30f3e18cdb AS gcc
ARG DEBIAN_FRONTEND=noninteractive
ARG GCC_VERSION=16.2.0
ARG GCC_SHA256=e6738e29597f733270731aa90600f37ffdc045079dfc27ec7e8192cc81085c3e
ARG GCC_SIGNER=7F74F97C103468EE5D750B583AB00996FC26A641
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates curl build-essential xz-utils file gpgv \
    libgmp-dev libmpfr-dev libmpc-dev libisl-dev zlib1g-dev && \
    rm -rf /var/lib/apt/lists/*
# Only image-jobs.sh is copied here: a layer that builds the compiler depends on nothing that changes with the runs.
COPY image-jobs.sh /opt/qvn-ci/image-jobs.sh
RUN set -eux; \
    . /opt/qvn-ci/image-jobs.sh; \
    jobs=$(qvn_machine_jobs); \
    curl --fail --location --retry 2 "https://ftp.gnu.org/gnu/gcc/gcc-${GCC_VERSION}/gcc-${GCC_VERSION}.tar.xz" -o /tmp/gcc.tar.xz; \
    echo "${GCC_SHA256}  /tmp/gcc.tar.xz" | sha256sum --check; \
    curl --fail --location --retry 2 "https://ftp.gnu.org/gnu/gcc/gcc-${GCC_VERSION}/gcc-${GCC_VERSION}.tar.xz.sig" -o /tmp/gcc.tar.xz.sig; \
    curl --fail --location --retry 2 "https://ftp.gnu.org/gnu/gnu-keyring.gpg" -o /tmp/gnu-keyring.gpg; \
    gpgv --keyring /tmp/gnu-keyring.gpg --status-fd 1 /tmp/gcc.tar.xz.sig /tmp/gcc.tar.xz | grep -q "^\[GNUPG:\] VALIDSIG ${GCC_SIGNER} "; \
    rm /tmp/gcc.tar.xz.sig /tmp/gnu-keyring.gpg; \
    mkdir /tmp/gcc-source /tmp/gcc-build; \
    tar -xJf /tmp/gcc.tar.xz -C /tmp/gcc-source --strip-components=1; rm /tmp/gcc.tar.xz; \
    cd /tmp/gcc-build; \
    /tmp/gcc-source/configure --prefix=/opt/gcc-${GCC_VERSION} --program-suffix=-16 --with-gcc-major-version-only \
        --enable-languages=c,c++ --disable-multilib --disable-nls --enable-checking=release --enable-default-pie \
        --enable-linker-build-id --with-system-zlib --enable-threads=posix; \
    (make -s -j"$jobs" && make -s install-strip) > /tmp/gcc-make.log 2>&1 || { tail -n 300 /tmp/gcc-make.log; exit 1; }; \
    # The runtime exception and the licence of the libraries that ship in a payload.
    for notice in libstdc++6 libgcc-s1; do \
        mkdir -p "/opt/gcc-${GCC_VERSION}/share/doc/$notice"; \
        cat /tmp/gcc-source/COPYING3 /tmp/gcc-source/COPYING.RUNTIME > "/opt/gcc-${GCC_VERSION}/share/doc/$notice/copyright"; \
    done; \
    cd /; rm -rf /tmp/gcc-source /tmp/gcc-build /tmp/gcc-make.log

# The TSDuck sources: empty here, so the build script clones the fork. A local checkout at the pinned revision
# replaces this stage with `--build-context tsduck-source=<folder>`, which spares the network.
FROM scratch AS tsduck-source

FROM ubuntu:22.04@sha256:b000e69a50ff940390233025e7a337fb8469b509e2334fa4d018ac30f3e18cdb AS release

ARG TARGETARCH
ARG DEBIAN_FRONTEND=noninteractive
ARG GCC_VERSION=16.2.0
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates curl git zip unzip pkg-config gnupg dirmngr build-essential \
    autoconf autoconf-archive automake libtool make bison flex python3 patchelf binutils \
    libicu-dev libssl-dev libkrb5-3 zlib1g-dev libgmp10 libmpfr6 libmpc3 libisl23 && \
    rm -rf /var/lib/apt/lists/*

COPY --from=gcc /opt/gcc-${GCC_VERSION} /opt/gcc-${GCC_VERSION}
RUN printf '%s\n' "/opt/gcc-${GCC_VERSION}/lib64" "/opt/gcc-${GCC_VERSION}/lib" > /etc/ld.so.conf.d/00-gcc-16.conf && ldconfig

COPY tool-pins.sh /opt/qvn-ci/tool-pins.sh
RUN set -eux; \
    . /opt/qvn-ci/tool-pins.sh; \
    case "$TARGETARCH" in \
      amd64) machine=x86_64 ;; \
      arm64) machine=aarch64 ;; \
      *) echo "Unsupported builder architecture '$TARGETARCH'" >&2; exit 64 ;; \
    esac; \
    qvn_pin_tools "$machine"; \
    curl --fail --location --retry 2 "$cmake_url" -o /tmp/cmake.tar.gz; \
    echo "${cmake_sha}  /tmp/cmake.tar.gz" | sha256sum --check; \
    mkdir -p /opt/cmake; tar -xzf /tmp/cmake.tar.gz -C /opt/cmake --strip-components=1; rm /tmp/cmake.tar.gz; \
    curl --fail --location --retry 2 "$pwsh_url" -o /tmp/pwsh.tar.gz; \
    echo "${pwsh_sha}  /tmp/pwsh.tar.gz" | sha256sum --check; \
    mkdir -p /opt/pwsh; tar -xzf /tmp/pwsh.tar.gz -C /opt/pwsh; chmod +x /opt/pwsh/pwsh; rm /tmp/pwsh.tar.gz; \
    curl --fail --location --retry 2 "$ninja_url" -o /tmp/ninja.zip; \
    echo "${ninja_sha}  /tmp/ninja.zip" | sha256sum --check; \
    mkdir -p /opt/ninja; unzip -q /tmp/ninja.zip -d /opt/ninja; chmod +x /opt/ninja/ninja; rm /tmp/ninja.zip

ENV PATH="/opt/gcc-${GCC_VERSION}/bin:/opt/cmake/bin:/opt/ninja:/opt/pwsh:${PATH}"
ENV CC=gcc-16 CXX=g++-16 LC_ALL=C.UTF-8 TSDUCK=/usr QVN_GCC_DOC=/opt/gcc-${GCC_VERSION}/share/doc
ENV QVN_CONTAINER_BASE_DIGEST=sha256:b000e69a50ff940390233025e7a337fb8469b509e2334fa4d018ac30f3e18cdb

COPY tsduck-revision /opt/tsduck-pinned-revision
COPY image-jobs.sh build-tsduck-fork.sh /opt/qvn-ci/
RUN --mount=type=bind,from=tsduck-source,target=/mnt/tsduck set -eux; \
    mkdir /tmp/tsduck; \
    cp -a /mnt/tsduck/. /tmp/tsduck/; \
    bash /opt/qvn-ci/build-tsduck-fork.sh /tmp/tsduck /opt/tsduck-pinned-revision; \
    git -C /tmp/tsduck rev-parse HEAD > /opt/tsduck-revision; \
    rm -rf /tmp/tsduck
WORKDIR /src

# The image of the gcc-coverage preset: the release image and gcovr, which no other preset builds or runs. The release image
# above is the stage every other preset selects with --target release, so nothing here reaches it.
FROM release AS coverage
COPY gcovr-requirements.txt /opt/qvn-ci/gcovr-requirements.txt
RUN set -eux; \
    apt-get update && apt-get install -y --no-install-recommends python3-pip && rm -rf /var/lib/apt/lists/*; \
    python3 -m pip install --no-cache-dir --require-hashes --only-binary=:all: --no-deps --target /opt/gcovr \
        -r /opt/qvn-ci/gcovr-requirements.txt
ENV PYTHONPATH=/opt/gcovr

# The image of the gcc-docs preset: the release image and Doxygen, built once from its released sources, which the archive's
# SHA-256 (the one GitHub states for the release asset, and measured on the file on 2026-12-10) checks. Doxygen 1.9 is the
# least the build asks for; this is the newest release. No other preset builds or runs it.
FROM release AS docs
ARG DOXYGEN_VERSION=1.18.0
ARG DOXYGEN_TAG=Release_1_18_0
ARG DOXYGEN_SHA256=a1deed70a6785bbec95a2b2a9e419dc7f7b223a9d74a8644ae611c8e2dcdd354
RUN set -eux; \
    . /opt/qvn-ci/image-jobs.sh; \
    jobs=$(qvn_machine_jobs); \
    curl --fail --location --retry 2 "https://github.com/doxygen/doxygen/releases/download/${DOXYGEN_TAG}/doxygen-${DOXYGEN_VERSION}.src.tar.gz" -o /tmp/doxygen.tar.gz; \
    echo "${DOXYGEN_SHA256}  /tmp/doxygen.tar.gz" | sha256sum --check; \
    mkdir /tmp/doxygen-source /tmp/doxygen-build; \
    tar -xzf /tmp/doxygen.tar.gz -C /tmp/doxygen-source --strip-components=1; rm /tmp/doxygen.tar.gz; \
    cmake -S /tmp/doxygen-source -B /tmp/doxygen-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/opt/doxygen \
        -DCMAKE_C_COMPILER=gcc-16 -DCMAKE_CXX_COMPILER=g++-16 > /tmp/doxygen-build.log 2>&1 || { tail -n 100 /tmp/doxygen-build.log; exit 1; }; \
    (cmake --build /tmp/doxygen-build --parallel "$jobs" && cmake --install /tmp/doxygen-build --strip) >> /tmp/doxygen-build.log 2>&1 \
        || { tail -n 200 /tmp/doxygen-build.log; exit 1; }; \
    rm -rf /tmp/doxygen-source /tmp/doxygen-build /tmp/doxygen-build.log; \
    /opt/doxygen/bin/doxygen --version | grep -E "^${DOXYGEN_VERSION}( |$)"
ENV PATH="/opt/doxygen/bin:${PATH}"
