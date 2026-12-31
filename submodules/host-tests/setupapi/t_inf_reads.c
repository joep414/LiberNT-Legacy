/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installing many devices reads each unchanged INF once, and a changed one again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>

int _wtoi(const wchar_t *String)
{
    return (int)wcstol(String, NULL, 10);
}

#define ClassGUID ParserClassGUID
#define Version ParserVersion
#include "dll/win32/setupapi/parser.c"
#undef ClassGUID
#undef Version
#include "dll/win32/setupapi/driver.c"

const GUID GUID_DEVCLASS_EXTENSION = { 0xe2f84ce7, 0x8efa, 0x411c, { 0xaa, 0x69, 0x97, 0x45, 0x4c, 0xa4, 0xcb, 0x57 } };

#define SECOND 10000000ULL
#define DAY (86400 * SECOND)
#define INF_DIRECTORY L"C:\\Windows\\inf"
#define BASE_INFS 30
#define DEVICES 12
#define MAX_FILES 40

#define EXTENSION_ID "{6d3f0c1e-4a52-4f3b-9c1d-2b8e7a5f9e01}"
#define SIGNATURE "[Version]\r\nSignature=\"$WINDOWS NT$\"\r\n"
#define BASE_INF SIGNATURE "ClassGuid={4d36e97d-e325-11ce-bfc1-08002be10318}\r\nProvider=Lnt\r\nDriverVer=11/15/2026,1.0.0.0\r\n"
#define EXTENSION_INF(version, section, id) \
    SIGNATURE "ClassGuid={e2f84ce7-8efa-411c-aa69-97454ca4cb57}\r\nExtensionId=" EXTENSION_ID "\r\nProvider=Lnt\r\n" \
    "DriverVer=11/15/2026," version "\r\n[Manufacturer]\r\nLnt=Models\r\n[Models]\r\nDevice=" section "," id "\r\n"

struct TestFile
{
    BOOL Present;
    WCHAR Path[64];
    const char *Text;
    ULONGLONG Created, Written;
    ULONG Reads;
};

struct TestFind
{
    WCHAR Directory[64];
    ULONG Next;
};

static struct TestFile Files[MAX_FILES];
static ULONGLONG Now = 1000 * DAY;
static DWORD LastError;
static ULONG FailAllocations;

static unsigned Checks, Failures;

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: check failed: %s\n", __FILE__, __LINE__, #e); } } while (0)

const char *wine_dbgstr_wn(const WCHAR *String, int Length) { return ""; }
unsigned char __wine_dbg_get_channel_flags(struct __wine_debug_channel *Channel) { return 0; }
int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...) { return 0; }

static struct TestFile *FindTestFile(PCWSTR Path)
{
    for (ULONG i = 0; i < MAX_FILES; i++)
    {
        if (Files[i].Present && !_wcsicmp(Files[i].Path, Path))
            return &Files[i];
    }
    return NULL;
}

static struct TestFile *WriteFileAt(PCWSTR Name, const char *Text, ULONGLONG Created, ULONGLONG Written)
{
    WCHAR Path[64] = INF_DIRECTORY L"\\";
    struct TestFile *File;

    wcscat(Path, Name);
    File = FindTestFile(Path);
    for (ULONG i = 0; !File && i < MAX_FILES; i++)
    {
        if (!Files[i].Present)
            File = &Files[i];
    }
    if (!File)
    {
        printf("the test has too many files\n");
        exit(1);
    }
    File->Present = TRUE;
    wcscpy(File->Path, Path);
    File->Text = Text;
    File->Created = Created;
    File->Written = Written;
    return File;
}

static FILETIME ToFileTime(ULONGLONG Time)
{
    FILETIME FileTime = { (DWORD)Time, (DWORD)(Time >> 32) };
    return FileTime;
}

DWORD WINAPI GetLastError(VOID) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }
HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }

/* New memory holds what was there before, and the bytes after a block belong to someone else */
#define GUARD_SIZE 2048
#define BLOCK_HEADER 16

static PVOID AllocateBlock(SIZE_T Size)
{
    PUCHAR Block = malloc(BLOCK_HEADER + Size + GUARD_SIZE);

    if (!Block)
        exit(1);
    *(SIZE_T *)Block = Size;
    memset(Block + BLOCK_HEADER, 0xCC, Size);
    memset(Block + BLOCK_HEADER + Size, 0xAB, GUARD_SIZE);
    return Block + BLOCK_HEADER;
}

static VOID FreeBlock(PVOID Memory)
{
    PUCHAR Block = (PUCHAR)Memory - BLOCK_HEADER;
    ULONG Changed = 0;

    if (!Memory)
        return;
    for (ULONG i = 0; i < GUARD_SIZE; i++)
        Changed += Block[BLOCK_HEADER + *(SIZE_T *)Block + i] != 0xAB;
    CHECK(Changed == 0);
    free(Block);
}

static PVOID ResizeBlock(DWORD Flags, PVOID Memory, SIZE_T Size)
{
    PUCHAR Block = (PUCHAR)Memory - BLOCK_HEADER;
    SIZE_T OldSize = Memory ? *(SIZE_T *)Block : 0;
    PVOID New;

    if (Flags & HEAP_REALLOC_IN_PLACE_ONLY)
    {
        if (Size > OldSize)
            return NULL;
        *(SIZE_T *)Block = Size;
        memset((PUCHAR)Memory + Size, 0xAB, GUARD_SIZE);
        return Memory;
    }
    New = AllocateBlock(Size);
    if (Memory)
        memcpy(New, Memory, min(Size, OldSize));
    if ((Flags & HEAP_ZERO_MEMORY) && Size > OldSize)
        memset((PUCHAR)New + OldSize, 0, Size - OldSize);
    FreeBlock(Memory);
    return New;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    PVOID Memory = FailAllocations ? NULL : AllocateBlock(Size);

    if (Memory && (Flags & HEAP_ZERO_MEMORY))
        memset(Memory, 0, Size);
    return Memory;
}
LPVOID WINAPI HeapReAlloc(HANDLE Heap, DWORD Flags, LPVOID Memory, SIZE_T Size) { return ResizeBlock(Flags, Memory, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory) { FreeBlock(Memory); return TRUE; }
LPVOID WINAPI MyMalloc(DWORD Size) { return AllocateBlock(Size); }
VOID WINAPI MyFree(LPVOID Memory) { FreeBlock(Memory); }
LPVOID WINAPI MyRealloc(LPVOID Memory, DWORD Size) { return ResizeBlock(0, Memory, Size); }

static LONG LockDepth;
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { CHECK(LockDepth == 0); LockDepth++; }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { CHECK(LockDepth == 1); LockDepth--; }

VOID WINAPI GetSystemTimeAsFileTime(LPFILETIME Time) { *Time = ToFileTime(Now); }

LONG WINAPI CompareFileTime(CONST FILETIME *Left, CONST FILETIME *Right)
{
    ULONGLONG A = ((ULONGLONG)Left->dwHighDateTime << 32) | Left->dwLowDateTime;
    ULONGLONG B = ((ULONGLONG)Right->dwHighDateTime << 32) | Right->dwLowDateTime;
    return A < B ? -1 : A > B;
}

BOOL WINAPI SystemTimeToFileTime(CONST SYSTEMTIME *SystemTime, LPFILETIME FileTime)
{
    *FileTime = ToFileTime((SystemTime->wYear * 372ULL + SystemTime->wMonth * 31 + SystemTime->wDay) * DAY);
    return TRUE;
}

UINT WINAPI GetWindowsDirectoryW(LPWSTR Buffer, UINT Size)
{
    if (Size <= wcslen(L"C:\\Windows"))
        return wcslen(L"C:\\Windows") + 1;
    wcscpy(Buffer, L"C:\\Windows");
    return wcslen(Buffer);
}

UINT WINAPI GetSystemWindowsDirectoryW(LPWSTR Buffer, UINT Size) { return GetWindowsDirectoryW(Buffer, Size); }

DWORD WINAPI GetFullPathNameW(LPCWSTR Name, DWORD Size, LPWSTR Buffer, LPWSTR *FilePart)
{
    if (Size <= wcslen(Name))
        return wcslen(Name) + 1;
    wcscpy(Buffer, Name);
    return wcslen(Name);
}

DWORD WINAPI GetFileAttributesW(LPCWSTR Path)
{
    return FindTestFile(Path) ? FILE_ATTRIBUTE_NORMAL : FILE_ATTRIBUTE_DIRECTORY;
}

BOOL WINAPI GetFileAttributesExW(LPCWSTR Path, GET_FILEEX_INFO_LEVELS Level, LPVOID Information)
{
    WIN32_FILE_ATTRIBUTE_DATA *Data = Information;
    struct TestFile *File = FindTestFile(Path);

    if (!File)
        return FALSE;
    memset(Data, 0, sizeof(*Data));
    Data->ftCreationTime = ToFileTime(File->Created);
    Data->ftLastWriteTime = ToFileTime(File->Written);
    Data->nFileSizeLow = strlen(File->Text);
    return TRUE;
}

BOOL WINAPI FindNextFileW(HANDLE Handle, LPWIN32_FIND_DATAW Data)
{
    struct TestFind *Find = Handle;
    SIZE_T Length = wcslen(Find->Directory);

    while (Find->Next < MAX_FILES)
    {
        struct TestFile *File = &Files[Find->Next++];

        if (!File->Present || _wcsnicmp(File->Path, Find->Directory, Length) || wcschr(File->Path + Length, '\\'))
            continue;
        memset(Data, 0, sizeof(*Data));
        Data->ftCreationTime = ToFileTime(File->Created);
        Data->ftLastWriteTime = ToFileTime(File->Written);
        Data->nFileSizeLow = strlen(File->Text);
        wcscpy(Data->cFileName, File->Path + Length);
        return TRUE;
    }
    SetLastError(ERROR_NO_MORE_FILES);
    return FALSE;
}

BOOL WINAPI FindClose(HANDLE Handle) { free(Handle); return TRUE; }

HANDLE WINAPI FindFirstFileW(LPCWSTR Pattern, LPWIN32_FIND_DATAW Data)
{
    struct TestFind *Find = calloc(1, sizeof(*Find));

    if (Pattern[1] != ':')
        wcscpy(Find->Directory, L"C:\\Windows\\");
    wcscat(Find->Directory, Pattern);
    wcsrchr(Find->Directory, '\\')[1] = UNICODE_NULL;
    if (FindNextFileW(Find, Data))
        return Find;
    free(Find);
    return INVALID_HANDLE_VALUE;
}

DWORD WINAPI GetPrivateProfileStringW(LPCWSTR Section, LPCWSTR Key, LPCWSTR Default, LPWSTR Buffer, DWORD Size,
                                      LPCWSTR Path)
{
    WCHAR FullPath[64] = L"";
    struct TestFile *File;
    const char *Value;
    DWORD Length = 0;

    CHECK(LockDepth == 0);
    CHECK(!_wcsicmp(Section, L"Version") && !_wcsicmp(Key, L"Signature"));
    if (Path[1] != ':')
        wcscpy(FullPath, L"C:\\Windows\\");
    wcscat(FullPath, Path);
    File = FindTestFile(FullPath);
    Buffer[0] = UNICODE_NULL;
    if (!File)
        return 0;
    File->Reads++;
    Value = strstr(File->Text, "Signature=\"");
    if (!Value)
        return 0;
    for (Value += strlen("Signature=\""); *Value != '"' && Length + 1 < Size; Value++)
        Buffer[Length++] = *Value;
    Buffer[Length] = UNICODE_NULL;
    return Length;
}

HANDLE WINAPI CreateFileW(LPCWSTR Path, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Attributes, DWORD Disposition,
                          DWORD Flags, HANDLE Template)
{
    struct TestFile *File = FindTestFile(Path);

    CHECK(LockDepth == 0);
    if (!File)
        return INVALID_HANDLE_VALUE;
    File->Reads++;
    return File;
}

BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
NTSTATUS NTAPI NtClose(HANDLE Handle) { return STATUS_SUCCESS; }
DWORD WINAPI GetFileSize(HANDLE Handle, LPDWORD High) { return strlen(((struct TestFile *)Handle)->Text); }
HANDLE WINAPI CreateFileMappingW(HANDLE Handle, LPSECURITY_ATTRIBUTES Attributes, DWORD Protect, DWORD High, DWORD Low,
                                 LPCWSTR Name) { return Handle; }
LPVOID WINAPI MapViewOfFile(HANDLE Handle, DWORD Access, DWORD High, DWORD Low, SIZE_T Size)
{
    return (PVOID)((struct TestFile *)Handle)->Text;
}
BOOL WINAPI UnmapViewOfFile(LPCVOID Address) { return TRUE; }
BOOLEAN NTAPI RtlIsTextUnicode(CONST VOID *Buffer, INT Size, INT *Flags) { return FALSE; }

int WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, LPCSTR Source, int SourceLength, LPWSTR Buffer, int Length)
{
    for (int i = 0; i < SourceLength; i++)
        Buffer[i] = Source[i];
    return SourceLength;
}

RPC_STATUS WINAPI UuidFromStringW(RPC_WSTR String, UUID *Uuid)
{
    ULONG Digits = 0;
    BYTE Bytes[16] = { 0 };

    for (PCWSTR p = (PCWSTR)String; *p; p++)
    {
        WCHAR c = towlower(*p);

        if (c == '-')
            continue;
        if (Digits == 32 || !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return RPC_S_INVALID_STRING_UUID;
        Bytes[Digits / 2] |= (c <= '9' ? c - '0' : c - 'a' + 10) << (Digits % 2 ? 0 : 4);
        Digits++;
    }
    if (Digits != 32)
        return RPC_S_INVALID_STRING_UUID;
    Uuid->Data1 = Bytes[0] << 24 | Bytes[1] << 16 | Bytes[2] << 8 | Bytes[3];
    Uuid->Data2 = Bytes[4] << 8 | Bytes[5];
    Uuid->Data3 = Bytes[6] << 8 | Bytes[7];
    memcpy(Uuid->Data4, Bytes + 8, 8);
    return RPC_S_OK;
}

BOOL WINAPI SetupDiGetActualSectionToInstallW(HINF Inf, PCWSTR Section, PWSTR Actual, DWORD Size, PDWORD Required,
                                              PWSTR *Extension)
{
    if (Actual != Section)
        wcscpy(Actual, Section);
    return TRUE;
}

LPWSTR WINAPI lstrcpynW(LPWSTR Buffer, LPCWSTR String, int Size)
{
    int i;

    for (i = 0; i + 1 < Size && String[i]; i++)
        Buffer[i] = String[i];
    if (Size > 0)
        Buffer[i] = UNICODE_NULL;
    return Buffer;
}

VOID WINAPI GetNativeSystemInfo(LPSYSTEM_INFO Info)
{
    memset(Info, 0, sizeof(*Info));
    Info->wProcessorArchitecture = PROCESSOR_ARCHITECTURE_INTEL;
}

static SP_DEVINSTALL_PARAMS_W InstallParams;

BOOL WINAPI SetupDiGetDeviceInstallParamsW(HDEVINFO Set, PSP_DEVINFO_DATA Device, PSP_DEVINSTALL_PARAMS_W Params)
{
    *Params = InstallParams;
    return TRUE;
}

BOOL WINAPI SetupDiSetDeviceInstallParamsW(HDEVINFO Set, PSP_DEVINFO_DATA Device, PSP_DEVINSTALL_PARAMS_W Params)
{
    InstallParams = *Params;
    return TRUE;
}

BOOL WINAPI SetupDiGetDeviceRegistryPropertyW(HDEVINFO Set, PSP_DEVINFO_DATA Device, DWORD Property, PDWORD Type,
                                              PBYTE Buffer, DWORD Size, PDWORD Required)
{
    static const WCHAR HardwareIds[] = L"TEST_DEVICE\0";

    if (Property != SPDRP_HARDWAREID)
    {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    memcpy(Buffer, HardwareIds, sizeof(HardwareIds));
    if (Required)
        *Required = sizeof(HardwareIds);
    return TRUE;
}

BOOL WINAPI GetFileTime(HANDLE Handle, LPFILETIME Creation, LPFILETIME Access, LPFILETIME Write)
{
    if (Write)
        *Write = ToFileTime(((struct TestFile *)Handle)->Written);
    return TRUE;
}

static ULONG SearchDrivers(PCWSTR Directory, PWSTR Description, PWSTR Section)
{
    struct DeviceInfoSet Set = { .magic = SETUP_DEVICE_INFO_SET_MAGIC, .HKLM = HKEY_LOCAL_MACHINE };
    struct DeviceInfo Device = { 0 };
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    ULONG Count = 0;

    InitializeListHead(&Set.DriverListHead);
    InitializeListHead(&Device.DriverListHead);
    Data.Reserved = (ULONG_PTR)&Device;
    memset(&InstallParams, 0, sizeof(InstallParams));
    InstallParams.cbSize = sizeof(InstallParams);
    wcscpy(InstallParams.DriverPath, Directory);
    CHECK(SetupDiBuildDriverInfoList((HDEVINFO)&Set, &Data, SPDIT_COMPATDRIVER));
    while (!IsListEmpty(&Device.DriverListHead))
    {
        struct DriverInfoElement *Driver = CONTAINING_RECORD(RemoveHeadList(&Device.DriverListHead),
                                                             struct DriverInfoElement, ListEntry);
        wcscpy(Description, Driver->Details.DrvDescription);
        wcscpy(Section, Driver->Details.SectionName);
        DestroyDriverInfoElement(Driver);
        Count++;
    }
    return Count;
}

static struct TestFile *WriteMediaFile(PCWSTR Path, const char *Text)
{
    struct TestFile *File = WriteFileAt(L"media.tmp", Text, Now - 30 * DAY, Now - 40 * DAY);

    wcscpy(File->Path, Path);
    return File;
}

static ULONG ListInfs(PCWSTR Directory, DWORD Style)
{
    static WCHAR Buffer[4096];
    DWORD Required = 0;
    ULONG Count = 0;

    CHECK(SetupGetInfFileListW(Directory, Style, Buffer, ARRAYSIZE(Buffer), &Required));
    for (PCWSTR Name = Buffer; Required > 1 && *Name; Name += wcslen(Name) + 1)
        Count++;
    return Count;
}

/* The list must end even when it is empty: its reader walks the names until it meets an empty one */
static VOID CheckEmptyList(PCWSTR Directory)
{
    WCHAR Buffer[8];
    DWORD Required = 0;

    memset(Buffer, 0xCC, sizeof(Buffer));
    CHECK(SetupGetInfFileListW(Directory, INF_STYLE_WIN4, Buffer, ARRAYSIZE(Buffer), &Required));
    CHECK(Required == 1);
    CHECK(Buffer[0] == UNICODE_NULL);
    CHECK(Buffer[1] == 0xCCCC);

    memset(Buffer, 0xCC, sizeof(Buffer));
    CHECK(SetupGetInfFileListW(Directory, INF_STYLE_WIN4, Buffer, 0, &Required));
    CHECK(Buffer[0] == 0xCCCC);
    CHECK(SetupGetInfFileListW(Directory, INF_STYLE_WIN4, NULL, 0, &Required) && Required == 1);
}

static DWORD FindSection(PCWSTR HardwareIds, PWSTR Section)
{
    struct DeviceExtension *Extensions = NULL;
    DWORD Count = ~0U;

    Section[0] = UNICODE_NULL;
    CHECK(SETUPAPI_FindDeviceExtensions(HardwareIds, NULL, &Extensions, &Count));
    if (Count == 1)
        wcscpy(Section, Extensions[0].Section);
    HeapFree(GetProcessHeap(), 0, Extensions);
    return Count;
}

static ULONG MostReads(VOID)
{
    ULONG Most = 0;

    for (ULONG i = 0; i < MAX_FILES; i++)
    {
        Most = max(Most, Files[i].Reads);
        Files[i].Reads = 0;
    }
    return Most;
}

#define DRIVER_INF(guid, description, section) \
    SIGNATURE "ClassGuid=" guid "\r\nProvider=Lnt\r\nDriverVer=11/15/2026,1.0.0.0\r\n" \
    "[Manufacturer]\r\nLnt=Models\r\n[Models]\r\n\"" description "\"=" section ",TEST_DEVICE\r\n"
#define NET_GUID "{4d36e972-e325-11ce-bfc1-08002be10318}"
#define TEXT_40 "0123456789012345678901234567890123456789"
#define TEXT_200 TEXT_40 TEXT_40 TEXT_40 TEXT_40 TEXT_40

static VOID TestMediaSearch(VOID)
{
    WCHAR Description[LINE_LEN], Section[LINE_LEN];

    /* The only .inf file of a disc is often the one that starts its setup program */
    WriteMediaFile(L"D:\\autorun.inf", "[autorun]\r\nopen=setup.exe\r\n");
    CheckEmptyList(L"D:\\");
    CheckEmptyList(L"E:\\");
    CHECK(SearchDrivers(L"D:\\", Description, Section) == 0);
    CHECK(SearchDrivers(L"E:\\", Description, Section) == 0);

    WriteMediaFile(L"F:\\net.inf", DRIVER_INF(NET_GUID, "Adapter", "Install"));
    CHECK(SearchDrivers(L"F:\\", Description, Section) == 1);
    CHECK(!wcscmp(Description, L"Adapter") && !wcscmp(Section, L"Install"));

    WriteMediaFile(L"G:\\long.inf", DRIVER_INF(NET_GUID, TEXT_200, TEXT_200));
    CHECK(SearchDrivers(L"G:\\", Description, Section) == 1);
    CHECK(wcslen(Description) == 200 && wcslen(Section) == 200);

    /* A class that is no GUID makes the file useless, whatever its length */
    WriteMediaFile(L"H:\\class.inf", DRIVER_INF("{4d36e972" TEXT_40 "}", "Adapter", "Install"));
    CHECK(SearchDrivers(L"H:\\", Description, Section) == 0);
}

int main(void)
{
    static WCHAR Names[BASE_INFS][16];
    struct TestFile *File;
    WCHAR Section[LINE_LEN];
    ULONG Most;

    for (ULONG i = 0; i < BASE_INFS; i++)
    {
        wcscpy(Names[i], L"base00.inf");
        Names[i][4] += i / 10;
        Names[i][5] += i % 10;
        WriteFileAt(Names[i], BASE_INF, Now - 30 * DAY, Now - 40 * DAY);
    }
    WriteFileAt(L"noclass.inf", SIGNATURE, Now - 30 * DAY, Now - 40 * DAY);
    WriteFileAt(L"old.inf", "[Version]\r\nSignature=\"Old\"\r\n", Now - 30 * DAY, Now - 40 * DAY);
    WriteFileAt(L"ext.inf", EXTENSION_INF("1.0.0.0", "First", "TEST_DEVICE"), Now - 30 * DAY, Now - 40 * DAY);

    for (ULONG i = 0; i < DEVICES; i++)
    {
        CHECK(FindSection(L"OTHER_DEVICE\0", Section) == 0);
        CHECK(FindSection(L"TEST_DEVICE\0", Section) == 1);
        CHECK(!wcscmp(Section, L"First"));
    }
    Most = MostReads();
    printf("extension search for %u devices: an INF was read %u times\n", 2 * DEVICES, Most);
    CHECK(Most <= 2);

    for (ULONG i = 0; i < DEVICES; i++)
    {
        CHECK(ListInfs(NULL, INF_STYLE_WIN4) == BASE_INFS + 2);
        CHECK(ListInfs(INF_DIRECTORY, INF_STYLE_OLDNT) == 1);
        CHECK(ListInfs(INF_DIRECTORY, INF_STYLE_OLDNT | INF_STYLE_WIN4) == BASE_INFS + 3);
    }
    Most = MostReads();
    printf("%u INF listings: an INF was read %u times\n", 3 * DEVICES, Most);
    CHECK(Most <= 1);

    CHECK(ListInfs(NULL, INF_STYLE_WIN4 | INF_STYLE_CACHE_DISABLE) == BASE_INFS + 2);
    CHECK(MostReads() == 1);

    /* A driver becomes an extension, and back */
    WriteFileAt(L"base07.inf", EXTENSION_INF("2.0.0.0", "Second", "TEST_DEVICE"), Now - 30 * DAY, Now - DAY);
    CHECK(FindSection(L"TEST_DEVICE\0", Section) == 1);
    CHECK(!wcscmp(Section, L"Second"));
    WriteFileAt(L"base07.inf", BASE_INF, Now - 30 * DAY, Now - DAY / 2);
    CHECK(FindSection(L"TEST_DEVICE\0", Section) == 1);
    CHECK(!wcscmp(Section, L"First"));

    /* Only the creation time tells a replaced file from the one before it */
    File = WriteFileAt(L"new.inf", SIGNATURE, Now - 30 * DAY, Now - 40 * DAY);
    CHECK(ListInfs(NULL, INF_STYLE_WIN4) == BASE_INFS + 3);
    CHECK(strlen("[Version]\r\nSignature=\"$WINDOWS XX$\"\r\n") == strlen(SIGNATURE));
    WriteFileAt(L"new.inf", "[Version]\r\nSignature=\"$WINDOWS XX$\"\r\n", Now - DAY, Now - 40 * DAY);
    CHECK(ListInfs(NULL, INF_STYLE_WIN4) == BASE_INFS + 2);

    /* A file changed twice within one clock tick keeps its times and size */
    WriteFileAt(L"new.inf", SIGNATURE, Now, Now);
    CHECK(ListInfs(NULL, INF_STYLE_WIN4) == BASE_INFS + 3);
    WriteFileAt(L"new.inf", "[Version]\r\nSignature=\"$WINDOWS XX$\"\r\n", Now, Now);
    CHECK(ListInfs(NULL, INF_STYLE_WIN4) == BASE_INFS + 2);

    File->Present = FALSE;
    CHECK(ListInfs(NULL, INF_STYLE_OLDNT | INF_STYLE_WIN4) == BASE_INFS + 3);

    /* A name relative to the current directory does not identify a file */
    MostReads();
    CHECK(ListInfs(L"inf", INF_STYLE_WIN4) == BASE_INFS + 2);
    CHECK(ListInfs(L"inf", INF_STYLE_WIN4) == BASE_INFS + 2);
    CHECK(MostReads() == 2);

    /* Without memory to remember it, a file is read again */
    File = WriteFileAt(L"late.inf", SIGNATURE, Now - 20 * DAY, Now - 20 * DAY);
    FailAllocations = 1;
    CHECK(ListInfs(NULL, INF_STYLE_WIN4) == BASE_INFS + 3);
    CHECK(ListInfs(NULL, INF_STYLE_WIN4) == BASE_INFS + 3);
    CHECK(File->Reads == 2);
    FailAllocations = 0;

    TestMediaSearch();

    CHECK(LockDepth == 0);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
