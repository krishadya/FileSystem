/**************************************************************
* Class::  CSC-415-01 Fall 2025
* Class::  CSC-415-01 Fall 2025
* Name:: Jeffern, Krish, Jenevieve, Rishika
* Student IDs:: 923359447, 923062215, 921668732, 922951819
* GitHub-Name:: JeffTheFern
* Group-Name:: Group Alpha
* Project:: Basic File System
*
* File:: volumeControlBlock.h
*
* Description:: Header file for volume contol block
*
**************************************************************/

#ifndef VCB_H
#define VCB_H

#define MAX_VOLUME_NAME 64                  // Max length of volume name
#define VCB_SIGNATURE 0x12345678            // Signature, can be changed


struct VolumeControlBlock {
    unsigned int signature;             // Check number for to see if initialized
    unsigned int blockSize;             // Size of each block in bytes
    unsigned int totalBlocks;           // Total number of blocks in the volume
    unsigned int freeBlocks;            // Number of blocks currently free

    unsigned int freeSpaceStartBlock;  // Starting block of free space bitmap
    unsigned int freeSpaceBlockCount;  // How many blocks the bitmap uses

    unsigned int rootDirLocation;       // Starting block of root directory
    unsigned int rootDirBlockCount;    // Number of blocks reserved for root dir

    char volumeName[MAX_VOLUME_NAME];   // Label for the volume
};

#define rootDirStartLBA rootDirLocation

void initVCB(struct VolumeControlBlock *vcb, unsigned int blockSize,
             unsigned int totalBlocks);

#endif
