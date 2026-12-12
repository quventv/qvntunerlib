#!/usr/bin/env bash
# What each preset of the Linux builder builds and runs. Sourced by build-linux-docker.sh and build-linux-jammy.sh.

# Layers of the library that the coverage summary reports, in the order of the dependency direction.
qvn_coverage_layers=(domain application adapters delivery host session server cabi)

# Sets what a preset does.
# $1: gcc, gcc-check, gcc-asan, gcc-tsan, gcc-coverage or gcc-docs.
# Sets preset_cmake (the preset of CMakePresets.json it configures), preset_stage (the stage of the image it runs in, which
# the Dockerfile names), preset_dir (the build folder under the revision's work folder), preset_build_type (empty keeps the
# preset's own), preset_timeout (seconds a test may run), preset_divisor (the build jobs divided by it run tests at once),
# preset_package (1 to package the payload) and preset_coverage (1 to report the coverage of each layer), and the arrays
# preset_cmake_options (more cache entries), preset_targets (targets built after the whole build) and preset_ctest_filter
# (what narrows the tests).
qvn_preset_plan() {
    preset_cmake=${1:-} preset_stage=release preset_cmake_options=() preset_targets=() preset_ctest_filter=()
    case "${1:-}" in
        gcc) preset_dir=build preset_build_type=Release preset_timeout=90 preset_divisor=1 preset_package=1 preset_coverage=0 preset_cmake_options=(-DQVN_TEST_SHARDS=4) ;;
        gcc-check) preset_cmake=gcc preset_dir=build-gcc-check preset_build_type=Release preset_timeout=90 preset_divisor=1 preset_package=0 preset_coverage=0 preset_cmake_options=(-DQVN_TEST_SHARDS=3) ;;
        gcc-asan) preset_dir=build-gcc-asan preset_build_type= preset_timeout=300 preset_divisor=2 preset_package=0 preset_coverage=0 preset_cmake_options=(-DQVN_TEST_SHARDS=4 -DQVN_SHARD_TIMEOUT=1800 -DQVN_CASE_TIMEOUT=300) ;;
        gcc-tsan) preset_dir=build-gcc-tsan preset_build_type= preset_timeout=900 preset_divisor=4 preset_package=0 preset_coverage=0 preset_cmake_options=(-DQVN_TEST_SHARDS=4 -DQVN_SHARD_TIMEOUT=5400 -DQVN_CASE_TIMEOUT=900) ;;
        gcc-coverage)
            preset_stage=coverage preset_dir=build-gcc-coverage preset_build_type= preset_timeout=300 preset_divisor=1
            preset_package=0 preset_coverage=1 ;;
        gcc-docs)
            preset_cmake=gcc preset_stage=docs preset_dir=build-gcc-docs preset_build_type=Release preset_timeout=900 preset_divisor=1
            preset_package=0 preset_coverage=0 preset_cmake_options=(-DQVN_REQUIRE_DOCS=ON) preset_targets=(docs)
            preset_ctest_filter=(-L '^package$' --no-tests=error) ;;
        *) echo "Unsupported builder preset '${1:-}'" >&2; return 64 ;;
    esac
}

# Prints how many tests run at once: the build jobs divided by the preset's divisor, at least one.
# $1: the build jobs. $2: the divisor.
qvn_preset_test_jobs() {
    local jobs=$(( $1 / $2 ))
    (( jobs >= 1 )) || jobs=1
    printf '%s\n' "$jobs"
}

# Exports the options that make a sanitizer error end the test that met it.
# $1: the preset.
qvn_preset_environment() {
    case "${1:-}" in
        gcc-asan)
            export ASAN_OPTIONS=detect_leaks=1:detect_stack_use_after_return=1:strict_string_checks=1:halt_on_error=1
            export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ;;
        gcc-tsan) export TSAN_OPTIONS=halt_on_error=1:second_deadlock_stack=1:suppressions=/src/tests/tsan.supp ;;
        gcc|gcc-check|gcc-coverage|gcc-docs) ;;
        *) echo "Unsupported builder preset '${1:-}'" >&2; return 64 ;;
    esac
}
