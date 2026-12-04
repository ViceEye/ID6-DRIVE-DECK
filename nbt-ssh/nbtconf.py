#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Config / password helper for nbt-ssh.sh (Python 3.9 standard library only).

  nbtconf.py load FILE PWFILE [--allow]   parse FILE, print non-secret settings as shell assignments;
                                          if plaintext passwords are allowed (--allow or
                                          allow_plaintext_password in FILE) and FILE has a password,
                                          write it byte-exact to PWFILE (mode 0600)
  nbtconf.py stdin PWFILE                 read the password from standard input into PWFILE
                                          (only one trailing newline is removed)

Formats by extension: .json, .toml, .yaml/.yml, anything else = .env (KEY=value).
Flat key/value files only (no sections / nesting). Settings, in any letter case, with an optional NBT_ prefix:
  host, port, user, password, allow_plaintext_password, quiet

The password is never printed. Error messages give a line number, never the line's text.
Exit codes: 0 ok, 2 configuration problem.
"""
import json
import os
import re
import shlex
import sys

KNOWN = ("host", "port", "user", "password", "allow_plaintext_password", "quiet")
TRUE = ("true", "yes", "on", "1")
FALSE = ("false", "no", "off", "0")
KEY_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_.-]*")


class ConfError(Exception):
    pass


def err(lineno, msg):
    return ConfError("第 %d 行：%s" % (lineno, msg) if lineno else msg)


def rest_is_comment(rest, lineno):
    rest = rest.strip()
    if rest and not rest.startswith("#"):
        raise err(lineno, "引号后面还有多余内容（需要的话把整个值放进引号里）")


ENV_ESC = {"\\": "\\", '"': '"', "'": "'", "$": "$", "`": "`", "n": "\n", "r": "\r", "t": "\t"}


def read_env_double(s, lineno):
    """s starts after the opening quote. Returns (value, rest after the closing quote).
    Known escapes are decoded; any other backslash is kept as is (\\q stays \\q). $ is never expanded."""
    out, i = [], 0
    while i < len(s):
        c = s[i]
        if c == '"':
            return "".join(out), s[i + 1 :]
        if c == "\\" and i + 1 < len(s):
            n = s[i + 1]
            out.append(ENV_ESC.get(n, "\\" + n))
            i += 2
            continue
        out.append(c)
        i += 1
    raise err(lineno, "双引号没有闭合（不支持跨行的值）")


def parse_env(text):
    d = {}
    for lineno, line in enumerate(text.split("\n"), 1):
        if line.endswith("\r"):
            line = line[:-1]
        s = line.lstrip(" \t")
        if not s or s.startswith("#"):
            continue
        if s.startswith("export ") or s.startswith("export\t"):
            s = s[7:].lstrip(" \t")
        m = KEY_RE.match(s)
        if not m:
            raise err(lineno, "应该是 KEY=value 的格式")
        key = m.group(0)
        r = s[m.end() :].lstrip(" \t")
        if not r.startswith("="):
            raise err(lineno, "应该是 KEY=value 的格式")
        r = r[1:].lstrip(" \t")
        if r.startswith('"'):
            val, rest = read_env_double(r[1:], lineno)
            rest_is_comment(rest, lineno)
        elif r.startswith("'"):
            end = r.find("'", 1)
            if end < 0:
                raise err(lineno, "单引号没有闭合（不支持跨行的值）")
            val = r[1:end]
            rest_is_comment(r[end + 1 :], lineno)
        else:
            val = re.split(r"[ \t]#", r, 1)[0].rstrip(" \t")
        add(d, key, val, lineno)
    return d


YAML_ESC = {
    "0": "\0",
    "a": "\a",
    "b": "\b",
    "t": "\t",
    "\t": "\t",
    "n": "\n",
    "v": "\v",
    "f": "\f",
    "r": "\r",
    "e": "\x1b",
    " ": " ",
    '"': '"',
    "/": "/",
    "\\": "\\",
    "N": "\x85",
    "_": "\xa0",
    "L": " ",
    "P": " ",
}


def parse_yaml(text):
    d = {}
    for lineno, line in enumerate(text.split("\n"), 1):
        if line.endswith("\r"):
            line = line[:-1]
        if not line.strip() or line.lstrip().startswith("#") or line.rstrip() in ("---", "..."):
            continue
        if line[0] in " \t":
            raise err(lineno, "只支持顶层的 key: value（不支持缩进和嵌套）")
        m = KEY_RE.match(line)
        if not m or not re.match(r"[ \t]*:([ \t]|$)", line[m.end() :]):
            raise err(lineno, "应该是 key: value 的格式")
        key = m.group(0)
        r = line[m.end() :].lstrip(" \t")[1:].lstrip(" \t")
        if r.startswith('"'):
            val, rest = read_yaml_double(r[1:], lineno)
            rest_is_comment(rest, lineno)
        elif r.startswith("'"):
            out, i = [], 1
            while True:
                j = r.find("'", i)
                if j < 0:
                    raise err(lineno, "单引号没有闭合（不支持跨行的值）")
                out.append(r[i:j])
                if r[j + 1 : j + 2] == "'":
                    out.append("'")
                    i = j + 2
                    continue
                break
            val = "".join(out)
            rest_is_comment(r[j + 1 :], lineno)
        else:
            val = re.split(r"[ \t]#", r, 1)[0].rstrip(" \t")
            if val[:1] in ("[", "]", "{", "}", "&", "*", "!", "|", ">", "%", "@", "`", ","):
                raise err(lineno, "这个值以 YAML 特殊符号开头，请用引号括起来")
            if re.search(r":([ \t]|$)", val):
                raise err(lineno, "值里有「: 」，请用引号括起来")
            if val in ("~", "null", "Null", "NULL"):
                val = ""
        add(d, key, val, lineno)
    return d


def read_yaml_double(s, lineno):
    out, i = [], 0
    while i < len(s):
        c = s[i]
        if c == '"':
            return "".join(out), s[i + 1 :]
        if c == "\\":
            n = s[i + 1 : i + 2]
            if n in ("x", "u", "U"):
                k = {"x": 2, "u": 4, "U": 8}[n]
                h = s[i + 2 : i + 2 + k]
                if len(h) != k or not re.fullmatch(r"[0-9A-Fa-f]+", h):
                    raise err(lineno, "\\%s 后面要跟 %d 位十六进制数" % (n, k))
                try:
                    out.append(chr(int(h, 16)))
                except ValueError:
                    raise err(lineno, "\\%s 转义的码点无效" % n)
                i += 2 + k
                continue
            if n and YAML_ESC.get(n) is not None:
                out.append(YAML_ESC[n])
                i += 2
                continue
            raise err(lineno, "不认识的转义（反斜杠本身请写成 \\\\，或者改用单引号）")
        out.append(c)
        i += 1
    raise err(lineno, "双引号没有闭合（不支持跨行的值）")


TOML_ESC = {"b": "\b", "t": "\t", "n": "\n", "f": "\f", "r": "\r", '"': '"', "\\": "\\", "e": "\x1b"}


def parse_toml(text):
    d = {}
    for lineno, line in enumerate(text.split("\n"), 1):
        if line.endswith("\r"):
            line = line[:-1]
        s = line.strip(" \t")
        if not s or s.startswith("#"):
            continue
        if s.startswith("["):
            raise err(lineno, "不支持 [表]，只支持顶层的 key = value")
        m = re.match(r"([A-Za-z0-9_-]+)[ \t]*=[ \t]*", s)
        if not m:
            raise err(lineno, "应该是 key = value 的格式（不支持点号和带引号的键）")
        key, r = m.group(1), s[m.end() :]
        if r.startswith('"""') or r.startswith("'''"):
            raise err(lineno, "不支持多行字符串")
        if r.startswith('"'):
            val, rest = read_toml_double(r[1:], lineno)
        elif r.startswith("'"):
            end = r.find("'", 1)
            if end < 0:
                raise err(lineno, "单引号没有闭合")
            val, rest = r[1:end], r[end + 1 :]
        else:
            mm = re.match(r"(true|false|[+-]?[0-9][0-9_]*)(?=[ \t]*(#|$))", r)
            if not mm:
                raise err(lineno, "字符串要加引号；只支持字符串、true/false 和整数")
            tok, rest = mm.group(1), r[mm.end() :]
            val = {"true": True, "false": False}.get(tok)
            if val is None:
                val = int(tok.replace("_", ""))
        rest_is_comment(rest, lineno)
        add(d, key, val, lineno)
    return d


def read_toml_double(s, lineno):
    out, i = [], 0
    while i < len(s):
        c = s[i]
        if c == '"':
            return "".join(out), s[i + 1 :]
        if c == "\\":
            n = s[i + 1 : i + 2]
            if n in ("u", "U"):
                k = 4 if n == "u" else 8
                h = s[i + 2 : i + 2 + k]
                if len(h) != k or not re.fullmatch(r"[0-9A-Fa-f]+", h):
                    raise err(lineno, "\\%s 后面要跟 %d 位十六进制数" % (n, k))
                try:
                    out.append(chr(int(h, 16)))
                except ValueError:
                    raise err(lineno, "\\%s 转义的码点无效" % n)
                i += 2 + k
                continue
            if n in TOML_ESC:
                out.append(TOML_ESC[n])
                i += 2
                continue
            raise err(lineno, "不认识的转义（反斜杠本身请写成 \\\\，或者改用单引号）")
        out.append(c)
        i += 1
    raise err(lineno, "双引号没有闭合")


def parse_json(text):
    try:
        obj = json.loads(text)
    except json.JSONDecodeError as e:  # message only; e.doc (the file text) is never shown
        raise err(e.lineno, "JSON 语法错误（第 %d 列）" % e.colno)
    if not isinstance(obj, dict):
        raise ConfError("JSON 顶层必须是一个对象 {...}")
    d = {}
    for k, v in obj.items():
        if isinstance(v, (dict, list)) or v is None:
            raise ConfError("JSON 里「%s」的值只能是字符串、true/false 或数字" % k[:40])
        add(d, k, v, 0)
    return d


def add(d, key, val, lineno):
    k = key.lower()
    if k.startswith("nbt_"):
        k = k[4:]
    if k in d:
        raise err(lineno, "「%s」写了两次" % key[:40])
    d[k] = val


def as_bool(d, k):
    v = d.get(k)
    if v is None or isinstance(v, bool):
        return bool(v)
    if isinstance(v, int):
        if v in (0, 1):
            return bool(v)
    elif str(v).strip().lower() in TRUE + FALSE:
        return str(v).strip().lower() in TRUE
    raise ConfError("%s 只能是 true 或 false" % k)


def as_str(d, k):
    v = d.get(k)
    if v is None:
        return ""
    if isinstance(v, bool):
        raise ConfError("%s 应该是文字，不是 true/false" % k)
    return str(v)


def check_password(pw):
    """ssh reads an askpass answer up to the first CR/LF and at most 1023 bytes."""
    if "\n" in pw or "\r" in pw or "\0" in pw:
        raise ConfError("密码里不能有换行或 NUL 字符（ssh 不支持）")
    if len(pw.encode("utf-8")) > 1023:
        raise ConfError("密码太长（ssh 最多 1023 字节）")


def write_secret(path, data):
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "wb") as f:
        f.write(data)


def load(path, pwfile, cli_allow):
    try:
        with open(path, "rb") as f:
            raw = f.read()
    except OSError as e:
        raise ConfError("读不了配置文件 %s（%s）" % (path, e.strerror))
    try:
        text = raw.decode("utf-8-sig")
    except UnicodeDecodeError:
        raise ConfError("配置文件 %s 不是 UTF-8 编码" % path)
    ext = os.path.splitext(path)[1].lower()
    parser = {".json": parse_json, ".toml": parse_toml, ".yaml": parse_yaml, ".yml": parse_yaml}.get(ext, parse_env)
    try:
        d = parser(text)
    except ConfError as e:
        raise ConfError("配置文件 %s %s" % (path, e))

    allow = cli_allow or as_bool(d, "allow_plaintext_password")
    quiet = as_bool(d, "quiet")
    host, user = as_str(d, "host"), as_str(d, "user")
    port = d.get("port")
    if port is not None and port != "":
        if isinstance(port, bool) or not re.fullmatch(r"[0-9]{1,5}", str(port)) or not 0 < int(port) < 65536:
            raise ConfError("port 应该是 1-65535 的数字")
        port = str(int(port))
    else:
        port = ""
    pw = as_str(d, "password")
    has_pw = pw != ""
    if has_pw and allow:
        check_password(pw)
        write_secret(pwfile, pw.encode("utf-8"))
    unknown = sorted(k for k in d if k not in KNOWN)

    out = {
        "CFG_HOST": host,
        "CFG_PORT": port,
        "CFG_USER": user,
        "CFG_ALLOW": "1" if allow else "0",
        "CFG_QUIET": "1" if quiet else "0",
        "CFG_HAS_PASSWORD": "1" if has_pw else "0",
        "CFG_PASSWORD_WRITTEN": "1" if (has_pw and allow) else "0",
        "CFG_UNKNOWN": " ".join(k[:40] for k in unknown),
        "CFG_MODE": "%o" % (os.stat(path).st_mode & 0o777),
    }
    for k, v in out.items():
        print("%s=%s" % (k, shlex.quote(v)))


def from_stdin(pwfile):
    data = sys.stdin.buffer.read()
    if data.endswith(b"\n"):
        data = data[:-1]
        if data.endswith(b"\r"):
            data = data[:-1]
    try:
        pw = data.decode("utf-8")
    except UnicodeDecodeError:
        raise ConfError("标准输入里的密码不是 UTF-8")
    if not pw:
        raise ConfError("标准输入里没有密码")
    check_password(pw)
    write_secret(pwfile, data)


def main(argv):
    try:
        if len(argv) >= 3 and argv[0] == "load":
            load(argv[1], argv[2], "--allow" in argv[3:])
        elif len(argv) == 2 and argv[0] == "stdin":
            from_stdin(argv[1])
        else:
            print(__doc__, file=sys.stderr)
            return 2
    except ConfError as e:
        print("配置错误：%s" % e, file=sys.stderr)
        return 2
    except Exception as e:  # never let a traceback (with file contents) reach the terminal
        print("配置错误：读取时出了意外（%s）" % type(e).__name__, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
