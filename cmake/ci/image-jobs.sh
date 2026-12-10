# Sourced by the steps of the builder image, which a change to the scripts of the runs must not reach: the file is copied before the
# compiler is built, so a change to it builds the compiler again. Keep it to what the image itself needs.

# Prints the parallel jobs the machine affords: one per core, at most one per 1.5 GiB of available memory, at least one.
qvn_machine_jobs() {
    qvn_jobs=$(nproc) || return 1
    qvn_jobs_memory=$(awk '/^MemAvailable:/ { print int($2 / 1572864) }' /proc/meminfo) || return 1
    if [ "$qvn_jobs_memory" -lt "$qvn_jobs" ]; then qvn_jobs=$qvn_jobs_memory; fi
    if [ "$qvn_jobs" -lt 1 ]; then qvn_jobs=1; fi
    printf '%s\n' "$qvn_jobs"
}