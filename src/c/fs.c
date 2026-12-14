/* fs.c - Milestone 2: syscall filesystem
   readSector, writeSector, fillMap, read, write.
   Tidak ada main() di sini (main tetap di kernel.c). */
#include "kernel.h"
#include "std_lib.h"
#include "filesystem.h"

void readSector(byte *buffer, int sector_number) {
    int sector_read_count = 0x01;
    int cylinder, sector;
    int head, drive;

    cylinder = div(sector_number, 36) << 8;      /* CH */
    sector   = mod(sector_number, 18) + 1;       /* CL */
    head     = mod(div(sector_number, 18), 2) << 8; /* DH */
    drive    = 0x00;                             /* DL */

    interrupt(0x13, 0x0200 | sector_read_count, buffer,
              cylinder | sector, head | drive);
}

void writeSector(byte *buffer, int sector_number) {
    int sector_write_count = 0x01;
    int cylinder, sector;
    int head, drive;

    cylinder = div(sector_number, 36) << 8;
    sector   = mod(sector_number, 18) + 1;
    head     = mod(div(sector_number, 18), 2) << 8;
    drive    = 0x00;

    interrupt(0x13, 0x0300 | sector_write_count, buffer,
              cylinder | sector, head | drive);
}

void fillMap() {
    struct map_filesystem map_fs_buffer;
    int i;

    readSector(&map_fs_buffer, FS_MAP_SECTOR_NUMBER);

    for (i = 0; i < 16; i++)   map_fs_buffer.is_filled[i] = 1;
    for (i = 256; i < 512; i++) map_fs_buffer.is_filled[i] = 1;

    writeSector(&map_fs_buffer, FS_MAP_SECTOR_NUMBER);
}

/* ---------- helper filesystem ---------- */

void fs_load_nodes(struct node_filesystem *fs) {
    readSector(&(fs->nodes[0]),  FS_NODE_SECTOR_NUMBER);
    readSector(&(fs->nodes[32]), FS_NODE_SECTOR_NUMBER + 1);
}

void fs_save_nodes(struct node_filesystem *fs) {
    writeSector(&(fs->nodes[0]),  FS_NODE_SECTOR_NUMBER);
    writeSector(&(fs->nodes[32]), FS_NODE_SECTOR_NUMBER + 1);
}

/* cari node dengan nama + parent tertentu, -1 jika tidak ada */
int fs_find_node(struct node_filesystem *fs, char *name, byte parent) {
    int i;
    for (i = 0; i < FS_MAX_NODE; i++) {
        if (fs->nodes[i].name[0] != 0
            && fs->nodes[i].parent_index == parent
            && strcmp(fs->nodes[i].name, name))
            return i;
    }
    return -1;
}

/* ---------- syscall read ---------- */

void read(struct file_metadata *metadata, enum fs_retcode *return_code) {
    struct node_filesystem node_fs_buffer;
    struct sector_filesystem sector_fs_buffer;
    struct sector_entry sector_entry_buffer;
    int node_idx, j;
    byte s_idx;
    unsigned int size;

    fs_load_nodes(&node_fs_buffer);
    readSector(&sector_fs_buffer, FS_SECTOR_SECTOR_NUMBER);

    node_idx = fs_find_node(&node_fs_buffer, metadata->node_name,
                            metadata->parent_index);
    if (node_idx < 0) {
        *return_code = FS_R_NODE_NOT_FOUND;
        return;
    }

    s_idx = node_fs_buffer.nodes[node_idx].sector_entry_index;
    if (s_idx == FS_NODE_S_IDX_FOLDER) {
        *return_code = FS_R_TYPE_IS_FOLDER;
        return;
    }

    memcpy((byte *) &sector_entry_buffer,
           (byte *) &(sector_fs_buffer.sector_list[s_idx]),
           sizeof(struct sector_entry));

    size = 0;
    for (j = 0; j < 16; j++) {
        if (sector_entry_buffer.sector_numbers[j] == 0) break;
        readSector(metadata->buffer + j * 512,
                   sector_entry_buffer.sector_numbers[j]);
        size += 512;
    }

    metadata->filesize = size;
    *return_code = FS_SUCCESS;
}

/* ---------- syscall write ---------- */

void write(struct file_metadata *metadata, enum fs_retcode *return_code) {
    struct node_filesystem node_fs_buffer;
    struct sector_filesystem sector_fs_buffer;
    struct map_filesystem map_fs_buffer;
    struct sector_entry entry;
    int node_idx, sec_idx, i, j, free_count, need;
    byte p;
    unsigned int filesize;

    filesize = metadata->filesize;

    fs_load_nodes(&node_fs_buffer);
    readSector(&map_fs_buffer, FS_MAP_SECTOR_NUMBER);
    readSector(&sector_fs_buffer, FS_SECTOR_SECTOR_NUMBER);

    /* 1. sudah ada? */
    if (fs_find_node(&node_fs_buffer, metadata->node_name,
                     metadata->parent_index) >= 0) {
        *return_code = FS_W_FILE_ALREADY_EXIST;
        return;
    }

    /* 2. cari node kosong */
    node_idx = -1;
    for (i = 0; i < FS_MAX_NODE; i++) {
        if (node_fs_buffer.nodes[i].name[0] == 0) {
            node_idx = i;
            break;
        }
    }
    if (node_idx < 0) {
        *return_code = FS_W_MAXIMUM_NODE_ENTRY;
        return;
    }

    /* 3. parent harus folder (atau root) */
    p = metadata->parent_index;
    if (p != FS_NODE_P_IDX_ROOT) {
        if (p >= FS_MAX_NODE
            || node_fs_buffer.nodes[p].name[0] == 0
            || node_fs_buffer.nodes[p].sector_entry_index != FS_NODE_S_IDX_FOLDER) {
            *return_code = FS_W_INVALID_FOLDER;
            return;
        }
    }

    /* 4. cukup storage? */
    if (filesize > FS_MAX_FILE_SIZE) {
        *return_code = FS_W_NOT_ENOUGH_STORAGE;
        return;
    }
    need = div(filesize + 511, 512);
    free_count = 0;
    for (i = 0; i < 256; i++) {
        if (!map_fs_buffer.is_filled[i]) free_count++;
    }
    if (need > free_count) {
        *return_code = FS_W_NOT_ENOUGH_STORAGE;
        return;
    }

    /* 5. entry sector kosong (khusus file) */
    sec_idx = -1;
    if (filesize > 0) {
        for (i = 0; i < FS_MAX_SECTOR; i++) {
            if (sector_fs_buffer.sector_list[i].sector_numbers[0] == 0) {
                sec_idx = i;
                break;
            }
        }
        if (sec_idx < 0) {
            *return_code = FS_W_MAXIMUM_SECTOR_ENTRY;
            return;
        }
    }

    /* Penulisan node */
    clear((byte *) node_fs_buffer.nodes[node_idx].name, FS_NAME_LEN);
    for (j = 0; j < FS_NAME_LEN - 1 && metadata->node_name[j] != 0; j++)
        node_fs_buffer.nodes[node_idx].name[j] = metadata->node_name[j];
    node_fs_buffer.nodes[node_idx].parent_index = p;

    if (filesize == 0) {
        node_fs_buffer.nodes[node_idx].sector_entry_index = FS_NODE_S_IDX_FOLDER;
    } else {
        node_fs_buffer.nodes[node_idx].sector_entry_index = (byte) sec_idx;

        clear((byte *) &entry, sizeof(struct sector_entry));
        j = 0;
        for (i = 0; i < 256 && j < need; i++) {
            if (map_fs_buffer.is_filled[i]) continue;
            map_fs_buffer.is_filled[i] = 1;
            entry.sector_numbers[j] = (byte) i;
            writeSector(metadata->buffer + j * 512, i);
            j++;
        }
        memcpy((byte *) &(sector_fs_buffer.sector_list[sec_idx]),
               (byte *) &entry,
               sizeof(struct sector_entry));
    }

    /* tulis balik semua filesystem */
    writeSector(&map_fs_buffer, FS_MAP_SECTOR_NUMBER);
    fs_save_nodes(&node_fs_buffer);
    writeSector(&sector_fs_buffer, FS_SECTOR_SECTOR_NUMBER);

    *return_code = FS_SUCCESS;
}
