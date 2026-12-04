#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Run one command on the head unit through the session opened with ./nbt-ssh.sh (reuses its login, no password).
#
#   ./nbt-run.sh 'cat /etc/nbt_version.txt'        read-only commands
#   ./nbt-run.sh --write 'rm /dev/shmem/file'      anything that changes the head unit
#
# Without --write, commands that look like they change the system (mount, rm, mv, cp, mkdir, chmod, ln, redirection >,
# tee, dd, kill/slay, reboot, OnOffDSICommander, sed -i, ...) are refused. This is a safety net, not a sandbox: use
# --write only for a change you have checked.
# Every command and its output are appended to logs/run-YYYYMMDD.log.
set -euo pipefail
cd "$(dirname "$0")"

write=0
if [ "${1:-}" = "--write" ]; then write=1; shift; fi
[ $# -eq 1 ] || { sed -n '3,11p' "$0"; exit 2; }
cmd=$1

[ -f state/session.env ] || { echo "No open session. Run ./nbt-ssh.sh in a terminal and log in first." >&2; exit 1; }
# shellcheck disable=SC1091
. state/session.env
NBT_USER=${NBT_USER:-root}; NBT_CONTAINER=${NBT_CONTAINER:-nbt-ssh-session}
docker ps -q -f "name=^/$NBT_CONTAINER\$" | grep -q . || { echo "The ./nbt-ssh.sh session has ended. Log in again." >&2; exit 1; }
docker exec "$NBT_CONTAINER" ssh -O check -o ControlPath=/tmp/nbt-cm nbt >/dev/null 2>&1 || {
    echo "登录已经断开（比如 appreset 之后）。重新登录：./nbt-ssh.sh --bg（或交互式 ./nbt-ssh.sh）" >&2; exit 1; }

if [ $write -eq 0 ]; then
    # Discarding output (2>/dev/null, >/dev/null, 2>&1) is fine; any other redirection writes a file.
    scrubbed=$(printf '%s' "$cmd" | sed -E 's#[0-9]*>[[:space:]]*/dev/null##g; s#[0-9]*>&[0-9]##g')
    if printf '%s' "$scrubbed" | grep -Eq '(^|[;&|[:space:]`(/])(mount|umount|rm|rmdir|mv|cp|mkdir|chmod|chown|ln|touch|dd|tee|truncate|install|pf_aa|pfctl|slay|kill|killall|shutdown|reboot|OnOffDSICommander|mkqnx6fs|fdisk|dinit|chkfsys)([[:space:]]|$)|sed[[:space:]]+-[a-zA-Z]*i|>'; then
        echo "Refused: this looks like a command that changes the head unit. Re-run with --write once you have confirmed it." >&2
        exit 3
    fi
fi

mkdir -p logs
log=logs/run-$(date +%Y%m%d).log
{
    echo "===== $(date '+%F %T') $([ $write -eq 1 ] && echo WRITE || echo read) @ $NBT_TARGET"
    echo "\$ $cmd"
} >> "$log"

set +e
docker exec "$NBT_CONTAINER" sh -c "ssh $(./ssh-opts.sh "$NBT_ALIAS") -o ControlMaster=no -o ControlPath=/tmp/nbt-cm \
    -o BatchMode=yes -p $NBT_PORT $NBT_USER@host.docker.internal \"\$1\"" _ "$cmd" 2>&1 | tee -a "$log"
rc=${PIPESTATUS[0]}
set -e
echo "[exit $rc]" >> "$log"
exit "$rc"
