/**************************************************************
* Class::  CSC-415-01 Fall 2025
* Name:: Jeffern, Krish, Jenevieve, Rishika
* Student IDs:: 923359447, 923062215, 921668732, 922951819
* GitHub-Name:: JeffTheFern
* Group-Name:: Group Alpha
* Project:: Basic File System
*
* File:: directory.c
*
* Description:: C file for directory management functions.
* This file contains the helpers for initializing, loading,
* saving, and traversing directories.
*
**************************************************************/

#include "directory.h"
#include "volumeControlBlock.h" // For VCB struct and g_VCB
#include "fsLow.h"      //f For LBAread/LBAwrite
#include "freespace.h"  
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <libgen.h>     // For strdup, basename, etc.

//GLOBAL VARIABLES
extern struct VolumeControlBlock *g_VCB;
extern struct DirectoryEntry *g_cwd_contents; // The loaded contents of the CWD
extern unsigned int g_cwd_lba; // The LBA of the CWD's content block
extern struct DirectoryEntry g_root_entry; // A copy of the root entry from the VCB

//Internal Helper Prototypes
static int dir_findEntryInDir(struct DirectoryEntry *dirBuffer, int numEntries, const char *entryName, struct DirectoryEntry **foundEntry);


/**
 * Initializes a new directory block with "." and ".." entries.
 */
int dir_initNewDirectory(unsigned int parentLBA, unsigned int newDirLBA) {
    if (g_VCB == NULL) {
        printf("ERROR: VCB not loaded in dir_initNewDirectory.\n");
        return -1;
    }

    const size_t bs   = g_VCB->blockSize;
    const size_t deSz = sizeof(struct DirectoryEntry);

    if (deSz == 0) {
        printf("ERROR: DirectoryEntry size is zero?\n");
        return -1;
    }

    /* 
     * Giving it space for
     * about 64 entries total.
     */
    const size_t entriesNeeded = 64;
    const size_t bytesNeeded   = entriesNeeded * deSz;
    const size_t blocksNeeded  = (bytesNeeded + bs - 1) / bs;  // ceil

    // Total bytes we will write for this directory.
    const size_t totalBytes = blocksNeeded * bs;

    // Allocate a zeroed buffer for all directory blocks.
    unsigned char *raw = (unsigned char *)calloc(1, totalBytes);
    if (!raw) {
        perror("dir_initNewDirectory: calloc failed");
        return -1;
    }

    time_t now = time(NULL);

    
    // Build "." entry 
    
    struct DirectoryEntry dot;
    memset(&dot, 0, sizeof(struct DirectoryEntry));

    strncpy(dot.name, ".", sizeof(dot.name) - 1);
    dot.name[sizeof(dot.name) - 1] = '\0';

    dot.type       = 1;                 // directory
    dot.blockCount = (unsigned int)blocksNeeded;
    dot.size       = (unsigned int)(blocksNeeded * bs);
    dot.created = dot.modified = dot.accessed = now;

    // Fill blockNumbers for "." 
    for (unsigned int i = 0; i < dot.blockCount && i < MAX_BLOCKS; i++) {
        dot.blockNumbers[i] = newDirLBA + i;
    }

    
    // Build ".." entry 
  
    struct DirectoryEntry dotdot;
    memset(&dotdot, 0, sizeof(struct DirectoryEntry));

    strncpy(dotdot.name, "..", sizeof(dotdot.name) - 1);
    dotdot.name[sizeof(dotdot.name) - 1] = '\0';

    dotdot.type    = 1;              // directory
    dotdot.blockCount = 1;           
    dotdot.size       = (unsigned int)bs;
    dotdot.created = dotdot.modified = dotdot.accessed = now;
    dotdot.blockNumbers[0] = parentLBA;    // first block of parent directory

    
    // Copy "." and ".." into buffer
    
    memcpy(raw + 0 * deSz, &dot,    deSz);  // index 0
    memcpy(raw + 1 * deSz, &dotdot, deSz);  // index 1

   
    // Write directory blocks to disk
    
    uint64_t w = LBAwrite(raw, (uint64_t)blocksNeeded, (uint64_t)newDirLBA);
    free(raw);

    if (w != (uint64_t)blocksNeeded) {
        printf("ERROR: LBAwrite failed in dir_initNewDirectory for LBA %u (wrote %llu of %zu blocks)\n",
               newDirLBA, (unsigned long long)w, blocksNeeded);
        return -1;
    }

    return 0;
}



/**
 * Finds an empty slot in a loaded directory buffer.
 */
int dir_findFreeSlot(struct DirectoryEntry *dirBuffer, int numEntries) {
    for (int i = 0; i < numEntries; i++) {
        // An empty slot is marked by a null character in the name
        if (dirBuffer[i].name[0] == '\0') {
            return i; // Found free slot at index i
        }
    }
    return -1; // No free slots found 
}

/**
 * Loads all blocks of a directory into a single, contiguous memory buffer.
 */
struct DirectoryEntry *dir_loadDirectory(struct DirectoryEntry *dirEntry) {
    if (g_VCB == NULL) {
        printf("ERROR: VCB not loaded in dir_loadDirectory.\n");
        return NULL;
    }
    if (dirEntry == NULL || dirEntry->type != 1) {
        printf("ERROR: Attempted to load a non-directory entry.\n");
        return NULL; // Not a directory
    }
    if (dirEntry->blockCount == 0) {
        printf("ERROR: Directory entry '%s' has 0 blocks.\n", dirEntry->name);
        return NULL;
    }

    // Allocate memory for all blocks of the directory
    uint64_t bytesToAlloc = dirEntry->blockCount * g_VCB->blockSize;
    struct DirectoryEntry *dirBuffer = malloc(bytesToAlloc);
    if (dirBuffer == NULL) {
        perror("dir_loadDirectory: malloc failed");
        return NULL;
    }

    // Read each block contiguously into the buffer
    for (int i = 0; i < dirEntry->blockCount; i++) {
        // Calculate the memory address to read into
        void *readLocation = (char*)dirBuffer + (i * g_VCB->blockSize);
        unsigned int lba = dirEntry->blockNumbers[i];
        
        if (LBAread(readLocation, 1, lba) != 1) {
            printf("ERROR: LBAread failed in dir_loadDirectory for LBA %u\n", lba);
            free(dirBuffer);
            return NULL;
        }
    }
    return dirBuffer; //return the loaded buffer
}

/**
 * Writes a modified directory buffer back to all its blocks on disk.
 */
int dir_saveDirectory(struct DirectoryEntry *dirBuffer, struct DirectoryEntry *dirEntry) {
     if (g_VCB == NULL) {
        printf("ERROR: VCB not loaded in dir_saveDirectory.\n");
        return -1;
     }
     if (dirEntry == NULL || dirEntry->type != 1) {
        printf("ERROR: Attempted to save a non-directory entry.\n");
        return -1; // Not a directory
    }

    // Write each block from the buffer back to its corresponding LBA
    for (int i = 0; i < dirEntry->blockCount; i++) {
        void *writeLocation = (char*)dirBuffer + (i * g_VCB->blockSize);
        unsigned int lba = dirEntry->blockNumbers[i];
        
        if (LBAwrite(writeLocation, 1, lba) != 1) {
            printf("ERROR: LBAwrite failed in dir_saveDirectory for LBA %u\n", lba);
            return -1;
        }
    }
    return 0; // Success
}

/**
 *Internal helper to find an entry by name in a *loaded* directory buffer.
 */
static int dir_findEntryInDir(struct DirectoryEntry *dirBuffer, int numEntries, const char *entryName, struct DirectoryEntry **foundEntry) {
    for (int i = 0; i < numEntries; i++) {
        // Check if the slot is used 
        if (dirBuffer[i].name[0] != '\0') {
            // Check for name match
            if (strcmp(dirBuffer[i].name, entryName) == 0) {
                *foundEntry = &dirBuffer[i]; // Point to the entry inside the buffer
                return 0; // Found
            }
        }
    }
    
    // Looped through all entries
    *foundEntry = NULL;
    return -1; // Not found
}


/**
 * The main path traversal function. Parses a path to find an entry and its parent.
 */

int dir_parsePath(const char *path,
                  struct DirectoryEntry **parentDirContents,
                  struct DirectoryEntry **targetEntry,
                  unsigned int *parentLBA,
                  struct DirectoryEntry *parentDirMeta)
{
    if (g_VCB == NULL || path == NULL)
    {
        printf("ERROR: VCB or path not initialized in dir_parsePath.\n");
        return -1;
    }

    // Make a mutable copy of the path for strtok()
    char *pathCopy = strdup(path);
    if (pathCopy == NULL)
    {
        perror("dir_parsePath: strdup failed");
        return -1;
    }

    // Allocate working DirectoryEntry that describes the directory
    // we are currently scanning.
    struct DirectoryEntry *currentDirEntry = malloc(sizeof(struct DirectoryEntry));
    if (currentDirEntry == NULL)
    {
        free(pathCopy);
        return -1;
    }

    struct DirectoryEntry *currentDirContents = NULL;
    unsigned int currentLBA = 0;

   
    // Decide starting directory
   
    if (path[0] == '/')
    {
        // Absolute path
        memcpy(currentDirEntry, &g_root_entry, sizeof(struct DirectoryEntry));
        currentLBA = g_VCB->rootDirLocation;
    }
    else
    {
        // Relative path.
        memset(currentDirEntry, 0, sizeof(struct DirectoryEntry));
        strncpy(currentDirEntry->name, ".", sizeof(currentDirEntry->name) - 1);
        currentDirEntry->name[sizeof(currentDirEntry->name) - 1] = '\0';
        currentDirEntry->type = 1;   // directory

        // Compute how many blocks a directory uses 
        size_t bs        = g_VCB->blockSize;
        size_t deSz      = sizeof(struct DirectoryEntry);
        size_t entries   = 64;                   // we decided directories hold ~64 entries
        size_t bytesNeed = entries * deSz;
        unsigned int blocksNeeded = (unsigned int)((bytesNeed + bs - 1) / bs);
        if (blocksNeeded == 0) blocksNeeded = 1;

        currentDirEntry->blockCount = blocksNeeded;
        currentLBA                  = g_cwd_lba;

        // Directories are allocated contiguously starting at currentLBA.
        for (unsigned int i = 0; i < currentDirEntry->blockCount && i < MAX_BLOCKS; i++)
        {
            currentDirEntry->blockNumbers[i] = currentLBA + i;
        }
    }

    // Load the contents of the starting directory.
    currentDirContents = dir_loadDirectory(currentDirEntry);
    if (currentDirContents == NULL)
    {
        printf("ERROR: Failed to load initial directory in parsePath.\n");
        free(pathCopy);
        free(currentDirEntry);
        return -1;
    }

    
    //Tokenize and traverse
    
    char *token = strtok(pathCopy, "/");
    struct DirectoryEntry *nextEntry = NULL;
    int numEntries;

    while (token != NULL)
    {
        char *nextToken = strtok(NULL, "/");

        // How many slots this directory can hold
        size_t totalBytes = (size_t)currentDirEntry->blockCount * g_VCB->blockSize;
        numEntries = (int)(totalBytes / sizeof(struct DirectoryEntry));

        // Search the current directory's loaded contents for the token.
        if (dir_findEntryInDir(currentDirContents, numEntries, token, &nextEntry) != 0)
        {
            //Entry NOT Found
            if (nextToken == NULL)
            {
                // Last component  not found.
                *parentDirContents = currentDirContents; // parent directory's contents
                *targetEntry       = NULL;               // target not found
                *parentLBA         = currentLBA;         // parent directory's LBA

                if (parentDirMeta)
                    memcpy(parentDirMeta, currentDirEntry, sizeof(struct DirectoryEntry));

                free(currentDirEntry);
                free(pathCopy);
                return 0;  // success
            }
            else
            {
                // A component in the middle of the path was not found.
                printf("ERROR: Path component '%s' not found.\n", token);
                free(pathCopy);
                free(currentDirEntry);
                free(currentDirContents);
                return -1;
            }
        }

        //Entry Found
        if (nextToken == NULL)
        {
            //last component
            *parentDirContents = currentDirContents; // parent directory's contents
            *targetEntry       = nextEntry;          // pointer inside that buffer
            *parentLBA         = currentLBA;         // parent directory's LBA

            if (parentDirMeta)
                memcpy(parentDirMeta, currentDirEntry, sizeof(struct DirectoryEntry));

            free(currentDirEntry);
            free(pathCopy);
            return 0;
        }

        // Not last component yet, so we must be stepping into a directory.
        if (nextEntry->type != 1)
        {
            printf("ERROR: Path component '%s' is not a directory.\n", token);
            free(pathCopy);
            free(currentDirEntry);
            free(currentDirContents);
            return -1;
        }

        // Move "down" into the next directory.
        free(currentDirContents);
        memcpy(currentDirEntry, nextEntry, sizeof(struct DirectoryEntry));
        currentLBA = currentDirEntry->blockNumbers[0];

        currentDirContents = dir_loadDirectory(currentDirEntry);
        if (currentDirContents == NULL)
        {
            printf("ERROR: Failed to load directory '%s'\n", currentDirEntry->name);
            free(pathCopy);
            free(currentDirEntry);
            return -1;
        }

        token = nextToken;
    }

    // This case handles paths like "/" or "" .
    *parentDirContents = currentDirContents;
    *targetEntry       = &currentDirContents[0]; // the "." entry
    *parentLBA         = currentLBA;

    if (parentDirMeta)
        memcpy(parentDirMeta, currentDirEntry, sizeof(struct DirectoryEntry));

    free(currentDirEntry);
    free(pathCopy);
    return 0;
}

