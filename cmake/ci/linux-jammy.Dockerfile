FROM ubuntu:22.04@sha256:b000e69a50ff940390233025e7a337fb8469b509e2334fa4d018ac30f3e18cdb

ARG TARGETARCH
ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates curl git zip unzip pkg-config software-properties-common gnupg dirmngr build-essential \
    autoconf autoconf-archive automake libtool make bison flex python3 patchelf binutils \
    libicu-dev libssl-dev libkrb5-3 zlib1g-dev && \
    add-apt-repository -y ppa:ubuntu-toolchain-r/test && apt-get update && \
    apt-get install -y --no-install-recommends \
      gcc-16=16-20260315-1ubuntu1~22~ppa1 g++-16=16-20260315-1ubuntu1~22~ppa1 && \
    rm -rf /var/lib/apt/lists/*

RUN set -eux; \
    case "$TARGETARCH" in \
      amd64) cmake_arch=x86_64; cmake_sha=83b71181fb62b4fe8f26067a9321448572e7a43bd04ff6c7f54a24c33698f16d; \
             pwsh_arch=x64; pwsh_sha=c89d9c682d2c403dfe726f3df948e359675235a5bd6fab535776de69729ca0cb; \
             ninja_zip=ninja-linux.zip; ninja_sha=6f98805688d19672bd699fbbfa2c2cf0fc054ac3df1f0e6a47664d963d530255 ;; \
      arm64) cmake_arch=aarch64; cmake_sha=3bec208f11ed96c173032eeaf97937c54dd246acefee22acd7794a6b4e70d536; \
             pwsh_arch=arm64; pwsh_sha=e59c89776eaa59790d44b3edd14277435225ab08b6e7603763101b89de83d935; \
             ninja_zip=ninja-linux-aarch64.zip; ninja_sha=5c25c6570b0155e95fce5918cb95f1ad9870df5768653afe128db822301a05a1 ;; \
      *) echo "Unsupported builder architecture '$TARGETARCH'" >&2; exit 64 ;; \
    esac; \
    curl --fail --location --retry 2 "https://github.com/Kitware/CMake/releases/download/v4.5.1/cmake-4.5.1-linux-${cmake_arch}.tar.gz" -o /tmp/cmake.tar.gz; \
    echo "${cmake_sha}  /tmp/cmake.tar.gz" | sha256sum --check; \
    mkdir -p /opt/cmake; tar -xzf /tmp/cmake.tar.gz -C /opt/cmake --strip-components=1; rm /tmp/cmake.tar.gz; \
    curl --fail --location --retry 2 "https://github.com/PowerShell/PowerShell/releases/download/v7.7.0/powershell-7.7.0-linux-${pwsh_arch}.tar.gz" -o /tmp/pwsh.tar.gz; \
    echo "${pwsh_sha}  /tmp/pwsh.tar.gz" | sha256sum --check; \
    mkdir -p /opt/pwsh; tar -xzf /tmp/pwsh.tar.gz -C /opt/pwsh; chmod +x /opt/pwsh/pwsh; rm /tmp/pwsh.tar.gz; \
    curl --fail --location --retry 2 "https://github.com/ninja-build/ninja/releases/download/v1.12.1/${ninja_zip}" -o /tmp/ninja.zip; \
    echo "${ninja_sha}  /tmp/ninja.zip" | sha256sum --check; \
    mkdir -p /opt/ninja; unzip -q /tmp/ninja.zip -d /opt/ninja; chmod +x /opt/ninja/ninja; rm /tmp/ninja.zip

ENV PATH="/opt/cmake/bin:/opt/ninja:/opt/pwsh:${PATH}"
ENV CC=gcc-16 CXX=g++-16 LC_ALL=C.UTF-8 TSDUCK=/usr
ENV QVN_CONTAINER_BASE_DIGEST=sha256:b000e69a50ff940390233025e7a337fb8469b509e2334fa4d018ac30f3e18cdb

COPY tsduck-revision /opt/tsduck-pinned-revision
COPY build-jobs.sh /opt/qvn-build-jobs.sh
RUN set -eux; \
    . /opt/qvn-build-jobs.sh; \
    jobs=$(qvn_build_jobs); \
    revision=$(tr -d '[:space:]' < /opt/tsduck-pinned-revision); \
    git clone --filter=blob:none --no-checkout https://github.com/quventv/tsduck.git /tmp/tsduck; \
    git -C /tmp/tsduck checkout --detach "$revision"; \
    test "$(git -C /tmp/tsduck rev-parse HEAD)" = "$revision"; \
    cd /tmp/tsduck; \
    # The GCC 16 snapshot reports a false array-bounds warning inside libstdc++'s shared_ptr; TSDuck builds with -Werror.
    # From the environment, since TSDuck's makefiles append their include folders to this variable.
    export CXXFLAGS_EXTRA=-Wno-error=array-bounds; \
    make -j"$jobs" CC=gcc-16 CXX=g++-16 NODEKTEC=1 NODTAPI=1 NOHIDES=1 NOVATEK=1 NOCURL=1 NOPCSC=1 NOOPENSSL=1 NOZLIB=1 NOSRT=1 NORIST=1 NOJAVA=1 NOPYTHON=1 NOEDITLINE=1 NOHWACCEL=1; \
    # NODOC: the HTML guides need asciidoctor, and the licences are installed without them.
    make install NODOC=1 CC=gcc-16 CXX=g++-16 NODEKTEC=1 NODTAPI=1 NOHIDES=1 NOVATEK=1 NOCURL=1 NOPCSC=1 NOOPENSSL=1 NOZLIB=1 NOSRT=1 NORIST=1 NOJAVA=1 NOPYTHON=1 NOEDITLINE=1 NOHWACCEL=1; \
    git rev-parse HEAD > /opt/tsduck-revision; ldconfig; cd /; rm -rf /tmp/tsduck
WORKDIR /src
