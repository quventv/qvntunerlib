# Sourced by the Ubuntu 22.04 builder, including its image's POSIX shell steps.

# Prints the parallel jobs the builder affords: one per core, at most one per 1.5 GiB of available memory.
qvn_build_jobs() {
    qvn_jobs=$(nproc) || return 1
    qvn_jobs_memory=$(awk '/^MemAvailable:/ { print int($2 / 1572864) }' /proc/meminfo) || return 1
    if [ "$qvn_jobs_memory" -lt "$qvn_jobs" ]; then qvn_jobs=$qvn_jobs_memory; fi
    if [ "$qvn_jobs" -lt 1 ]; then qvn_jobs=1; fi
    printf '%s\n' "$qvn_jobs"
}
