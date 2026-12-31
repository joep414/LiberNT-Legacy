/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The archive reader of the setup launcher finds and unpacks files, and refuses damaged archives
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "isetup.h"

static int Failures;
#define CHECK(Condition) do { if (!(Condition)) { printf("line %d: %s\n", __LINE__, #Condition); Failures++; } } while (0)

/* The example of the format's description: "AIAIAIAIAIAIA" */
static const unsigned char Packed[] = { 0x00, 0x04, 0x82, 0x24, 0x25, 0x8F, 0x80, 0x7F };
static const char Text[] = "AIAIAIAIAIAIA";
#define TEXT_LENGTH 13

static unsigned char Archive[512];

static void PutLong(unsigned char *At, unsigned int Value)
{
    int i;

    for (i = 0; i < 4; i++)
        At[i] = (unsigned char)(Value >> (8 * i));
}

static unsigned int PutEntry(unsigned int At, unsigned int Offset, const char *Role, const char *Name)
{
    const char *Names[2] = { Role, Name };
    int i;

    PutLong(Archive + At, Offset);
    PutLong(Archive + At + 4, sizeof(Packed));
    PutLong(Archive + At + 8, TEXT_LENGTH);
    At += 20;
    for (i = 0; i < 2; i++)
    {
        Archive[At] = (unsigned char)strlen(Names[i]);
        Archive[At + 1] = 0;
        memcpy(Archive + At + 2, Names[i], strlen(Names[i]));
        At += 2 + strlen(Names[i]);
    }
    return At;
}

static unsigned int Build(const char *SecondName)
{
    unsigned int At;

    memset(Archive, 0, sizeof(Archive));
    PutLong(Archive, 0xD879AB2A);
    PutLong(Archive + 0x4E, 2);
    At = PutEntry(0x52, 300, "INSTALL.EXE", "_INS0000._MP");
    PutEntry(At, 300 + sizeof(Packed), "zdata.dll", SecondName);
    memcpy(Archive + 300, Packed, sizeof(Packed));
    memcpy(Archive + 300 + sizeof(Packed), Packed, sizeof(Packed));
    return 300 + 2 * sizeof(Packed);
}

/* Reads through a heap block of the exact size, so that ASan sees a read past the end */
static int Get(unsigned int Size, unsigned int Index, IS_ARCHIVE_FILE *File)
{
    unsigned char *Copy = malloc(Size ? Size : 1);
    int Result;

    memcpy(Copy, Archive, Size);
    Result = IsArchiveGetFile(Copy, Size, Index, File);
    if (Result)
        File->Data = Archive + (File->Data - Copy);
    free(Copy);
    return Result;
}

static int Explode(const unsigned char *Data, unsigned int Size, unsigned int OutputSize, char *Output)
{
    unsigned char *In = malloc(Size ? Size : 1), *Out = malloc(OutputSize ? OutputSize : 1);
    int Result;

    memcpy(In, Data, Size);
    Result = IsExplode(In, Size, Out, OutputSize);
    if (Result && Output)
        memcpy(Output, Out, OutputSize);
    free(In);
    free(Out);
    return Result;
}

int main(void)
{
    IS_ARCHIVE_FILE File;
    unsigned char Damaged[sizeof(Packed)];
    char Output[TEXT_LENGTH];
    unsigned int Size, i, Bit;

    Size = Build("ZData.dll");
    CHECK(Get(Size, 0, &File) && !strcmp(File.Role, "INSTALL.EXE") && !strcmp(File.Name, "_INS0000._MP"));
    CHECK(File.Data == Archive + 300 && File.PackedSize == sizeof(Packed) && File.Size == TEXT_LENGTH);
    CHECK(Explode(File.Data, File.PackedSize, File.Size, Output) && !memcmp(Output, Text, TEXT_LENGTH));
    CHECK(Get(Size, 1, &File) && !strcmp(File.Name, "ZData.dll") && File.Data == Archive + 308);
    CHECK(!Get(Size, 2, &File));

    /* Every shorter archive lacks part of the second file */
    for (i = 0; i < Size; i++)
        CHECK(!Get(i, 1, &File));

    /* No name leads out of the folder */
    Size = Build("..\\evil.dll");
    CHECK(Get(Size, 0, &File) && !Get(Size, 1, &File));
    Size = Build("C:evil.dll");
    CHECK(!Get(Size, 1, &File));
    Size = Build("..");
    CHECK(!Get(Size, 1, &File));

    Size = Build("ZData.dll");
    PutLong(Archive + 0x52, 0xFFFFFFF0);
    CHECK(!Get(Size, 0, &File));
    Archive[0] ^= 1;
    CHECK(!Get(Size, 1, &File));

    /* The length has to match, and damaged data never leaves the buffers */
    CHECK(!Explode(Packed, sizeof(Packed), TEXT_LENGTH - 1, NULL));
    CHECK(!Explode(Packed, sizeof(Packed), TEXT_LENGTH + 1, NULL));
    for (i = 0; i < sizeof(Packed); i++)
        CHECK(!Explode(Packed, i, TEXT_LENGTH, NULL));
    for (Bit = 0; Bit < 8 * sizeof(Packed); Bit++)
    {
        memcpy(Damaged, Packed, sizeof(Packed));
        Damaged[Bit / 8] ^= 1 << (Bit % 8);
        Explode(Damaged, sizeof(Damaged), TEXT_LENGTH, NULL);
    }

    printf("%s\n", Failures ? "FAILED" : "ok");
    return Failures != 0;
}
