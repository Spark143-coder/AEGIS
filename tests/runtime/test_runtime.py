"""Checks the AEGIS runtime (runtime/aegis_rt.c): print/read formats, input errors, and
tests/misc/aes.aegis end to end against the FIPS-197 appendix C.1 test vector.
Run: python3 tests/runtime/test_runtime.py -v. Override tools with AEGIS_BIN or CLANG_BIN.
"""

from __future__ import annotations

import os
import platform
import shutil
import subprocess
import tempfile
import unittest

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
RUNTIME = os.path.join(REPO_ROOT, "runtime", "aegis_rt.c")


def _find_tool(env_var, candidates):
    explicit = os.environ.get(env_var)
    if explicit:
        return explicit
    for name in candidates:
        path = shutil.which(name)
        if path:
            return path
    return None


COMPILER = os.environ.get("AEGIS_BIN", os.path.join(REPO_ROOT, "build-qa-rel", "aegis"))
CLANG = _find_tool("CLANG_BIN", ["clang-18", "clang"]) or ""
X86 = platform.machine() in ("x86_64", "AMD64")


def _aes_sbox():
    sbox = [0] * 256
    p = q = 1
    sbox[0] = 0x63
    while True:
        p = (p ^ (p << 1) ^ (0x1B if p & 0x80 else 0)) & 0xFF
        q ^= q << 1
        q ^= q << 2
        q ^= q << 4
        q &= 0xFF
        if q & 0x80:
            q ^= 0x09
        rot = lambda x, n: ((x << n) | (x >> (8 - n))) & 0xFF
        sbox[p] = q ^ rot(q, 1) ^ rot(q, 2) ^ rot(q, 3) ^ rot(q, 4) ^ 0x63
        if p == 1:
            return sbox


def aes128_key_expansion(key):
    sbox = _aes_sbox()
    words = [list(key[4 * i:4 * i + 4]) for i in range(4)]
    rcon = 1
    for i in range(4, 44):
        t = list(words[i - 1])
        if i % 4 == 0:
            t = [sbox[b] for b in t[1:] + t[:1]]
            t[0] ^= rcon
            rcon = ((rcon << 1) ^ (0x1B if rcon & 0x80 else 0)) & 0xFF
        words.append([a ^ b for a, b in zip(words[i - 4], t)])
    return bytes(b for w in words for b in w)


FIPS197_KEY = bytes(range(16))
FIPS197_PLAINTEXT = bytes.fromhex("00112233445566778899aabbccddeeff")
FIPS197_CIPHERTEXT = "69c4e0d86a7b0430d8cdb78070b4c55a"

FORMATS_PROGRAM = """
fn main() {
    let pub u8 a = 0; let pub u16 b = 0; let pub u32 c = 0; let pub u64 d = 0; let pub u128 e = 0; let pub bool f = false;
    read(a); read(b); read(c); read(d); read(e); read(f);
    print(a, b, c, d, e, f);
    print_hex(a, b, c, d, e, f);
    let pub u8[4] x; read_hex(x);
    let pub u32[2] y; read_hex(y);
    let pub bool[3] z; read_hex(z);
    print(x, y, z);
    print_hex(x, y, z);
    read(x[2]);
    print(x);
    print(7);
}
"""

FORMATS_INPUT = ("255 0xffff 4294967295 18446744073709551615 340282366920938463463374607431768211455 true\n"
                 "01 ab 00 ff  0000001f deadbeef  01 00 01\n 9\n")

FORMATS_OUTPUT = ("255 65535 4294967295 18446744073709551615 340282366920938463463374607431768211455 true\n"
                  "ff ffff ffffffff ffffffffffffffff ffffffffffffffffffffffffffffffff 01\n"
                  "[1, 171, 0, 255] [31, 3735928559] [true, false, true]\n"
                  "01ab00ff 0000001fdeadbeef 010001\n"
                  "[1, 171, 9, 255]\n"
                  "7\n")

INPUT_ERRORS = [
    ("256\n", "read(u8): value '256' is out of range"),
    ("abc\n", "read(u8): invalid number 'abc'"),
    ("", "read(u8): unexpected end of input"),
    ("1 1 1 1 1 maybe\n", "read(bool): expected true/false/1/0 but found 'maybe'"),
    ("1 1 1 1 340282366920938463463374607431768211456 1\n", "read(u128): value"),
    ("1 1 1 1 1 1\n01ab00f", "read_hex(u8[]): unexpected end of input"),
    ("1 1 1 1 1 1\n01ab00ff 0000001fdeadbeef 010002\n", "read_hex(bool[]): element 2 is out of range"),
    ("1 1 1 1 1 1\n01zb00ff\n", "read_hex(u8[]): invalid hex digit 'z'"),
]


class Runtime(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not os.path.exists(COMPILER):
            raise unittest.SkipTest(f"compiler not found: {COMPILER} (set AEGIS_BIN)")
        if not CLANG:
            raise unittest.SkipTest("clang not found; set CLANG_BIN")
        cls._tmp = tempfile.TemporaryDirectory(prefix="aegis_runtime_")
        cls.workdir = cls._tmp.name

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    def _build(self, name, source_path, *flags, opt="-O2"):
        ll = os.path.join(self.workdir, name + ".ll")
        proc = subprocess.run([COMPILER, source_path, "-o", ll, *flags], cwd=self.workdir,
                              capture_output=True, text=True, timeout=120)
        self.assertEqual(proc.returncode, 0, proc.stderr.strip())
        exe = os.path.join(self.workdir, name)
        link = subprocess.run([CLANG, opt, "-w", ll, RUNTIME, "-o", exe], capture_output=True, text=True,
                              timeout=300)
        self.assertEqual(link.returncode, 0, link.stderr.strip())
        return exe

    def _source(self, name, text):
        path = os.path.join(self.workdir, name + ".aegis")
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        return path

    def test_runtime_compiles_cleanly(self):
        obj = os.path.join(self.workdir, "aegis_rt.o")
        proc = subprocess.run([CLANG, "-std=c11", "-Wall", "-Wextra", "-Werror", "-c", RUNTIME, "-o", obj],
                              capture_output=True, text=True, timeout=120)
        self.assertEqual(proc.returncode, 0, proc.stderr.strip())

    def test_aes_fips197_end_to_end(self):
        stdin = FIPS197_PLAINTEXT.hex() + "\n" + aes128_key_expansion(FIPS197_KEY).hex() + "\n"
        aes = os.path.join(REPO_ROOT, "tests", "misc", "aes.aegis")
        modes = [("default", ())] + ([("simd", ("--simd",))] if X86 else [])
        for mode, flags in modes:
            for opt in ("-O0", "-O2"):
                with self.subTest(mode=mode, opt=opt):
                    exe = self._build(f"aes_{mode}{opt}", aes, *flags, opt=opt)
                    run = subprocess.run([exe], input=stdin, capture_output=True, text=True, timeout=60)
                    self.assertEqual(run.returncode, 0, run.stderr.strip())
                    self.assertEqual(run.stdout.strip(), FIPS197_CIPHERTEXT)

    def test_formats(self):
        exe = self._build("formats", self._source("formats", FORMATS_PROGRAM))
        run = subprocess.run([exe], input=FORMATS_INPUT, capture_output=True, text=True, timeout=60)
        self.assertEqual(run.returncode, 0, run.stderr.strip())
        self.assertEqual(run.stdout, FORMATS_OUTPUT)

    def test_input_errors_exit_1(self):
        exe = self._build("errors", self._source("errors", FORMATS_PROGRAM))
        for stdin, message in INPUT_ERRORS:
            with self.subTest(input=stdin):
                run = subprocess.run([exe], input=stdin, capture_output=True, text=True, timeout=60)
                self.assertEqual(run.returncode, 1)
                self.assertIn("aegis runtime: " + message, run.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
