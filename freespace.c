/**************************************************************
* Class::  CSC-415-01 Fall 2025
* Name:: Jeffern, Krish, Jenevieve, Rishika
* Student IDs:: 923359447, 923062215, 921668732, 922951819
* GitHub-Name:: JeffTheFern
* Group-Name:: Group Alpha
* Project:: Basic File System
*
* File:: freespace.c
*
* Description:: c file for freespace
*
**************************************************************/
#include "freespace.h"
#include "fsLow.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

unsigned char *g_freeMap     = NULL;
unsigned int   g_freeMapBytes = 0;

// Bit helpers
static inline void mark_used(unsigned int b) { g_freeMap[b >> 3] |=  (1u << (b & 7)); }
static inline void mark_free(unsigned int b) { g_freeMap[b >> 3] &= ~(1u << (b & 7)); }
static inline int  is_used  (unsigned int b) { return (g_freeMap[b >> 3] >> (b & 7)) & 1u; }

static int writeBitmapToDisk(const struct VolumeControlBlock *vcb)
{
    // Write the bitmap region back to disk 
    uint64_t wrote = LBAwrite(
        g_freeMap,
        vcb->freeSpaceBlockCount,
        vcb->freeSpaceStartBlock
    );
    if (wrote != vcb->freeSpaceBlockCount)
    {
        printf("ERROR: writeBitmapToDisk failed (wrote=%llu, expect=%u)\n",
               (unsigned long long)wrote, vcb->freeSpaceBlockCount);
        return -1;
    }
    return 0;
}

// Initialize free space bitmap
int initFreeSpace(struct VolumeControlBlock *vcb) {
    if (!vcb) { printf("ERROR: initFreeSpace vcb==NULL\n"); return -1; }

    // 1 bit per block
    unsigned int totalBits   = vcb->totalBlocks;
    g_freeMapBytes           = (totalBits + 7) / 8;

    // Round up to whole blocks for storage
    unsigned int mapBlocks   = (g_freeMapBytes + vcb->blockSize - 1) / vcb->blockSize;

    vcb->freeSpaceStartBlock = 1;         // VCB is at 0 so bitmap starts at 1
    vcb->freeSpaceBlockCount = mapBlocks;

    // Allocate a full number of blocks so LBAwrite is happy
    unsigned int allocBytes  = mapBlocks * vcb->blockSize;
    g_freeMap = (unsigned char*) malloc(allocBytes);
    if (!g_freeMap)
    {
        printf("ERROR: malloc free space bitmap (%u bytes)\n", allocBytes);
        return -1;
    }
    memset(g_freeMap, 0, allocBytes);

    // Reserve block 0 
    mark_used(0);

    // Reserve the bitmap blocks themselves
    for (unsigned int i = 0; i < mapBlocks; i++)
        mark_used(vcb->freeSpaceStartBlock + i);

    // Persist the clean/initial bitmap
    if (writeBitmapToDisk(vcb) != 0) return -1;

    // Update free count in VCB 
    vcb->freeBlocks = 0;
    for (unsigned int b = 0; b < vcb->totalBlocks; b++)
        if (!is_used(b)) vcb->freeBlocks++;

    return 0;
}

// Load existing on-disk bitmap into RAM
int loadFreeSpace(const struct VolumeControlBlock *vcb)
{
    if (!vcb) { printf("ERROR: loadFreeSpace vcb==NULL\n"); return -1; }

    g_freeMapBytes = ((vcb->totalBlocks + 7) / 8);
    unsigned int allocBytes = vcb->freeSpaceBlockCount * vcb->blockSize;

    g_freeMap = (unsigned char*) malloc(allocBytes);
    if (!g_freeMap)
    {
        printf("ERROR: malloc free space bitmap (%u bytes)\n", allocBytes);
        return -1;
    }

    uint64_t read = LBAread(
        g_freeMap,
        vcb->freeSpaceBlockCount,
        vcb->freeSpaceStartBlock
    );
    if (read != vcb->freeSpaceBlockCount)
    {
        printf("ERROR: loadFreeSpace read mismatch (read=%llu, expect=%u)\n",
               (unsigned long long)read, vcb->freeSpaceBlockCount);
        return -1;
    }
    return 0;
}

// First-fit allocator for free blocks
int allocateBlocks(unsigned int count, unsigned int blockNumbers[]) {
   extern struct VolumeControlBlock *g_VCB; 

    if (!g_VCB || !g_freeMap) return -1;
    if (count == 0) return 0;

    unsigned int run = 0, start = 0;

    for (unsigned int b = 0; b < g_VCB->totalBlocks; b++)
    {
        if (!is_used(b))
        {
            if (run == 0) start = b;
            run++;
            if (run == count)
            {
                // mark used and fill out
                for (unsigned int i = 0; i < count; i++)
                {
                    mark_used(start + i);
                    blockNumbers[i] = start + i;
                }
                // write-through so hex dump reflects reality
                if (writeBitmapToDisk(g_VCB) != 0) return -1;

                // adjust free count
                if (g_VCB->freeBlocks >= count)
                    g_VCB->freeBlocks -= count;
                else
                    g_VCB->freeBlocks = 0;

                return (int)count;
            }
        }
        else
        {
            run = 0;
        }
    }
    return -1; // not enough contiguous space
}

// Free the blocks
int freeBlocks(unsigned int count, unsigned int blockNumbers[]) {
      extern struct VolumeControlBlock *g_VCB;

    if (!g_VCB || !g_freeMap) return -1;
    for (unsigned int i = 0; i < count; i++)
        mark_free(blockNumbers[i]);

    if (writeBitmapToDisk(g_VCB) != 0) return -1;

    g_VCB->freeBlocks += count;
    if (g_VCB->freeBlocks > g_VCB->totalBlocks)
        g_VCB->freeBlocks = g_VCB->totalBlocks;

    return 0;
}

// Count of free blocks
int getFreeBlockCount() {
   extern struct VolumeControlBlock *g_VCB;

    if (!g_VCB || !g_freeMap) return -1;

    int freeCt = 0;
    for (unsigned int b = 0; b < g_VCB->totalBlocks; b++)
        freeCt += !is_used(b);

    return freeCt;
}