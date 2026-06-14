/**************************************************************
* Class::  CSC-415-01 Fall 2025
* Name::  Jeffern, Krish, Jenevieve, Rishika
* Student IDs:: 923359447, 923062215, 921668732, 922951819
* GitHub-Name:: JeffTheFern
* Group-Name:: Group Alpha
* Project:: Basic File System
*
* File:: b_io.c
*
* Description::
*   Buffered File I/O layer on top of our custom file system.
*
*   This file implements:
*     - b_open
*     - b_read
*     - b_write
*     - b_seek
*     - b_close
*
*   It uses our DirectoryEntry, VCB, freespace, and LBAread/LBAwrite
*   instead of the normal Linux open/read/write.
*
**************************************************************/

#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>      // O_CREAT, O_TRUNC, O_APPEND, O_RDONLY, O_WRONLY, O_RDWR
#include <time.h>

#include "b_io.h"
#include "directory.h"
#include "volumeControlBlock.h"
#include "freespace.h"
#include "fsLow.h"

//Globals from fsInit.c
extern struct VolumeControlBlock *g_VCB;

// We don't use g_cwd_contents directly here; we let dir_parsePath do that
// via the directory.c helpers.


// File Control Block structure for each open file
#define MAXFCBS 20   // maximum number of simultaneously open files

typedef struct b_fcb
{
    char  *buf;              // block-sized buffer for this file
    int    bufLen;           // size of buf in bytes 
    int    bufValid;         // 1 if buf contains a valid block, 0 otherwise
    int    bufDirty;         // 1 if buf needs to be written back to disk
    unsigned int bufBlockIndex; // which file-block index is currently in buf

    off_t filePos;           // current file position (in bytes)
    int   flags;             // open flags as passed in
    int   accMode;           // O_RDONLY, O_WRONLY, or O_RDWR

    struct DirectoryEntry *fileEntry;         // pointer to this file's DE
    struct DirectoryEntry *parentDirContents; // whole parent directory buffer
    struct DirectoryEntry  parentMeta;        // DE describing the parent dir
    unsigned int           parentLBA;         // LBA of parent dir contents
} b_fcb;

// Global table of open files
static b_fcb fcbArray[MAXFCBS];

static int startup = 0;  // 0 means not initialized yet


// Helpers

// Initialize the FCB array
static void b_init(void)
{
    for (int i = 0; i < MAXFCBS; i++)
    {
        memset(&fcbArray[i], 0, sizeof(b_fcb));
        fcbArray[i].buf = NULL;   // buf == NULL 
    }
    startup = 1;
}

// Get a free FCB slot index
static b_io_fd b_getFCB(void)
{
    for (int i = 0; i < MAXFCBS; i++)
    {
        if (fcbArray[i].buf == NULL)
        {
            return i;
        }
    }
    return -1;  // all in use
}

// Flush the current buffer of an FCB back to disk if dirty.
static int flush_fcb_buffer(b_fcb *fcb)
{
    if (!fcb || !fcb->buf || !fcb->fileEntry)
        return 0;

    if (!fcb->bufValid || !fcb->bufDirty)
        return 0;

    // Make sure the block index is valid for this file
    if (fcb->bufBlockIndex >= fcb->fileEntry->blockCount)
        return -1;

    unsigned int lba = fcb->fileEntry->blockNumbers[fcb->bufBlockIndex];
    if (LBAwrite(fcb->buf, 1, lba) != 1)
    {
        printf("ERROR: flush_fcb_buffer LBAwrite failed.\n");
        return -1;
    }

    fcb->bufDirty = 0;
    return 0;
}

// Load a file block into the FCB buffer (and flush old one if needed)
static int load_fcb_block(b_fcb *fcb, unsigned int blockIndex)
{
    if (!fcb || !fcb->fileEntry || !fcb->buf)
        return -1;

    // Flush old block if dirty
    if (flush_fcb_buffer(fcb) != 0)
        return -1;

    // If this block is beyond current blockCount, just clear the buffer.
    if (blockIndex >= fcb->fileEntry->blockCount)
    {
        memset(fcb->buf, 0, fcb->bufLen);
        fcb->bufBlockIndex = blockIndex;
        fcb->bufValid      = 1;
        fcb->bufDirty      = 0;
        return 0;
    }

    unsigned int lba = fcb->fileEntry->blockNumbers[blockIndex];
    if (LBAread(fcb->buf, 1, lba) != 1)
    {
        printf("ERROR: load_fcb_block LBAread failed.\n");
        return -1;
    }

    fcb->bufBlockIndex = blockIndex;
    fcb->bufValid      = 1;
    fcb->bufDirty      = 0;
    return 0;
}


// b_open

// Opens/creates a file in our custom file system.
b_io_fd b_open(char *filename, int flags)
{
    if (!filename || !g_VCB)
        return -1;

    if (startup == 0)
        b_init();

    // Get a free FCB slot
    b_io_fd fd = b_getFCB();
    if (fd < 0)
        return -1;

    b_fcb *fcb = &fcbArray[fd];
    memset(fcb, 0, sizeof(b_fcb));

    // Access mode: use O_ACCMODE to extract it, default to O_RDWR if weird
    int acc = flags & O_ACCMODE;
    if (acc != O_RDONLY && acc != O_WRONLY && acc != O_RDWR)
        acc = O_RDWR;

    // Resolve the path using our directory helper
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

    
    // Case 1: target does NOT exist
    if (targetEntry == NULL)
    {
        if (!(flags & O_CREAT))
        {
            // File does not exist and no O_CREAT -> error
            if (parentDirContents)
                free(parentDirContents);
            return -1;
        }

        // Need to create a new file entry in the parent directory
        size_t totalBytes = (size_t)parentMeta.blockCount * g_VCB->blockSize;
        int    numEntries = (int)(totalBytes / sizeof(struct DirectoryEntry));

        int freeIdx = dir_findFreeSlot(parentDirContents, numEntries);
        if (freeIdx < 0)
        {
            printf("ERROR: No free directory slots to create file.\n");
            free(parentDirContents);
            return -1;
        }

        struct DirectoryEntry *newEntry = &parentDirContents[freeIdx];
        memset(newEntry, 0, sizeof(struct DirectoryEntry));

        // Extract leaf name from path
        const char *leaf = strrchr(filename, '/');
        leaf = (leaf) ? (leaf + 1) : filename;

        strncpy(newEntry->name, leaf, sizeof(newEntry->name) - 1);
        newEntry->name[sizeof(newEntry->name) - 1] = '\0';

        newEntry->type       = 0;  // regular file
        newEntry->blockCount = 0;  // no data blocks yet
        newEntry->size       = 0;

        time_t now = time(NULL);
        newEntry->created  = now;
        newEntry->modified = now;
        newEntry->accessed = now;

        // Save parent directory so new entry persists on disk
        if (dir_saveDirectory(parentDirContents, &parentMeta) != 0)
        {
            printf("ERROR: dir_saveDirectory failed while creating file.\n");
            free(parentDirContents);
            return -1;
        }

        targetEntry = newEntry;  // point to our newly created file entry
    }
    else
    {

        // Case 2: target exists already
        
        if (targetEntry->type != 0)
        {
            // It's a directory, not a regular file
            if (parentDirContents)
                free(parentDirContents);
            return -1;
        }

        // Handle O_TRUNC (truncate file to length 0)
        if (flags & O_TRUNC)
        {
            if (targetEntry->blockCount > 0)
            {
                if (freeBlocks(targetEntry->blockCount,
                               targetEntry->blockNumbers) != 0)
                {
                    printf("WARNING: freeBlocks failed in b_open(O_TRUNC).\n");
                }
            }

            memset(targetEntry->blockNumbers, 0, sizeof(targetEntry->blockNumbers));
            targetEntry->blockCount = 0;
            targetEntry->size       = 0;
            targetEntry->modified   = time(NULL);

            if (dir_saveDirectory(parentDirContents, &parentMeta) != 0)
            {
                printf("ERROR: dir_saveDirectory failed in b_open(O_TRUNC).\n");
                free(parentDirContents);
                return -1;
            }
        }
    }

    
    // Set up the FCB.
    
    fcb->bufLen  = (int)g_VCB->blockSize;
    fcb->buf     = (char *)malloc((size_t)fcb->bufLen);
    if (!fcb->buf)
    {
        if (parentDirContents)
            free(parentDirContents);
        return -1;
    }

    fcb->bufValid      = 0;
    fcb->bufDirty      = 0;
    fcb->bufBlockIndex = 0;

    fcb->flags   = flags;
    fcb->accMode = acc;

    // Initial file position:
    if (flags & O_APPEND)
    {
        // Append -> start at end of file
        fcb->filePos = (off_t)targetEntry->size;
    }
    else
    {
        fcb->filePos = 0;   // start at beginning
    }

    fcb->fileEntry         = targetEntry;
    fcb->parentDirContents = parentDirContents;
    fcb->parentMeta        = parentMeta;
    fcb->parentLBA         = parentLBA;

    return fd;
}


// b_seek

// Move file position according to whence.
int b_seek(b_io_fd fd, off_t offset, int whence)
{
    if (startup == 0)
        b_init();

    if (fd < 0 || fd >= MAXFCBS)
        return -1;

    b_fcb *fcb = &fcbArray[fd];
    if (!fcb->buf || !fcb->fileEntry)
        return -1;

    off_t newPos = 0;
    off_t fileSize = (off_t)fcb->fileEntry->size;

    switch (whence)
    {
        case SEEK_SET:
            newPos = offset;
            break;
        case SEEK_CUR:
            newPos = fcb->filePos + offset;
            break;
        case SEEK_END:
            newPos = fileSize + offset;
            break;
        default:
            return -1;
    }

    if (newPos < 0)
        return -1;

    // For reads, we shouldn't go negative. For writes, it's okay to
    // seek beyond EOF and then grow the file on write.

    // If we are moving to a different block, flush the old one.
    size_t bs = g_VCB->blockSize;
    unsigned int oldBlockIndex = (unsigned int)(fcb->filePos / bs);
    unsigned int newBlockIndex = (unsigned int)(newPos      / bs);

    if (fcb->bufValid && oldBlockIndex != newBlockIndex)
    {
        if (flush_fcb_buffer(fcb) != 0)
            return -1;
        fcb->bufValid = 0;   // will reload on next read/write
    }

    fcb->filePos = newPos;
    return 0;
}


// b_read

// Reads up to 'count' bytes from file into 'buffer'.
int b_read(b_io_fd fd, char *buffer, int count)
{
    if (startup == 0)
        b_init();

    if (fd < 0 || fd >= MAXFCBS || !buffer || count <= 0)
        return -1;

    b_fcb *fcb = &fcbArray[fd];
    if (!fcb->buf || !fcb->fileEntry)
        return -1;

    // Access check: cannot read if O_WRONLY
    if (fcb->accMode == O_WRONLY)
        return -1;

    off_t fileSize = (off_t)fcb->fileEntry->size;
    if (fcb->filePos >= fileSize)
        return 0;   // already at or past EOF

    // Don't read past EOF
    if (fcb->filePos + count > fileSize)
        count = (int)(fileSize - fcb->filePos);

    int totalRead = 0;
    size_t bs = g_VCB->blockSize;

    while (totalRead < count)
    {
        unsigned int blockIndex   = (unsigned int)(fcb->filePos / bs);
        size_t       offsetInBlock = (size_t)(fcb->filePos % bs);
        int          remaining     = count - totalRead;
        size_t       bytesInBlock  = bs - offsetInBlock;

        if (bytesInBlock > (size_t)remaining)
            bytesInBlock = (size_t)remaining;

        if (blockIndex >= fcb->fileEntry->blockCount)
            break;   // nothing more to read

        // Make sure the buffer holds this block
        if (!fcb->bufValid || fcb->bufBlockIndex != blockIndex)
        {
            if (load_fcb_block(fcb, blockIndex) != 0)
                return -1;
        }

        memcpy(buffer + totalRead, fcb->buf + offsetInBlock, bytesInBlock);

        totalRead    += (int)bytesInBlock;
        fcb->filePos += (off_t)bytesInBlock;
    }

    // Update last access time
    fcb->fileEntry->accessed = time(NULL);

    return totalRead;
}


// b_write

// Writes up to 'count' bytes from 'buffer' into the file.
int b_write(b_io_fd fd, char *buffer, int count)
{
    if (startup == 0)
        b_init();

    if (fd < 0 || fd >= MAXFCBS || !buffer || count <= 0)
        return -1;

    b_fcb *fcb = &fcbArray[fd];
    if (!fcb->buf || !fcb->fileEntry)
        return -1;

    // Access check: must have write permission
    if (!(fcb->accMode == O_WRONLY || fcb->accMode == O_RDWR))
        return -1;

    size_t bs = g_VCB->blockSize;
    off_t startPos = fcb->filePos;
    off_t endPos   = fcb->filePos + count;

    // Compute how many file-system blocks are required to hold up to endPos
    unsigned int requiredBlocks = (unsigned int)((endPos + (off_t)bs - 1) / (off_t)bs);

    // Grow the file by allocating new blocks if needed
    if (requiredBlocks > fcb->fileEntry->blockCount)
    {
        unsigned int extraBlocks = requiredBlocks - fcb->fileEntry->blockCount;

        // Cap at MAX_BLOCKS so we don't overflow the blockNumbers array
        if (fcb->fileEntry->blockCount + extraBlocks > MAX_BLOCKS)
        {
            extraBlocks = MAX_BLOCKS - fcb->fileEntry->blockCount;
            if (extraBlocks == 0)
                return 0;  // cannot grow more
        }

        unsigned int *newBlocks = (unsigned int *)malloc(sizeof(unsigned int) * extraBlocks);
        if (!newBlocks)
            return -1;

        int allocated = allocateBlocks(extraBlocks, newBlocks);
        if (allocated < (int)extraBlocks)
        {
            free(newBlocks);
            return -1;
        }

        // Append new block numbers to the file's directory entry
        for (unsigned int i = 0; i < extraBlocks; i++)
        {
            fcb->fileEntry->blockNumbers[fcb->fileEntry->blockCount + i] = newBlocks[i];
        }
        fcb->fileEntry->blockCount += extraBlocks;
        free(newBlocks);
    }

    // Now perform the actual write, block by block through the buffer.
    int totalWritten = 0;

    while (totalWritten < count)
    {
        unsigned int blockIndex    = (unsigned int)(fcb->filePos / bs);
        size_t       offsetInBlock = (size_t)(fcb->filePos % bs);
        int          remaining     = count - totalWritten;
        size_t       bytesInBlock  = bs - offsetInBlock;

        if (bytesInBlock > (size_t)remaining)
            bytesInBlock = (size_t)remaining;

        // Make sure the buffer holds this block
        if (!fcb->bufValid || fcb->bufBlockIndex != blockIndex)
        {
            // If we are overwriting part of an existing block 
            // we read it first so we don't clobber unrelated bytes.
            off_t blockStartPos = (off_t)blockIndex * (off_t)bs;
            if (blockStartPos < (off_t)fcb->fileEntry->size)
            {
                if (load_fcb_block(fcb, blockIndex) != 0)
                    return -1;
            }
            else
            {
                // Clear new block beyond old EOF
                if (load_fcb_block(fcb, blockIndex) != 0)
                    return -1;
                memset(fcb->buf, 0, fcb->bufLen);
            }
        }

        memcpy(fcb->buf + offsetInBlock, buffer + totalWritten, bytesInBlock);
        fcb->bufDirty = 1;
        fcb->bufValid = 1;
        fcb->bufBlockIndex = blockIndex;

        totalWritten += (int)bytesInBlock;
        fcb->filePos += (off_t)bytesInBlock;
    }

    // Update file size if we wrote past the old end.
    if (fcb->filePos > (off_t)fcb->fileEntry->size)
        fcb->fileEntry->size = (unsigned int)fcb->filePos;

    fcb->fileEntry->modified = time(NULL);

    // Save the directory so size/blockCount are not lost if we crash
    if (fcb->parentDirContents)
    {
        if (dir_saveDirectory(fcb->parentDirContents, &fcb->parentMeta) != 0)
        {
            printf("WARNING: dir_saveDirectory failed in b_write.\n");
        }
    }

    return totalWritten;
}


// b_close

int b_close(b_io_fd fd)
{
    if (startup == 0)
        b_init();

    if (fd < 0 || fd >= MAXFCBS)
        return -1;

    b_fcb *fcb = &fcbArray[fd];

    if (!fcb->buf || !fcb->fileEntry)
        return -1;

    // Flush any dirty block in the buffer
    if (flush_fcb_buffer(fcb) != 0)
    {
        printf("WARNING: flush_fcb_buffer failed in b_close.\n");
    }

    // Save the parent directory so size and blockCount changes persist
    if (fcb->parentDirContents)
    {
        if (dir_saveDirectory(fcb->parentDirContents, &fcb->parentMeta) != 0)
        {
            printf("WARNING: dir_saveDirectory failed in b_close.\n");
        }
        free(fcb->parentDirContents);
        fcb->parentDirContents = NULL;
    }

    free(fcb->buf);
    fcb->buf = NULL;  // marks this FCB as free

    memset(fcb, 0, sizeof(b_fcb));
    return 0;
}
