/*
 * PROJECT:     LiberNT Zip Shell Extension
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Open files of an archive with their programs
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

#define MAX_OPEN_FOLDERS 10000

struct ZIPOPEN
{
    CStringW ZipFile;
    CAtlArray<ZipDataItem> Items;
    HWND hwndOwner;
};

static void ShowOpenError(HWND hwndOwner, PCWSTR Name, HRESULT hr)
{
    CStringW Title(MAKEINTRESOURCEW(IDS_ERRORTITLE)), Text, Reason;
    PWSTR System = NULL;

    Text.FormatMessage(IDS_CANTEXTRACTFILE, Name);
    if (FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       NULL, hr, 0, (PWSTR)&System, 0, NULL))
    {
        Reason = System;
        LocalFree(System);
    }
    else
    {
        Reason.Format(IDS_UNKNOWNERROR, hr);
    }
    MessageBoxW(hwndOwner, Text + L"\r\n\r\n" + Reason, Title, MB_ICONWARNING);
}

// Each opened file gets a folder of its own, so that it keeps its name and never replaces a file that is still open
static HRESULT CreateOpenFolder(PCWSTR ZipFile, CStringW &Folder)
{
    WCHAR Temp[MAX_PATH];
    DWORD Length = GetTempPathW(_countof(Temp), Temp);

    if (!Length || Length >= _countof(Temp))
        return HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);

    for (UINT i = 1; i <= MAX_OPEN_FOLDERS; ++i)
    {
        Folder.Format(L"%sTemp%u_%s", Temp, i, PathFindFileNameW(ZipFile));
        if (CreateDirectoryW(Folder, NULL))
            return S_OK;

        DWORD Error = GetLastError();
        if (Error != ERROR_ALREADY_EXISTS && Error != ERROR_FILE_EXISTS)
            return HRESULT_FROM_WIN32(Error);
    }
    return HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
}

static HRESULT OpenItemStream(const ZIPOPEN &Open, const ZipDataItem &Item, CStringA &Password, IStream **ppStream)
{
    for (;;)
    {
        if (!Item.Password || !Password.IsEmpty())
        {
            HRESULT hr = _CZipStream_CreateInstance(Open.ZipFile, &Item, Password, IID_PPV_ARG(IStream, ppStream));
            if (hr != HRESULT_FROM_WIN32(ERROR_INVALID_PASSWORD))
                return hr;
        }
        if (_CZipAskPassword(Open.hwndOwner, Item.Name, Password) != eAccept)
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    }
}

static HRESULT OpenItem(const ZIPOPEN &Open, const ZipDataItem &Item, CStringA &Password)
{
    const ULARGE_INTEGER All = { { MAXDWORD, MAXDWORD } };
    CComPtr<IStream> pSource, pTarget;
    CStringW Folder, File;

    HRESULT hr = OpenItemStream(Open, Item, Password, &pSource);
    if (FAILED(hr))
        return hr;
    hr = CreateOpenFolder(Open.ZipFile, Folder);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    // The copy is read-only: changes in it would not get into the archive
    File = Folder + L"\\" + Item.Name;
    hr = SHCreateStreamOnFileEx(File, STGM_WRITE | STGM_CREATE | STGM_SHARE_EXCLUSIVE, FILE_ATTRIBUTE_READONLY, TRUE, NULL, &pTarget);
    if (SUCCEEDED(hr))
    {
        hr = pSource->CopyTo(pTarget, All, NULL, NULL);
        pTarget.Release();
        if (FAILED(hr))
        {
            SetFileAttributesW(File, FILE_ATTRIBUTE_NORMAL);
            DeleteFileW(File);
        }
    }
    if (FAILED_UNEXPECTEDLY(hr))
    {
        RemoveDirectoryW(Folder);
        return hr;
    }

    // This one shows its own errors
    SHELLEXECUTEINFOW Info = { sizeof(Info), SEE_MASK_NOASYNC, Open.hwndOwner };
    Info.lpFile = File;
    Info.lpDirectory = Folder;
    Info.nShow = SW_SHOWNORMAL;
    ShellExecuteExW(&Info);
    return S_OK;
}

static DWORD WINAPI OpenProc(LPVOID arg)
{
    ZIPOPEN *pOpen = (ZIPOPEN *)arg;
    HRESULT hrInit = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    CStringA Password;

    for (size_t i = 0; i < pOpen->Items.GetCount(); ++i)
    {
        HRESULT hr = OpenItem(*pOpen, pOpen->Items[i], Password);
        if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED))
            break;
        if (FAILED(hr))
            ShowOpenError(pOpen->hwndOwner, pOpen->Items[i].Name, hr);
    }

    delete pOpen;
    if (SUCCEEDED(hrInit))
        CoUninitialize();
    InterlockedDecrement(&g_ModuleRefCnt);
    return 0;
}

// Unpacks on a thread of its own: a big file must not stop the window
HRESULT _CZipOpen_Start(HWND hwndOwner, PCWSTR ZipFile, const CAtlArray<ZipDataItem> &Items)
{
    ZIPOPEN *pOpen = new ZIPOPEN;

    if (!pOpen)
        return E_OUTOFMEMORY;
    pOpen->ZipFile = ZipFile;
    pOpen->hwndOwner = hwndOwner;
    for (size_t i = 0; i < Items.GetCount(); ++i)
        pOpen->Items.Add(Items[i]);

    InterlockedIncrement(&g_ModuleRefCnt);
    HANDLE hThread = CreateThread(NULL, 0, OpenProc, pOpen, 0, NULL);
    if (!hThread)
    {
        HRESULT hr = HRESULT_FROM_WIN32(GetLastError());
        InterlockedDecrement(&g_ModuleRefCnt);
        delete pOpen;
        return hr;
    }
    CloseHandle(hThread);
    return S_OK;
}
