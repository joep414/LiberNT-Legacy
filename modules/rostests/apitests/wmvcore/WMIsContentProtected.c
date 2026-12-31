/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Test for WMIsContentProtected
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#define COBJMACROS
#include <apitest.h>
#include <wmsdk.h>
#include <nserror.h>

static const GUID HeaderGuid = {0x75b22630, 0x668e, 0x11cf, {0xa6,0xd9,0x00,0xaa,0x00,0x62,0xce,0x6c}};
static const GUID FileGuid = {0x8cabdca1, 0xa947, 0x11cf, {0x8e,0xe4,0x00,0xc0,0x0c,0x20,0x53,0x65}};
static const GUID StreamGuid = {0xb7dc0791, 0xa9b7, 0x11cf, {0x8e,0xe6,0x00,0xc0,0x0c,0x20,0x53,0x65}};
static const GUID ExtensionGuid = {0x5fbf03b5, 0xa92e, 0x11cf, {0x8e,0xe3,0x00,0xc0,0x0c,0x20,0x53,0x65}};
static const GUID ExtensionReserved = {0xabd3d211, 0xa9ba, 0x11cf, {0x8e,0xe6,0x00,0xc0,0x0c,0x20,0x53,0x65}};
static const GUID AudioGuid = {0xf8699e40, 0x5b4d, 0x11cf, {0xa8,0xfd,0x00,0x80,0x5f,0x5c,0x44,0x2b}};
static const GUID NoCorrection = {0x20fb5700, 0x5b55, 0x11cf, {0xa8,0xfd,0x00,0x80,0x5f,0x5c,0x44,0x2b}};
static const GUID DataGuid = {0x75b22636, 0x668e, 0x11cf, {0xa6,0xd9,0x00,0xaa,0x00,0x62,0xce,0x6c}};
static const GUID EncryptionGuid = {0x2211b3fb, 0xbd23, 0x11d2, {0xb4,0xb7,0x00,0xa0,0xc9,0x55,0xfc,0x6e}};

static BYTE g_Data[2048];
static DWORD g_Size;
static WCHAR g_Path[MAX_PATH];

static void Add(const void *Data, DWORD Size)
{
    memcpy(g_Data + g_Size, Data, Size);
    g_Size += Size;
}

static void AddInt(ULONGLONG Value, DWORD Size)
{
    Add(&Value, Size);
}

static void AddObject(const GUID *Guid, ULONGLONG Size)
{
    Add(Guid, sizeof(*Guid));
    AddInt(24 + Size, 8);
}

/* A file with one PCM stream and no packets */
static void MakeFile(WORD StreamFlags, const GUID *Extra, DWORD ExtraSize)
{
    ULONGLONG HeaderSize;
    BYTE Zero[64] = {0};

    g_Size = 0;
    AddObject(&HeaderGuid, 0);
    AddInt(Extra ? 4 : 3, 4);
    AddInt(0x0201, 2);

    AddObject(&FileGuid, 80);
    Add(&FileGuid, 16);             /* File id */
    AddInt(0, 8);                   /* File size, set below */
    AddInt(0, 8);                   /* Creation time */
    AddInt(0, 8);                   /* Packets */
    AddInt(10000000, 8);            /* Play duration */
    AddInt(10000000, 8);            /* Send duration */
    AddInt(0, 8);                   /* Preroll */
    AddInt(2, 4);                   /* Seekable */
    AddInt(1024, 4);
    AddInt(1024, 4);
    AddInt(64000, 4);

    AddObject(&ExtensionGuid, 22);
    Add(&ExtensionReserved, 16);
    AddInt(6, 2);
    AddInt(0, 4);

    AddObject(&StreamGuid, 54 + 18);
    Add(&AudioGuid, 16);
    Add(&NoCorrection, 16);
    AddInt(0, 8);
    AddInt(18, 4);
    AddInt(0, 4);
    AddInt(1 | StreamFlags, 2);
    AddInt(0, 4);
    AddInt(1, 2);                   /* WAVEFORMATEX */
    AddInt(1, 2);
    AddInt(8000, 4);
    AddInt(8000, 4);
    AddInt(1, 2);
    AddInt(8, 2);
    AddInt(0, 2);

    if (Extra)
    {
        AddObject(Extra, ExtraSize);
        Add(Zero, ExtraSize);
    }

    HeaderSize = g_Size;
    memcpy(g_Data + 16, &HeaderSize, 8);

    AddObject(&DataGuid, 26);
    Add(&FileGuid, 16);
    AddInt(0, 8);
    AddInt(0x0101, 2);
    HeaderSize = g_Size;
    memcpy(g_Data + 30 + 24 + 16, &HeaderSize, 8);
}

static void WriteTestFile(PCSTR Name, DWORD Size)
{
    HANDLE File;
    DWORD Written;

    File = CreateFileW(g_Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s: cannot create the file\n", Name);
    WriteFile(File, g_Data, Size, &Written, NULL);
    CloseHandle(File);
}

/* Windows fails for files that are neither Windows Media files nor named .mp3 */
static void CheckOther(PCSTR Name, DWORD Size)
{
    BOOL Protected = 0xcc;
    HRESULT hr;

    WriteTestFile(Name, Size);
    hr = WMIsContentProtected(g_Path, &Protected);
    ok(hr == S_FALSE || broken(hr == NS_E_INVALID_DATA), "%s: got hr 0x%lx\n", Name, hr);
    ok(Protected == (hr != S_FALSE), "%s: got protected %d\n", Name, Protected);
    ok(DeleteFileW(g_Path), "%s: the file is still open, error %lu\n", Name, GetLastError());
}

static void Check(PCSTR Name, DWORD Size, HRESULT Expected, BOOL ExpectedProtected)
{
    BOOL Protected = 0xcc;
    HRESULT hr;

    WriteTestFile(Name, Size);
    hr = WMIsContentProtected(g_Path, &Protected);
    ok(hr == Expected, "%s: got hr 0x%lx\n", Name, hr);
    ok(Protected == ExpectedProtected, "%s: got protected %d\n", Name, Protected);
    ok(DeleteFileW(g_Path), "%s: the file is still open, error %lu\n", Name, GetLastError());
}

START_TEST(WMIsContentProtected)
{
    static const BYTE Mp3Frame[4] = { 0xff, 0xfb, 0x90, 0x00 };
    WCHAR Directory[MAX_PATH];
    BOOL Protected;
    HRESULT hr;

    CoInitialize(NULL);
    GetTempPathW(_countof(Directory), Directory);
    wsprintfW(g_Path, L"%swmvprot.wma", Directory);
    DeleteFileW(g_Path);

    Protected = 0xcc;
    hr = WMIsContentProtected(g_Path, &Protected);
    ok(hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), "Got hr 0x%lx\n", hr);
    ok(Protected == TRUE, "Got protected %d\n", Protected);
    hr = WMIsContentProtected(NULL, &Protected);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    hr = WMIsContentProtected(g_Path, NULL);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);

    MakeFile(0, NULL, 0);
    Check("Plain", g_Size, S_FALSE, FALSE);
    MakeFile(0x8000, NULL, 0);
    Check("Stream flag alone", g_Size, S_FALSE, FALSE);
    MakeFile(0, &EncryptionGuid, 16);
    Check("Encryption object", g_Size, S_OK, TRUE);
    MakeFile(0x8000, &EncryptionGuid, 16);
    Check("Encrypted stream and object", g_Size, S_OK, TRUE);

    MakeFile(0, NULL, 0);
    Check("Short header", 60, NS_E_INVALID_DATA, TRUE);
    CheckOther("Short object", 10);
    CheckOther("Empty", 0);
    memset(g_Data, 0, sizeof(g_Data));
    CheckOther("Zeroes", sizeof(g_Data));
    memcpy(g_Data, Mp3Frame, sizeof(Mp3Frame));
    CheckOther("MP3 under another name", sizeof(g_Data));

    CoUninitialize();
}
