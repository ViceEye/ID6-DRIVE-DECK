#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copy a file from the Mac to the head unit through the open ./nbt-ssh.sh session.
#
#   ./nbt-put.sh ./file /dev/shmem/file              RAM only (gone after a restart): allowed directly
#   ./nbt-put.sh --write ./file /other/folder/file   anywhere else: needs --write (confirm first)
#
# Refuses macOS ._* / .DS_Store files and overwriting a file on the head unit. Checks size and POSIX cksum afterwards.
set -euo pipefail
cd "$(dirname "$0")"

write=0
if [ "${1:-}" = "--write" ]; then write=1; shift; fi
[ $# -eq 2 ] || { sed -n '3,8p' "$0"; exit 2; }
src=$1; dst=$2
[ -f "$src" ] || { echo "No such local file: $src" >&2; exit 1; }
case "$(basename "$src")" in ._*|.DS_Store) echo "Refused: macOS metadata file $src" >&2; exit 1 ;; esac
case "$dst" in
    /dev/shmem/*) ;;
    *) [ $write -eq 1 ] || { echo "Refused: $dst is outside /dev/shmem. Re-run with --write once confirmed." >&2; exit 3; } ;;
esac
case "$dst" in *[!A-Za-z0-9._/-]*) echo "Refused: unusual characters in $dst" >&2; exit 1 ;; esac

[ -f state/session.env ] || { echo "No open session. Run ./nbt-ssh.sh and log in first." >&2; exit 1; }
# shellcheck disable=SC1091
. state/session.env
NBT_USER=${NBT_USER:-root}; NBT_CONTAINER=${NBT_CONTAINER:-nbt-ssh-session}
docker ps -q -f "name=^/$NBT_CONTAINER\$" | grep -q . || { echo "The ./nbt-ssh.sh session has ended. Log in again." >&2; exit 1; }
docker exec "$NBT_CONTAINER" ssh -O check -o ControlPath=/tmp/nbt-cm nbt >/dev/null 2>&1 || {
    echo "登录已经断开（比如 appreset 之后）。重新登录：./nbt-ssh.sh --bg（或交互式 ./nbt-ssh.sh）" >&2; exit 1; }

remote() {  # remote "<command>"   (stdin is passed through)
    docker exec -i "$NBT_CONTAINER" sh -c "ssh $(./ssh-opts.sh "$NBT_ALIAS") -o ControlMaster=no -o ControlPath=/tmp/nbt-cm \
        -o BatchMode=yes -p $NBT_PORT $NBT_USER@host.docker.internal \"\$1\"" _ "$1"
}

if remote "test -e '$dst' && echo EXISTS || true" < /dev/null | grep -q EXISTS; then
    echo "Refused: $dst already exists on the head unit. Move it away first (that is a --write step)." >&2
    exit 1
fi

mkdir -p logs
log=logs/run-$(date +%Y%m%d).log
local_size=$(wc -c < "$src" | tr -d ' ')
local_sum=$(cksum < "$src" | awk '{print $1}')
echo "===== $(date '+%F %T') PUT $src -> $NBT_TARGET:$dst ($local_size bytes, cksum $local_sum)" >> "$log"

remote "cat > '$dst'" < "$src"
remote_out=$(remote "ls -l '$dst'; cksum < '$dst' 2>/dev/null || echo NO_CKSUM" < /dev/null)
echo "$remote_out" | tee -a "$log"
remote_size=$(echo "$remote_out" | awk 'NR==1{print $5}')
remote_sum=$(echo "$remote_out" | awk 'NR==2{print $1}')

if [ "$remote_size" != "$local_size" ]; then
    echo "MISMATCH: size $remote_size on the head unit, $local_size locally" | tee -a "$log" >&2; exit 4
fi
if [ "$remote_sum" = "NO_CKSUM" ]; then
    echo "Size matches ($local_size bytes); cksum not available on the head unit." | tee -a "$log"
elif [ "$remote_sum" != "$local_sum" ]; then
    echo "MISMATCH: cksum $remote_sum on the head unit, $local_sum locally" | tee -a "$log" >&2; exit 4
else
    echo "OK: $dst matches ($local_size bytes, cksum $local_sum)" | tee -a "$log"
fi
