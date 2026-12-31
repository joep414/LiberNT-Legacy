/*
 * PROJECT:     LiberNT setup launcher for 32-bit installers with a 16-bit launcher
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read the archive that holds the 32-bit setup engine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <string.h>
#include "isetup.h"

/*
 * Layout of the archive, little endian:
 *   0x00  signature
 *   0x4E  number of files
 *   0x52  one entry per file: offset, packed size, size, 8 unused bytes,
 *         then the role and the name, each a 16-bit length and its characters
 */
#define IS_SIGNATURE     0xD879AB2A
#define IS_COUNT_OFFSET  0x4E
#define IS_ENTRY_OFFSET  0x52
#define IS_ENTRY_FIXED   20

static unsigned int
ReadLong(const unsigned char *Data)
{
    return Data[0] | (Data[1] << 8) | (Data[2] << 16) | ((unsigned int)Data[3] << 24);
}

static int
ReadName(const unsigned char *Archive, unsigned int ArchiveSize, unsigned int *Position, char *Name)
{
    unsigned int Length;

    if (ArchiveSize - *Position < 2)
        return 0;
    Length = Archive[*Position] | (Archive[*Position + 1] << 8);
    *Position += 2;
    if (!Length || Length >= IS_NAME_LENGTH || Length > ArchiveSize - *Position)
        return 0;

    memcpy(Name, Archive + *Position, Length);
    Name[Length] = 0;
    *Position += Length;

    /* A name never leads out of the folder the archive is unpacked to */
    return strlen(Name) == Length && !strpbrk(Name, "\\/:*?\"<>|") && strcmp(Name, ".") && strcmp(Name, "..");
}

int
IsArchiveGetFile(const unsigned char *Archive, unsigned int ArchiveSize, unsigned int Index, IS_ARCHIVE_FILE *File)
{
    unsigned int Position = IS_ENTRY_OFFSET, Offset, i;

    if (ArchiveSize < IS_ENTRY_OFFSET || ReadLong(Archive) != IS_SIGNATURE ||
        Index >= ReadLong(Archive + IS_COUNT_OFFSET))
    {
        return 0;
    }

    for (i = 0; ; i++)
    {
        if (ArchiveSize - Position < IS_ENTRY_FIXED)
            return 0;
        Offset = ReadLong(Archive + Position);
        File->PackedSize = ReadLong(Archive + Position + 4);
        File->Size = ReadLong(Archive + Position + 8);
        Position += IS_ENTRY_FIXED;

        if (!ReadName(Archive, ArchiveSize, &Position, File->Role) ||
            !ReadName(Archive, ArchiveSize, &Position, File->Name))
        {
            return 0;
        }
        if (i == Index)
            break;
    }

    if (Offset > ArchiveSize || File->PackedSize > ArchiveSize - Offset)
        return 0;
    File->Data = Archive + Offset;
    return 1;
}

/*
 * The files are packed with the PKWARE Data Compression Library. Its format is described by
 * Ben Rudiak-Gould in comp.compression, 13 August 2001, and in contrib/blast of zlib:
 * a byte that tells whether literals are coded, a byte with the number of low distance bits,
 * then a bit stream, lowest bit first, of literals (a 0 bit) and copies (a 1 bit).
 * The codes are canonical with their bits inverted. The tables hold (count - 1) << 4 | length.
 */
#define MAX_CODE_BITS 13
#define END_OF_DATA   519

typedef struct _BIT_READER
{
    const unsigned char *Data;
    unsigned int Left;
    unsigned int Buffer;
    unsigned int Count;
    int Failed;
} BIT_READER;

typedef struct _CODE_TABLE
{
    unsigned short Count[MAX_CODE_BITS + 1];
    unsigned short Symbol[256];
} CODE_TABLE;

static const unsigned char LiteralLengths[] =
{
    11, 124, 8, 7, 28, 7, 188, 13, 76, 4, 10, 8, 12, 10, 12, 10, 8, 23, 8, 9, 7, 6, 7, 8, 7, 6, 55, 8, 23, 24, 12, 11, 7,
    9, 11, 12, 6, 7, 22, 5, 7, 24, 6, 11, 9, 6, 7, 22, 7, 11, 38, 7, 9, 8, 25, 11, 8, 11, 9, 12, 8, 12, 5, 38, 5, 38, 5,
    11, 7, 5, 6, 21, 6, 10, 53, 8, 7, 24, 10, 27, 44, 253, 253, 253, 252, 252, 252, 13, 12, 45, 12, 45, 12, 61, 12, 45,
    44, 173
};
static const unsigned char CopyLengths[] = { 2, 35, 36, 53, 38, 23 };
static const unsigned char DistanceLengths[] = { 2, 20, 53, 230, 247, 151, 248 };

static const unsigned short CopyBase[16] = { 3, 2, 4, 5, 6, 7, 8, 9, 10, 12, 16, 24, 40, 72, 136, 264 };
static const unsigned char CopyExtra[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8 };

static void
BuildTable(CODE_TABLE *Table, const unsigned char *Packed, unsigned int PackedCount)
{
    unsigned char Lengths[256];
    unsigned short Next[MAX_CODE_BITS + 2];
    unsigned int Count = 0, i, Repeat;

    memset(Table, 0, sizeof(*Table));
    for (i = 0; i < PackedCount; i++)
    {
        for (Repeat = (Packed[i] >> 4) + 1; Repeat; Repeat--)
        {
            Lengths[Count++] = Packed[i] & 15;
            Table->Count[Packed[i] & 15]++;
        }
    }

    Next[1] = 0;
    for (i = 1; i <= MAX_CODE_BITS; i++)
        Next[i + 1] = Next[i] + Table->Count[i];
    for (i = 0; i < Count; i++)
        Table->Symbol[Next[Lengths[i]]++] = i;
}

static unsigned int
ReadBits(BIT_READER *Reader, unsigned int Count)
{
    unsigned int Value;

    while (Reader->Count < Count)
    {
        if (!Reader->Left)
        {
            Reader->Failed = 1;
            return 0;
        }
        Reader->Buffer |= (unsigned int)*Reader->Data++ << Reader->Count;
        Reader->Left--;
        Reader->Count += 8;
    }

    Value = Reader->Buffer & ((1u << Count) - 1);
    Reader->Buffer >>= Count;
    Reader->Count -= Count;
    return Value;
}

static unsigned int
ReadSymbol(BIT_READER *Reader, const CODE_TABLE *Table)
{
    unsigned int Code = 0, First = 0, Index = 0, Bits;

    for (Bits = 1; Bits <= MAX_CODE_BITS; Bits++)
    {
        Code |= ReadBits(Reader, 1) ^ 1;
        if (Reader->Failed)
            return 0;
        if (Code < First + Table->Count[Bits])
            return Table->Symbol[Index + Code - First];
        Index += Table->Count[Bits];
        First = (First + Table->Count[Bits]) << 1;
        Code <<= 1;
    }

    Reader->Failed = 1;
    return 0;
}

int
IsExplode(const unsigned char *Input, unsigned int InputSize, unsigned char *Output, unsigned int OutputSize)
{
    CODE_TABLE Literals, Copies, Distances;
    BIT_READER Reader = { 0 };
    unsigned int Position = 0, Symbol, Length, Distance, LowBits, DistanceBits;
    int CodedLiterals;

    if (InputSize < 2 || Input[0] > 1 || Input[1] < 4 || Input[1] > 6)
        return 0;
    CodedLiterals = Input[0];
    DistanceBits = Input[1];
    Reader.Data = Input + 2;
    Reader.Left = InputSize - 2;

    BuildTable(&Literals, LiteralLengths, sizeof(LiteralLengths));
    BuildTable(&Copies, CopyLengths, sizeof(CopyLengths));
    BuildTable(&Distances, DistanceLengths, sizeof(DistanceLengths));

    for (;;)
    {
        if (!ReadBits(&Reader, 1))
        {
            Symbol = CodedLiterals ? ReadSymbol(&Reader, &Literals) : ReadBits(&Reader, 8);
            if (Reader.Failed || Position == OutputSize)
                return 0;
            Output[Position++] = (unsigned char)Symbol;
            continue;
        }

        Symbol = ReadSymbol(&Reader, &Copies);
        Length = CopyBase[Symbol] + ReadBits(&Reader, CopyExtra[Symbol]);
        if (Reader.Failed)
            return 0;
        if (Length == END_OF_DATA)
            return Position == OutputSize;

        LowBits = Length == 2 ? 2 : DistanceBits;
        Distance = ReadSymbol(&Reader, &Distances) << LowBits;
        Distance += ReadBits(&Reader, LowBits) + 1;
        if (Reader.Failed || Distance > Position || Length > OutputSize - Position)
            return 0;

        /* The source may overlap what is being written */
        for (; Length; Length--, Position++)
            Output[Position] = Output[Position - Distance];
    }
}
