#!/usr/bin/env python3
"""run_test.py - jalankan OS di Bochs tanpa GUI dan ketik perintah otomatis.

Keystroke dimasukkan lewat debugger Bochs ke buffer keyboard BIOS
(BDA 0x41A head, 0x41C tail, 0x41E..0x43D buffer), sehingga INT 0x16 di
readString() menerimanya seperti ketikan biasa. Setelah tiap perintah,
layar teks (0xB8000) di-dump dan dicetak.

Usage (dari root project, di WSL):
  python3 tests/run_test.py boot                 # boot sekali (inisialisasi map)
  python3 tests/run_test.py A|B|C|D              # tc_gen + jalankan skenario
  python3 tests/run_test.py all
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "out")
CONFIG = os.path.join(OUT, "bochs-test.config")
RC = os.path.join(OUT, "bochs-test.rc")

BOOT_TICKS = 40_000_000      # instruksi sampai shell siap
CMD_TICKS = 25_000_000       # instruksi per potongan ketikan

SCENARIOS = {
    "A": ["cd folder1", "cd folder4", "cd folder5", "cd ..", "ls"],
    "B": ["cat file_idx_0", "cat file_idx_63",
          "mv file_idx_0 folder1", "mv file_idx_63 folder1",
          "ls", "cd folder1", "ls"],
    "C": ["mkdir test", "mkdir A2", "mkdir C11", "ls"],
    "D": ["cp 8192 salin8192", "cp 512 salin512", "ls", "cat salin512"],
}

# Kriteria lulus: (perintah ke-i, teks yang harus muncul setelahnya)
EXPECT = {
    "A": [(4, ["folder5", "keos", "keoskeos"])],
    "B": [(0, ["Lampu kota menyala"]), (1, ["Di floppy satu koma"]),
          (6, ["file_idx_0", "file_idx_63"])],
    "C": [(3, ["test", "A2", "C11"])],
    "D": [(0, ["Error: storage tidak cukup"]), (2, ["salin512"]),
          (3, ["BBBBBBBB"])],
}
FORBID = {
    "A": [], "B": [(4, ["file_idx_0"])],
    "C": [(0, ["Error"]), (1, ["Error"]), (2, ["Error"])],
    "D": [(1, ["Error"]), (2, ["salin8192"])],
}


def write_config():
    with open(os.path.join(ROOT, "src/config/if2230.config")) as f:
        lines = [l for l in f if not l.startswith("log:")]
    lines += ["log: out/bochs-test.txt\n"]
    with open(CONFIG, "w") as f:
        f.writelines(lines)


def key_word(ch):
    return 0x1C0D if ch == "\r" else ord(ch)


def run(commands, tag):
    rc = ["sb %d" % BOOT_TICKS, "c"]
    dumps = []
    for i, cmd in enumerate(commands):
        keys = cmd + "\r"
        for start in range(0, len(keys), 15):          # buffer BIOS maks 15
            chunk = keys[start:start + 15]
            for j, ch in enumerate(chunk):
                rc.append("setpmem 0x%x 2 0x%x" % (0x41E + 2 * j, key_word(ch)))
            rc.append("setpmem 0x41a 2 0x1e")
            rc.append("setpmem 0x41c 2 0x%x" % (0x1E + 2 * len(chunk)))
            rc += ["sb %d" % CMD_TICKS, "c"]
        dump = os.path.join(OUT, "screen_%s_%d.bin" % (tag, i))
        rc.append('writemem "%s" 0xb8000 4000' % dump)
        dumps.append(dump)
    if not commands:
        dump = os.path.join(OUT, "screen_%s.bin" % tag)
        rc.append('writemem "%s" 0xb8000 4000' % dump)
        dumps.append(dump)
    rc.append("q")
    with open(RC, "w") as f:
        f.write("\n".join(rc) + "\n")
    for d in dumps:
        if os.path.exists(d):
            os.remove(d)
    subprocess.run(["bochs", "-f", CONFIG, "-q", "-rc", RC], cwd=ROOT,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                   timeout=600)
    screens = []
    for d in dumps:
        if not os.path.exists(d):
            screens.append("<dump tidak ada - Bochs crash? cek out/bochs-test.txt>")
            continue
        raw = open(d, "rb").read()
        rows = ["".join(chr(c) if 32 <= c < 127 else " " for c in raw[r * 160:(r + 1) * 160:2]).rstrip()
                for r in range(25)]
        while rows and not rows[-1]:
            rows.pop()
        screens.append("\n".join(rows))
    return screens


def test_case(case):
    subprocess.run([sys.executable, os.path.join(ROOT, "tests/tc_gen.py"), case], cwd=ROOT, check=True)
    cmds = SCENARIOS[case]
    screens = run(cmds, case)
    ok = True
    for i, (cmd, scr) in enumerate(zip(cmds, screens)):
        print("---- [%s] setelah '%s' ----" % (case, cmd))
        print(scr)
    # cek hanya bagian layar setelah prompt perintah tsb.
    for idx, needles in EXPECT[case]:
        part = screens[idx].split("$" + cmds[idx])[-1]
        for n in needles:
            if n not in part:
                ok = False
                print("GAGAL: '%s' tidak muncul setelah '%s'" % (n, cmds[idx]))
    for idx, needles in FORBID[case]:
        part = screens[idx].split("$" + cmds[idx])[-1]
        for n in needles:
            if n in part:
                ok = False
                print("GAGAL: '%s' tidak boleh muncul setelah '%s'" % (n, cmds[idx]))
    print("==== Test case %s: %s ====\n" % (case, "LULUS" if ok else "GAGAL"))
    return ok


def boot():
    print(run([], "boot")[0])


if __name__ == "__main__":
    arg = sys.argv[1].upper() if len(sys.argv) > 1 else "ALL"
    write_config()
    if arg == "BOOT":
        boot()
        sys.exit(0)
    cases = list(SCENARIOS) if arg == "ALL" else [arg]
    results = {}
    for c in cases:
        boot()                      # boot bersih: fillMap() di image baru
        results[c] = test_case(c)
    print("Ringkasan:", ", ".join("%s=%s" % (c, "LULUS" if r else "GAGAL") for c, r in results.items()))
    sys.exit(0 if all(results.values()) else 1)
