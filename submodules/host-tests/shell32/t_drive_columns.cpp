/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Details view of This PC does not read floppy drives, neither to fill nor to sort its columns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <string.h>
#include <strings.h>
#include <hostcheck.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winerror.h>

enum
{
    IDS_SHV_COLUMN_NAME = 1, IDS_SHV_COLUMN_TYPE, IDS_SHV_COLUMN_DISK_CAPACITY, IDS_SHV_COLUMN_DISK_AVAILABLE,
    IDS_SHV_COLUMN_FILESYSTEM, IDS_SHV_COLUMN_COMMENTS, IDS_SHV_COLUMN_NETLOCATION, IDS_SHV_COLUMN_PERCENTFULL,
    IDS_SHV_COLUMN_FREESPACE, IDS_DRIVE_FLOPPY, IDS_COMPUTER_FREE_SPACE
};
enum { SHFSF_COL_NAME, SHFSF_COL_TYPE, SHFSF_COL_COMMENT };
enum { SHGDN_NORMAL = 0, SHGDN_INFOLDER = 1, STRRET_CSTR = 2 };
#define SHCIDS_CANONICALONLY 0x10000000
#define TRACE(...)
#define ERR(...)
#undef DEFAULT_UNREACHABLE
#define DEFAULT_UNREACHABLE default: HOST_CHECK(FALSE); break
#define FAILED_UNEXPECTEDLY(hr) FAILED(hr)
#define MAKE_COMPARE_HRESULT(x) ((x) < 0 ? (HRESULT)0xffff : (x) > 0 ? 1 : 0)
#define IID_PPV_ARG(type, p) 0, (void **)(p)
#undef min
#define min(a, b) ((a) < (b) ? (a) : (b))

typedef CHAR ITEM[8];
typedef const ITEM *PCUITEMID_CHILD, *PCUIDLIST_RELATIVE;
struct STRRET { UINT uType; CHAR cStr[MAX_PATH]; WCHAR Text[MAX_PATH]; };
struct SHELLDETAILS { int fmt, cxChar; STRRET str; };
struct { int colnameid, pcsFlags, fmt, cxChar; } MyComputerSFHeader[] =
{
    { IDS_SHV_COLUMN_NAME }, { IDS_SHV_COLUMN_TYPE }, { IDS_SHV_COLUMN_DISK_CAPACITY }, { IDS_SHV_COLUMN_DISK_AVAILABLE },
    { IDS_SHV_COLUMN_FILESYSTEM }, { IDS_SHV_COLUMN_COMMENTS }, { IDS_SHV_COLUMN_NETLOCATION },
    { IDS_SHV_COLUMN_PERCENTFULL }, { IDS_SHV_COLUMN_FREESPACE },
};
static const int iDriveTypeIds[7] = { 0 };
static HINSTANCE shell32_hInstance;

struct IShellFolder
{
    HRESULT QueryInterface(int, void **) { return E_NOINTERFACE; }
};
struct IShellFolder2 : IShellFolder { HRESULT GetDetailsOf(PCUITEMID_CHILD, UINT, SHELLDETAILS *) { return E_FAIL; } };
template<class T> struct CComPtr { T *p = NULL; T **operator&() { return &p; } T *operator->() { return p; } };

static int FloppyReads, Reads;

static void Read(char Letter) { ++(Letter == 'A' || Letter == 'B' ? FloppyReads : Reads); }
static bool IsFloppyDrive(PCWSTR Path) { return Path[0] == L'A' || Path[0] == L'B'; }
static INT8 GetDrivePath(PCUITEMID_CHILD Item, PWSTR Path)
{
    for (int i = 0; i < 4; i++) Path[i] = (*Item)[i];
    return (INT8)((*Item)[0] - 'A');
}
static UINT GetCachedDriveType(INT8 Drive) { return Drive < 2 ? DRIVE_REMOVABLE : DRIVE_FIXED; }
static BOOL WINAPI TestVolume(PCWSTR Path, PWSTR, DWORD, DWORD *, DWORD *, DWORD *, PWSTR FileSystem, DWORD)
{
    Read((char)Path[0]);
    if (FileSystem) wcscpy(FileSystem, L"NTFS");
    return TRUE;
}
static BOOL WINAPI TestSpace(PCWSTR Path, PULARGE_INTEGER Free, PULARGE_INTEGER Total, PULARGE_INTEGER)
{
    Read((char)Path[0]);
    Free->QuadPart = Path[0] == L'C' ? 25 : 10;
    Total->QuadPart = Path[0] == L'C' ? 100 : 200;
    return TRUE;
}
static BOOL TestVolumeA(PCSTR Path, PSTR, DWORD, DWORD *, DWORD *, DWORD *, PSTR, DWORD)
{
    WCHAR Wide[2] = { (WCHAR)Path[0] };
    return TestVolume(Wide, NULL, 0, NULL, NULL, NULL, NULL, 0);
}
static BOOL TestSpaceA(PCSTR Path, PULARGE_INTEGER Free, PULARGE_INTEGER Total, PULARGE_INTEGER)
{
    WCHAR Wide[2] = { (WCHAR)Path[0] };
    return TestSpace(Wide, Free, Total, NULL);
}
#define GetVolumeInformationW TestVolume
#define GetVolumeInformationA TestVolumeA
#define GetDiskFreeSpaceExW TestSpace
#define GetDiskFreeSpaceExA TestSpaceA
#define _stricmp strcasecmp
static int LoadStringW(HINSTANCE, UINT, PWSTR Text, int) { wcscpy(Text, L"%s/%s"); return 5; }
static void StrFormatByteSize64A(LONGLONG Size, PSTR Text, UINT) { snprintf(Text, 32, "%lld", (long long)Size); }
static void StrFormatByteSizeW(LONGLONG Size, PWSTR Text, UINT) { Text[0] = (WCHAR)(L'0' + Size % 10); Text[1] = 0; }
static void StringCchPrintfW(PWSTR Text, size_t, PCWSTR, ...) { wcscpy(Text, L"space"); }
static HRESULT SHSetStrRet(STRRET *Str, int) { wcscpy(Str->Text, L"id"); Str->uType = 0; return S_OK; }
static HRESULT SHSetStrRet(STRRET *Str, PCWSTR Text) { wcscpy(Str->Text, Text); Str->uType = 0; return S_OK; }
static HRESULT SHSetStrRetEmpty(STRRET *Str) { Str->Text[0] = 0; Str->cStr[0] = 0; Str->uType = STRRET_CSTR; return S_OK; }
static bool IsFileSystemFolderItem(PCUIDLIST_RELATIVE) { return false; }
static bool IsSimpleDriveItem(PCUIDLIST_RELATIVE) { return true; }
static bool IsRegItem(PCUIDLIST_RELATIVE) { return false; }
static bool IsDelegateItem(PCUIDLIST_RELATIVE) { return false; }

struct CDrivesFolder
{
    IShellFolder2 *m_regFolder;
    IShellFolder *FindDelegate(PCUIDLIST_RELATIVE) { return NULL; }
    HRESULT GetDisplayNameOf(PCUITEMID_CHILD, DWORD, STRRET *Str) { return SHSetStrRet(Str, L"name"); }
    HRESULT WINAPI GetDetailsOf(PCUITEMID_CHILD pidl, UINT iColumn, SHELLDETAILS *psd);
    HRESULT CompareSpace(LPARAM lParam, PCUIDLIST_RELATIVE pidl1, PCUIDLIST_RELATIVE pidl2);
};

#include "drive_columns.h"

HRESULT CDrivesFolder::CompareSpace(LPARAM lParam, PCUIDLIST_RELATIVE pidl1, PCUIDLIST_RELATIVE pidl2)
{
    const CHAR *pszDrive1 = *pidl1, *pszDrive2 = *pidl2;
    UINT iColumn = LOWORD(lParam);
    HRESULT hres = E_FAIL;

    (void)pszDrive1; (void)pszDrive2;
    switch (MyComputerSFHeader[iColumn].colnameid)
    {
#include "drive_compare.h"
    }
    return hres;
}

int main(void)
{
    static const ITEM Floppy = "A:\\", Second = "B:\\", Small = "C:\\", Large = "D:\\";
    CDrivesFolder Folder = {};
    SHELLDETAILS Details;

    for (UINT Column = 0; Column < _countof(MyComputerSFHeader); Column++)
    {
        const int Id = MyComputerSFHeader[Column].colnameid;

        memset(&Details, 0, sizeof(Details));
        HRESULT hr = Folder.GetDetailsOf(&Floppy, Column, &Details);
        HOST_CHECK_MSG(FloppyReads == 0, "column %d read the floppy drive %d times", Id, FloppyReads);
        FloppyReads = 0;
        if (Id == IDS_SHV_COLUMN_NAME || Id == IDS_SHV_COLUMN_TYPE)
            HOST_CHECK(hr == S_OK && Details.str.Text[0]);
        else if (Id != IDS_SHV_COLUMN_COMMENTS)
            HOST_CHECK_MSG(hr == S_OK && !Details.str.Text[0] && !Details.str.cStr[0], "column %d is not empty", Id);
    }

    /* Other drives still show their space */
    HOST_CHECK(Folder.GetDetailsOf(&Small, 2, &Details) == S_OK && !strcmp(Details.str.cStr, "100"));
    HOST_CHECK(Folder.GetDetailsOf(&Small, 3, &Details) == S_OK && !strcmp(Details.str.cStr, "25"));
    HOST_CHECK(Folder.GetDetailsOf(&Small, 4, &Details) == S_OK && !wcscmp(Details.str.Text, L"NTFS"));
    HOST_CHECK(Folder.GetDetailsOf(&Small, 7, &Details) == S_OK && !wcscmp(Details.str.Text, L"space"));
    HOST_CHECK(Folder.GetDetailsOf(&Small, 8, &Details) == S_OK && wcsstr(Details.str.Text, L"space"));
    HOST_CHECK(Reads > 0);

    for (UINT Column = 2; Column <= 3; Column++)
    {
        FloppyReads = 0;
        HOST_CHECK(Folder.CompareSpace(Column, &Floppy, &Small) == 1);
        HOST_CHECK((SHORT)HRESULT_CODE(Folder.CompareSpace(Column, &Small, &Floppy)) < 0);
        HOST_CHECK(Folder.CompareSpace(Column, &Floppy, &Second) == 0);
        HOST_CHECK_MSG(FloppyReads == 0, "sorting read the floppy drives %d times", FloppyReads);
    }
    HOST_CHECK((SHORT)HRESULT_CODE(Folder.CompareSpace(2, &Small, &Large)) < 0);
    HOST_CHECK(Folder.CompareSpace(3, &Small, &Large) == 1);
    return HOST_CHECK_DONE();
}
