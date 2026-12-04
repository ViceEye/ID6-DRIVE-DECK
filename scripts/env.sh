# SPDX-License-Identifier: GPL-3.0-or-later
# Shared settings, sourced by scripts/*.sh and install/install.sh after they set ROOT.
# Precedence: the environment > local.env > the defaults below. local.env.example describes every setting.

if [ -f "$ROOT/local.env" ]; then
    while IFS= read -r line || [ -n "$line" ]; do
        case "$line" in ''|\#*) continue ;; esac
        key=${line%%=*}; value=${line#*=}
        case "$key" in *[!A-Z0-9_]*|'') echo "local.env: bad line: $line" >&2; exit 2 ;; esac
        eval "[ -n \"\${$key+x}\" ] || $key=\$value"
        export "$key"
    done < "$ROOT/local.env"
    unset line key value
fi

: "${CAR_LIBS:=$ROOT/car-libs}"
: "${QNX_IMAGE:=qnx65-armv7-toolchain:8.5}"
: "${QNX_IMAGE_49:=qnx65-armv7-toolchain:4.9}"
if [ -z "${PYTHON:-}" ]; then
    if [ -x "$ROOT/.venv/bin/python" ]; then PYTHON=$ROOT/.venv/bin/python; else PYTHON=python3; fi
fi
: "${SPEED_UNIT:=kmh}"
: "${NBT_TOOLS:=$ROOT/nbt-ssh}"
# Relative paths in local.env are relative to the repository.
for key in CAR_LIBS NBT_TOOLS QEMU_BIN QNX_QEMU_BOOT DIST DECK_TESTS; do
    eval "value=\${$key:-}"
    case "$value" in ''|/*) ;; *) eval "$key=\$ROOT/\$value" ;; esac
done
case "$PYTHON" in /*) ;; */*) PYTHON=$ROOT/$PYTHON ;; esac
unset key value
export CAR_LIBS QNX_IMAGE QNX_IMAGE_49 PYTHON SPEED_UNIT NBT_TOOLS

abspath() { (cd "$(dirname "$1")" && printf '%s/%s\n' "$(pwd)" "$(basename "$1")"); }
need_image() {
    docker image inspect "$1" >/dev/null 2>&1 || { echo "Docker image $1 not found: build it first (docs/build.md)." >&2; exit 1; }
}
need_car_libs() {
    for f in frameworks/libAppFramework.A.so frameworks/libCoreFramework.A.so runtime/libc.so.3.dynsyms \
             runtime/libm.so.2 runtime/libsocket.so.3 runtime/libstdc++.so.6; do
        [ -e "$CAR_LIBS/$f" ] || { echo "Missing $CAR_LIBS/$f: run scripts/fetch-car-libs.sh (docs/build.md)." >&2; exit 1; }
    done
}
