/**************************************************************
* Class::  CSC-415-01 Fall 2025
* Name:: Jeffern, Krish, Jenevieve, Rishika
* Student IDs:: 923359447, 923062215, 921668732, 922951819
* GitHub-Name:: JeffTheFern
* Group-Name:: Group Alpha
* Project:: Basic File System
*
* File:: freespace.h
*
* Description:: Header file for freespace
*
**************************************************************/
#ifndef FREESPACE_H
#define FREESPACE_H

#include "volumeControlBlock.h"  // To access VCB structure

// Global RAM copy of the bitmap
extern unsigned char *g_freeMap;
extern unsigned int   g_freeMapBytes;

int initFreeSpace(struct VolumeControlBlock *vcb);                      // initialize bitmap

// Load existing bitmap into RAM (mount path)
int loadFreeSpace(const struct VolumeControlBlock *vcb);

int allocateBlocks(unsigned int count, unsigned int blockNumbers[]);    // allocate free blocks

int freeBlocks(unsigned int count, unsigned int blockNumbers[]);        // release the blocks

int getFreeBlockCount();                                                // count of free blocks

#endif