/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The boot loader disables legacy services that start at boot and leaves those started on demand alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define VOID void
#define TRUE 1
#define FALSE 0
#define HCELL_NIL ((HCELL_INDEX)-1)
#define REG_DWORD 4
#define SERVICE_BOOT_START 0
#define SERVICE_SYSTEM_START 1
#define SERVICE_AUTO_START 2
#define SERVICE_DEMAND_START 3
#define SERVICE_DISABLED 4
#define CM_KEY_VALUE_SPECIAL_SIZE 0x80000000u
#define RTL_CONSTANT_STRING(s) { 0, 0, s }
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
typedef unsigned char BOOLEAN;
typedef unsigned int ULONG, *PULONG, HCELL_INDEX;
typedef const wchar_t *PCWSTR;
typedef struct { unsigned short Length, MaximumLength; PCWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { int Unused; } HHIVE, *PHHIVE;
typedef struct { int Unused; } CM_KEY_NODE, *PCM_KEY_NODE;
typedef struct { ULONG Type, DataLength, Data; } CM_KEY_VALUE, *PCM_KEY_VALUE;

#define SERVICES_CELL 1000
#define VALUE_CELL    100

typedef struct { PCWSTR Name; ULONG Start, Expected; } SERVICE;
static const SERVICE Services[] = {
    { L"VgaSave", SERVICE_DEMAND_START, SERVICE_DEMAND_START },
    { L"Vga", SERVICE_SYSTEM_START, SERVICE_DISABLED },
    { L"Floppy", SERVICE_AUTO_START, SERVICE_DISABLED },
    { L"Sacdrv", SERVICE_BOOT_START, SERVICE_DISABLED },
    { L"BusLogic", SERVICE_DISABLED, SERVICE_DISABLED },
    { L"disk", SERVICE_BOOT_START, SERVICE_BOOT_START },
};
static CM_KEY_NODE Nodes[RTL_NUMBER_OF(Services)];
static CM_KEY_VALUE Values[RTL_NUMBER_OF(Services)];
static HHIVE Hive;
static PHHIVE OslSystemHive = &Hive;
static HCELL_INDEX OslControlSet = 1;
static int HeldCells;

static HCELL_INDEX BlRegSubKey(PHHIVE SystemHive, HCELL_INDEX Key, PCWSTR Name)
{
    ULONG i;

    (void)SystemHive;
    if (Key == OslControlSet)
        return wcscmp(Name, L"Services") ? HCELL_NIL : SERVICES_CELL;
    for (i = 0; i < RTL_NUMBER_OF(Services); i++)
    {
        if (!wcscmp(Services[i].Name, Name))
            return i;
    }
    return HCELL_NIL;
}

static void *HvGetCell(PHHIVE SystemHive, HCELL_INDEX Cell)
{
    (void)SystemHive;
    HeldCells++;
    return Cell >= VALUE_CELL ? (void *)&Values[Cell - VALUE_CELL] : (void *)&Nodes[Cell];
}

static void HvReleaseCell(PHHIVE SystemHive, HCELL_INDEX Cell)
{
    (void)SystemHive;
    (void)Cell;
    HeldCells--;
}

static HCELL_INDEX CmpFindValueByName(PHHIVE SystemHive, PCM_KEY_NODE Node, PUNICODE_STRING Name)
{
    (void)SystemHive;
    return wcscmp(Name->Buffer, L"Start") ? HCELL_NIL : VALUE_CELL + (HCELL_INDEX)(Node - Nodes);
}

static BOOLEAN CmpIsKeyValueSmall(PULONG Length, ULONG DataLength)
{
    *Length = DataLength & ~CM_KEY_VALUE_SPECIAL_SIZE;
    return (DataLength & CM_KEY_VALUE_SPECIAL_SIZE) != 0;
}

#include "legacy_boot_services.h"

int main(void)
{
    int Failures = 0;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Services); i++)
    {
        Values[i].Type = REG_DWORD;
        Values[i].DataLength = CM_KEY_VALUE_SPECIAL_SIZE | sizeof(ULONG);
        Values[i].Data = Services[i].Start;
    }

    OslDisableLegacyBootServices();

    for (i = 0; i < RTL_NUMBER_OF(Services); i++)
    {
        if (Values[i].Data != Services[i].Expected)
        {
            printf("FAIL: %ls with start type %u became %u, not %u\n",
                   Services[i].Name, Services[i].Start, Values[i].Data, Services[i].Expected);
            Failures++;
        }
    }
    if (HeldCells)
    {
        printf("FAIL: %d cells stay referenced\n", HeldCells);
        Failures++;
    }
    return Failures != 0;
}
