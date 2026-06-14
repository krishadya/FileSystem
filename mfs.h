/**************************************************************
* Class::  CSC-415-01 Fall 2025
* Name:: Jeffern, Krish, Jenevieve, Rishika
* Student IDs:: 923359447, 923062215, 921668732, 922951819
* GitHub-Name:: JeffTheFern
* Group-Name:: Group Alpha
* Project:: Basic File System
*
* File:: mfs.h
*
* Description:: 
*   This is the file system interface.
*   This is the interface needed by the driver to interact with
*   your filesystem.
*
**************************************************************/

#ifndef _MFS_H
#define _MFS_H
#include <sys/types.h>
#include <unistd.h>
#include <time.h>
#include "b_io.h"

#include <dirent.h>
#define FT_REGFILE   DT_REG
#define FT_DIRECTORY DT_DIR
#define FT_LINK      DT_LNK

#ifndef uint64_t
typedef u_int64_t uint64_t;
#endif
#ifndef uint32_t
typedef u_int32_t uint32_t;
#endif

// Returned by fs_readdir
struct fs_diriteminfo
{
    unsigned short d_reclen;
    unsigned char  fileType;
    char           d_name[256];
};

// Private directory handle
typedef struct
{
    unsigned short  d_reclen;
    unsigned short  dirEntryPosition;

    struct fs_diriteminfo *di;

    void *dirBuffer;
    int   numEntries;
} fdDir;

// Key directory functions
int fs_mkdir(const char *pathname, mode_t mode);
int fs_rmdir(const char *pathname);

// Directory iteration functions
fdDir * fs_opendir(const char *pathname);
struct fs_diriteminfo *fs_readdir(fdDir *dirp);
int fs_closedir(fdDir *dirp);

// Misc directory functions
char * fs_getcwd(char *pathname, size_t size);
int fs_setcwd(char *pathname);
int fs_isFile(char * filename);
int fs_isDir(char * pathname);
int fs_delete(char* filename);

// ⭐ Added for mv functionality
int fs_mv(char *src, char *dest);

// Stat structure
struct fs_stat
{
    off_t     st_size;
    blksize_t st_blksize;
    blkcnt_t  st_blocks;
    time_t    st_accesstime;
    time_t    st_modtime;
    time_t    st_createtime;

    /* add additional attributes here if needed */
};

int fs_stat(const char *path, struct fs_stat *buf);

#endif
