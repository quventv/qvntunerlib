#!/usr/bin/env bash
# Builds and installs the TSDuck fork at the revision a pin file names.
#
# $1: the folder of the checkout. A folder with no files is filled by cloning the company fork at the pinned
#     revision, so a builder with a local clone hands that clone in and one without reaches the network.
# $2: the file that holds the pinned revision.
set -euo pipefail
source=${1:?Folder of the TSDuck checkout}
pin=${2:?File naming the pinned revision}
revision=$(tr -d '[:space:]' < "$pin")
[[ "$revision" =~ ^[0-9a-f]{40}$ ]]
. "$(dirname "$0")/image-jobs.sh"
jobs=$(qvn_machine_jobs)

mkdir -p "$source"
if [[ -z "$(ls -A "$source")" ]]; then
    git clone --filter=blob:none --no-checkout https://github.com/quventv/tsduck.git "$source"
    git -C "$source" checkout --detach "$revision"
fi
git config --global --add safe.directory "$source"
test "$(git -C "$source" rev-parse HEAD)" = "$revision"
test -z "$(git -C "$source" status --porcelain)"

cd "$source"
# GCC 16 reports a false array-bounds warning inside libstdc++'s shared_ptr, and TSDuck builds with -Werror.
# It goes in through the environment, since TSDuck's makefiles append their include folders to this variable.
export CXXFLAGS_EXTRA=-Wno-error=array-bounds
options=(NODEKTEC=1 NODTAPI=1 NOHIDES=1 NOVATEK=1 NOCURL=1 NOPCSC=1 NOOPENSSL=1 NOZLIB=1 NOSRT=1 NORIST=1 NOJAVA=1 NOPYTHON=1 NOEDITLINE=1 NOHWACCEL=1)
compilers=()
if [[ -n "${CC:-}" && -n "${CXX:-}" ]]; then compilers=("CC=$CC" "CXX=$CXX"); fi
make -j"$jobs" ${compilers[@]+"${compilers[@]}"} "${options[@]}"
# NODOC: the HTML guides need asciidoctor, and the licences are installed without them.
make install NODOC=1 ${compilers[@]+"${compilers[@]}"} "${options[@]}"
ldconfig
