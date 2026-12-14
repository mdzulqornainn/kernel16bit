#ifndef __FILESYSTEM_H
#define __FILESYSTEM_H

#include "std_type.h"

#define FS_MAP_SECTOR_NUMBER    0x100
#define FS_NODE_SECTOR_NUMBER   0x101  /* node memakai 2 sektor: 0x101 dan 0x102 */
#define FS_SECTOR_SECTOR_NUMBER 0x103

#define FS_NODE_P_IDX_ROOT   0xFF   /* byte P: node ada di root   */
#define FS_NODE_S_IDX_FOLDER 0xFF   /* byte S: node adalah folder */

#define FS_MAX_NODE      64
#define FS_MAX_SECTOR    32
#define FS_NAME_LEN      14         /* 13 karakter + '\0' */
#define FS_MAX_FILE_SIZE 8192

enum fs_retcode {
    FS_SUCCESS = 0,
    FS_R_NODE_NOT_FOUND,
    FS_R_TYPE_IS_FOLDER,
    FS_W_FILE_ALREADY_EXIST,
    FS_W_NOT_ENOUGH_STORAGE,
    FS_W_MAXIMUM_NODE_ENTRY,
    FS_W_MAXIMUM_SECTOR_ENTRY,
    FS_W_INVALID_FOLDER,
    FS_UNKNOWN_ERROR
};

struct map_filesystem {
    byte is_filled[512];
};

struct node_entry {
    byte parent_index;
    byte sector_entry_index;
    char name[FS_NAME_LEN];
};

struct node_filesystem {
    struct node_entry nodes[FS_MAX_NODE];
};

struct sector_entry {
    byte sector_numbers[16];
};

struct sector_filesystem {
    struct sector_entry sector_list[FS_MAX_SECTOR];
};

struct file_metadata {
    byte *buffer;
    char *node_name;
    byte parent_index;
    unsigned int filesize;
};

#endif
