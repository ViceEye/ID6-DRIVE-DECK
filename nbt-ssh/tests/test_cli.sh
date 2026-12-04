#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# End-to-end tests of nbt-ssh.sh / nbt-run.sh with a fake `docker` (tests/fake-docker): no container,
# no head unit, no Keychain access, nothing outside a temporary folder is touched.
#   bash tests/test_cli.sh
set -uo pipefail
export LANG=${LANG:-en_US.UTF-8} LC_ALL=${LC_ALL:-en_US.UTF-8}
SRC=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d "${TMPDIR:-/tmp}/nbt-cli-test.XXXXXX")
trap 'for f in "$T"/*/tool/state/session.env; do [ -f "$f" ] && (cd "$(dirname "$f")/.." && ./nbt-ssh.sh --stop >/dev/null 2>&1); done; rm -rf "$T"' EXIT

# Spaces (leading/trailing too), both quotes, backslash, $, backtick, #, =, Chinese, shell metacharacters.
SPECIAL=$'  p a"ss\'\\ $HOME `id` 中文密码 #!=;&|*?<>~%{}  '
q() { python3 -I -c 'import json,sys; print(json.dumps(sys.argv[1], ensure_ascii=False))' "$1"; }

pass=0; fail=0
ok()  { pass=$((pass+1)); echo "  ok   $1"; }
bad() { fail=$((fail+1)); echo "  FAIL $1"; [ -f "$out" ] && sed 's/^/       | /' "$out"; }
check() { if eval "$2"; then ok "$1"; else bad "$1"; fi; }

n=0
newcase() {   # fresh copy of the tools + fake docker; sets $tool, $FAKE_DIR, $out
    n=$((n+1)); local c=$T/c$n
    mkdir -p "$c/tool" "$c/bin" "$c/fake"
    cp "$SRC"/{nbt-ssh.sh,nbt-run.sh,nbt-get.sh,nbt-put.sh,ssh-opts.sh,relay.py,nbtconf.py,Dockerfile} "$c/tool/"
    ln -s "$SRC/tests/fake-docker" "$c/bin/docker"
    tool=$c/tool; out=$c/out.txt
    export FAKE_DIR=$c/fake PATH="$c/bin:$PATH"
    printf '%s' "${1:-$SPECIAL}" > "$FAKE_DIR/expected_pw"
    echo "[$n] $2"
}
export NBT_KEYCHAIN_SERVICE=nbt-test-does-not-exist-$$ NBT_CONTAINER=nbt-test
unset NBT_CONFIG NBT_ALLOW_PLAINTEXT_PASSWORD NBT_QUIET NBT_NO_KEYCHAIN
ssh_() { "$tool/nbt-ssh.sh" "$@" </dev/null >"$out" 2>&1; }
run_() { "$tool/nbt-run.sh" "$@" >>"$out" 2>&1; }

# ------------------------------------------------------------------ plaintext mode works
newcase "" "YAML config file, special-character password"
printf 'allow_plaintext_password: true\npassword: %s\nhost: 127.0.0.1\nport: 9\nuser: root\n' "$(q "$SPECIAL")" > "$tool/nbt-ssh.yaml"
chmod 600 "$tool/nbt-ssh.yaml"
ssh_; rc=$?
check "login succeeds (exit 0)" '[ $rc -eq 0 ]'
check "reports which node the shell is on" 'grep -q "shell 在 hu-test" "$out" && grep -q "NBT_NODE=hu-test" "$tool/state/session.env"'
check "no hint for a 600 config" '! grep -q "提示" "$out"'
run_ 'uname -a'; check "nbt-run reuses the login" 'grep -q "fake-car(root): uname -a" "$out"'
ssh_; check "second --bg says already connected" 'grep -q "已经连着" "$out"'
python3 -I -c 'import json,sys;p=sys.argv[1];s=json.load(open(p));s["nbt-test"]["master"]=False;json.dump(s,open(p,"w"))' "$FAKE_DIR/containers.json"
run_ 'uname -a'; check "dropped login gives a clear message" 'grep -q "登录已经断开" "$out"'
ssh_; rc=$?; check "re-login after a drop works without typing" '[ $rc -eq 0 ] && grep -q "已在后台登录" "$out"'
"$tool/nbt-ssh.sh" --stop >"$out" 2>&1; check "--stop closes it" 'grep -q "已断开" "$out" && [ ! -f "$tool/state/session.env" ]'

for fmt in conf json toml; do
    newcase "" "default config file nbt-ssh.$fmt"
    case $fmt in
        conf) printf 'NBT_ALLOW_PLAINTEXT_PASSWORD=true\nNBT_PASSWORD=%s\nNBT_HOST=127.0.0.1\nNBT_PORT=9\n' "$(q "$SPECIAL")" ;;
        json) printf '{"allow_plaintext_password": true, "password": %s, "host": "127.0.0.1", "port": 9}\n' "$(q "$SPECIAL")" ;;
        toml) printf 'allow_plaintext_password = true\npassword = %s\nhost = "127.0.0.1"\nport = 9\n' "$(q "$SPECIAL")" ;;
    esac > "$tool/nbt-ssh.$fmt"
    chmod 600 "$tool/nbt-ssh.$fmt"
    ssh_; rc=$?; check "login succeeds" '[ $rc -eq 0 ]'
    "$tool/nbt-ssh.sh" --stop >/dev/null 2>&1
done

newcase "" "--host/--user/--password on the command line"
ssh_ --host 127.0.0.1 --port 9 --user username --allow-plaintext-password --password "$SPECIAL"; rc=$?
check "login succeeds" '[ $rc -eq 0 ]'
run_ 'id'; check "user is passed through" 'grep -q "fake-car(username): id" "$out"'
"$tool/nbt-ssh.sh" --stop >/dev/null 2>&1

newcase "" "--password=VALUE form and NBT_ALLOW_PLAINTEXT_PASSWORD=1"
NBT_ALLOW_PLAINTEXT_PASSWORD=1 "$tool/nbt-ssh.sh" --target 127.0.0.1:9 "--password=$SPECIAL" </dev/null >"$out" 2>&1; rc=$?
check "login succeeds" '[ $rc -eq 0 ]'
"$tool/nbt-ssh.sh" --stop >/dev/null 2>&1

newcase "" "--password-stdin"
printf '%s\n' "$SPECIAL" | "$tool/nbt-ssh.sh" --target 127.0.0.1:9 --allow-plaintext-password --password-stdin >"$out" 2>&1; rc=$?
check "login succeeds" '[ $rc -eq 0 ]'
"$tool/nbt-ssh.sh" --stop >/dev/null 2>&1

newcase "" "command-line password wins over the config file"
printf 'allow_plaintext_password=true\npassword=wrong-one\n' > "$tool/nbt-ssh.conf"; chmod 600 "$tool/nbt-ssh.conf"
ssh_ --target 127.0.0.1:9 --password "$SPECIAL"; rc=$?
check "login succeeds" '[ $rc -eq 0 ]'
"$tool/nbt-ssh.sh" --stop >/dev/null 2>&1

# ------------------------------------------------------------------ hints
newcase "" "config readable by others: one chmod hint, --quiet / quiet: true silence it"
printf 'allow_plaintext_password: true\npassword: %s\n' "$(q "$SPECIAL")" > "$T/my.yaml"; chmod 644 "$T/my.yaml"
ssh_ --config "$T/my.yaml" --target 127.0.0.1:9; rc=$?
check "still logs in (hint is not an error)" '[ $rc -eq 0 ]'
check "exactly one hint line, mentioning chmod 600" '[ "$(grep -c "提示" "$out")" -eq 1 ] && grep -q "chmod 600" "$out"'
"$tool/nbt-ssh.sh" --stop >/dev/null 2>&1
ssh_ --config "$T/my.yaml" --target 127.0.0.1:9 --quiet; check "--quiet: no hint" '! grep -q "提示" "$out"'
"$tool/nbt-ssh.sh" --stop >/dev/null 2>&1
printf 'quiet: true\n' >> "$T/my.yaml"
ssh_ --config "$T/my.yaml" --target 127.0.0.1:9; check "quiet: true: no hint" '! grep -q "提示" "$out"'
"$tool/nbt-ssh.sh" --stop >/dev/null 2>&1

newcase "" "no host anywhere: the head unit is found at an address that is not hard-coded"
bin=$T/c$n/bin
printf '#!/bin/sh\necho "? (169.254.42.7) at 0:1c:d7:c8:b1:a5 on en7 [ethernet]"\necho "? (169.254.255.255) at ff:ff:ff:ff:ff:ff on en7 [ethernet]"\n' > "$bin/arp"
printf '#!/bin/sh\nfor a; do last=$prev; prev=$a; done\n[ "$last" = 169.254.42.7 ]\n' > "$bin/nc"   # only 169.254.42.7:22 answers
chmod +x "$bin/arp" "$bin/nc"
printf 'allow_plaintext_password: true\npassword: %s\n' "$(q "$SPECIAL")" > "$tool/nbt-ssh.yaml"; chmod 600 "$tool/nbt-ssh.yaml"
ssh_; rc=$?
check "found via the ENET neighbour list and logged in" '[ $rc -eq 0 ] && grep -q "169.254.42.7:22 open" "$out" && grep -q "NBT_TARGET=169.254.42.7" "$tool/state/session.env"'
check "the usual addresses were tried first" 'grep -q "169.254.199.119:22 no answer" "$out" && ! grep -q "169.254.255.255" "$out"'
"$tool/nbt-ssh.sh" --stop >/dev/null 2>&1
printf '#!/bin/sh\nexit 1\n' > "$bin/nc"
ssh_; rc=$?
check "nothing answers: connection failure (exit 1), not a config error" '[ $rc -eq 1 ] && grep -q "No head unit answered" "$out"'

newcase "" "--scan reports every address and its node; --node picks one; switching nodes"
bin=$T/c$n/bin
printf '#!/bin/sh\necho "? (169.254.42.7) at 0:1c:d7:c8:b1:a5 on en7 [ethernet]"\necho "? (169.254.42.8) at a8:10:87:f0:69:9e on en7 [ethernet]"\necho "? (169.254.42.9) at 0:52:c2:1e:f3:da on en7 [ethernet]"\n' > "$bin/arp"
printf '#!/bin/sh\nfor a; do last=$prev; prev=$a; done\ncase "$last" in 169.254.42.7|169.254.42.8) exit 0 ;; esac\nexit 1\n' > "$bin/nc"
chmod +x "$bin/arp" "$bin/nc"
printf '169.254.42.7 hu-omap\n169.254.42.8 hu-jacinto\n' > "$FAKE_DIR/nodes"
printf 'allow_plaintext_password: true\npassword: %s\n' "$(q "$SPECIAL")" > "$tool/nbt-ssh.yaml"; chmod 600 "$tool/nbt-ssh.yaml"
ssh_ --scan; rc=$?
check "--scan exit 0" '[ $rc -eq 0 ]'
check "--scan lists each usable address with its node" 'grep -Eq "169.254.42.7 +可以连  hu-omap" "$out" && grep -Eq "169.254.42.8 +可以连  hu-jacinto" "$out"'
check "--scan lists closed addresses" 'grep -Eq "169.254.42.9 +不通" "$out" && grep -Eq "169.254.199.119 +不通" "$out"'
check "--scan only scans: no session, no container left" '[ ! -f "$tool/state/session.env" ] && [ "$(cat "$FAKE_DIR/containers.json" 2>/dev/null || echo "{}")" = "{}" ]'
check "--scan leaves no relay running" '! pgrep -f "relay.py [0-9]+ 169.254.42" >/dev/null'
ssh_ --bg --node hu-jacinto; rc=$?
check "--node hu-jacinto connects to the jacinto address" '[ $rc -eq 0 ] && grep -q "NBT_TARGET=169.254.42.8" "$tool/state/session.env" && grep -q "NBT_NODE=hu-jacinto" "$tool/state/session.env"'
ssh_ --bg --node hu-jacinto; check "same node again: already connected, no scan" 'grep -q "已经连着（169.254.42.8，hu-jacinto）" "$out" && ! grep -q "扫描" "$out"'
ssh_ --bg --node hu-nothing; rc=$?
check "unknown node: exit 1, and the open session is kept" '[ $rc -eq 1 ] && grep -q "没有找到" "$out" && grep -q "NBT_TARGET=169.254.42.8" "$tool/state/session.env"'
run_ 'uname -n'; check "kept session still works" 'tail -1 "$out" | grep -q "fake-car(root): uname -n"'
ssh_ --bg --node hu-omap; rc=$?
check "--node hu-omap switches: old session closed, new one on omap" '[ $rc -eq 0 ] && grep -q "已断开原来的后台会话（169.254.42.8，hu-jacinto）" "$out" && grep -q "NBT_NODE=hu-omap" "$tool/state/session.env"'
ssh_ --bg --host 169.254.42.8; rc=$?
check "--host switches back" '[ $rc -eq 0 ] && grep -q "NBT_TARGET=169.254.42.8" "$tool/state/session.env"'
ssh_ --bg --host 169.254.42.8 --node hu-omap; rc=$?; check "--host with --node: config error" '[ $rc -eq 2 ]'
"$tool/nbt-ssh.sh" --stop >/dev/null 2>&1
printf 'right-password' > "$FAKE_DIR/expected_pw"
ssh_ --scan; rc=$?
check "--scan with a wrong password: exit 5, says so per address" '[ $rc -eq 5 ] && grep -q "密码被拒绝" "$out"'
printf 'password: x\n' > "$tool/nbt-ssh.yaml"
ssh_ --scan; rc=$?
check "--scan without a usable password: ports only, exit 0" '[ $rc -eq 0 ] && grep -q "识别不了节点" "$out"'
ssh_ --node hu-omap; rc=$?; check "--node without a usable password: exit 2" '[ $rc -eq 2 ]'
rm -f "$tool/nbt-ssh.yaml"

# ------------------------------------------------------------------ errors only for config / connection / auth
newcase "right-password" "wrong password"
ssh_ --target 127.0.0.1:9 --allow-plaintext-password --password "$SPECIAL"; rc=$?
check "authentication failure: exit 5 with message" '[ $rc -eq 5 ] && grep -q "认证失败" "$out"'
check "nothing left behind" '[ ! -f "$tool/state/session.env" ] && [ -z "$(ls -A "$tool/state" | grep -v known_hosts)" ]'

newcase "" "connection failure"
touch "$FAKE_DIR/refuse_connect"
ssh_ --target 127.0.0.1:9 --allow-plaintext-password --password "$SPECIAL"; rc=$?
check "connection failure: exit 1 with message" '[ $rc -eq 1 ] && grep -q "连接失败" "$out"'

newcase "" "missing / broken config"
ssh_ --config "$T/nope.yaml"; rc=$?; check "missing --config file: exit 2" '[ $rc -eq 2 ] && grep -q "找不到配置文件" "$out"'
printf 'allow_plaintext_password: true\npassword: "%s\n' "$SPECIAL" > "$T/broken.yaml"
ssh_ --config "$T/broken.yaml" --target 127.0.0.1:9; rc=$?
check "unparsable config: exit 2, line number given" '[ $rc -eq 2 ] && grep -q "第 2 行" "$out"'
printf 'allow_plaintext_password: true\nhost: 127.0.0.1\n' > "$T/nopw.yaml"
ssh_ --config "$T/nopw.yaml" --target 127.0.0.1:9; rc=$?
check "plaintext on but no password anywhere: exit 2, no prompt" '[ $rc -eq 2 ] && grep -q "都没有密码" "$out"'

# ------------------------------------------------------------------ plaintext mode not enabled
newcase "" "allow_plaintext_password missing / false"
for line in "" "allow_plaintext_password: false"; do
    printf '%s\npassword: %s\n' "$line" "$(q "$SPECIAL")" > "$tool/nbt-ssh.yaml"
    : > "$FAKE_DIR/calls.log"
    ssh_ --target 127.0.0.1:9; rc=$?
    check "config password NOT used (${line:-no allow line}); hint shown" '[ $rc -eq 2 ] && grep -q "password 没有使用" "$out"'
    check "no login attempt was made" '! grep -q "ControlMaster=yes" "$FAKE_DIR/calls.log"'
done
ssh_ --target 127.0.0.1:9 --password "$SPECIAL"; rc=$?
check "--password without the switch: exit 2 explaining how to enable" '[ $rc -eq 2 ] && grep -q "allow-plaintext-password" "$out"'
rm -f "$tool/nbt-ssh.yaml"
check "nbt-ssh.sh --help still works" '"$tool/nbt-ssh.sh" --help | grep -q "save-password"'

# ------------------------------------------------------------------ the password never leaks
echo "[leak check] terminal output, logs, docker command lines, leftover files"
leak=0
for f in "$T"/c*/out.txt "$T"/c*/tool/logs/* "$T"/c*/fake/calls.log; do
    [ -f "$f" ] || continue
    if grep -qF -- 'a"ss' "$f" || grep -qF -- '中文密码' "$f" || grep -qF -- 'wrong-one' "$f"; then
        leak=1; echo "  password found in $f"
    fi
done
check "password not in any output, log or docker argv" '[ $leak -eq 0 ]'
check "no secret folders left behind" '[ -z "$(find "$T" -name ".secret.*" -mindepth 3)" ]'

echo
echo "passed $pass, failed $fail"
[ $fail -eq 0 ]
