#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copy a file from the head unit to the Mac through the open ./nbt-ssh.sh session. Read only: runs just `ls -l` and
# `cat` of that file on the head unit.
#
#   ./nbt-get.sh /opt/hmi/ID5/lib/libAppFramework.A.so ./libAppFramework.A.so
#
# Refuses to overwrite a local file. The head unit has no checksum tool, so the file is read twice: both copies must be
# identical and match the size `ls -l` reports. Prints the SHA-256.
set -euo pipefail
cd "$(dirname "$0")"
here=$PWD

[ $# -eq 2 ] || { sed -n '3,9p' "$0"; exit 2; }
src=$1; dst=$2
case "$src" in /*) ;; *) echo "Give an absolute path on the head unit: $src" >&2; exit 1 ;; esac
case "$src" in *[!A-Za-z0-9._/+-]*) echo "Refused: unusual characters in $src" >&2; exit 1 ;; esac
case "$dst" in /*) ;; *) dst="$OLDPWD/$dst" ;; esac
[ ! -e "$dst" ] || { echo "Refused: $dst already exists on the Mac." >&2; exit 1; }

[ -f state/session.env ] || { echo "No open session. Run ./nbt-ssh.sh and log in first." >&2; exit 1; }
# shellcheck disable=SC1091
. state/session.env
NBT_USER=${NBT_USER:-root}; NBT_CONTAINER=${NBT_CONTAINER:-nbt-ssh-session}
docker ps -q -f "name=^/$NBT_CONTAINER\$" | grep -q . || { echo "The ./nbt-ssh.sh session has ended. Log in again." >&2; exit 1; }
docker exec "$NBT_CONTAINER" ssh -O check -o ControlPath=/tmp/nbt-cm nbt >/dev/null 2>&1 || {
    echo "登录已经断开（比如 appreset 之后）。重新登录：./nbt-ssh.sh --bg（或交互式 ./nbt-ssh.sh）" >&2; exit 1; }

remote() {  # remote "<command>": stdout only, so binary output stays clean
    docker exec "$NBT_CONTAINER" sh -c "ssh $(./ssh-opts.sh "$NBT_ALIAS") -o ControlMaster=no -o ControlPath=/tmp/nbt-cm \
        -o BatchMode=yes -p $NBT_PORT $NBT_USER@host.docker.internal \"\$1\"" _ "$1"
}

mkdir -p logs
log=logs/run-$(date +%Y%m%d).log
listing=$(remote "ls -l '$src'" < /dev/null)
size=$(echo "$listing" | awk 'NR==1{print $5}')
case "$size" in ''|*[!0-9]*) echo "Could not read the size of $src: $listing" >&2; exit 1 ;; esac
echo "===== $(date '+%F %T') GET $NBT_TARGET:$src -> $dst ($size bytes)" >> "$log"

tmp=$(mktemp -d "$here/state/.get.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
remote "cat '$src'" < /dev/null > "$tmp/a"
remote "cat '$src'" < /dev/null > "$tmp/b"
a=$(wc -c < "$tmp/a" | tr -d ' ')
if [ "$a" != "$size" ] || ! cmp -s "$tmp/a" "$tmp/b"; then
    echo "MISMATCH: read $a bytes (ls -l says $size) or the two reads differ" | tee -a "$log" >&2
    exit 4
fi
mkdir -p "$(dirname "$dst")"
mv "$tmp/a" "$dst"
chmod 644 "$dst"
sum=$(shasum -a 256 "$dst" | awk '{print $1}')
echo "OK: $size bytes, read twice identically, sha256 $sum" | tee -a "$log"
