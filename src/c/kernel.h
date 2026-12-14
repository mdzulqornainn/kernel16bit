#ifndef __KERNEL_H
#define __KERNEL_H

#include "std_type.h"
#include "filesystem.h"

/* Implementasi di kernel.asm */
extern void putInMemory(int segment, int address, byte b);
extern int interrupt(int int_number, int AX, int BX, int CX, int DX);
extern void makeInterrupt21();

/* Implementasi di kernel.c */
void handleInterrupt21(int AX, int BX, int CX, int DX);
void printString(char *str);
void readString(char *buf);
void clearScreen();

/* Milestone 2: implementasi di fs.c */
void readSector(byte *buffer, int sector_number);
void writeSector(byte *buffer, int sector_number);
void fillMap();
void read(struct file_metadata *metadata, enum fs_retcode *return_code);
void write(struct file_metadata *metadata, enum fs_retcode *return_code);

/* Milestone 2: implementasi di shell.c */
void shell();

#endif
