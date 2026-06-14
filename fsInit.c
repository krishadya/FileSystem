/**************************************************************
* Class::  CSC-415-01 Fall 2025
* Name:: Jeffern, Krish, Jenevieve, Rishika
* Student IDs:: 923359447, 923062215, 921668732, 922951819
* GitHub-Name:: JeffTheFern
* Group-Name:: Group Alpha
* Project:: Basic File System
*
* File:: fsInit.c
*
* Description:: Main driver for file system assignment.
*
* This file is where you will start and initialize your system
*
**************************************************************/

#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <stdio.h>
#include <string.h>

#include "fsLow.h"
#include "mfs.h"
#include "volumeControlBlock.h"   // VCB struct + initVCB
#include "freespace.h"            // initFreeSpace, loadFreeSpace, allocateBlocks
#include "directory.h"            // dir_initNewDirectory, dir_loadDirectory

//Globals
struct VolumeControlBlock *g_VCB        = NULL;
struct DirectoryEntry     *g_cwd_contents = NULL;   // current working dir entries 
unsigned int               g_cwd_lba      = 0;      // LBA of the cwd dir
struct DirectoryEntry      g_root_entry;            // struct describing root

// Local helpers
static int mountExistingVolume(uint64_t numberOfBlocks, uint64_t blockSize);
static int formatNewVolume(uint64_t numberOfBlocks, uint64_t blockSize);

// Public API
int initFileSystem (uint64_t numberOfBlocks, uint64_t blockSize)
{
    // correct format specifiers for 64-bit unsigned
    printf("Initializing File System with %llu blocks with a block size of %llu\n",
           (unsigned long long)numberOfBlocks,
           (unsigned long long)blockSize);

    // Try to read an existing VCB from LBA 0 
    // read into a block-sized buffer, then memcpy just the VCB struct
    void *blk = malloc((size_t)blockSize);
    if (!blk) {
        perror("initFileSystem: malloc block failed");
        return -1;
    }

    uint64_t readCnt = LBAread(blk, 1, 0);
    struct VolumeControlBlock onDiskVCB = {0};
    if (readCnt == 1) {
        memcpy(&onDiskVCB, blk, sizeof(onDiskVCB));
    }
    free(blk);

    if (readCnt == 1 && onDiskVCB.signature == VCB_SIGNATURE) {
        printf("VCB signature found. Mounting existing volume...\n");
        return mountExistingVolume(numberOfBlocks, blockSize);
    }

    //format a fresh volume
    printf("No valid VCB found. Formatting new volume...\n");
    return formatNewVolume(numberOfBlocks, blockSize);
}
	
	
void exitFileSystem (void)
{
    printf ("System exiting\n");
}

static int mountExistingVolume(uint64_t numberOfBlocks, uint64_t blockSize)
{
    //Read the VCB from LBA 0 safely
    // use a full-block buffer and memcpy into struct
    void *blk = malloc((size_t)blockSize);
    if (!blk) {
        perror("mountExistingVolume: malloc block failed");
        return -1;
    }
    if (LBAread(blk, 1, 0) != 1) {
        printf("ERROR: Failed to read VCB during mount.\n");
        free(blk);
        return -1;
    }

    struct VolumeControlBlock onDisk = {0};
    memcpy(&onDisk, blk, sizeof(onDisk));
    free(blk);

    //Keep a heap copy
    g_VCB = (struct VolumeControlBlock *) malloc(sizeof(*g_VCB));
    if (!g_VCB) {
        printf("ERROR: malloc VCB\n");
        return -1;
    }
    *g_VCB = onDisk;

    //Load the bitmap into RAM so allocation works
    if (loadFreeSpace(g_VCB) != 0) {
        printf("ERROR: Failed to load free-space bitmap.\n");
        return -1;
    }

    //Set CWD = root and load its entries for convenience
    g_cwd_lba = g_VCB->rootDirLocation;

    struct DirectoryEntry tmpRoot = {0};
    strcpy(tmpRoot.name, "/");
    tmpRoot.type              = 1; // directory
    tmpRoot.blockNumbers[0]   = g_VCB->rootDirLocation;
    tmpRoot.blockCount        = g_VCB->rootDirBlockCount;

    /* filled all blockNumbers for the root directory */
    for (unsigned int i = 0; i < tmpRoot.blockCount; i++) {               
        tmpRoot.blockNumbers[i] = g_VCB->rootDirLocation + i;             
    }                                                                       

    if (g_cwd_contents) {
        free(g_cwd_contents);
        g_cwd_contents = NULL;
    }
    g_cwd_contents = dir_loadDirectory(&tmpRoot);
    g_root_entry   = tmpRoot;

    printf("Mounted.\n");
    return 0;
}

//Format path
static int formatNewVolume(uint64_t numberOfBlocks, uint64_t blockSize)
{
    //Build a fresh VCB in RAM
    g_VCB = (struct VolumeControlBlock *) malloc(sizeof(*g_VCB));
    if (!g_VCB) { printf("ERROR: malloc VCB\n"); return -1; }
    initVCB(g_VCB, (unsigned int)blockSize, (unsigned int)numberOfBlocks);

    //Initialize the free-space bitmap on disk
    if (initFreeSpace(g_VCB) != 0)
    {
        printf("ERROR: initFreeSpace failed\n");
        return -1;
    }

    //Allocate enough blocks for the root directory to hold multiple entries
    size_t deSize = sizeof(struct DirectoryEntry);
    size_t bs     = g_VCB->blockSize;

    //Root directory has room for about 64 entries
    size_t entriesNeeded = 64;

    /* Compute blocks by total bytes so entries can span blocks */
    size_t bytesNeeded  = entriesNeeded * deSize;
    size_t blocksNeeded = (bytesNeeded + bs - 1) / bs;
    if (blocksNeeded == 0) blocksNeeded = 1;
                               


    unsigned int *rootBlocks = malloc(sizeof(unsigned int) * blocksNeeded);
    if (!rootBlocks) { perror("malloc rootBlocks"); return -1; }

    if (allocateBlocks((unsigned int)blocksNeeded, rootBlocks) < 0) {
        printf("ERROR: failed to allocate root dir blocks\n");
        free(rootBlocks);
        return -1;
    }

    g_VCB->rootDirLocation   = rootBlocks[0];
    g_VCB->rootDirBlockCount = (unsigned int)blocksNeeded;
    free(rootBlocks);

    //Initialize the root directory 
    if (dir_initNewDirectory(g_VCB->rootDirLocation, g_VCB->rootDirLocation) != 0) {
        printf("ERROR: dir_initNewDirectory failed\n");
        return -1;
    }

    /* Write VCB as a full block to avoid ASan overflow */
    void *vcbblk = calloc(1, (size_t)g_VCB->blockSize);                   
    if (!vcbblk) {                                                           
    perror("formatNewVolume: calloc vcbblk failed");                     
    return -1;                                                           
    }                                                                        
    memcpy(vcbblk, g_VCB, sizeof(*g_VCB));                                  
    if (LBAwrite(vcbblk, 1, 0) != 1) {                                       
    printf("ERROR: writing VCB to LBA 0\n");                            
    free(vcbblk);                                                     
    return -1;                                                       
    }                                                                        
    free(vcbblk);                                                        


    //Set CWD = root and load entries 
    g_cwd_lba = g_VCB->rootDirLocation;

    struct DirectoryEntry tmpRoot = {0};
    strcpy(tmpRoot.name, "/");
    tmpRoot.type            = 1; // directory
    tmpRoot.blockNumbers[0] = g_VCB->rootDirLocation;
    tmpRoot.blockCount      = g_VCB->rootDirBlockCount;

    /* filled all blockNumbers for the root directory  */
    for (unsigned int i = 0; i < tmpRoot.blockCount; i++) {                
        tmpRoot.blockNumbers[i] = g_VCB->rootDirLocation + i;              
    }                                                                       

    if (g_cwd_contents) { free(g_cwd_contents); g_cwd_contents = NULL; }
    g_cwd_contents = dir_loadDirectory(&tmpRoot);
    g_root_entry   = tmpRoot;

    printf("Formatted new volume.\n");
    return 0;
}
