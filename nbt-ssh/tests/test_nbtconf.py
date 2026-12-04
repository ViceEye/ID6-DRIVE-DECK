#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Unit tests for nbtconf.py (config formats, escapes, special characters, no password in errors).
Run:  python3 -I tests/test_nbtconf.py"""
import json
import os
import shlex
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
NBTCONF = os.path.join(HERE, "..", "nbtconf.py")
# spaces (also leading/trailing), both quotes, backslash, $, backtick, #, =, Chinese, shell metacharacters
SPECIAL = "  p a\"ss'\\ $HOME `id` 中文密码 #!=;&|*?<>~%{}  "
MARK = "SeCrEt-7f3a"


def run(args, stdin=None):
    p = subprocess.run([sys.executable, "-I", NBTCONF] + args, input=stdin, capture_output=True)
    return p.returncode, p.stdout.decode(), p.stderr.decode()


def parse_assignments(out):
    d = {}
    for line in out.splitlines():
        k, v = line.split("=", 1)
        d[k] = shlex.split(v)[0] if v else ""
    return d


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.pw = os.path.join(self.tmp.name, "pw")

    def tearDown(self):
        self.tmp.cleanup()

    def conf(self, name, text, mode=0o600):
        p = os.path.join(self.tmp.name, name)
        with open(p, "w", encoding="utf-8") as f:
            f.write(text)
        os.chmod(p, mode)
        return p

    def load(self, name, text, *extra):
        rc, out, err = run(["load", self.conf(name, text), self.pw] + list(extra))
        return rc, (parse_assignments(out) if rc == 0 else {}), out, err

    def secret(self):
        with open(self.pw, "rb") as f:
            return f.read().decode("utf-8")


class Formats(Base):
    def check(self, name, text, expect_pw):
        rc, cfg, out, err = self.load(name, text)
        self.assertEqual(rc, 0, err)
        self.assertEqual(cfg["CFG_ALLOW"], "1")
        self.assertEqual(cfg["CFG_PASSWORD_WRITTEN"], "1")
        self.assertEqual(self.secret(), expect_pw)
        self.assertNotIn(expect_pw.strip() or "x", out + err)
        self.assertEqual(os.stat(self.pw).st_mode & 0o777, 0o600)
        return cfg

    def test_yaml_example(self):
        cfg = self.check(
            "c.yaml",
            'allow_plaintext_password: true\npassword: "mypassword"\n'
            "host: 192.168.1.100\nuser: username\nport: 2222\n",
            "mypassword",
        )
        self.assertEqual((cfg["CFG_HOST"], cfg["CFG_USER"], cfg["CFG_PORT"]), ("192.168.1.100", "username", "2222"))

    def test_special_in_every_format_json_style_escapes(self):
        q = json.dumps(SPECIAL, ensure_ascii=False)  # "\"" and "\\" escapes are valid in all four formats
        self.check("c.env", "ALLOW_PLAINTEXT_PASSWORD=true\nPASSWORD=%s\n" % q, SPECIAL)
        self.check(
            "c.json", json.dumps({"allow_plaintext_password": True, "password": SPECIAL}, ensure_ascii=False), SPECIAL
        )
        self.check("c.toml", "allow_plaintext_password = true\npassword = %s\n" % q, SPECIAL)
        self.check("c.yaml", "allow_plaintext_password: true\npassword: %s\n" % q, SPECIAL)
        self.check("c.yml", "allow_plaintext_password: yes\npassword: %s  # comment\n" % q, SPECIAL)

    def test_env_variants(self):
        self.check("a.env", "export NBT_ALLOW_PLAINTEXT_PASSWORD=1\nNBT_PASSWORD='a\"b\\c $x #y'\n", 'a"b\\c $x #y')
        self.check(
            "b.env",
            "allow_plaintext_password = on\npassword = plain$word#notcomment   # comment\n",
            "plain$word#notcomment",
        )
        self.check("c.env", 'allow_plaintext_password=true\npassword="tab\\there \\$HOME \\q"\n', "tab\there $HOME \\q")
        self.check("d.env", "\ufeffallow_plaintext_password=true\r\npassword=中文 密码\r\n", "中文 密码")

    def test_yaml_variants(self):
        self.check(
            "a.yaml", "---\nallow_plaintext_password: true\npassword: 'it''s \\ $x \"q\" #h'\n", 'it\'s \\ $x "q" #h'
        )
        self.check("b.yaml", 'allow_plaintext_password: true\npassword: "\\u4e2d\\x41\\t\\\\"\n', "中A\t\\")
        self.check("c.yaml", "allow_plaintext_password: true\npassword: 0123 # octal-looking stays text\n", "0123")

    def test_toml_variants(self):
        self.check("a.toml", "allow_plaintext_password = true\npassword = 'C:\\path \"x\" $y'\n", 'C:\\path "x" $y')
        self.check(
            "b.toml", 'allow_plaintext_password = true\npassword = "\\u00e9\\\\ \\"q\\""\nport = 2_222\n', 'é\\ "q"'
        )

    def test_json_number_password_and_nbt_prefix(self):
        self.check("a.json", '{"NBT_ALLOW_PLAINTEXT_PASSWORD": "true", "NBT_PASSWORD": 123456}', "123456")


class DefaultModeUnchanged(Base):
    def test_password_ignored_when_not_allowed(self):
        for allow_line in ("", "allow_plaintext_password: false\n"):
            if os.path.exists(self.pw):
                os.remove(self.pw)
            rc, cfg, out, err = self.load("c.yaml", allow_line + "password: %s\n" % MARK)
            self.assertEqual(rc, 0, err)
            self.assertEqual(cfg["CFG_ALLOW"], "0")
            self.assertEqual(cfg["CFG_HAS_PASSWORD"], "1")
            self.assertEqual(cfg["CFG_PASSWORD_WRITTEN"], "0")
            self.assertFalse(os.path.exists(self.pw))

    def test_cli_allow_flag(self):
        rc, cfg, _, err = self.load("c.env", "password=%s\n" % MARK, "--allow")
        self.assertEqual(rc, 0, err)
        self.assertEqual(self.secret(), MARK)

    def test_mode_reported(self):
        rc, cfg, _, _ = self.load("c.env", "password=x\n")
        self.assertEqual(cfg["CFG_MODE"], "600")


class ErrorsNeverShowPassword(Base):
    BAD = {
        "u.yaml": 'allow_plaintext_password: true\npassword: "%s\n',  # unclosed quote
        "x.yaml": 'allow_plaintext_password: true\npassword: "%s \\q"\n',  # bad escape
        "n.yaml": "allow_plaintext_password: true\npassword:\n  nested: %s\n",
        "u.env": 'allow_plaintext_password=true\npassword="%s\n',
        "t.env": "allow_plaintext_password=true\npassword='%s' trailing\n",
        "u.toml": "allow_plaintext_password = true\npassword = %s\n",  # unquoted string
        "s.toml": '[server]\npassword = "%s"\n',
        "b.json": '{"allow_plaintext_password": true, "password": "%s" "oops"}',
        "d.yaml": "password: a\npassword: %s\n",  # duplicate key
        "v.yaml": "allow_plaintext_password: maybe\npassword: %s\n",
    }

    def test_errors(self):
        for name, tmpl in self.BAD.items():
            rc, _, out, err = self.load(name, tmpl % MARK)
            self.assertEqual(rc, 2, name)
            self.assertIn("配置错误", err, name)
            self.assertNotIn(MARK, out + err, name)
            self.assertNotIn("Traceback", err, name)

    def test_newline_rejected(self):
        rc, _, out, err = self.load("c.json", json.dumps({"allow_plaintext_password": True, "password": MARK + "\nx"}))
        self.assertEqual(rc, 2)
        self.assertNotIn(MARK, out + err)

    def test_missing_file(self):
        rc, out, err = run(["load", os.path.join(self.tmp.name, "nope.yaml"), self.pw])
        self.assertEqual(rc, 2)


class Stdin(Base):
    def test_one_newline_removed_only(self):
        for data, want in (
            (SPECIAL.encode() + b"\n", SPECIAL),
            (b"abc\r\n", "abc"),
            (b"abc", "abc"),
            (b" x \n", " x "),
        ):
            rc, out, err = run(["stdin", self.pw], stdin=data)
            self.assertEqual(rc, 0, err)
            self.assertEqual(self.secret(), want)
            self.assertEqual(out, "")

    def test_empty_and_multiline(self):
        self.assertEqual(run(["stdin", self.pw], stdin=b"")[0], 2)
        rc, out, err = run(["stdin", self.pw], stdin=MARK.encode() + b"\nsecond\n")
        self.assertEqual(rc, 2)
        self.assertNotIn(MARK, out + err)


if __name__ == "__main__":
    unittest.main(verbosity=1)
