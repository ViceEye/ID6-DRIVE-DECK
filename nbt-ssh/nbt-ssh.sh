#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SSH into a BMW NBT Evo head unit from macOS.
#
#   ./nbt-ssh.sh --probe            show the Mac's ENET address and which head-unit address answers on port 22
#   ./nbt-ssh.sh --scan             which addresses can be logged into, and which node (hu-jacinto / hu-omap)
#                                   each one lands on; logs in once per address with the same password, then exits
#   ./nbt-ssh.sh --node hu-jacinto  scan, then connect to the address whose shell is on that node
#   ./nbt-ssh.sh 169.254.199.99     connect to a specific address (same as --host 169.254.199.99)
#   ./nbt-ssh.sh                    connect to the first head unit that answers (.119, .99, then every ENET neighbour)
#   ./nbt-ssh.sh --target HOST:PORT connect to any host/port (used for the local self-test)
#   ./nbt-ssh.sh --save-password    store the head unit's root password in your macOS Keychain (you type it once)
#   ./nbt-ssh.sh --forget-password  remove it from the Keychain again
#
#   --config FILE                   default: nbt-ssh.conf / .env / .json / .toml / .yaml / .yml next to this script
#   --host H  --port P  --user U    override the config file (defaults: probe, 22, root)
#   --bg                            log in in the background (no shell); nbt-run/get/put reuse it.
#                                   Already connected to another address/node: that session is closed first.
#   --stop                          close a --bg session
#   -q, --quiet                     no hints
# Without a terminal on stdin (scripts, --password-stdin) the login is done in the background (--bg).
#
# Plaintext-password mode (off by default; README "Plaintext password mode" / "明文密码模式"):
#   --allow-plaintext-password      or allow_plaintext_password: true in the config file
#   --password PW                   password on the command line
#   --password-stdin                password on standard input (one trailing newline is removed)
#
# Exit codes: 0 ok, 1 connection failed, 2 configuration missing/invalid, 5 authentication failed.
# With a saved password, login needs no typing. Set NBT_NO_KEYCHAIN=1 to type it instead.
# SSH must be open on the head unit (some units run sshd from boot; others need it opened first, e.g. with Bavarian
# SSH Client). Keep iDrive awake and ENET connected.
# Every session is recorded to logs/ (the password is never echoed, so it is not recorded).
# The car's host key is pinned in state/known_hosts on first connect; a changed key aborts the login.
set -euo pipefail

orig_pwd=$PWD
cd "$(dirname "$0")"
here=$PWD
IMAGE=nbt-ssh:bookworm
CONTAINER=${NBT_CONTAINER:-nbt-ssh-session}
CANDIDATES=(169.254.199.119 169.254.199.99)
KC_SERVICE=${NBT_KEYCHAIN_SERVICE:-nbt-headunit-ssh}
KC_ACCOUNT=root
CONFIG_NAMES=(nbt-ssh.conf nbt-ssh.env nbt-ssh.json nbt-ssh.toml nbt-ssh.yaml nbt-ssh.yml)

die() { echo "$1" >&2; exit "${2:-1}"; }
hint() { [ "$quiet" = 1 ] || echo "提示：$*" >&2; }
abs_path() { case "$1" in /*) printf '%s\n' "$1" ;; *) printf '%s\n' "$orig_pwd/$1" ;; esac; }

ensure_image() {
    docker info >/dev/null 2>&1 || { echo "Docker is not running. Start Docker Desktop first." >&2; exit 1; }
    docker image inspect "$IMAGE" >/dev/null 2>&1 || docker build -q -t "$IMAGE" . >/dev/null
}

enet_address() {
    ifconfig | awk '/^[a-z]/{ifc=$1} /inet 169\.254\./{print ifc, $2}'
}

arp_neighbours() {   # 169.254.x.x addresses already seen on the ENET link (the car's ECUs)
    arp -an 2>/dev/null | awk '$2 ~ /^\(169\.254\./ && $4 ~ /:/ && $4 != "ff:ff:ff:ff:ff:ff" { gsub(/[()]/, "", $2); print $2 }'
}

candidate_hosts() {   # the head unit's address is not fixed: the usual ones first, then every ENET neighbour
    local ip seen=" "
    for ip in "${CANDIDATES[@]}" $(arp_neighbours); do
        case "$seen" in *" $ip "*) continue ;; esac
        seen="$seen$ip "
        echo "$ip"
    done
}

probe() {
    local found="" ip
    echo "Mac link-local (ENET) addresses:"
    enet_address | sed 's/^/  /' || true
    [ -n "$(enet_address)" ] || echo "  none - check the ENET cable / adapter and wait ~1 min for a 169.254.x.x address"
    for ip in $(candidate_hosts); do
        if nc -z -G 2 "$ip" 22 </dev/null 2>/dev/null; then
            echo "  $ip:22 open"
            [ -n "$found" ] || found=$ip
        else
            echo "  $ip:22 no answer"
        fi
    done
    PROBED=$found
}

free_port() {
    python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])'
}

keychain_has_password() {
    security find-generic-password -s "$KC_SERVICE" -a "$KC_ACCOUNT" >/dev/null 2>&1
}

container_running() { docker ps -q -f "name=^/$1\$" | grep -q .; }
master_alive() { docker exec "$1" ssh -O check -o ControlPath=/tmp/nbt-cm nbt >/dev/null 2>&1; }

identify_node() {   # a short login to $1 that runs only `uname -n`; prints the node name or why it failed
    local ip=$1 p rp errf out rc=0
    p=$(free_port)
    python3 relay.py "$p" "$ip" "$target_port" </dev/null >/dev/null 2>>logs/relay.log &
    rp=$!
    sleep 0.3
    errf=$(mktemp "$here/state/.err.XXXXXX")
    out=$(docker run --rm -v "$PWD/state:/state" ${mount_args[@]+"${mount_args[@]}"} ${env_args[@]+"${env_args[@]}"} \
        "$IMAGE" sh -c "ssh $(./ssh-opts.sh "nbt-$ip") -o ControlMaster=no -o ControlPath=none \
        -o NumberOfPasswordPrompts=1 -o ConnectTimeout=10 -p $p $user@host.docker.internal uname -n" \
        </dev/null 2>"$errf") || rc=$?
    kill "$rp" 2>/dev/null || true
    wait "$rp" 2>/dev/null || true
    { echo "--- $ip (exit $rc)"; cat "$errf"; } >> "$scan_log"
    out=$(printf '%s' "$out" | tr -d '\r\n')
    if [ $rc -eq 0 ] && [ -n "$out" ] && [ -z "${out//[A-Za-z0-9._-]/}" ]; then
        rm -f "$errf"; echo "$out"; return 0
    fi
    if grep -q "Permission denied" "$errf"; then rm -f "$errf"; echo "密码被拒绝"; return 5; fi
    rm -f "$errf"; echo "登录失败（详情见 ${scan_log}）"; return 1
}

SCAN_RESULT=""
scan_report() {   # table of every candidate address; SCAN_RESULT gets one "address node" line per usable one
    local ip node rc any_open=0 any_ok=0 auth_fail=0
    scan_log=logs/scan-$(date +%Y%m%d-%H%M%S).log
    echo "扫描（端口 ${target_port}，用户 ${user}）："
    for ip in $(candidate_hosts); do
        if ! nc -z -G 2 "$ip" "$target_port" </dev/null 2>/dev/null; then
            printf '  %-16s 不通\n' "$ip"; continue
        fi
        any_open=1
        if [ "$pw_source" = prompt ]; then
            printf '  %-16s 端口开着（没有可用的密码，识别不了节点）\n' "$ip"; continue
        fi
        rc=0; node=$(identify_node "$ip") || rc=$?
        if [ $rc -eq 0 ]; then
            printf '  %-16s 可以连  %s\n' "$ip" "$node"
            SCAN_RESULT="$SCAN_RESULT$ip $node"$'\n'
            any_ok=1
        else
            printf '  %-16s 端口开着，但%s\n' "$ip" "$node"
            [ $rc -eq 5 ] && auth_fail=1
        fi
    done
    [ $any_ok = 1 ] && return 0
    [ $auth_fail = 1 ] && return 5
    [ $any_open = 1 ] && [ "$pw_source" = prompt ] && return 0
    return 1
}

stop_bg() {
    [ -f state/session.env ] || { echo "没有打开的后台会话。"; return 0; }
    # shellcheck disable=SC1091
    . state/session.env
    local c=${NBT_CONTAINER:-$CONTAINER}
    if [ "${NBT_MODE:-}" != bg ]; then
        container_running "$c" && die "现在打开的是交互式会话：在那个终端里 exit 即可。" 1
        rm -f state/session.env; echo "没有打开的后台会话。"; return 0
    fi
    docker rm -f "$c" >/dev/null 2>&1 || true
    if [ -n "${NBT_RELAY_PID:-}" ] && ps -p "$NBT_RELAY_PID" -o command= 2>/dev/null | grep -q relay.py; then
        kill "$NBT_RELAY_PID" 2>/dev/null || true
    fi
    rm -f state/session.env
    echo "已断开后台会话（${NBT_TARGET:-?}）。"
}

mode=interactive; target_host=""; target_port=""; user=""; config=""; want_node=""; scan_log=/dev/null
cli_allow=0; [ "${NBT_ALLOW_PLAINTEXT_PASSWORD:-0}" = 1 ] && cli_allow=1
cli_pw=""; cli_pw_set=0; pw_stdin=0; quiet=${NBT_QUIET:-0}
need() { [ "$2" -ge 2 ] || die "$1 后面要跟一个值" 2; }
while [ $# -gt 0 ]; do
    case "$1" in --*=*) set -- "${1%%=*}" "${1#*=}" "${@:2}" ;; esac
    case "$1" in
        --probe) probe; exit 0 ;;
        --save-password)
            echo "Type the head unit's root password at the 'password data' prompt (nothing is shown while typing)."
            # -w last: security(1) prompts for the password, so it never appears in shell history.
            security add-generic-password -U -s "$KC_SERVICE" -a "$KC_ACCOUNT" -l "NBT Evo head unit SSH (root)" -w
            echo "Saved in your login Keychain as '$KC_SERVICE'."
            exit 0 ;;
        --forget-password)
            security delete-generic-password -s "$KC_SERVICE" -a "$KC_ACCOUNT" >/dev/null && echo "Removed '$KC_SERVICE' from the Keychain."
            exit 0 ;;
        --stop) stop_bg; exit 0 ;;
        --target) need "$1" $#; target_host=${2%:*}; target_port=${2##*:}; shift 2 ;;
        --host) need "$1" $#; target_host=$2; shift 2 ;;
        --port) need "$1" $#; target_port=$2; shift 2 ;;
        --user) need "$1" $#; user=$2; shift 2 ;;
        --config) need "$1" $#; config=$(abs_path "$2"); [ -f "$config" ] || die "找不到配置文件：$config" 2; shift 2 ;;
        --allow-plaintext-password) cli_allow=1; shift ;;
        --password) need "$1" $#; cli_pw=$2; cli_pw_set=1; shift 2 ;;
        --password-stdin) pw_stdin=1; shift ;;
        --bg) mode=bg; shift ;;
        --scan) mode=scan; shift ;;
        --node) need "$1" $#; want_node=$2; shift 2 ;;
        -q|--quiet|--silent) quiet=1; shift ;;
        -h|--help) sed -n '3,33p' "$0"; exit 0 ;;
        -*) die "不认识的选项：$1（--help 查看用法）" 2 ;;
        *) target_host=$1; shift ;;
    esac
done

if [ -z "$config" ]; then
    if [ -n "${NBT_CONFIG:-}" ]; then
        config=$(abs_path "$NBT_CONFIG"); [ -f "$config" ] || die "找不到配置文件（NBT_CONFIG）：$config" 2
    else
        for f in "${CONFIG_NAMES[@]}"; do [ -f "$here/$f" ] && { config=$here/$f; break; }; done
    fi
fi

mkdir -p logs state
secret_dir=$(mktemp -d "$here/state/.secret.XXXXXX")
chmod 700 "$secret_dir"
relay_pid=""; keep_relay=0; wrote_env=0; errfile=""
cleanup() {
    if [ "$keep_relay" != 1 ]; then
        [ -n "$relay_pid" ] && kill "$relay_pid" 2>/dev/null || true
        [ "$wrote_env" = 1 ] && rm -f state/session.env
    fi
    rm -rf "$secret_dir"
    [ -n "$errfile" ] && rm -f "$errfile"
    return 0
}
trap cleanup EXIT

CFG_HOST=""; CFG_PORT=""; CFG_USER=""; CFG_ALLOW=0; CFG_QUIET=0; CFG_HAS_PASSWORD=0; CFG_PASSWORD_WRITTEN=0
CFG_UNKNOWN=""; CFG_MODE=""
if [ -n "$config" ]; then
    allow_flag=(); [ "$cli_allow" = 1 ] && allow_flag=(--allow)
    cfg_out=$(python3 nbtconf.py load "$config" "$secret_dir/pw" ${allow_flag[@]+"${allow_flag[@]}"}) || exit 2
    eval "$cfg_out"
fi
[ "$CFG_QUIET" = 1 ] && quiet=1
[ -n "$target_host" ] || target_host=$CFG_HOST
[ -n "$target_port" ] || target_port=${CFG_PORT:-22}
[ -n "$user" ] || user=${CFG_USER:-root}
allow=$cli_allow; [ "$CFG_ALLOW" = 1 ] && allow=1
[ -z "$CFG_UNKNOWN" ] || hint "配置文件里有不认识的项，已忽略：$CFG_UNKNOWN"

case "$target_port" in ''|*[!0-9]*) die "端口不对：$target_port" 2 ;; esac
[ "$target_port" -ge 1 ] && [ "$target_port" -le 65535 ] || die "端口不对：$target_port" 2
case "$user" in *[!A-Za-z0-9._-]*|'') die "用户名里只能有字母、数字和 . _ -" 2 ;; esac
case "$target_host" in *[!A-Za-z0-9._:-]*) die "主机地址里有不允许的字符：${target_host}" 2 ;; esac
case "$want_node" in *[!A-Za-z0-9._-]*) die "节点名里有不允许的字符：${want_node}" 2 ;; esac
[ -z "$want_node" ] || [ -z "$target_host" ] || die "--node 和 --host 只能用一个" 2

# Password source. Plaintext mode: --password-stdin > --password > config file > Keychain, never a prompt.
# Otherwise: the Keychain unless NBT_NO_KEYCHAIN=1, else ssh asks.
pw_source=prompt
if [ "$allow" = 1 ]; then
    if [ "$pw_stdin" = 1 ]; then
        python3 nbtconf.py stdin "$secret_dir/pw" || exit 2
        pw_source=stdin
    elif [ "$cli_pw_set" = 1 ]; then
        [ -n "$cli_pw" ] || die "--password 后面的密码是空的" 2
        case "$cli_pw" in *$'\n'*|*$'\r'*) die "密码里不能有换行（ssh 不支持）" 2 ;; esac
        [ "$(LC_ALL=C; printf '%s' "${#cli_pw}")" -le 1023 ] || die "密码太长（ssh 最多 1023 字节）" 2
        (umask 077; printf '%s' "$cli_pw" > "$secret_dir/pw")
        pw_source=argument
    elif [ "$CFG_PASSWORD_WRITTEN" = 1 ]; then
        pw_source=config
        case "$CFG_MODE" in 600|400) ;; *) hint "${config} 的权限是 ${CFG_MODE}，建议运行：chmod 600 '$config'（--quiet 可关闭此提示）" ;; esac
    fi
else
    if [ "$cli_pw_set" = 1 ] || [ "$pw_stdin" = 1 ]; then
        die "要用 --password / --password-stdin，请加 --allow-plaintext-password，或在配置文件里写 allow_plaintext_password: true" 2
    fi
    [ "$CFG_HAS_PASSWORD" = 1 ] && hint "配置文件里的 password 没有使用，因为 allow_plaintext_password 没有开启。"
fi
cli_pw=""
if [ "$pw_source" = prompt ] && [ -z "${NBT_NO_KEYCHAIN:-}" ] && keychain_has_password; then
    (umask 077; security find-generic-password -s "$KC_SERVICE" -a "$KC_ACCOUNT" -w | tr -d '\n' > "$secret_dir/pw")
    [ -s "$secret_dir/pw" ] || die "Could not read the password from the Keychain (access denied?)." 1
    pw_source=keychain
fi
if [ "$pw_source" = prompt ] && [ "$allow" = 1 ]; then
    die "已开启明文密码模式，但配置文件、--password、--password-stdin 和钥匙串里都没有密码。" 2
fi

if [ "$mode" = interactive ] && { [ "$pw_stdin" = 1 ] || [ ! -t 0 ]; }; then
    mode=bg
fi
if [ "$mode" = bg ] && [ "$pw_source" = prompt ]; then
    die "后台登录（--bg）不能手动输入密码：请开启明文密码模式，或先运行 ./nbt-ssh.sh --save-password。" 2
fi

# The password reaches ssh only through an askpass helper reading a private (0700) folder mounted read-only,
# never through an environment variable, a docker/ssh command line, a log or an error message.
mount_args=(); env_args=()
pw_prompts=3
if [ "$pw_source" != prompt ]; then
    (umask 077; printf '#!/bin/sh\ncat /run/nbtsecret/pw\n' > "$secret_dir/askpass"; chmod 700 "$secret_dir/askpass")
    mount_args=(-v "$secret_dir:/run/nbtsecret:ro")
    env_args=(-e SSH_ASKPASS=/run/nbtsecret/askpass -e SSH_ASKPASS_REQUIRE=force)
    pw_prompts=1   # a wrong saved password fails once instead of looping
fi

ensure_image
if [ "$mode" = scan ]; then
    rc=0; scan_report || rc=$?
    [ -z "$SCAN_RESULT" ] || echo "连接：./nbt-ssh.sh --bg --node <节点名>，或 ./nbt-ssh.sh --bg --host <地址>"
    exit $rc
fi

prev_mode=""; prev_target=""; prev_node=""; prev_alive=0
if container_running "$CONTAINER"; then
    if [ -f state/session.env ]; then
        prev_mode=$(sed -n 's/^NBT_MODE=//p' state/session.env)
        prev_target=$(sed -n 's/^NBT_TARGET=//p' state/session.env)
        prev_node=$(sed -n 's/^NBT_NODE=//p' state/session.env)
    fi
    [ "$prev_mode" = bg ] || die "A session is already open (container $CONTAINER). Exit it first, or run: docker rm -f $CONTAINER" 1
    if master_alive "$CONTAINER"; then
        prev_alive=1
        if { [ -z "$target_host" ] && [ -z "$want_node" ]; } || [ "$target_host" = "$prev_target" ] \
            || { [ -n "$want_node" ] && [ "$want_node" = "$prev_node" ]; }; then
            echo "后台会话已经连着（${prev_target}${prev_node:+，${prev_node}}），不用重新登录。"
            exit 0
        fi
    fi
fi

if [ -n "$want_node" ]; then   # scan before closing the open session, so a wrong name keeps it
    [ "$pw_source" != prompt ] || die "--node 要先登录各个地址才能认出节点，需要可用的密码（配置文件、--password 或钥匙串）。" 2
    rc=0; scan_report || rc=$?
    target_host=$(printf '%s' "$SCAN_RESULT" | awk -v n="$want_node" '$2 == n { print $1; exit }')
    if [ -z "$target_host" ]; then
        [ $rc -eq 5 ] && die "认证失败：密码被拒绝，找不到 ${want_node}。" 5
        die "没有找到 shell 在 ${want_node} 上的地址（看上面的扫描结果）。" 1
    fi
fi

if [ "$prev_mode" = bg ]; then
    stop_bg >/dev/null    # switching address, or left over from a dropped connection
    [ "$prev_alive" = 1 ] && echo "已断开原来的后台会话（${prev_target}${prev_node:+，${prev_node}}），改连 ${target_host:-（自动探测）}。"
fi

if [ -z "$target_host" ]; then
    probe; target_host=${PROBED:-}
    [ -n "$target_host" ] || die "No head unit answered on port 22. Is iDrive awake and the ENET cable connected?（车机唤醒了吗？ENET 线接好了吗？）" 1
fi

port=$(free_port)
stamp=$(date +%Y%m%d-%H%M%S)
alias_name=nbt-$target_host
ssh_cmd="ssh $(./ssh-opts.sh "$alias_name") -o ControlMaster=yes -o ControlPath=/tmp/nbt-cm \
    -o NumberOfPasswordPrompts=$pw_prompts -p $port $user@host.docker.internal"

if [ "$mode" = bg ]; then
    nohup python3 relay.py "$port" "$target_host" "$target_port" </dev/null >/dev/null 2>>logs/relay.log &
    relay_pid=$!
    sleep 0.5
    log=logs/session-$stamp-bg.log
    echo "===== $(date '+%F %T') background login $user@$target_host:$target_port (password from: $pw_source)" >> "$log"
    docker run -d --rm --init --name "$CONTAINER" -v "$PWD/state:/state" -v "$PWD/logs:/logs" \
        ${mount_args[@]+"${mount_args[@]}"} "$IMAGE" sleep infinity >/dev/null
    errfile=$(mktemp "$here/state/.err.XXXXXX")
    set +e
    docker exec ${env_args[@]+"${env_args[@]}"} "$CONTAINER" \
        sh -c "$ssh_cmd -o ConnectTimeout=20 -N -f" </dev/null 2>"$errfile"
    rc=$?
    set -e
    rm -rf "$secret_dir"/*          # the password is not needed once the master connection is up
    cat "$errfile" >> "$log"
    if [ $rc -ne 0 ]; then
        docker rm -f "$CONTAINER" >/dev/null 2>&1 || true
        sed 's/^/  ssh: /' "$errfile" >&2
        echo "[exit $rc]" >> "$log"
        if grep -q "Permission denied" "$errfile"; then
            die "认证失败：$user@$target_host 拒绝了这个密码（密码或用户名不对）。" 5
        fi
        die "连接失败：连不上 ${target_host}:${target_port}（看上面的 ssh 输出和 logs/relay.log）。" 1
    fi
    grep -v "^Warning: Permanently added" "$errfile" >&2 || true
    # The node the shell lands on depends on the address.
    node=$(docker exec "$CONTAINER" sh -c "ssh $(./ssh-opts.sh "$alias_name") -o ControlMaster=no \
        -o ControlPath=/tmp/nbt-cm -o BatchMode=yes -p $port $user@host.docker.internal uname -n" \
        </dev/null 2>/dev/null | tr -d '\r\n' || true)
    case "$node" in *[!A-Za-z0-9._-]*) node="" ;; esac
    cat > state/session.env <<EOF
NBT_PORT=$port
NBT_ALIAS=$alias_name
NBT_TARGET=$target_host
NBT_USER=$user
NBT_CONTAINER=$CONTAINER
NBT_MODE=bg
NBT_RELAY_PID=$relay_pid
NBT_NODE=$node
EOF
    keep_relay=1
    echo "OK (shell on ${node:-unknown})" >> "$log"
    echo "已在后台登录 ${user}@${target_host}，shell 在 ${node:-（未知节点）} 上。执行命令：./nbt-run.sh '命令'；断开：./nbt-ssh.sh --stop"
    exit 0
fi

python3 relay.py "$port" "$target_host" "$target_port" 2>>logs/relay.log &
relay_pid=$!
sleep 0.5
[ "$pw_source" = prompt ] || (sleep 15; rm -rf "$secret_dir") &

# nbt-run.sh, nbt-put.sh and nbt-get.sh reuse this login through the ControlMaster socket in the same container.
cat > state/session.env <<EOF
NBT_PORT=$port
NBT_ALIAS=$alias_name
NBT_TARGET=$target_host
NBT_USER=$user
NBT_CONTAINER=$CONTAINER
NBT_MODE=interactive
EOF
wrote_env=1

[ "$pw_source" = prompt ] || echo "Using the password from: $pw_source."
echo "Connecting to $user@$target_host:$target_port (session log: logs/session-$stamp.log)"
echo "While this session is open, ./nbt-run.sh and ./nbt-put.sh reuse it without asking for the password."
docker run --rm -it --name "$CONTAINER" \
    -v "$PWD/state:/state" -v "$PWD/logs:/logs" ${mount_args[@]+"${mount_args[@]}"} ${env_args[@]+"${env_args[@]}"} \
    "$IMAGE" \
    script -q -f "/logs/session-$stamp.log" -c "$ssh_cmd"
