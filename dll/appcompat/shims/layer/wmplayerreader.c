/*
 * PROJECT:     LiberNT 'Layers' Shim library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Shim for playing files from removable media in old media players
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <shimlib.h>
#include "ntndk.h"

#define SHIM_NS         WMPlayerRemovableMedia
#include <setup_shim.inl>

/*
 * Before it opens a file, the player asks WMIsContentProtected whether the file is protected, and uses a
 * plain reader when it is not. It only asks for files on fixed disks: on all other drives it takes every
 * file for a protected one, and wants a secure channel to a media component with a trusted signature.
 *
 * This makes it ask for files on all drives. Protected files take the same way as before.
 *
 *      cmp eax, DRIVE_FIXED            cmp eax, 7Fh
 *      sete byte ptr [ebp+0Bh]   -->   setbe byte ptr [ebp+0Bh]
 *      cmp byte ptr [ebp+0Bh], 0       cmp byte ptr [ebp+0Bh], 0
 *
 * The player uses 80h for floppy disks, those stay as they are.
 */

static const struct
{
    ULONG CheckSum;
    ULONG Offset;
} KnownVersions[] =
{
    { 0x54E91A, 0x186508 },     /* 10.0.0.3646 */
    { 0xA638C4, 0x077FCD },     /* 11.0.5721.5262 */
    { 0xA2AB8F, 0x361AD7 },     /* 11.0.6002.18005 */
};

static const UCHAR Match[] = { 0x83, 0xF8, 0x03, 0x0F, 0x94, 0x45, 0x0B, 0x80, 0x7D, 0x0B, 0x00 };
static const UCHAR Replacement[] = { 0x83, 0xF8, 0x7F, 0x0F, 0x96, 0x45, 0x0B };

static VOID FixupPlayer(PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PIMAGE_NT_HEADERS NtHeader = RtlImageNtHeader(LdrEntry->DllBase);
    PVOID Address, BaseAddress;
    SIZE_T RegionSize;
    ULONG OldProtection, n;
    NTSTATUS Status;

    if (!NtHeader || NtHeader->FileHeader.Machine != IMAGE_FILE_MACHINE_I386)
        return;

    for (n = 0; n < _countof(KnownVersions); n++)
    {
        if (NtHeader->OptionalHeader.CheckSum == KnownVersions[n].CheckSum)
            break;
    }
    if (n == _countof(KnownVersions) ||
        KnownVersions[n].Offset + sizeof(Match) > NtHeader->OptionalHeader.SizeOfImage)
    {
        return;
    }

    Address = (PUCHAR)LdrEntry->DllBase + KnownVersions[n].Offset;
    if (memcmp(Address, Match, sizeof(Match)))
        return;

    BaseAddress = Address;
    RegionSize = sizeof(Replacement);
    Status = NtProtectVirtualMemory(NtCurrentProcess(), &BaseAddress, &RegionSize, PAGE_EXECUTE_READWRITE, &OldProtection);
    if (!NT_SUCCESS(Status))
    {
        SHIM_WARN("Cannot change %wZ, status 0x%lx\n", &LdrEntry->BaseDllName, Status);
        return;
    }
    memcpy(Address, Replacement, sizeof(Replacement));
    NtProtectVirtualMemory(NtCurrentProcess(), &BaseAddress, &RegionSize, OldProtection, &OldProtection);
    NtFlushInstructionCache(NtCurrentProcess(), Address, sizeof(Replacement));
    SHIM_MSG("%wZ checks files on all drives\n", &LdrEntry->BaseDllName);
}

#define SHIM_NUM_HOOKS  0
#define SHIM_NOTIFY_FN SHIM_OBJ_NAME(Notify)

BOOL WINAPI SHIM_OBJ_NAME(Notify)(DWORD fdwReason, PVOID ptr)
{
    if (fdwReason == SHIM_REASON_DLL_LOAD)
    {
        static const UNICODE_STRING PlayerName = RTL_CONSTANT_STRING(L"wmp.dll");
        PLDR_DATA_TABLE_ENTRY LdrEntry = ptr;

        if (RtlEqualUnicodeString(&PlayerName, &LdrEntry->BaseDllName, TRUE))
            FixupPlayer(LdrEntry);
    }
    return TRUE;
}

#include <implement_shim.inl>
