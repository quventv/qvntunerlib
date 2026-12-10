#!/usr/bin/env bash
# Proves that build-linux-docker.sh leaves with the status of the container build.
# Exits 77 where the checkout is not clean, since the script refuses one.
set -euo pipefail
src=$(cd "$(dirname "$0")/../.." && pwd)
revision=$(git -C "$src" rev-parse HEAD)
if [[ -n "$(git -C "$src" status --porcelain)" ]]; then
    echo "The checkout is not clean; skipped." >&2
    exit 77
fi
scratch=$(mktemp -d)
trap 'rm -r -- "$scratch"' EXIT
mkdir "$scratch/bin"
# A docker whose build and inspect succeed and whose run ends with the status in STUB_RUN_STATUS.
cat > "$scratch/bin/docker" <<'STUB'
#!/usr/bin/env bash
case "$1" in
    build) exit 0 ;;
    image) echo "sha256:0000000000000000000000000000000000000000000000000000000000000000"; exit 0 ;;
    run) exit "${STUB_RUN_STATUS:?}" ;;
    *) exit 99 ;;
esac
STUB
chmod +x "$scratch/bin/docker"

run_with() {
    local run_status=$1 work=$2
    STUB_RUN_STATUS=$run_status PATH="$scratch/bin:$PATH" bash "$src/cmake/ci/build-linux-docker.sh" linux/amd64 "$work" "$revision" > "$scratch/out" 2>&1
}

status=0
run_with 0 "$scratch/work-success" || status=$?
[[ "$status" -eq 0 ]] || { echo "A build that succeeded left with status $status." >&2; cat "$scratch/out" >&2; exit 1; }

status=0
run_with 3 "$scratch/work-failure" || status=$?
[[ "$status" -eq 3 ]] || { echo "A build that failed with status 3 left with status $status." >&2; cat "$scratch/out" >&2; exit 1; }
grep -q "failed with status 3" "$scratch/out" || { echo "The failure was not named." >&2; exit 1; }

# Through a pipe the failure must still reach a reader that asks for it.
status=0
(
    set -o pipefail
    STUB_RUN_STATUS=4 PATH="$scratch/bin:$PATH" bash "$src/cmake/ci/build-linux-docker.sh" linux/amd64 "$scratch/work-piped" "$revision" 2>&1 | cat > /dev/null
) || status=$?
[[ "$status" -eq 4 ]] || { echo "A failure through a pipe left with status $status." >&2; exit 1; }
echo "The builder leaves with the status of the build."
