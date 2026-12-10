# Sourced by the Ubuntu 22.04 builder when it runs, not by its image, whose steps read image-jobs.sh.
. "$(dirname "${BASH_SOURCE[0]}")/image-jobs.sh"

# Prints the parallel jobs a run affords: the jobs of the machine shared by the runs that go on together (QVN_PARALLEL_RUNS, one
# by default), at least one.
qvn_build_jobs() {
    qvn_runs=${QVN_PARALLEL_RUNS-1}
    case "$qvn_runs" in ''|*[!0-9]*|0) return 1 ;; esac
    qvn_jobs=$(qvn_machine_jobs) || return 1
    qvn_jobs=$(( qvn_jobs / qvn_runs ))
    if [ "$qvn_jobs" -lt 1 ]; then qvn_jobs=1; fi
    printf '%s\n' "$qvn_jobs"
}
