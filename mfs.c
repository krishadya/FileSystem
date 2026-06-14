/**************************************************************
* Class::  CSC-415-01 Fall 2025
* Name::  Jeffern, Krish, Jenevieve, Rishika
* Student IDs:: 923359447, 923062215, 921668732, 922951819
* GitHub-Name:: JeffTheFern
* Group-Name:: Group Alpha
* Project:: Basic File System
*
* File:: mfs.c
*
* Description::
*   Main file system interface implementation.
*   This file handles:
*     - current working directory (getcwd / chdir)
*     - checking if a path is a file or directory
*     - opening / reading directories (ls)
*     - basic stat info
*     - making and removing directories
*     - deleting files (directory entry + free space)
*
*   It uses helper modules:
*     - volumeControlBlock.c / .h  (VCB / g_VCB)
*     - freespace.c / .h           (allocateBlocks, freeBlocks)
*     - directory.c / .h           (DirectoryEntry, dir_* helpers)
*
**************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>

#include "mfs.h"
#include "directory.h"
#include "volumeControlBlock.h"
#include "freespace.h"

// ---- Globals from fsInit.c ----
extern struct VolumeControlBlock *g_VCB;
extern struct DirectoryEntry     *g_cwd_contents;  // contents of current directory
extern unsigned int               g_cwd_lba;       // LBA of current directory
extern struct DirectoryEntry      g_root_entry;    // entry for root directory

// simple CWD path string for fs_getcwd / fs_setcwd
#define MFS_MAX_PATH 4096
static char g_cwd_path[MFS_MAX_PATH] = "/";

// -------------------------------------------------------------------------
//  calculate how many blocks a directory should use
// -------------------------------------------------------------------------
static unsigned int mfs_calculateDirBlocks(void)
{
    if (!g_VCB)
        return 1;

    size_t bs        = g_VCB->blockSize;
    size_t deSz      = sizeof(struct DirectoryEntry);
    size_t entries   = 64;                     // match directory.c and fsInit
    size_t bytesNeed = entries * deSz;
    unsigned int blocksNeeded = (unsigned int)((bytesNeed + bs - 1) / bs);

    if (blocksNeeded == 0)
        blocksNeeded = 1;

    return blocksNeeded;
}

// -------------------------------------------------------------------------
//  helpers: path building and normalization (for g_cwd_path)
// -------------------------------------------------------------------------

static void mfs_build_full_path(const char *relOrAbs, char *out, size_t outSize)
{
    if (!relOrAbs || !out || outSize == 0)
        return;

    if (relOrAbs[0] == '/')
    {
        // absolute path
        strncpy(out, relOrAbs, outSize - 1);
        out[outSize - 1] = '\0';
        return;
    }

    // relative path -> join with cwd string
    if (strcmp(g_cwd_path, "/") == 0)
        snprintf(out, outSize, "/%s", relOrAbs);
    else
        snprintf(out, outSize, "%s/%s", g_cwd_path, relOrAbs);
}

static void mfs_normalize_path(const char *in, char *out, size_t outSize)
{
    if (!in || !out || outSize == 0)
        return;

    char *copy = strdup(in);
    if (!copy)
    {
        strncpy(out, in, outSize - 1);
        out[outSize - 1] = '\0';
        return;
    }

    char *tokens[MFS_MAX_PATH / 2];
    int   depth = 0;

    char *saveptr = NULL;
    char *tok = strtok_r(copy, "/", &saveptr);
    while (tok != NULL)
    {
        if (strcmp(tok, ".") == 0 || strcmp(tok, "") == 0)
        {
            // ignore
        }
        else if (strcmp(tok, "..") == 0)
        {
            if (depth > 0)
                depth--;
        }
        else
        {
            if (depth < (int)(sizeof(tokens) / sizeof(tokens[0])))
                tokens[depth++] = tok;
        }

        tok = strtok_r(NULL, "/", &saveptr);
    }

    if (depth == 0)
    {
        strncpy(out, "/", outSize - 1);
        out[outSize - 1] = '\0';
    }
    else
    {
        out[0] = '\0';
        size_t remain = outSize;
        char *p = out;

        *p++ = '/';
        *p = '\0';
        remain--;

        for (int i = 0; i < depth; i++)
        {
            size_t len = strlen(tokens[i]);
            if (len + 1 >= remain)
                break;

            memcpy(p, tokens[i], len);
            p += len;
            *p++ = (i == depth - 1) ? '\0' : '/';
            remain = outSize - (size_t)(p - out);
        }
    }

    free(copy);
}

static void mfs_full_and_normalized(const char *relOrAbs, char *out, size_t outSize)
{
    char temp[MFS_MAX_PATH];
    mfs_build_full_path(relOrAbs, temp, sizeof(temp));
    mfs_normalize_path(temp, out, outSize);
}

// -------------------------------------------------------------------------
//  fs_getcwd / fs_setcwd
// -------------------------------------------------------------------------

char *fs_getcwd(char *pathbuffer, size_t size)
{
    if (!pathbuffer || size == 0)
        return NULL;

    strncpy(pathbuffer, g_cwd_path, size - 1);
    pathbuffer[size - 1] = '\0';
    return pathbuffer;
}

int fs_setcwd(char *pathname)
{
    if (!pathname || !g_VCB || !g_cwd_contents)
        return -1;

    struct DirectoryEntry *parentDirContents = NULL;
    struct DirectoryEntry *targetEntry       = NULL;
    unsigned int           parentLBA         = 0;

    if (dir_parsePath(pathname, &parentDirContents, &targetEntry, &parentLBA, NULL) < 0)
        return -1;

    if (!targetEntry || targetEntry->type != 1)
    {
        if (parentDirContents)
            free(parentDirContents);
        return -1;
    }

    struct DirectoryEntry *newContents = dir_loadDirectory(targetEntry);
    if (!newContents)
    {
        if (parentDirContents)
            free(parentDirContents);
        return -1;
    }

    if (g_cwd_contents)
        free(g_cwd_contents);

    g_cwd_contents = newContents;
    if (targetEntry->blockCount > 0)
        g_cwd_lba = targetEntry->blockNumbers[0];

    char full[MFS_MAX_PATH];
    mfs_full_and_normalized(pathname, full, sizeof(full));
    strncpy(g_cwd_path, full, sizeof(g_cwd_path) - 1);
    g_cwd_path[sizeof(g_cwd_path) - 1] = '\0';

    if (parentDirContents)
        free(parentDirContents);

    return 0;
}

// -------------------------------------------------------------------------
//  fs_isFile / fs_isDir
// -------------------------------------------------------------------------

int fs_isFile(char *filename)
{
    if (!filename || !g_VCB || !g_cwd_contents)
        return 0;

    struct DirectoryEntry *parentDirContents = NULL;
    struct DirectoryEntry *targetEntry       = NULL;
    unsigned int           parentLBA         = 0;

    if (dir_parsePath(filename, &parentDirContents, &targetEntry, &parentLBA, NULL) < 0)
        return 0;

    int isFile = (targetEntry != NULL && targetEntry->type == 0);

    if (parentDirContents)
        free(parentDirContents);

    return isFile ? 1 : 0;
}

int fs_isDir(char *pathname)
{
    if (!pathname || !g_VCB || !g_cwd_contents)
        return 0;

    struct DirectoryEntry *parentDirContents = NULL;
    struct DirectoryEntry *targetEntry       = NULL;
    unsigned int           parentLBA         = 0;

    if (dir_parsePath(pathname, &parentDirContents, &targetEntry, &parentLBA, NULL) < 0)
        return 0;

    int isDir = (targetEntry != NULL && targetEntry->type == 1);

    if (parentDirContents)
        free(parentDirContents);

    return isDir ? 1 : 0;
}

// -------------------------------------------------------------------------
//  fs_opendir / fs_readdir / fs_closedir
// -------------------------------------------------------------------------

fdDir *fs_opendir(const char *pathname)
{
    if (!g_VCB || !g_cwd_contents)
        return NULL;

    const char *pathToUse = pathname;
    if (!pathToUse || pathToUse[0] == '\0')
        pathToUse = ".";


    struct DirectoryEntry *parentDirContents = NULL;
    struct DirectoryEntry *targetEntry       = NULL;
    unsigned int           parentLBA         = 0;

    if (dir_parsePath(pathToUse, &parentDirContents, &targetEntry, &parentLBA, NULL) < 0)
        return NULL;

    if (!targetEntry || targetEntry->type != 1)
    {
        if (parentDirContents)
            free(parentDirContents);
        return NULL;
    }

    struct DirectoryEntry *dirBuf = dir_loadDirectory(targetEntry);
    if (!dirBuf)
    {
        if (parentDirContents)
            free(parentDirContents);
        return NULL;
    }

    size_t totalBytes = (size_t)targetEntry->blockCount * g_VCB->blockSize;
    int    numEntries = (int)(totalBytes / sizeof(struct DirectoryEntry));

    fdDir *dirp = (fdDir *)malloc(sizeof(fdDir));
    if (!dirp)
    {
        free(dirBuf);
        if (parentDirContents)
            free(parentDirContents);
        return NULL;
    }
    memset(dirp, 0, sizeof(fdDir));

    dirp->d_reclen         = sizeof(struct fs_diriteminfo);
    dirp->dirEntryPosition = 0;
    dirp->dirBuffer        = dirBuf;
    dirp->numEntries       = numEntries;
    dirp->di               = (struct fs_diriteminfo *)malloc(sizeof(struct fs_diriteminfo));

    if (!dirp->di)
    {
        free(dirBuf);
        free(dirp);
        if (parentDirContents)
            free(parentDirContents);
        return NULL;
    }

    if (parentDirContents)
        free(parentDirContents);

    return dirp;
}

struct fs_diriteminfo *fs_readdir(fdDir *dirp)
{
    if (!dirp || !dirp->dirBuffer || !dirp->di)
        return NULL;

    struct DirectoryEntry *entries = (struct DirectoryEntry *)dirp->dirBuffer;

    while (dirp->dirEntryPosition < dirp->numEntries)
    {
        struct DirectoryEntry *de = &entries[dirp->dirEntryPosition++];
        

        if (de->name[0] == '\0')
            continue;

        dirp->di->d_reclen = sizeof(struct fs_diriteminfo);
        dirp->di->fileType = (de->type == 1) ? FT_DIRECTORY : FT_REGFILE;

        strncpy(dirp->di->d_name, de->name, sizeof(dirp->di->d_name) - 1);
        dirp->di->d_name[sizeof(dirp->di->d_name) - 1] = '\0';

        return dirp->di;
    }

    return NULL;
}

int fs_closedir(fdDir *dirp)
{
    if (!dirp)
        return -1;

    if (dirp->dirBuffer)
        free(dirp->dirBuffer);
    if (dirp->di)
        free(dirp->di);

    free(dirp);
    return 0;
}

// -------------------------------------------------------------------------
//  fs_stat
// -------------------------------------------------------------------------

int fs_stat(const char *path, struct fs_stat *buf)
{
    if (!path || !buf || !g_VCB || !g_cwd_contents)
        return -1;

    struct DirectoryEntry *parentDirContents = NULL;
    struct DirectoryEntry *targetEntry       = NULL;
    unsigned int           parentLBA         = 0;

    if (dir_parsePath(path, &parentDirContents, &targetEntry, &parentLBA, NULL) < 0)
        return -1;

    if (!targetEntry)
    {
        if (parentDirContents)
            free(parentDirContents);
        return -1;
    }

    memset(buf, 0, sizeof(struct fs_stat));

    buf->st_size       = (off_t)targetEntry->size;
    buf->st_blksize    = (blksize_t)g_VCB->blockSize;

    size_t totalBytes  = (size_t)targetEntry->blockCount * g_VCB->blockSize;
    buf->st_blocks     = (blkcnt_t)((totalBytes + 511) / 512);

    buf->st_createtime = targetEntry->created;
    buf->st_modtime    = targetEntry->modified;
    buf->st_accesstime = targetEntry->accessed;

    if (parentDirContents)
        free(parentDirContents);

    return 0;
}

// -------------------------------------------------------------------------
//  fs_mkdir
// -------------------------------------------------------------------------

int fs_mkdir(const char *pathname, mode_t mode)
{
    (void)mode;

    if (!pathname || !g_VCB || !g_cwd_contents)
        return -1;

    struct DirectoryEntry *parentDirContents = NULL;
    struct DirectoryEntry *targetEntry       = NULL;
    unsigned int           parentLBA         = 0;
    struct DirectoryEntry  parentMeta;

    if (dir_parsePath(pathname,
                      &parentDirContents,
                      &targetEntry,
                      &parentLBA,
                      &parentMeta) < 0)
    {
        return -1;
    }

    if (targetEntry != NULL)
    {
        if (parentDirContents)
            free(parentDirContents);
        return -1;
    }

    const char *leaf = strrchr(pathname, '/');
    leaf = (leaf) ? (leaf + 1) : pathname;

    if (leaf[0] == '\0')
    {
        if (parentDirContents)
            free(parentDirContents);
        return -1;
    }

    int numEntries = (int)((parentMeta.blockCount * g_VCB->blockSize) /
                           sizeof(struct DirectoryEntry));

    int freeIdx = dir_findFreeSlot(parentDirContents, numEntries);
    if (freeIdx < 0)
    {
        printf("ERROR: Parent directory is full in fs_mkdir.\n");
        free(parentDirContents);
        return -1;
    }

    unsigned int blocksNeeded = mfs_calculateDirBlocks();
    unsigned int *newBlocks   = (unsigned int *)malloc(sizeof(unsigned int) * blocksNeeded);
    if (!newBlocks)
    {
        free(parentDirContents);
        return -1;
    }

    int allocated = allocateBlocks(blocksNeeded, newBlocks);
    if (allocated < (int)blocksNeeded)
    {
        printf("ERROR: allocateBlocks failed in fs_mkdir (wanted %u, got %d).\n",
               blocksNeeded, allocated);
        free(newBlocks);
        free(parentDirContents);
        return -1;
    }

    if (dir_initNewDirectory(parentLBA, newBlocks[0]) != 0)
    {
        printf("ERROR: dir_initNewDirectory failed in fs_mkdir.\n");
        freeBlocks(blocksNeeded, newBlocks);
        free(newBlocks);
        free(parentDirContents);
        return -1;
    }

    struct DirectoryEntry *newEntry = &parentDirContents[freeIdx];
    memset(newEntry, 0, sizeof(struct DirectoryEntry));

    strncpy(newEntry->name, leaf, sizeof(newEntry->name) - 1);
    newEntry->name[sizeof(newEntry->name) - 1] = '\0';
    newEntry->type       = 1;
    newEntry->blockCount = blocksNeeded;
    newEntry->size       = blocksNeeded * g_VCB->blockSize;

    time_t now = time(NULL);
    newEntry->created  = now;
    newEntry->modified = now;
    newEntry->accessed = now;

    for (unsigned int i = 0; i < blocksNeeded; i++)
        newEntry->blockNumbers[i] = newBlocks[i];

    if (dir_saveDirectory(parentDirContents, &parentMeta) != 0)
    {
        printf("ERROR: dir_saveDirectory failed in fs_mkdir.\n");
        free(newBlocks);
        free(parentDirContents);
        return -1;
    }

    free(newBlocks);
    free(parentDirContents);
    return 0;
}

// -------------------------------------------------------------------------
//  fs_rmdir
// -------------------------------------------------------------------------

int fs_rmdir(const char *pathname)
{
    if (!pathname || !g_VCB || !g_cwd_contents)
        return -1;

    struct DirectoryEntry *parentDirContents = NULL;
    struct DirectoryEntry *targetEntry       = NULL;
    unsigned int           parentLBA         = 0;
    struct DirectoryEntry  parentMeta;

    if (dir_parsePath(pathname,
                      &parentDirContents,
                      &targetEntry,
                      &parentLBA,
                      &parentMeta) < 0)
    {
        return -1;
    }

    if (!targetEntry || targetEntry->type != 1)
    {
        if (parentDirContents)
            free(parentDirContents);
        return -1;
    }

    struct DirectoryEntry *dirBuf = dir_loadDirectory(targetEntry);
    if (!dirBuf)
    {
        if (parentDirContents)
            free(parentDirContents);
        return -1;
    }

    int numEntries = (int)((targetEntry->blockCount * g_VCB->blockSize) /
                           sizeof(struct DirectoryEntry));
    int nonDotCount = 0;

    for (int i = 0; i < numEntries; i++)
    {
        if (dirBuf[i].name[0] == '\0')
            continue;

        if (strcmp(dirBuf[i].name, ".") == 0 ||
            strcmp(dirBuf[i].name, "..") == 0)
        {
            continue;
        }

        nonDotCount++;
        break;
    }

    if (nonDotCount > 0)
    {
        printf("ERROR: Directory not empty in fs_rmdir.\n");
        free(dirBuf);
        if (parentDirContents)
            free(parentDirContents);
        return -1;
    }

    if (targetEntry->blockCount > 0)
    {
        if (freeBlocks(targetEntry->blockCount, targetEntry->blockNumbers) != 0)
            printf("WARNING: freeBlocks failed in fs_rmdir.\n");
    }

    free(dirBuf);

    memset(targetEntry, 0, sizeof(struct DirectoryEntry));

    if (dir_saveDirectory(parentDirContents, &parentMeta) != 0)
    {
        printf("ERROR: dir_saveDirectory failed in fs_rmdir.\n");
        free(parentDirContents);
        return -1;
    }

    free(parentDirContents);
    return 0;
}

// -------------------------------------------------------------------------
//  fs_delete - remove a regular file
// -------------------------------------------------------------------------

int fs_delete(char *filename)
{
    if (!filename || !g_VCB || !g_cwd_contents)
        return -1;

    struct DirectoryEntry *parentDirContents = NULL;
    struct DirectoryEntry *targetEntry       = NULL;
    unsigned int           parentLBA         = 0;
    struct DirectoryEntry  parentMeta;

    if (dir_parsePath(filename,
                      &parentDirContents,
                      &targetEntry,
                      &parentLBA,
                      &parentMeta) < 0)
    {
        return -1;
    }

    if (!targetEntry || targetEntry->type != 0)
    {
        if (parentDirContents)
            free(parentDirContents);
        return -1;
    }

    if (targetEntry->blockCount > 0)
    {
        if (freeBlocks(targetEntry->blockCount, targetEntry->blockNumbers) != 0)
            printf("WARNING: freeBlocks failed in fs_delete.\n");
    }

    memset(targetEntry, 0, sizeof(struct DirectoryEntry));

    if (dir_saveDirectory(parentDirContents, &parentMeta) != 0)
    {
        printf("ERROR: dir_saveDirectory failed in fs_delete.\n");
        free(parentDirContents);
        return -1;
    }

    free(parentDirContents);
    return 0;
}

// -------------------------------------------------------------------------
//  fs_mv - rename a file or directory (same parent directory)
// -------------------------------------------------------------------------

int fs_mv(char *src, char *dest)
{
    if (!src || !dest || !g_VCB || !g_cwd_contents)
        return -1;

    // parse source path
    struct DirectoryEntry *srcParentContents = NULL;
    struct DirectoryEntry *srcEntry          = NULL;
    unsigned int           srcParentLBA      = 0;
    struct DirectoryEntry  srcParentMeta;

    if (dir_parsePath(src,
                      &srcParentContents,
                      &srcEntry,
                      &srcParentLBA,
                      &srcParentMeta) < 0)
    {
        return -1;
    }

    if (!srcEntry)
    {
        if (srcParentContents) free(srcParentContents);
        return -1;
    }

    // parse destination path (we only use this to check existence and parent)
    struct DirectoryEntry *destParentContents = NULL;
    struct DirectoryEntry *destEntry          = NULL;
    unsigned int           destParentLBA      = 0;
    struct DirectoryEntry  destParentMeta;

    if (dir_parsePath(dest,
                      &destParentContents,
                      &destEntry,
                      &destParentLBA,
                      &destParentMeta) < 0)
    {
        if (srcParentContents) free(srcParentContents);
        return -1;
    }

    // if destination already exists, fail
    if (destEntry != NULL)
    {
        if (srcParentContents)  free(srcParentContents);
        if (destParentContents) free(destParentContents);
        return -1;
    }

    // only support rename inside same parent directory
    if (srcParentLBA != destParentLBA)
    {
        if (srcParentContents)  free(srcParentContents);
        if (destParentContents) free(destParentContents);
        return -1;
    }

    // get leaf name from dest
    const char *leaf = strrchr(dest, '/');
    leaf = (leaf ? leaf + 1 : dest);

    if (leaf[0] == '\0')
    {
        if (srcParentContents)  free(srcParentContents);
        if (destParentContents) free(destParentContents);
        return -1;
    }

    // rename the entry in the parent directory buffer
    strncpy(srcEntry->name, leaf, MAX_NAME_LEN - 1);
    srcEntry->name[MAX_NAME_LEN - 1] = '\0';

    // save parent directory back to disk
    if (dir_saveDirectory(srcParentContents, &srcParentMeta) != 0)
    {
        printf("ERROR: dir_saveDirectory failed in fs_mv.\n");
        if (srcParentContents)  free(srcParentContents);
        if (destParentContents) free(destParentContents);
        return -1;
    }

    if (srcParentContents)  free(srcParentContents);
    if (destParentContents) free(destParentContents);

    return 0;
}
