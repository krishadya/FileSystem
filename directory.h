/**************************************************************
* Class::  CSC-415-01 Fall 2025
* Name:: Jeffern, Krish, Jenevieve, Rishika
* Student IDs:: 923359447, 923062215, 921668732, 922951819
* GitHub-Name:: JeffTheFern
* Group-Name:: Group Alpha
* Project:: Basic File System
*
* File:: directory.h
*
* Description:: Header file for directory
*
**************************************************************/
#ifndef DIRECTORY_H
#define DIRECTORY_H

#include <time.h>
#include "volumeControlBlock.h" 

#define MAX_NAME_LEN 256                    // Max length of file or folder name
#define MAX_BLOCKS 128                      // Max number of blocks per file


struct DirectoryEntry {
char name[MAX_NAME_LEN];                    // Name of the file or directory
unsigned char type;                         // 0 = file, 1 = directory
unsigned int size;                          // File size in bytes

unsigned int blockNumbers[MAX_BLOCKS];      // list of block numbers where file data is stored
unsigned int blockCount;                    // How many blocks the file uses

time_t created;                             // When the file was created
time_t modified;                            // When the file was last modified
time_t accessed;                            // When the file was last read or opened

unsigned int permissions;                   // Access permissions, read/write/execute 
};


//Directory Function Prototypes


 //Initializes a new directory block with "." and ".." entries.
int dir_initNewDirectory(unsigned int parentLBA, unsigned int newDirLBA);


//Finds an empty slot in a loaded directory buffer.
int dir_findFreeSlot(struct DirectoryEntry *dirBuffer, int numEntries);


//The main path traversal function. Parses a path to find an entry and its parent.
int dir_parsePath(const char *path,
                  struct DirectoryEntry **parentDirContents,
                  struct DirectoryEntry **targetEntry,
                  unsigned int *parentLBA,
                  struct DirectoryEntry *parentDirMeta);



//Loads all blocks of a directory into a single, contiguous memory buffer.
struct DirectoryEntry *dir_loadDirectory(struct DirectoryEntry *dirEntry);


//Writes a modified directory buffer back to all its blocks on disk.
int dir_saveDirectory(struct DirectoryEntry *dirBuffer, struct DirectoryEntry *dirEntry);


#endif

