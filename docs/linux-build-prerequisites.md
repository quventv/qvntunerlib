# Linux build prerequisites

- Ubuntu 26.04 x64, GCC 16 (`g++-16` distro build reports 16.0.1 experimental), CMake, Ninja, Git, curl, zip, unzip, pkg-config.
- TSDuck runtime and development packages: [runtime](https://github.com/tsduck/tsduck/releases/download/v3.45-4798/tsduck_3.45-4798.ubuntu26_amd64.deb), [development](https://github.com/tsduck/tsduck/releases/download/v3.45-4798/tsduck-dev_3.45-4798.ubuntu26_amd64.deb). Use existing Ubuntu package sources; no additional apt repository or signing key is required.
- Linux kernel headers of 5.15 or later (`linux-libc-dev`; Ubuntu 22.04 ships 5.15). The library names no symbol of the DVB header that 5.15 lacks: the numbers it needs are in its own tables, and only the test that compares them with the header reads the header, taking `SYS_DVBC2` where the build finds it.
- C++ dependencies resolve through `vcpkg.json` and its baseline. Build as an ordinary user with `CC=gcc-16 CXX=g++-16`.

## Resolved apt packages, Ubuntu 26.04 x64

| Package | Version |
|---|---|
| `comerr-dev` | `2.1-1.47.2-3ubuntu4` |
| `cpp-16-x86-64-linux-gnu` | `16-20260322-1ubuntu1` |
| `cpp-16` | `16-20260322-1ubuntu1` |
| `g++-16-x86-64-linux-gnu` | `16-20260322-1ubuntu1` |
| `g++-16` | `16-20260322-1ubuntu1` |
| `gcc-16-x86-64-linux-gnu` | `16-20260322-1ubuntu1` |
| `gcc-16` | `16-20260322-1ubuntu1` |
| `krb5-locales` | `1.22.1-2ubuntu4.3` |
| `krb5-multidev` | `1.22.1-2ubuntu4.3` |
| `libbrotli-dev` | `1.2.0-3ubuntu0.1` |
| `libbsd-dev` | `0.12.2-2build2` |
| `libcjson-dev` | `1.7.19-2` |
| `libcjson1` | `1.7.19-2` |
| `libcurl4-openssl-dev` | `8.18.0-1ubuntu2.8` |
| `libedit-dev` | `3.1-20251016-1` |
| `libevent-2.1-7t64` | `2.1.12-stable-10ubuntu0.3` |
| `libevent-core-2.1-7t64` | `2.1.12-stable-10ubuntu0.3` |
| `libgcc-16-dev` | `16-20260322-1ubuntu1` |
| `libgmp-dev` | `2:6.3.0+dfsg-5ubuntu2` |
| `libgmpxx4ldbl` | `2:6.3.0+dfsg-5ubuntu2` |
| `libgnutls-dane0t64` | `3.8.12-2ubuntu1.1` |
| `libgnutls-openssl27t64` | `3.8.12-2ubuntu1.1` |
| `libgnutls28-dev` | `3.8.12-2ubuntu1.1` |
| `libgssapi-krb5-2` | `1.22.1-2ubuntu4.3` |
| `libgssrpc4t64` | `1.22.1-2ubuntu4.3` |
| `libidn2-dev` | `2.3.8-4build1` |
| `libk5crypto3` | `1.22.1-2ubuntu4.3` |
| `libkadm5clnt-mit12` | `1.22.1-2ubuntu4.3` |
| `libkadm5srv-mit12` | `1.22.1-2ubuntu4.3` |
| `libkdb5-10t64` | `1.22.1-2ubuntu4.3` |
| `libkrb5-3` | `1.22.1-2ubuntu4.3` |
| `libkrb5-dev` | `1.22.1-2ubuntu4.3` |
| `libkrb5support0` | `1.22.1-2ubuntu4.3` |
| `libldap-dev` | `2.6.10+dfsg-1ubuntu5` |
| `libmbedcrypto16` | `3.6.5-0.1ubuntu2` |
| `libmbedtls-dev` | `3.6.5-0.1ubuntu2` |
| `libmbedtls21` | `3.6.5-0.1ubuntu2` |
| `libmbedx509-7` | `3.6.5-0.1ubuntu2` |
| `libmd-dev` | `1.1.0-2build4` |
| `libncurses-dev` | `6.6+20251231-1` |
| `libncurses6` | `6.6+20251231-1` |
| `libnghttp2-14` | `1.68.0-2ubuntu0.3` |
| `libnghttp2-dev` | `1.68.0-2ubuntu0.3` |
| `libp11-kit-dev` | `0.26.2-2` |
| `libpcsclite-dev` | `2.4.1-1` |
| `libpsl-dev` | `0.21.2-1.1build2` |
| `librist-dev` | `0.2.11+dfsg-1build1` |
| `librist4` | `0.2.11+dfsg-1build1` |
| `librtmp-dev` | `2.4+20151223.gitfa8646d.1-3` |
| `libsrt-openssl-dev` | `1.5.4-3` |
| `libsrt1.5-openssl` | `1.5.4-3` |
| `libssh2-1-dev` | `1.11.1-1ubuntu0.26.04.4` |
| `libssl-dev` | `3.5.5-1ubuntu3.8` |
| `libssl3t64` | `3.5.5-1ubuntu3.8` |
| `libstdc++-16-dev` | `16-20260322-1ubuntu1` |
| `libtasn1-6-dev` | `4.21.0-2` |
| `libunbound8` | `1.24.2-1ubuntu2.4` |
| `libusb-1.0-0-dev` | `2:1.0.29-2build1` |
| `libusb-1.0-0` | `2:1.0.29-2build1` |
| `libzstd-dev` | `1.5.7+dfsg-3ubuntu0.1` |
| `libzstd1` | `1.5.7+dfsg-3ubuntu0.1` |
| `nettle-dev` | `3.10.2-1` |
| `tsduck-dev` | `3.45-4798.ubuntu26` |
| `tsduck` | `3.45-4798.ubuntu26` |
| `zip` | `3.0-15ubuntu3.1` |
| `zstd` | `1.5.7+dfsg-3ubuntu0.1` |


## Configure and build (ordinary user)

```sh
export VCPKG_ROOT="$HOME/qvntuner-build/vcpkg" CC=gcc-16 CXX=g++-16 VCPKG_MAX_CONCURRENCY="$(nproc)"
cmake --preset gcc -B "$HOME/qvntuner-build/build" -DCMAKE_C_COMPILER=gcc-16 -DCMAKE_CXX_COMPILER=g++-16 -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build "$HOME/qvntuner-build/build" --parallel "$(nproc)"
ctest --test-dir "$HOME/qvntuner-build/build" --output-on-failure --timeout 90 --parallel
```

Use a separate out-of-tree build and vcpkg install directory per worker. This distribution compiler is experimental; it is not proof of the GCC 16.2.0 of the Linux builder.

The transport-enabled release uses the manifest `telemetry` feature (Sentry Native 0.17.7, transport only). The WSL focused proof without the unavailable SDK build uses `-DVCPKG_MANIFEST_NO_DEFAULT_FEATURES=ON -DQVN_SENTRY=OFF`; this does not prove the transport-enabled build of the Linux builder, whose image installs the autotools prerequisites of the unmodified port.

## Distribution build

- linux-x64 and linux-arm64 minimum glibc: 2.35 (Ubuntu 22.04 LTS).
- Builder: `cmake/ci/linux-jammy.Dockerfile` for `linux/amd64` and `linux/arm64` (pinned Ubuntu image index, GCC 16.2.0 built from its released sources and checked against a pinned SHA-256, CMake, Ninja and PowerShell per architecture with their versions and checksums in `cmake/ci/tool-pins.sh`, and the TSDuck fork revision of `cmake/ci/tsduck-revision`, built without libcurl and OpenSSL by `cmake/ci/build-tsduck-fork.sh`).
- Compiler: GCC 16.2.0, the release of the Windows reference. The toolchain PPA holds only a March 2026 snapshot of GCC 16 for Jammy and publishes 16.2 for newer Ubuntu series alone, so the image builds the compiler once (a bootstrap, an hour or more, kept as an image layer until the version changes). The archive is checked against a SHA-256 measured on the file `ftp.gnu.org` serves, since the release carries no checksum list, and against its detached signature, which the GNU keyring vouches for and which must come from the key of the release manager that signed 16.2.0 (7F74F97C103468EE5D750B583AB00996FC26A641, checked on 2026-12-10).
- Build entry point: `bash cmake/ci/build-linux-docker.sh <platform> <work> <revision>` from a clean checkout of the revision; it builds the image and runs `cmake/ci/build-linux-jammy.sh` in it with a writable private /work mount. An amd64 host builds `linux/arm64` under QEMU once its binfmt handler is registered. With `QVN_TSDUCK_SOURCE` naming a clean local clone of the TSDuck fork at the pinned revision, the image reads that clone instead of cloning the fork from GitHub. With `QVN_BUILD_CACHE` naming a folder kept between runs, the vcpkg checkout, its binary archives and its downloads live there instead of in the revision's work folder, so a later revision builds again only the ports whose inputs changed. With `QVN_PRESET` set to `gcc-asan` or `gcc-tsan` the builder compiles that sanitizer preset in `<revision>/build-<preset>` of the work folder, runs the tests with the sanitizer errors fatal (a wider timeout and fewer tests at once for ThreadSanitizer) and makes no package; the same revision may be run again, as nothing is shipped from it. With `gcc-coverage` it runs the tests and writes the coverage of `domain`, `application`, `adapters`, `delivery`, `host`, `session`, `server` and `cabi` to `coverage-<revision>.txt` in the work root, read with gcovr 8.9, which a stage of the image of its own installs from pinned wheels; no other preset builds or runs it. With `gcc-docs` it builds the documentation of the public headers with Doxygen required and runs the tests labelled `package`; Doxygen 1.18.0 is built from its released sources, checked against a SHA-256, in a stage of the image of its own. With `gcc-check` it runs the tests of the release build without packaging it. The `gcc-asan`, `gcc-tsan` and `gcc-docs` presets have run on this library with every test passing; `gcc-coverage` and `gcc-check` have no recorded run.
- Packaging rejects any required GLIBC symbol version above the declared minimum. The Ubuntu 26.04 development build is not a distributable Linux payload.
- Incremental runs: `QVN_INCREMENTAL=1` (off by default) keeps, for a preset that packages nothing, a source tree and a build folder under `<work>/incremental/<preset>`. The tree is a clone that the builder moves to the revision in place, so that only the files that changed are newer than the objects, and a clean status is asserted before and after the build; the build goes on from the previous one, and vcpkg, its tools and the home folder of the run stay there too. A preset that packages (`gcc`) is refused, since a release is built from a clean checkout in a folder of its own. Two runs of one preset do not go together (the second leaves with status 75); runs of different presets may, each given the number of runs in `QVN_PARALLEL_RUNS`, which divides the build jobs, for example `QVN_PARALLEL_RUNS=2 QVN_INCREMENTAL=1 QVN_PRESET=gcc-asan bash cmake/ci/build-linux-docker.sh linux/amd64 <work> <revision>` beside the same command with `gcc-tsan`. The source commit the build records is a compile definition of a few targets, so those alone are built again at each revision.
- The ThreadSanitizer run reads `tests/tsan.supp`, which suppresses three things, each with its reason in the file: the two functions of libhdhomerun that write and read its volatile stop flag of the video thread, which the library joins before it frees the object; the lock order of the name tables of TSDuck (`ts::Names::AllInstances`); and the control block of a `shared_ptr` or `weak_ptr` (`std::_Sp_counted_base`), whose fence ThreadSanitizer does not model. Nothing else is suppressed.
- The layer of the image that builds GCC copies one file only, `cmake/ci/image-jobs.sh` (the jobs of the machine), so that a change to the scripts of the runs, such as `build-jobs.sh`, never builds the compiler again; the contract test checks it.
- Builder runs use fresh revision-private tool, cache and build directories, except the incremental ones. The manifest records the pinned base digest, the built image ID and installed package versions; mutable APT/PPA repositories do not establish bit-for-bit reproducibility.
