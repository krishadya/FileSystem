/**************************************************************
* Class::  CSC-415-01 Fall 2025
* Name:: Jeffern, Krish, Jenevieve, Rishika
* Student IDs:: 923359447, 923062215, 921668732, 922951819
* GitHub-Name:: JeffTheFern
* Group-Name:: Group Alpha
* Project:: Basic File System
*
* File:: volumeControlBlock.c
*
* Description:: initialization of volume control block
*
**************************************************************/
#include "volumeControlBlock.h"
#include <string.h>
#include <stdio.h>

// initializes vcb, with defined values
void initVCB(struct VolumeControlBlock *vcb, unsigned int blockSize,
             unsigned int totalBlocks) {

    if (vcb == NULL)
    {
        printf("ERROR: VCB pointer is NULL.\n");
        return;
    }

    vcb->signature = VCB_SIGNATURE;
    vcb->blockSize = blockSize;
    vcb->totalBlocks = totalBlocks; 
    vcb->freeBlocks = vcb->totalBlocks;

    vcb->freeSpaceStartBlock = 0;
    vcb->freeSpaceBlockCount = 0;
    vcb->rootDirLocation     = 0;
    vcb->rootDirBlockCount   = 0;

    strncpy(vcb->volumeName, "CSC415_VOLUME", MAX_VOLUME_NAME - 1);
    vcb->volumeName[MAX_VOLUME_NAME - 1] = '\0';

    // Debug print for confirmation
    printf("VCB initialized: blockSize=%u totalBlocks=%u\n",
           vcb->blockSize, vcb->totalBlocks);
}

