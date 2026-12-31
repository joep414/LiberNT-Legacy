/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A process descriptor table grows without losing entries, and frees the old one only after the hand-over
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#define VOID void
#define NTAPI
#define _In_
#define _Out_
#define TRUE 1
#define FALSE 0
#define PAGE_SIZE 0x1000
#define PAGED_CODE() ((void)0)
#define ASSERT(Condition) do { if (!(Condition)) { printf("%s: assertion %s\n", Name, #Condition); Failures++; } } while (0)
#define DPRINT1(...) ((void)0)
#define DPRINT(...) ((void)0)
#define UNREFERENCED_PARAMETER(P) ((void)(P))
#define ROUND_TO_PAGES(Size) (((Size) + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1))
#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_QUOTA_EXCEEDED ((NTSTATUS)0xC0000044)
#define STATUS_INVALID_LDT_DESCRIPTOR ((NTSTATUS)0xC000011A)
#define KGDT_LDT 0x48
#define TAG_LDT 0
#define NonPagedPool 0
#define RtlCopyMemory memcpy
#define KeMemoryBarrier() __asm__ __volatile__("" : : : "memory")

typedef void *PVOID;
typedef uint8_t UCHAR, BOOLEAN, KIRQL;
typedef uint16_t USHORT, *PUSHORT;
typedef uint32_t ULONG, *PULONG;
typedef uintptr_t ULONG_PTR;
typedef size_t SIZE_T;
typedef int32_t NTSTATUS;
typedef int EX_PUSH_LOCK;

#define max(A, B) ((A) > (B) ? (A) : (B))

#include "i386_ldt_switch_gdt.h"

typedef KGDTENTRY LDT_ENTRY, *PLDT_ENTRY;
typedef struct _KPROCESS { KGDTENTRY LdtDescriptor; } KPROCESS, *PKPROCESS;
typedef struct _EPROCESS { KPROCESS Pcb; } EPROCESS, *PEPROCESS;
typedef struct { struct { PKPROCESS Process; } ApcState; } KTHREAD, *PKTHREAD;
typedef ULONG_PTR (*PKIPI_BROADCAST_WORKER)(ULONG_PTR);

static const char *Name = "";
static int Failures;
static ULONG_PTR MmHighestUserAddress = 0x7FFEFFFF;
static EPROCESS TestProcess;
static KTHREAD Thread = { { &TestProcess.Pcb } };
static KGDTENTRY LoadedLdt;
static long Charged;
static int FailCharge, FailAllocation, FreedBeforeHandOver, Locked;

#define PsGetCurrentProcess() (&TestProcess)
#define KeGetCurrentThread() (&Thread)
#define KeEnterCriticalRegion() ((void)0)
#define KeLeaveCriticalRegion() ((void)0)
#define ExAcquirePushLockExclusive(Lock) ((void)(Lock), (void)Locked++)
#define ExReleasePushLockExclusive(Lock) ((void)(Lock), (void)Locked--)

static PVOID Allocate(SIZE_T Size, int Fill)
{
    PVOID Block;

    if (FailAllocation) return NULL;
    Block = mmap(NULL, Size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (Block == MAP_FAILED) return NULL;
    memset(Block, Fill, Size);
    return Block;
}

static ULONG BaseOf(const KGDTENTRY *Entry)
{
    return Entry->BaseLow | (Entry->HighWord.Bytes.BaseMid << 16) | ((ULONG)Entry->HighWord.Bytes.BaseHi << 24);
}

static VOID ExFreePool(PVOID Block)
{
    if (BaseOf(&LoadedLdt) == (ULONG)(ULONG_PTR)Block) FreedBeforeHandOver++;
}

#define ExAllocatePool(Type, Size) Allocate(Size, 0xA5)
#define ExAllocatePoolZero(Type, Size, Tag) Allocate(Size, 0)
#define ExFreePoolWithTag(Block, Tag) ExFreePool(Block)

static NTSTATUS PsChargeProcessNonPagedPoolQuota(PEPROCESS Target, SIZE_T Amount)
{
    (void)Target;
    if (FailCharge) return STATUS_QUOTA_EXCEEDED;
    Charged += Amount;
    return STATUS_SUCCESS;
}

static VOID PsReturnProcessNonPagedPoolQuota(PEPROCESS Target, SIZE_T Amount) { (void)Target; Charged -= Amount; }
static ULONG_PTR KeIpiGenericCall(PKIPI_BROADCAST_WORKER Worker, ULONG_PTR Argument) { return Worker(Argument); }
static VOID KiLoadProcessLdt(PKPROCESS Target) { LoadedLdt = Target->LdtDescriptor; }

static EX_PUSH_LOCK KiLdtLock;
#include "i386_boot_address_ldt.h"
#include "i386_ldt_growth_code.h"

static LDT_ENTRY Entry(ULONG Base)
{
    LDT_ENTRY Result = { .LimitLow = 0xFFF, .BaseLow = (USHORT)Base };

    Result.HighWord.Bytes.BaseMid = (UCHAR)(Base >> 16);
    Result.HighWord.Bytes.Flags1 = 0xF2;
    Result.HighWord.Bytes.Flags2 = 0x40;
    return Result;
}

static NTSTATUS Set(ULONG Selector, ULONG Base)
{
    LDT_ENTRY None;

    memset(&None, 0, sizeof(None));
    return NtSetLdtEntries(Selector, Entry(Base), 0, None);
}

static int Holds(ULONG Selector, ULONG Base)
{
    LDT_ENTRY Expected = Entry(Base);
    ULONG_PTR Table = BaseOf(&TestProcess.Pcb.LdtDescriptor);

    if (!Table || TestProcess.Pcb.LdtDescriptor.LimitLow < (Selector | 7)) return 0;
    return !memcmp((PVOID)(Table + (Selector & ~7)), &Expected, sizeof(Expected));
}

#define CHECK(Condition) do { if (!(Condition)) { printf("%s: %s\n", Name, #Condition); Failures++; } } while (0)

int main(void)
{
    KGDTENTRY Before;

    Name = "first entry";
    CHECK(Set(0x0F, 0x10000) == STATUS_SUCCESS);
    CHECK(Holds(0x0F, 0x10000));
    CHECK(Charged == 0x1000);

    Name = "growth";
    CHECK(Set(0x2FFF, 0x20000) == STATUS_SUCCESS);
    CHECK(Holds(0x0F, 0x10000) && Holds(0x2FFF, 0x20000));
    CHECK(Charged == 0x3000);
    CHECK(!FreedBeforeHandOver);
    CHECK(!memcmp(&LoadedLdt, &TestProcess.Pcb.LdtDescriptor, sizeof(LoadedLdt)));

    Name = "refused charge";
    Before = TestProcess.Pcb.LdtDescriptor;
    FailCharge = 1;
    CHECK(Set(0xFFFF, 0x30000) == STATUS_QUOTA_EXCEEDED);
    FailCharge = 0;
    CHECK(!memcmp(&Before, &TestProcess.Pcb.LdtDescriptor, sizeof(Before)));
    CHECK(Holds(0x0F, 0x10000) && Holds(0x2FFF, 0x20000));
    CHECK(Charged == 0x3000);

    Name = "refused allocation";
    Before = TestProcess.Pcb.LdtDescriptor;
    FailAllocation = 1;
    CHECK(Set(0xFFFF, 0x30000) == STATUS_INSUFFICIENT_RESOURCES);
    FailAllocation = 0;
    CHECK(!memcmp(&Before, &TestProcess.Pcb.LdtDescriptor, sizeof(Before)));
    CHECK(Charged == 0x3000);

    Name = "largest selector";
    CHECK(Set(0xFFFF, 0x30000) == STATUS_SUCCESS);
    CHECK(Holds(0xFFFF, 0x30000) && Holds(0x0F, 0x10000));
    CHECK(TestProcess.Pcb.LdtDescriptor.LimitLow == 0xFFFF);
    CHECK(Charged == 0x10000);
    CHECK(!Locked);
    return Failures != 0;
}
