/* shell.c - Milestone 2: shell + utility (cd, ls, mkdir, cat, cp, mv)
   Semua akses disk lewat syscall interrupt 0x21. */
#include "kernel.h"
#include "std_lib.h"
#include "filesystem.h"

#define MAX_ARGS 4
#define INPUT_LEN 128   /* sama dengan MAX_INPUT di kernel.c (readString) */

byte file_buf[FS_MAX_FILE_SIZE + 1];
struct node_filesystem node_fs;

/* ---------- wrapper syscall ---------- */
void sys_print(char *s) { interrupt(0x21, 0x0, (int) s, 0, 0); }
void sys_readStr(char *s) { interrupt(0x21, 0x1, (int) s, 0, 0); }
void sys_readSector(byte *b, int n) { interrupt(0x21, 0x2, (int) b, n, 0); }
void sys_read(struct file_metadata *m, enum fs_retcode *rc) {
    interrupt(0x21, 0x4, (int) m, (int) rc, 0);
}
void sys_write(struct file_metadata *m, enum fs_retcode *rc) {
    interrupt(0x21, 0x5, (int) m, (int) rc, 0);
}

void load_nodes() {
    sys_readSector(&(node_fs.nodes[0]), FS_NODE_SECTOR_NUMBER);
    sys_readSector(&(node_fs.nodes[32]), FS_NODE_SECTOR_NUMBER + 1);
}

void save_nodes() {
    interrupt(0x21, 0x3, (int) &(node_fs.nodes[0]),  FS_NODE_SECTOR_NUMBER, 0);
    interrupt(0x21, 0x3, (int) &(node_fs.nodes[32]), FS_NODE_SECTOR_NUMBER + 1, 0);
}

int sh_find(char *name, byte parent) {
    int i;
    for (i = 0; i < FS_MAX_NODE; i++) {
        if (node_fs.nodes[i].name[0] != 0
            && node_fs.nodes[i].parent_index == parent
            && strcmp(node_fs.nodes[i].name, name))
            return i;
    }
    return -1;
}

int is_folder(int idx) {
    return node_fs.nodes[idx].sector_entry_index == FS_NODE_S_IDX_FOLDER;
}

/* ---------- helper tampilan ---------- */
void print_char(char c) {
    interrupt(0x10, 0x0E00 + (c & 0xFF), 0, 0, 0);
}

/* cetak teks; LF -> CR LF supaya tidak "tangga" */
void print_text(char *s) {
    int i;
    for (i = 0; s[i] != 0; i++) {
        if (s[i] == '\n') print_char('\r');
        print_char(s[i]);
    }
}

void print_error(enum fs_retcode rc) {
    switch (rc) {
        case FS_R_NODE_NOT_FOUND:      sys_print("Error: file/folder tidak ditemukan\r\n"); break;
        case FS_R_TYPE_IS_FOLDER:      sys_print("Error: target adalah folder\r\n"); break;
        case FS_W_FILE_ALREADY_EXIST:  sys_print("Error: nama sudah ada\r\n"); break;
        case FS_W_NOT_ENOUGH_STORAGE:  sys_print("Error: storage tidak cukup\r\n"); break;
        case FS_W_MAXIMUM_NODE_ENTRY:  sys_print("Error: node penuh\r\n"); break;
        case FS_W_MAXIMUM_SECTOR_ENTRY:sys_print("Error: entry sector penuh\r\n"); break;
        case FS_W_INVALID_FOLDER:      sys_print("Error: folder parent tidak valid\r\n"); break;
        default:                       sys_print("Error: tidak diketahui\r\n");
    }
}

/* ---------- printCWD ---------- */
void printCWD(char *path_str, byte cwd) {
    byte chain[FS_MAX_NODE];
    int depth, i, k, pos;
    byte cur;

    load_nodes();
    depth = 0;
    cur = cwd;
    while (cur != FS_NODE_P_IDX_ROOT && depth < FS_MAX_NODE) {
        chain[depth] = cur;
        depth++;
        cur = node_fs.nodes[cur].parent_index;
    }

    pos = 0;
    path_str[pos++] = '/';
    for (i = depth - 1; i >= 0; i--) {
        k = 0;
        while (k < 13 && node_fs.nodes[chain[i]].name[k] != 0 && pos < 120) {
            path_str[pos++] = node_fs.nodes[chain[i]].name[k];
            k++;
        }
        if (pos < 126) path_str[pos++] = '/';
    }
    path_str[pos] = 0;
    sys_print(path_str);
}

/* ---------- argument splitter ---------- */
int split_args(char *buf, char **argv, int max) {
    int argc;
    argc = 0;
    while (*buf != 0) {
        while (*buf == ' ') { *buf = 0; buf++; }
        if (*buf == 0) break;
        if (argc < max) { argv[argc] = buf; argc++; }
        while (*buf != 0 && *buf != ' ') buf++;
    }
    return argc;
}

/* ---------- utilities ---------- */
void cmd_cd(int argc, char **argv, byte *cwd) {
    int idx;
    if (argc < 2) { sys_print("Usage: cd <folder|..|/>\r\n"); return; }
    load_nodes();
    if (strcmp(argv[1], "/")) {
        *cwd = FS_NODE_P_IDX_ROOT;
    } else if (strcmp(argv[1], "..")) {
        if (*cwd != FS_NODE_P_IDX_ROOT)
            *cwd = node_fs.nodes[*cwd].parent_index;
    } else {
        idx = sh_find(argv[1], *cwd);
        if (idx < 0) sys_print("cd: folder tidak ditemukan\r\n");
        else if (!is_folder(idx)) sys_print("cd: bukan folder\r\n");
        else *cwd = (byte) idx;
    }
}

void cmd_ls(int argc, char **argv, byte cwd) {
    int i, idx;
    byte target;
    load_nodes();
    target = cwd;
    if (argc >= 2) {
        idx = sh_find(argv[1], cwd);
        if (idx < 0) { sys_print("ls: folder tidak ditemukan\r\n"); return; }
        if (!is_folder(idx)) { sys_print("ls: bukan folder\r\n"); return; }
        target = (byte) idx;
    }
    for (i = 0; i < FS_MAX_NODE; i++) {
        if (node_fs.nodes[i].name[0] != 0
            && node_fs.nodes[i].parent_index == target) {
            sys_print(node_fs.nodes[i].name);
            sys_print("\r\n");
        }
    }
}

void cmd_mkdir(int argc, char **argv, byte cwd) {
    struct file_metadata md;
    enum fs_retcode rc;
    if (argc < 2) { sys_print("Usage: mkdir <nama>\r\n"); return; }
    if (strlen(argv[1]) > 13) { sys_print("Nama maksimal 13 karakter\r\n"); return; }
    md.buffer = file_buf;
    md.node_name = argv[1];
    md.parent_index = cwd;
    md.filesize = 0;
    sys_write(&md, &rc);
    if (rc != FS_SUCCESS) print_error(rc);
}

void cmd_cat(int argc, char **argv, byte cwd) {
    struct file_metadata md;
    enum fs_retcode rc;
    if (argc < 2) { sys_print("Usage: cat <file>\r\n"); return; }
    clear((byte *) file_buf, FS_MAX_FILE_SIZE + 1);
    md.buffer = file_buf;
    md.node_name = argv[1];
    md.parent_index = cwd;
    md.filesize = 0;
    sys_read(&md, &rc);
    if (rc != FS_SUCCESS) { print_error(rc); return; }
    print_text((char *) file_buf);
    sys_print("\r\n");
}

void cmd_cp(int argc, char **argv, byte cwd) {
    struct file_metadata md;
    enum fs_retcode rc;
    if (argc < 3) { sys_print("Usage: cp <src> <dst>\r\n"); return; }
    if (strlen(argv[2]) > 13) { sys_print("Nama maksimal 13 karakter\r\n"); return; }
    clear((byte *) file_buf, FS_MAX_FILE_SIZE + 1);
    md.buffer = file_buf;
    md.node_name = argv[1];
    md.parent_index = cwd;
    md.filesize = 0;
    sys_read(&md, &rc);
    if (rc != FS_SUCCESS) { print_error(rc); return; }

    md.node_name = argv[2];     /* filesize dari hasil read dipakai lagi */
    md.parent_index = cwd;
    sys_write(&md, &rc);
    if (rc != FS_SUCCESS) print_error(rc);
}

void cmd_mv(int argc, char **argv, byte cwd) {
    int src, idx2, i;
    byte new_parent, cur;
    char *new_name;
    char *slash;
    char tmp[FS_NAME_LEN];

    if (argc < 3) { sys_print("Usage: mv <src> <dst>\r\n"); return; }
    load_nodes();

    src = sh_find(argv[1], cwd);
    if (src < 0) { sys_print("mv: sumber tidak ditemukan\r\n"); return; }

    /* tentukan parent & nama tujuan */
    if (argv[2][0] == '/') {
        new_parent = FS_NODE_P_IDX_ROOT;
        new_name = argv[2] + 1;
    } else if (argv[2][0] == '.' && argv[2][1] == '.' && argv[2][2] == '/') {
        if (cwd == FS_NODE_P_IDX_ROOT) { sys_print("mv: sudah di root\r\n"); return; }
        new_parent = node_fs.nodes[cwd].parent_index;
        new_name = argv[2] + 3;
    } else {
        new_parent = cwd;
        new_name = argv[2];
    }

    /* "folder/nama" -> masuk ke folder pada new_parent */
    slash = new_name;
    while (*slash != 0 && *slash != '/') slash++;
    if (*slash == '/') {
        *slash = 0;
        idx2 = sh_find(new_name, new_parent);
        if (idx2 < 0 || !is_folder(idx2)) {
            sys_print("mv: folder tujuan tidak valid\r\n");
            return;
        }
        new_parent = (byte) idx2;
        new_name = slash + 1;
    }

    /* nama kosong ("/" atau "../") -> pakai nama asal */
    if (new_name[0] == 0) new_name = node_fs.nodes[src].name;

    /* simpan nama ke tmp (new_name bisa menunjuk ke node itu sendiri) */
    for (i = 0; i < FS_NAME_LEN - 1 && new_name[i] != 0; i++) tmp[i] = new_name[i];
    if (new_name[i] != 0) { sys_print("mv: nama maksimal 13 karakter\r\n"); return; }
    tmp[i] = 0;

    /* jika tujuan sudah ada dan berupa folder -> masuk ke dalamnya */
    idx2 = sh_find(tmp, new_parent);
    if (idx2 == src) return; /* tidak ada perubahan */
    if (idx2 >= 0) {
        if (!is_folder(idx2)) { sys_print("mv: tujuan sudah ada\r\n"); return; }
        new_parent = (byte) idx2;
        for (i = 0; node_fs.nodes[src].name[i] != 0; i++) tmp[i] = node_fs.nodes[src].name[i];
        tmp[i] = 0;
        if (sh_find(tmp, new_parent) >= 0) { sys_print("mv: tujuan sudah ada\r\n"); return; }
    }

    /* cegah memindahkan folder ke dalam dirinya sendiri */
    cur = new_parent;
    while (cur != FS_NODE_P_IDX_ROOT) {
        if (cur == src) { sys_print("mv: tidak bisa pindah ke dalam dirinya\r\n"); return; }
        cur = node_fs.nodes[cur].parent_index;
    }

    clear((byte *) node_fs.nodes[src].name, FS_NAME_LEN);
    for (i = 0; tmp[i] != 0; i++) node_fs.nodes[src].name[i] = tmp[i];
    node_fs.nodes[src].parent_index = new_parent;
    save_nodes();
}

/* ---------- shell ---------- */
void shell() {
    char input_buf[INPUT_LEN];
    char path_str[128];
    char *argv[MAX_ARGS];
    int argc;
    byte current_dir;

    current_dir = FS_NODE_P_IDX_ROOT;

    while (1) {
        sys_print("OS@IF2230:");
        printCWD(path_str, current_dir);
        sys_print("$");
        sys_readStr(input_buf);

        argc = split_args(input_buf, argv, MAX_ARGS);
        if (argc == 0) continue;

        if (strcmp(argv[0], "cd"))         cmd_cd(argc, argv, &current_dir);
        else if (strcmp(argv[0], "ls"))    cmd_ls(argc, argv, current_dir);
        else if (strcmp(argv[0], "mkdir")) cmd_mkdir(argc, argv, current_dir);
        else if (strcmp(argv[0], "cat"))   cmd_cat(argc, argv, current_dir);
        else if (strcmp(argv[0], "cp"))    cmd_cp(argc, argv, current_dir);
        else if (strcmp(argv[0], "mv"))    cmd_mv(argc, argv, current_dir);
        else sys_print("Unknown command\r\n");
    }
}
