#!/usr/bin/env python3
"""tc_gen.py - pengganti tc_gen.c (kit) untuk Milestone 2.

Membuat struktur filesystem test case langsung di out/system.img, sesuai
format pada src/c/filesystem.h:
  sektor 0x100 : map (512 byte, 1 = terpakai)
  sektor 0x101-0x102 : 64 node x 16 byte (P, S, nama[14])
  sektor 0x103 : 32 sector entry x 16 byte

Jalankan SETELAH OS di-boot sekali (agar fillMap() sudah menandai sektor
reserved), lalu:  python3 tests/tc_gen.py A|B|C|D [path/system.img]
"""
import sys

SECTOR = 512
MAP_SEC, NODE_SEC, SECT_SEC = 0x100, 0x101, 0x103
ROOT, FOLDER = 0xFF, 0xFF
MAX_NODE, MAX_SECTOR = 64, 32

LYRIC_A = (
    "Lampu kota menyala satu per satu\n"
    "kernel kecil berjalan di dalam waktu\n"
    "sektor demi sektor kubaca perlahan\n"
    "interrupt dua satu jadi jalan pulang\n"
)
LYRIC_B = (
    "Di floppy satu koma empat empat\n"
    "node dan map tersusun rapat\n"
    "bootloader memanggil, kernel menjawab\n"
    "shell menunggu perintah yang tepat\n"
)


class FS:
    def __init__(self, path):
        self.path = path
        with open(path, "rb") as f:
            self.img = bytearray(f.read())
        self.map = self.img[MAP_SEC * SECTOR:(MAP_SEC + 1) * SECTOR]
        self.nodes = self.img[NODE_SEC * SECTOR:(NODE_SEC + 2) * SECTOR]
        self.sects = self.img[SECT_SEC * SECTOR:(SECT_SEC + 1) * SECTOR]
        if not any(self.map[:16]):
            sys.exit("Map belum diinisialisasi: jalankan OS sekali dulu (make build-run).")
        # mulai dari filesystem kosong
        self.nodes[:] = bytes(len(self.nodes))
        self.sects[:] = bytes(len(self.sects))
        for i in range(16, 256):
            self.map[i] = 0

    def _set_node(self, idx, parent, s, name):
        assert 0 <= idx < MAX_NODE and len(name) <= 13
        off = idx * 16
        raw = name.encode("ascii")
        self.nodes[off:off + 16] = bytes([parent, s]) + raw + bytes(14 - len(raw))

    def folder(self, idx, parent, name):
        self._set_node(idx, parent, FOLDER, name)
        return idx

    def file(self, idx, parent, name, data):
        data = data.encode("ascii") if isinstance(data, str) else data
        need = max(1, (len(data) + SECTOR - 1) // SECTOR)
        assert need <= 16
        sidx = next(i for i in range(MAX_SECTOR) if self.sects[i * 16] == 0)
        free = [i for i in range(16, 256) if not self.map[i]][:need]
        assert len(free) == need, "storage habis"
        for j, sec in enumerate(free):
            self.map[sec] = 1
            chunk = data[j * SECTOR:(j + 1) * SECTOR]
            self.img[sec * SECTOR:(sec + 1) * SECTOR] = chunk + bytes(SECTOR - len(chunk))
            self.sects[sidx * 16 + j] = sec
        self._set_node(idx, parent, sidx, name)
        return idx

    def fill_storage(self, leave_free):
        """Tandai sektor data sebagai terpakai sampai tersisa leave_free."""
        free = [i for i in range(16, 256) if not self.map[i]]
        for sec in free[:max(0, len(free) - leave_free)]:
            self.map[sec] = 1

    def save(self):
        self.img[MAP_SEC * SECTOR:(MAP_SEC + 1) * SECTOR] = self.map
        self.img[NODE_SEC * SECTOR:(NODE_SEC + 2) * SECTOR] = self.nodes
        self.img[SECT_SEC * SECTOR:(SECT_SEC + 1) * SECTOR] = self.sects
        with open(self.path, "wb") as f:
            f.write(self.img)


def case_a(fs):
    """cd folder1 -> folder4 -> folder5, cd .., ls => folder5 keos keoskeos"""
    f1 = fs.folder(0, ROOT, "folder1")
    fs.folder(1, ROOT, "folder2")
    fs.folder(2, ROOT, "folder3")
    f4 = fs.folder(3, f1, "folder4")
    fs.folder(4, f4, "folder5")
    fs.file(5, f4, "keos", "keos\n")
    fs.file(6, f4, "keoskeos", "keoskeos\n")


def case_b(fs):
    """cat file_idx_0 & file_idx_63, lalu mv keduanya ke folder1"""
    fs.file(0, ROOT, "file_idx_0", LYRIC_A)
    fs.folder(10, ROOT, "folder1")
    fs.file(63, ROOT, "file_idx_63", LYRIC_B)


def case_c(fs):
    """mkdir test, A2, C11 di root (root dimulai dengan beberapa node)"""
    fs.folder(0, ROOT, "folder1")
    fs.file(1, ROOT, "readme", "halo\n")


def case_d(fs):
    """cp 8192 gagal (storage tidak cukup), cp 512 berhasil"""
    fs.file(0, ROOT, "8192", ("A" * 63 + "\n") * 128)   # 8192 byte, 16 sektor
    fs.file(1, ROOT, "512", ("B" * 63 + "\n") * 8)      # 512 byte, 1 sektor
    fs.fill_storage(leave_free=8)                         # < 16, >= 1


CASES = {"A": case_a, "B": case_b, "C": case_c, "D": case_d}

if __name__ == "__main__":
    if len(sys.argv) < 2 or sys.argv[1].upper() not in CASES:
        sys.exit("Usage: tc_gen.py A|B|C|D [system.img]")
    fs = FS(sys.argv[2] if len(sys.argv) > 2 else "out/system.img")
    CASES[sys.argv[1].upper()](fs)
    fs.save()
    print("Test case %s ditulis ke %s" % (sys.argv[1].upper(), fs.path))
