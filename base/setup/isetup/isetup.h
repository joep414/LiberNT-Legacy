/*
 * PROJECT:     LiberNT setup launcher for 32-bit installers with a 16-bit launcher
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The archive that holds the 32-bit setup engine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define IS_NAME_LENGTH 64

typedef struct _IS_ARCHIVE_FILE
{
    char Role[IS_NAME_LENGTH];      /* What the file is for, "INSTALL.EXE" is the setup engine */
    char Name[IS_NAME_LENGTH];      /* The name it is stored under */
    const unsigned char *Data;
    unsigned int PackedSize;
    unsigned int Size;
} IS_ARCHIVE_FILE;

/* Reads the entry at Index. Returns 0 past the last entry and for a damaged archive. */
int IsArchiveGetFile(const unsigned char *Archive, unsigned int ArchiveSize, unsigned int Index, IS_ARCHIVE_FILE *File);

/* Unpacks exactly OutputSize bytes. Returns 0 if the data is damaged or has another length. */
int IsExplode(const unsigned char *Input, unsigned int InputSize, unsigned char *Output, unsigned int OutputSize);
