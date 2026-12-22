/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The i386 kernel rebuilds addresses above 2 GB from descriptors and page table entries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VOID void
#define NTAPI
#define FASTCALL
#define CODE_SEG(Name)
#define IN
#define _In_
#define TRUE 1
#define FALSE 0
#define PAGE_SHIFT 12
#define RPL_MASK 3
#define DPRINT1(...) Warnings++

typedef void *PVOID;
typedef uint8_t UCHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef uintptr_t ULONG_PTR;
typedef uint32_t PFN_NUMBER;
typedef unsigned char BOOLEAN;
typedef union { int64_t QuadPart; } PHYSICAL_ADDRESS;
typedef struct _KIPCR *PKIPCR;
typedef struct _KTSS *PKTSS;
typedef struct { ULONG Unused; } KIDTENTRY, *PKIDTENTRY;
typedef struct { USHORT Pad; USHORT Limit; ULONG_PTR Base; } KDESCRIPTOR;
typedef struct { ULONG Unused; } LARGE_IDENTITY_MAP, *PLARGE_IDENTITY_MAP;

#include "i386_boot_address_types.h"
#include "i386_boot_address_gdt.h"

typedef HARDWARE_PTE_X86 *PHARDWARE_PTE;
typedef KGDTENTRY LDT_ENTRY, *PLDT_ENTRY;
typedef uint16_t *PUSHORT;

static KGDTENTRY TestGdt[8];
static KIDTENTRY TestIdt[1];
static PVOID TranslatedAddress;
static struct { PKTSS TSS; } TestPcr;
static ULONG_PTR MmHighestUserAddress = 0x7FFEFFFF;
static int Warnings;
static int Failures;

#define KeGetPcr() (&TestPcr)

static USHORT Ke386GetTr(void) { return 5 << 3; }
static USHORT Ke386GetFs(void) { return (6 << 3) | RPL_MASK; }

static void Ke386GetGlobalDescriptorTable(void *Limit)
{
    ULONG_PTR Base = (ULONG_PTR)TestGdt;

    memcpy((char *)Limit - offsetof(KDESCRIPTOR, Limit) + offsetof(KDESCRIPTOR, Base), &Base, sizeof(Base));
}

static void __sidt(void *Limit)
{
    ULONG_PTR Base = (ULONG_PTR)TestIdt;

    memcpy((char *)Limit - offsetof(KDESCRIPTOR, Limit) + offsetof(KDESCRIPTOR, Base), &Base, sizeof(Base));
}

static PVOID Ki386AllocateContiguousMemory(PLARGE_IDENTITY_MAP Map, ULONG Pages, BOOLEAN InLower4Gb)
{
    (void)Map; (void)Pages; (void)InLower4Gb;
    return NULL;
}

static PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical = { 0x00345000 };

    TranslatedAddress = Address;
    return Physical;
}

#include "i386_boot_address_kiinit.h"
#include "i386_boot_address_patpge.h"
#include "i386_boot_address_ldt.h"

static void SetNmiTss(PKGDTENTRY TssGdt)
{
    PKTSS NmiTss;

#include "i386_boot_address_nmi.h"
}

static void SetDoubleFaultTss(PKGDTENTRY TssGdt)
{
    PKTSS DfTss;

#include "i386_boot_address_double_fault.h"
}

static ULONG GetLdtBase(PUSHORT LdtDescriptor, ULONG *Limit)
{
    ULONG LdtBase, LdtLimit;

#include "i386_boot_address_ldt_base.h"
    *Limit = LdtLimit;
    return LdtBase;
}

static void Check(const char *What, ULONG Expected, ULONG_PTR Actual)
{
    if (Actual != Expected)
    {
        printf("%s: expected 0x%lx, got 0x%lx\n", What, (unsigned long)Expected, (unsigned long)Actual);
        Failures++;
    }
}

static void SetBase(KGDTENTRY *Entry, ULONG Base)
{
    Entry->BaseLow = (USHORT)Base;
    Entry->HighWord.Bytes.BaseMid = (UCHAR)(Base >> 16);
    Entry->HighWord.Bytes.BaseHi = (UCHAR)(Base >> 24);
}

int main(int argc, char **argv)
{
    static const ULONG Bases[] = { 0x00012345, 0x7FFFF120, 0x80000000, 0xBF8FD000, 0xFFDFF000 };
    unsigned int i;

    if (argc != 2)
        return 2;

    for (i = 0; i < sizeof(Bases) / sizeof(Bases[0]); i++)
    {
        ULONG Page = Bases[i] & ~0xFFFu;

        if (!strcmp(argv[1], "descriptor"))
        {
            PKGDTENTRY Gdt;
            PKIDTENTRY Idt;
            PKIPCR Pcr;
            PKTSS Tss;

            SetBase(&TestGdt[6], Bases[i]);
            SetBase(&TestGdt[5], ~Bases[i]);
            KiGetMachineBootPointers(&Gdt, &Idt, &Pcr, &Tss);
            Check("PCR", Bases[i], (ULONG_PTR)Pcr);
            Check("TSS", ~Bases[i], (ULONG_PTR)Tss);
        }
        else if (!strcmp(argv[1], "page_table"))
        {
            HARDWARE_PTE_X86 Pde = { .Valid = 1, .PageFrameNumber = Page >> PAGE_SHIFT };
            PHARDWARE_PTE PageTable = NULL;

            Check("valid", TRUE, Ki386IdentityMapMakeValid(NULL, &Pde, &PageTable));
            Check("page table", Page, (ULONG_PTR)PageTable);
        }
        else if (!strcmp(argv[1], "convert"))
        {
            HARDWARE_PTE_X86 Pte = { .Valid = 1, .Write = 1, .PageFrameNumber = Page >> PAGE_SHIFT };

            Ki386ConvertPte(&Pte);
            Check("translated address", Page, (ULONG_PTR)TranslatedAddress);
            Check("frame", 0x345, Pte.PageFrameNumber);
            Check("flags", 3, Pte.Valid | Pte.Write << 1);
        }
        else if (!strcmp(argv[1], "nmi") || !strcmp(argv[1], "double_fault"))
        {
            SetBase(&TestGdt[1], Bases[i]);
            TestPcr.TSS = NULL;
            if (!strcmp(argv[1], "nmi"))
                SetNmiTss(&TestGdt[1]);
            else
                SetDoubleFaultTss(&TestGdt[1]);
            Check("TSS", Bases[i], (ULONG_PTR)TestPcr.TSS);
        }
        else if (!strcmp(argv[1], "ldt_entry"))
        {
            LDT_ENTRY Entry = { .LimitLow = 0xFFF };

            SetBase(&Entry, Bases[i]);
            Entry.HighWord.Bits.Type = 0x12;
            Entry.HighWord.Bits.Dpl = 3;
            Entry.HighWord.Bits.Pres = 1;
            Warnings = 0;
            Check("valid", TRUE, PspIsDescriptorValid(&Entry));
            Check("above the user addresses", Bases[i] + 0xFFF > MmHighestUserAddress, Warnings);
        }
        else if (!strcmp(argv[1], "ldt_base"))
        {
            KGDTENTRY Entry = { .LimitLow = 0x1FFF };
            USHORT Words[4];
            ULONG Limit;

            SetBase(&Entry, Bases[i]);
            Entry.HighWord.Bits.LimitHi = 5;
            memcpy(Words, &Entry, sizeof(Words));
            Check("LDT base", Bases[i], GetLdtBase(Words, &Limit));
            Check("LDT limit", 0x51FFF, Limit);
        }
        else
        {
            return 2;
        }
    }

    return Failures != 0;
}
