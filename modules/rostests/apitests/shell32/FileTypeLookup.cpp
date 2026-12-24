/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a folder reads the registration of a file type once and follows its changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <winternl.h>
#include <strsafe.h>

#define TYPE_EXTENSION L".lntlookup"
#define TYPE_PROGID    L"LiberNT.FileTypeLookup"
#define CLASSES_KEY    L"Software\\Classes\\"

typedef NTSTATUS (NTAPI *NT_OPEN_KEY)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES);
typedef NTSTATUS (NTAPI *NT_OPEN_KEY_EX)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, ULONG);

static NT_OPEN_KEY g_OpenKey;
static NT_OPEN_KEY_EX g_OpenKeyEx;
static LONG g_Opens, g_SettingOpens;

static VOID
CountOpen(POBJECT_ATTRIBUTES Attributes)
{
    WCHAR Name[MAX_PATH];
    PUNICODE_STRING String = Attributes ? Attributes->ObjectName : NULL;

    if (!String || !String->Buffer || String->Length / sizeof(WCHAR) >= _countof(Name))
        return;
    CopyMemory(Name, String->Buffer, String->Length);
    Name[String->Length / sizeof(WCHAR)] = UNICODE_NULL;
    if (StrStrIW(Name, TYPE_EXTENSION) || StrStrIW(Name, TYPE_PROGID))
        InterlockedIncrement(&g_Opens);
    if (StrStrIW(Name, L"Advanced"))
        InterlockedIncrement(&g_SettingOpens);
}

static NTSTATUS NTAPI
HookOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    CountOpen(Attributes);
    return g_OpenKey(Key, Access, Attributes);
}

static NTSTATUS NTAPI
HookOpenKeyEx(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG Options)
{
    CountOpen(Attributes);
    return g_OpenKeyEx(Key, Access, Attributes, Options);
}

static UINT
PatchImport(HMODULE Module, PVOID Old, PVOID New)
{
    PBYTE Base = (PBYTE)Module;
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    PIMAGE_DATA_DIRECTORY Directory = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    UINT Count = 0;

    if (!Directory->VirtualAddress)
        return 0;
    for (PIMAGE_IMPORT_DESCRIPTOR Import = (PIMAGE_IMPORT_DESCRIPTOR)(Base + Directory->VirtualAddress); Import->Name; Import++)
    {
        for (PVOID *Thunk = (PVOID *)(Base + Import->FirstThunk); *Thunk; Thunk++)
        {
            DWORD Protection;

            if (*Thunk != Old || !VirtualProtect(Thunk, sizeof(*Thunk), PAGE_READWRITE, &Protection))
                continue;
            *Thunk = New;
            VirtualProtect(Thunk, sizeof(*Thunk), Protection, &Protection);
            Count++;
        }
    }
    return Count;
}

static VOID
SetClassValue(PCWSTR SubKey, PCWSTR Value)
{
    WCHAR Key[MAX_PATH];

    StringCchPrintfW(Key, _countof(Key), CLASSES_KEY L"%s", SubKey);
    ok_long(SHSetValueW(HKEY_CURRENT_USER, Key, NULL, REG_SZ, Value, (lstrlenW(Value) + 1) * sizeof(WCHAR)), ERROR_SUCCESS);
}

static VOID
DeleteClasses(VOID)
{
    SHDeleteKeyW(HKEY_CURRENT_USER, CLASSES_KEY TYPE_EXTENSION);
    SHDeleteKeyW(HKEY_CURRENT_USER, CLASSES_KEY TYPE_PROGID);
}

static VOID
GetItem(IShellFolder2 *Folder, PCWSTR File, PWSTR TypeName, UINT Length, INT *Icon)
{
    PITEMID_CHILD Child = NULL;
    SHELLDETAILS Details;
    SFGAOF Attributes = SFGAO_FOLDER;
    HRESULT hr;

    TypeName[0] = UNICODE_NULL;
    *Icon = -1;
    hr = Folder->ParseDisplayName(NULL, NULL, const_cast<PWSTR>(File), NULL, (PIDLIST_RELATIVE *)&Child, NULL);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    g_Opens = 0;
    hr = Folder->GetDetailsOf(Child, 2, &Details);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
        StrRetToBufW(&Details.str, Child, TypeName, Length);
    *Icon = SHMapPIDLToSystemImageListIndex(Folder, Child, NULL);
    ok_hex(Folder->GetAttributesOf(1, (PCUITEMID_CHILD *)&Child, &Attributes), S_OK);
    ok(!(Attributes & SFGAO_FOLDER), "%s is a folder\n", wine_dbgstr_w(File));
    ILFree(Child);
}

static VOID
GetFolderName(IShellFolder2 *Folder, PCWSTR File, PWSTR Name, UINT Length)
{
    PITEMID_CHILD Child = NULL;
    STRRET Value;
    HRESULT hr;

    Name[0] = UNICODE_NULL;
    hr = Folder->ParseDisplayName(NULL, NULL, const_cast<PWSTR>(File), NULL, (PIDLIST_RELATIVE *)&Child, NULL);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    g_Opens = g_SettingOpens = 0;
    hr = Folder->GetDisplayNameOf(Child, SHGDN_INFOLDER, &Value);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
        StrRetToBufW(&Value, Child, Name, Length);
    ILFree(Child);
}

static VOID
TestNames(IShellFolder2 *Folder, PCWSTR First, PCWSTR Second)
{
    SHELLSTATE State = { 0 }, Shown = { 0 };
    WCHAR Name[MAX_PATH];

    SHGetSetSettings(&State, SSF_SHOWEXTENSIONS, FALSE);
    Shown.fShowExtensions = -1;
    SHGetSetSettings(&Shown, SSF_SHOWEXTENSIONS, TRUE);

    DeleteClasses();
    SetClassValue(TYPE_EXTENSION, TYPE_PROGID);
    SetClassValue(TYPE_PROGID, L"First type name");
    GetFolderName(Folder, First, Name, _countof(Name));
    ok_wstr(Name, First);
    GetFolderName(Folder, Second, Name, _countof(Name));
    ok(g_Opens == 0, "The name of the second file of a type opened %ld keys\n", g_Opens);
    ok(g_SettingOpens == 0, "The name of the second file opened the shell settings %ld times\n", g_SettingOpens);
    ok_wstr(Name, Second);

    ok_long(SHSetValueW(HKEY_CURRENT_USER, CLASSES_KEY TYPE_PROGID, L"NeverShowExt", REG_SZ, L"", sizeof(WCHAR)), ERROR_SUCCESS);
    GetFolderName(Folder, First, Name, _countof(Name));
    ok_wstr(Name, L"first");
    GetFolderName(Folder, Second, Name, _countof(Name));
    ok(g_Opens == 0, "The hidden extension of the second file opened %ld keys\n", g_Opens);
    ok_wstr(Name, L"second");

    ok_long(SHDeleteValueW(HKEY_CURRENT_USER, CLASSES_KEY TYPE_PROGID, L"NeverShowExt"), ERROR_SUCCESS);
    GetFolderName(Folder, First, Name, _countof(Name));
    ok_wstr(Name, First);

    DeleteClasses();
    GetFolderName(Folder, First, Name, _countof(Name));
    ok_wstr(Name, First);
    GetFolderName(Folder, Second, Name, _countof(Name));
    ok(g_Opens == 0, "The name of an unregistered type opened %ld keys again\n", g_Opens);
    ok_wstr(Name, Second);

    Shown.fShowExtensions = 0;
    SHGetSetSettings(&Shown, SSF_SHOWEXTENSIONS, TRUE);
    GetFolderName(Folder, First, Name, _countof(Name));
    ok_wstr(Name, L"first");
    GetFolderName(Folder, Second, Name, _countof(Name));
    ok(g_SettingOpens == 0, "A name without its extension opened the shell settings %ld times\n", g_SettingOpens);
    ok_wstr(Name, L"second");

    SHGetSetSettings(&State, SSF_SHOWEXTENSIONS, TRUE);
}

START_TEST(FileTypeLookup)
{
    static const PCWSTR Files[] = { L"first" TYPE_EXTENSION, L"second" TYPE_EXTENSION, L"THIRD.LNTLOOKUP" };
    WCHAR Directory[MAX_PATH], Path[MAX_PATH], TypeName[MAX_PATH];
    CComPtr<IShellFolder> Desktop;
    CComPtr<IShellFolder2> Folder;
    PIDLIST_ABSOLUTE Pidl;
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll"), KernelBase = GetModuleHandleW(L"kernelbase.dll");
    INT Icon, OtherIcon;
    UINT Patched;

    CoInitialize(NULL);
    DeleteClasses();
    GetTempPathW(_countof(Path), Path);
    GetTempFileNameW(Path, L"lnt", 0, Directory);
    DeleteFileW(Directory);
    ok(CreateDirectoryW(Directory, NULL), "CreateDirectoryW failed: %lu\n", GetLastError());
    for (UINT i = 0; i < _countof(Files); i++)
    {
        PathCombineW(Path, Directory, Files[i]);
        CloseHandle(CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL));
    }

    Pidl = ILCreateFromPathW(Directory);
    ok(Pidl != NULL, "ILCreateFromPathW failed\n");
    ok_hex(SHGetDesktopFolder(&Desktop), S_OK);
    ok_hex(Desktop->BindToObject(Pidl, NULL, IID_IShellFolder2, (PVOID *)&Folder), S_OK);
    ILFree(Pidl);
    if (!Folder)
        return;

    g_OpenKey = (NT_OPEN_KEY)GetProcAddress(Ntdll, "NtOpenKey");
    g_OpenKeyEx = (NT_OPEN_KEY_EX)GetProcAddress(Ntdll, "NtOpenKeyEx");
    Patched = PatchImport(KernelBase, (PVOID)g_OpenKeyEx, (PVOID)HookOpenKeyEx);
    Patched += PatchImport(KernelBase, (PVOID)g_OpenKey, (PVOID)HookOpenKey);
    ok(Patched != 0, "The registry opens cannot be counted\n");

    SetClassValue(TYPE_EXTENSION, TYPE_PROGID);
    SetClassValue(TYPE_PROGID, L"First type name");
    SetClassValue(TYPE_PROGID L"\\DefaultIcon", L"shell32.dll,3");
    GetItem(Folder, Files[0], TypeName, _countof(TypeName), &Icon);
    ok(g_Opens != 0, "The first file of a type opened no key\n");
    ok_wstr(TypeName, L"First type name");
    ok(Icon >= 0, "Icon %d\n", Icon);

    GetItem(Folder, Files[1], TypeName, _countof(TypeName), &OtherIcon);
    ok(g_Opens == 0, "The second file of a type opened %ld keys\n", g_Opens);
    ok_wstr(TypeName, L"First type name");
    ok_int(OtherIcon, Icon);

    GetItem(Folder, Files[2], TypeName, _countof(TypeName), &OtherIcon);
    ok(g_Opens == 0, "The same extension in upper case opened %ld keys\n", g_Opens);
    ok_wstr(TypeName, L"First type name");
    ok_int(OtherIcon, Icon);

    SetClassValue(TYPE_PROGID, L"Second type name");
    GetItem(Folder, Files[1], TypeName, _countof(TypeName), &OtherIcon);
    ok_wstr(TypeName, L"Second type name");
    ok_int(OtherIcon, Icon);

    SetClassValue(TYPE_PROGID L"\\DefaultIcon", L"shell32.dll,8");
    GetItem(Folder, Files[1], TypeName, _countof(TypeName), &OtherIcon);
    ok(OtherIcon >= 0 && OtherIcon != Icon, "Icon %d after the change, %d before\n", OtherIcon, Icon);

    DeleteClasses();
    GetItem(Folder, Files[1], TypeName, _countof(TypeName), &OtherIcon);
    ok_wstr(TypeName, L"LNTLOOKUP File");
    GetItem(Folder, Files[0], TypeName, _countof(TypeName), &Icon);
    ok(g_Opens == 0, "An unregistered type opened %ld keys again\n", g_Opens);
    ok_int(OtherIcon, Icon);

    SetClassValue(TYPE_EXTENSION, TYPE_PROGID);
    SetClassValue(TYPE_PROGID, L"Third type name");
    GetItem(Folder, Files[0], TypeName, _countof(TypeName), &Icon);
    ok_wstr(TypeName, L"Third type name");
    DeleteClasses();

    TestNames(Folder, Files[0], Files[1]);

    PatchImport(KernelBase, (PVOID)HookOpenKeyEx, (PVOID)g_OpenKeyEx);
    PatchImport(KernelBase, (PVOID)HookOpenKey, (PVOID)g_OpenKey);
    Folder.Release();
    Desktop.Release();
    for (UINT i = 0; i < _countof(Files); i++)
    {
        PathCombineW(Path, Directory, Files[i]);
        DeleteFileW(Path);
    }
    RemoveDirectoryW(Directory);
    CoUninitialize();
}
