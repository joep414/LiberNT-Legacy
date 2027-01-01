/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test opening an Internet shortcut to a file
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <intshcut.h>
#include <shlobj.h>
#include <shlwapi.h>

START_TEST(InternetShortcutOpen)
{
    static const WCHAR Extension[] = L"Software\\Classes\\.lnturltest";
    static const WCHAR Command[] = L"cmd.exe /c exit";
    URLINVOKECOMMANDINFOW Info = { sizeof(Info), IURL_INVOKECOMMAND_FL_USE_DEFAULT_VERB };
    IUniformResourceLocatorW *Url = NULL;
    WCHAR Path[MAX_PATH], Address[MAX_PATH + 16];
    DWORD Length = ARRAYSIZE(Address);
    HANDLE File;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    SHSetValueW(HKEY_CURRENT_USER, L"Software\\Classes\\.lnturltest\\shell\\open\\command", NULL, REG_SZ, Command, sizeof(Command));
    GetTempPathW(ARRAYSIZE(Path), Path);
    PathAppendW(Path, L"target.lnturltest");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating the file failed with %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    hr = UrlCreateFromPathW(Path, Address, &Length, 0);
    ok(hr == S_OK, "UrlCreateFromPathW returned 0x%08lx\n", hr);
    hr = CoCreateInstance(&CLSID_InternetShortcut, NULL, CLSCTX_ALL, &IID_IUniformResourceLocatorW, (void **)&Url);
    ok(hr == S_OK, "CoCreateInstance returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = Url->lpVtbl->SetURL(Url, Address, 0);
        ok(hr == S_OK, "SetURL returned 0x%08lx\n", hr);
        hr = Url->lpVtbl->InvokeCommand(Url, &Info);
        ok(hr == S_OK, "Opening %ls returned 0x%08lx\n", Address, hr);
        Url->lpVtbl->Release(Url);
    }

    DeleteFileW(Path);
    SHDeleteKeyW(HKEY_CURRENT_USER, Extension);
    CoUninitialize();
}
