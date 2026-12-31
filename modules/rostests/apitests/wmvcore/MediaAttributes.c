/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Test for the attributes that are stored in a media file
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <objbase.h>
#include <wmsdk.h>
#include <asferr.h>
#include <nserror.h>

/* The attributes that every file has come first */
#define FIRST_STORED 21

/* Not compared, because the value has pointers */
#define SIZE_ONLY 0x80000000

typedef struct _EXPECTED
{
    PCWSTR Name;
    WMT_ATTR_DATATYPE Type;
    const void *Value;
    DWORD Size;
    BOOL Hidden;
} EXPECTED;

#define STRING_ENTRY(Name, Value) { Name, WMT_TYPE_STRING, Value, sizeof(Value) }

static WCHAR g_Path[MAX_PATH];
static BYTE g_Tag[256 * 1024];
static DWORD g_TagSize;
static BYTE g_Value[128 * 1024];

static void Append(const void *Data, DWORD Size)
{
    CopyMemory(g_Tag + g_TagSize, Data, Size);
    g_TagSize += Size;
}

static void AppendWord(WORD Value)
{
    Append(&Value, sizeof(Value));
}

static void AppendDword(DWORD Value)
{
    Append(&Value, sizeof(Value));
}

static void StartTag(BYTE Version, BYTE Flags)
{
    BYTE Header[10] = { 'I', 'D', '3', Version, 0, Flags };

    g_TagSize = 0;
    Append(Header, sizeof(Header));
}

static void FinishTag(void)
{
    const DWORD Size = g_TagSize - 10;

    g_Tag[6] = (Size >> 21) & 0x7f;
    g_Tag[7] = (Size >> 14) & 0x7f;
    g_Tag[8] = (Size >> 7) & 0x7f;
    g_Tag[9] = Size & 0x7f;
}

static void AppendFrame(PCSTR Id, BYTE Flags, const void *Data, DWORD Size)
{
    const DWORD IdLength = lstrlenA(Id);
    const BYTE BigEndian[4] = { Size >> 24, Size >> 16, Size >> 8, Size };
    const BYTE FlagBytes[2] = { 0, Flags };

    Append(Id, IdLength);
    /* Version 2.2 has short identifiers and sizes, and no flags */
    Append(BigEndian + 4 - IdLength, IdLength);
    if (IdLength == 4)
        Append(FlagBytes, sizeof(FlagBytes));
    Append(Data, Size);
}

static void AppendText(PCSTR Id, PCSTR Text)
{
    CHAR Buffer[128] = { 0 };

    lstrcpyA(Buffer + 1, Text);
    AppendFrame(Id, 0, Buffer, 1 + lstrlenA(Text));
}

static BOOL WriteTestFile(PCWSTR Name, const void *First, DWORD FirstSize, const void *Second, DWORD SecondSize,
                          const void *Third, DWORD ThirdSize)
{
    DWORD Written;
    HANDLE File;

    GetTempPathW(RTL_NUMBER_OF(g_Path), g_Path);
    lstrcatW(g_Path, Name);
    File = CreateFileW(g_Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(File, First, FirstSize, &Written, NULL);
    WriteFile(File, Second, SecondSize, &Written, NULL);
    WriteFile(File, Third, ThirdSize, &Written, NULL);
    CloseHandle(File);
    return TRUE;
}

static const BYTE *GetFileData(UINT Id, DWORD *Size)
{
    HRSRC Resource = FindResourceW(NULL, MAKEINTRESOURCEW(Id), (LPCWSTR)RT_RCDATA);

    *Size = SizeofResource(NULL, Resource);
    return LockResource(LoadResource(NULL, Resource));
}

/* The strings and the data of a structure follow it */
#define CheckPointer(Pointer, Size) CheckPointer_(__LINE__, Pointer, Size)
static BOOL CheckPointer_(int Line, const void *Pointer, DWORD Size)
{
    const BOOL Inside = (const BYTE *)Pointer >= g_Value && (const BYTE *)Pointer < g_Value + Size;

    ok_(__FILE__, Line)(Inside, "Pointer %p is outside of %p, %lu bytes\n", Pointer, g_Value, Size);
    return Inside;
}

static void CheckPicture(IWMHeaderInfo3 *Info, WORD Index, BYTE Type, PCWSTR Mime, PCWSTR Description,
                         const void *Data, DWORD DataSize)
{
    const DWORD ExpectedSize = sizeof(WM_PICTURE) + (lstrlenW(Mime) + lstrlenW(Description) + 2) * sizeof(WCHAR) + DataSize;
    const WM_PICTURE *Picture = (const WM_PICTURE *)g_Value;
    WORD NameLength = 0, Language;
    DWORD Size = sizeof(g_Value);
    WMT_ATTR_DATATYPE DataType;
    HRESULT hr;

    FillMemory(g_Value, sizeof(g_Value), 0xcc);
    hr = IWMHeaderInfo3_GetAttributeByIndexEx(Info, 0xffff, Index, NULL, &NameLength, &DataType, &Language, g_Value, &Size);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(Size == ExpectedSize, "Got size %lu, expected %lu\n", Size, ExpectedSize);
    if (hr != S_OK || !CheckPointer(Picture->pwszMIMEType, Size) || !CheckPointer(Picture->pwszDescription, Size)
        || !CheckPointer(Picture->pbData, Size))
        return;
    ok(Picture->bPictureType == Type, "Got type %u\n", Picture->bPictureType);
    ok(!lstrcmpW(Picture->pwszMIMEType, Mime), "Got type %S\n", Picture->pwszMIMEType);
    ok(!lstrcmpW(Picture->pwszDescription, Description), "Got description %S\n", Picture->pwszDescription);
    ok(Picture->dwDataLen == DataSize, "Got length %lu\n", Picture->dwDataLen);
    ok(!memcmp(Picture->pbData, Data, DataSize), "Got other data\n");
}

static void CheckStringPair(IWMHeaderInfo3 *Info, WORD Index, PCWSTR First, PCWSTR Second)
{
    const WM_USER_TEXT *Pair = (const WM_USER_TEXT *)g_Value;
    WORD NameLength = 0, Language;
    DWORD Size = sizeof(g_Value);
    WMT_ATTR_DATATYPE Type;
    HRESULT hr;

    hr = IWMHeaderInfo3_GetAttributeByIndexEx(Info, 0xffff, Index, NULL, &NameLength, &Type, &Language, g_Value, &Size);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (hr != S_OK || !CheckPointer(Pair->pwszDescription, Size) || !CheckPointer(Pair->pwszText, Size))
        return;
    ok(!lstrcmpW(Pair->pwszDescription, First), "Got %S\n", Pair->pwszDescription);
    ok(!lstrcmpW(Pair->pwszText, Second), "Got %S\n", Pair->pwszText);
}

/* Native describes the streams between the tags of version 2 and version 1 */
static BOOL IsStreamEntry(IWMHeaderInfo3 *Info, WORD Index)
{
    static const PCWSTR Names[] = { L"WM/StreamTypeInfo", L"IsVBR", L"WM/PeakBitrate" };
    WMT_ATTR_DATATYPE Type;
    WCHAR Name[64] = { 0 };
    WORD NameLength = RTL_NUMBER_OF(Name), Language;
    DWORD Size = 0;
    ULONG i;

    IWMHeaderInfo3_GetAttributeByIndexEx(Info, 0xffff, Index, Name, &NameLength, &Type, &Language, NULL, &Size);
    for (i = 0; i < RTL_NUMBER_OF(Names); ++i)
        if (!lstrcmpW(Name, Names[i]))
            return TRUE;
    return FALSE;
}

/* Both sets of methods list the entries, but the older one leaves some out */
static void CheckEntries_(int Line, IWMHeaderInfo3 *Info, const EXPECTED *Expected, ULONG Count)
{
    WMT_ATTR_DATATYPE Type;
    WORD NameLength, Language, Stream, ShortSize, Index = FIRST_STORED, OldIndex = FIRST_STORED;
    WCHAR Name[64];
    DWORD Size;
    HRESULT hr;
    ULONG i;

    for (i = 0; i < Count; ++i)
    {
        const DWORD ExpectedSize = Expected[i].Size & ~SIZE_ONLY;

        while (IsStreamEntry(Info, Index))
            ++Index;

        Name[0] = 0;
        NameLength = RTL_NUMBER_OF(Name);
        Size = sizeof(g_Value);
        Type = 0x55;
        Language = 0x55;
        hr = IWMHeaderInfo3_GetAttributeByIndexEx(Info, 0xffff, Index++, Name, &NameLength, &Type, &Language,
                                                  g_Value, &Size);
        ok_(__FILE__, Line)(hr == S_OK, "%lu: got hr 0x%lx\n", i, hr);
        ok_(__FILE__, Line)(!lstrcmpW(Name, Expected[i].Name), "%lu: got %S, expected %S\n", i, Name, Expected[i].Name);
        ok_(__FILE__, Line)(NameLength == lstrlenW(Name) + 1, "%lu: got name length %u\n", i, NameLength);
        ok_(__FILE__, Line)(Type == Expected[i].Type, "%lu: got type %d\n", i, Type);
        ok_(__FILE__, Line)(Language == 0, "%lu: got language %u\n", i, Language);
        ok_(__FILE__, Line)(Size == ExpectedSize, "%lu: got size %lu, expected %lu\n", i, Size, ExpectedSize);
        if (!(Expected[i].Size & SIZE_ONLY) && Size == ExpectedSize)
            ok_(__FILE__, Line)(!memcmp(g_Value, Expected[i].Value, Size), "%lu: got another value\n", i);

        if (Expected[i].Hidden)
            continue;
        Name[0] = 0;
        NameLength = RTL_NUMBER_OF(Name);
        ShortSize = 0xffff;
        Stream = 0;
        Type = 0x55;
        hr = IWMHeaderInfo3_GetAttributeByIndex(Info, OldIndex++, &Stream, Name, &NameLength, &Type, g_Value, &ShortSize);
        ok_(__FILE__, Line)(hr == S_OK, "%lu: got hr 0x%lx\n", i, hr);
        ok_(__FILE__, Line)(!lstrcmpW(Name, Expected[i].Name), "%lu: got %S, expected %S\n", i, Name, Expected[i].Name);
        ok_(__FILE__, Line)(Type == Expected[i].Type, "%lu: got type %d\n", i, Type);
        ok_(__FILE__, Line)(ShortSize == ExpectedSize, "%lu: got size %u\n", i, ShortSize);
    }
}
#define CheckEntries(Info, Expected) CheckEntries_(__LINE__, Info, Expected, RTL_NUMBER_OF(Expected))

static BOOL GetFlag(IWMHeaderInfo3 *Info, PCWSTR Name)
{
    WMT_ATTR_DATATYPE Type;
    WORD Stream = 0, Size = sizeof(BOOL);
    BOOL Value = 0x55;
    HRESULT hr;

    hr = IWMHeaderInfo3_GetAttributeByName(Info, &Stream, Name, &Type, (BYTE *)&Value, &Size);
    ok(hr == S_OK, "%S: got hr 0x%lx\n", Name, hr);
    return Value;
}

static IWMHeaderInfo3 *OpenInfo(IWMMetadataEditor **Editor)
{
    IWMHeaderInfo3 *Info = NULL;
    HRESULT hr;

    hr = WMCreateEditor(Editor);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (FAILED(hr))
        return NULL;
    hr = IWMMetadataEditor_Open(*Editor, g_Path);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IWMMetadataEditor_QueryInterface(*Editor, &IID_IWMHeaderInfo3, (void **)&Info);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    }
    if (!Info)
        IWMMetadataEditor_Release(*Editor);
    return Info;
}

static void CloseInfo(IWMMetadataEditor *Editor, IWMHeaderInfo3 *Info)
{
    IWMHeaderInfo3_Release(Info);
    IWMMetadataEditor_Close(Editor);
    IWMMetadataEditor_Release(Editor);
    ok(DeleteFileW(g_Path), "The file is still open, error %lu\n", GetLastError());
}

/* The file in the resources has a tag of version 1 at its end, which can be left out */
static IWMHeaderInfo3 *OpenMp3(IWMMetadataEditor **Editor, const void *LastTag)
{
    DWORD Size;
    const BYTE *Data = GetFileData(1, &Size);

    if (!WriteTestFile(L"wmvattr.mp3", g_Tag, g_TagSize, Data, Size - 128, LastTag, LastTag ? 128 : 0))
    {
        skip("Cannot write the test file\n");
        return NULL;
    }
    return OpenInfo(Editor);
}

static void Test_Version3(void)
{
    static const BYTE Utf16Text[] = { 1, 0xff, 0xfe, 'U', 0, 0x3b, 0x26 };
    static const BYTE Comment[] = "\0engabout\0Comment";
    static const BYTE UserText[] = "\0key\0value";
    static const BYTE UserUrl[] = "\0site\0http://b";
    static const BYTE Picture[] = "\0image/png\0\3front\0PNGDATA";
    static const BYTE Rating[] = { 'a', 0, 196, 0, 0, 0, 1 };
    static const BYTE Private[] = "Owner\0\1\2\3";
    static const BYTE Provider[] = "WM/Provider\0A\0M\0\0";
    static const BYTE Level[] = { 'P', 'e', 'a', 'k', 'V', 'a', 'l', 'u', 'e', 0, 1, 2, 0, 0 };
    static const BYTE Class[] = "WM/WMContentID\0\0\1\2\3\4\5\6\7\10\11\12\13\14\15\16\17";
    static const BYTE Grouped[] = { 0x55, 0, 'G' };
    static const DWORD FourStars = 75, Peak = 0x201;
    static const EXPECTED Expected[] =
    {
        { L"Title", WMT_TYPE_STRING, L"U\x263b", 3 * sizeof(WCHAR) },
        STRING_ENTRY(L"Author", L"One"),
        { L"Author", WMT_TYPE_STRING, L"Two", 4 * sizeof(WCHAR), TRUE },
        STRING_ENTRY(L"WM/AlbumTitle", L"A/B"),
        STRING_ENTRY(L"WM/Genre", L"Rock Hard"),
        STRING_ENTRY(L"WM/Year", L"1999"),
        STRING_ENTRY(L"WM/Track", L"3/12"),
        STRING_ENTRY(L"WM/TrackNumber", L"3/12"),
        STRING_ENTRY(L"WM/Language", L"en"),
        STRING_ENTRY(L"ID3/TDAT", L"3112"),
        STRING_ENTRY(L"CopyrightURL", L"http://a"),
        STRING_ENTRY(L"Description", L"Comment"),
        { L"WM/Text", WMT_TYPE_BINARY, NULL, SIZE_ONLY | (sizeof(WM_USER_TEXT) + 10 * sizeof(WCHAR)) },
        { L"WM/UserWebURL", WMT_TYPE_BINARY, NULL, SIZE_ONLY | (sizeof(WM_USER_WEB_URL) + 14 * sizeof(WCHAR)) },
        { L"WM/Picture", WMT_TYPE_BINARY, NULL, SIZE_ONLY | (sizeof(WM_PICTURE) + 16 * sizeof(WCHAR) + 7) },
        { L"WM/SharedUserRating", WMT_TYPE_DWORD, &FourStars, sizeof(FourStars) },
        { L"ID3/PRIV", WMT_TYPE_BINARY, Private, sizeof(Private) - 1 },
        STRING_ENTRY(L"WM/Provider", L"AM"),
        { L"PeakValue", WMT_TYPE_DWORD, &Peak, sizeof(Peak) },
        { L"WM/WMContentID", WMT_TYPE_GUID, Class + 15, sizeof(GUID), TRUE },
        { L"WM/MCDI", WMT_TYPE_BINARY, "\1\2\3", 3 },
        STRING_ENTRY(L"WM/Composer", L"Last"),
    };
    IWMMetadataEditor *Editor;
    IWMHeaderInfo3 *Info;
    WMT_ATTR_DATATYPE Type;
    WORD Stream, Count, CountEx, Size, Indices[4];
    WCHAR Value[16];
    HRESULT hr;

    StartTag(3, 0);
    AppendFrame("TIT2", 0, Utf16Text, sizeof(Utf16Text));
    AppendText("TPE1", "One/Two");
    AppendText("TALB", "A/B");
    AppendText("TCON", "(17)Hard");
    AppendText("TYER", "1999");
    AppendText("TRCK", "3/12");
    AppendText("TLAN", "eng");
    AppendText("TDAT", "3112");
    AppendText("ABCD", "Unknown");
    AppendFrame("WCOP", 0, "http://a", 8);
    AppendFrame("COMM", 0, Comment, sizeof(Comment) - 1);
    AppendFrame("TXXX", 0, UserText, sizeof(UserText) - 1);
    AppendFrame("WXXX", 0, UserUrl, sizeof(UserUrl) - 1);
    AppendFrame("APIC", 0, Picture, sizeof(Picture) - 1);
    AppendFrame("POPM", 0, Rating, sizeof(Rating));
    AppendFrame("PRIV", 0, Private, sizeof(Private) - 1);
    AppendFrame("PRIV", 0, Provider, sizeof(Provider));
    AppendFrame("PRIV", 0, Level, sizeof(Level));
    AppendFrame("PRIV", 0, Class, sizeof(Class) - 1);
    AppendFrame("MCDI", 0, "\1\2\3", 3);
    /* Not read because of its flag */
    AppendFrame("TPUB", 0x20, Grouped, sizeof(Grouped));
    AppendText("TCOM", "Last");
    FinishTag();

    if (!(Info = OpenMp3(&Editor, NULL)))
        return;
    CheckEntries(Info, Expected);
    CheckStringPair(Info, FIRST_STORED + 12, L"key", L"value");
    CheckStringPair(Info, FIRST_STORED + 13, L"site", L"http://b");
    CheckPicture(Info, FIRST_STORED + 14, 3, L"image/png", L"front", "PNGDATA", 7);
    ok(GetFlag(Info, L"HasAttachedImages") == TRUE, "There is no picture\n");

    hr = IWMHeaderInfo3_GetAttributeCount(Info, 0, &Count);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMHeaderInfo3_GetAttributeCountEx(Info, 0, &CountEx);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(CountEx > Count, "Got %u and %u attributes\n", Count, CountEx);

    /* The first one of several is found, by its exact name or not */
    Stream = 0;
    Size = sizeof(Value);
    hr = IWMHeaderInfo3_GetAttributeByName(Info, &Stream, L"Author", &Type, (BYTE *)Value, &Size);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(!lstrcmpW(Value, L"One"), "Got %S\n", Value);
    Size = 2;
    hr = IWMHeaderInfo3_GetAttributeByName(Info, &Stream, L"Author", &Type, (BYTE *)Value, &Size);
    ok(hr == ASF_E_BUFFERTOOSMALL, "Got hr 0x%lx\n", hr);
    ok(Size == 4 * sizeof(WCHAR), "Got size %u\n", Size);
    Size = sizeof(Value);
    hr = IWMHeaderInfo3_GetAttributeByName(Info, &Stream, L"author", &Type, (BYTE *)Value, &Size);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    Count = RTL_NUMBER_OF(Indices);
    hr = IWMHeaderInfo3_GetAttributeIndices(Info, 0xffff, L"Author", NULL, Indices, &Count);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(Count == 2, "Got %u entries\n", Count);
    ok(Indices[0] == FIRST_STORED + 1 && Indices[1] == FIRST_STORED + 2, "Got %u and %u\n", Indices[0], Indices[1]);
    CloseInfo(Editor, Info);
}

static void Test_LargePicture(void)
{
    static BYTE Frame[70014] = "\0image/jpeg\0\3";
    IWMMetadataEditor *Editor;
    IWMHeaderInfo3 *Info;
    WMT_ATTR_DATATYPE Type;
    WORD Stream = 0, ShortSize, NameLength = 0;
    DWORD Size = 0;
    HRESULT hr;

    FillMemory(Frame + 14, sizeof(Frame) - 14, 0x37);
    StartTag(3, 0);
    AppendFrame("APIC", 0, Frame, sizeof(Frame));
    FinishTag();
    if (!(Info = OpenMp3(&Editor, NULL)))
        return;
    CheckPicture(Info, FIRST_STORED, 3, L"image/jpeg", L"", Frame + 14, 70000);

    hr = IWMHeaderInfo3_GetAttributeByIndexEx(Info, 0xffff, FIRST_STORED, NULL, &NameLength, &Type, NULL, NULL, &Size);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(Size > 70000, "Got size %lu\n", Size);
    /* The older methods do not know it, because they return sizes of 16 bits */
    ShortSize = 0xffff;
    hr = IWMHeaderInfo3_GetAttributeByName(Info, &Stream, L"WM/Picture", &Type, g_Value, &ShortSize);
    ok(hr == ASF_E_NOTFOUND, "Got hr 0x%lx\n", hr);
    ok(ShortSize == 0xffff, "Got size %u\n", ShortSize);
    ok(GetFlag(Info, L"HasAttachedImages") == TRUE, "There is no picture\n");
    CloseInfo(Editor, Info);
}

static void Test_OtherVersions(void)
{
    static const BYTE Picture[] = "\0PNG\3x\0DATA";
    static const BYTE Unsynchronized[] = { 1, 0xff, 0, 0xfe, 'U', 0 };
    static const BYTE ExtendedHeader[] = { 0, 0, 0, 6, 0, 0, 0, 0, 0, 0 };
    static const EXPECTED Version2[] =
    {
        STRING_ENTRY(L"Title", L"Old"),
        STRING_ENTRY(L"WM/Genre", L"Remix"),
        { L"WM/Picture", WMT_TYPE_BINARY, NULL, SIZE_ONLY | (sizeof(WM_PICTURE) + 6 * sizeof(WCHAR) + 4) },
    };
    static const EXPECTED Extended[] = { STRING_ENTRY(L"Title", L"Extended") };
    static const EXPECTED Unsync[] = { STRING_ENTRY(L"Title", L"U"), STRING_ENTRY(L"WM/AlbumTitle", L"Next") };
    IWMMetadataEditor *Editor;
    IWMHeaderInfo3 *Info;
    WMT_ATTR_DATATYPE Type;
    WORD Stream = 0, Size = 0;
    HRESULT hr;

    StartTag(2, 0);
    AppendText("TT2", "Old");
    AppendText("TCO", "(RX)");
    AppendFrame("PIC", 0, Picture, sizeof(Picture) - 1);
    FinishTag();
    if ((Info = OpenMp3(&Editor, NULL)))
    {
        CheckEntries(Info, Version2);
        CheckPicture(Info, FIRST_STORED + 2, 3, L"PNG", L"x", "DATA", 4);
        CloseInfo(Editor, Info);
    }

    StartTag(3, 0x40);
    Append(ExtendedHeader, sizeof(ExtendedHeader));
    AppendText("TIT2", "Extended");
    FinishTag();
    if ((Info = OpenMp3(&Editor, NULL)))
    {
        CheckEntries(Info, Extended);
        CloseInfo(Editor, Info);
    }

    /* The size in the frame does not count the null bytes that were added */
    StartTag(3, 0x80);
    AppendFrame("TIT2", 0, Unsynchronized, sizeof(Unsynchronized));
    g_Tag[10 + 7] -= 1;
    AppendText("TALB", "Next");
    FinishTag();
    if ((Info = OpenMp3(&Editor, NULL)))
    {
        CheckEntries(Info, Unsync);
        CloseInfo(Editor, Info);
    }

    /* This version is not read */
    StartTag(4, 0);
    AppendText("TIT2", "New");
    FinishTag();
    if ((Info = OpenMp3(&Editor, NULL)))
    {
        hr = IWMHeaderInfo3_GetAttributeByName(Info, &Stream, L"Title", &Type, NULL, &Size);
        ok(hr == ASF_E_NOTFOUND, "Got hr 0x%lx\n", hr);
        ok(GetFlag(Info, L"HasAttachedImages") == FALSE, "There is a picture\n");
        CloseInfo(Editor, Info);
    }
}

static void Test_Version1(void)
{
    static const EXPECTED OnlyVersion1[] =
    {
        STRING_ENTRY(L"Title", L"First "),
        STRING_ENTRY(L"Author", L"Artist"),
        STRING_ENTRY(L"WM/AlbumTitle", L"Album"),
        STRING_ENTRY(L"WM/Year", L"2001"),
        STRING_ENTRY(L"Description", L"Text"),
        STRING_ENTRY(L"WM/Track", L"9"),
        STRING_ENTRY(L"WM/TrackNumber", L"9"),
        STRING_ENTRY(L"WM/Genre", L"Jazz"),
    };
    static const EXPECTED BothVersions[] =
    {
        STRING_ENTRY(L"WM/AlbumTitle", L"Better"),
        STRING_ENTRY(L"Title", L"First "),
        STRING_ENTRY(L"Author", L"Artist"),
        STRING_ENTRY(L"WM/Year", L"2001"),
        STRING_ENTRY(L"Description", L"Text"),
        STRING_ENTRY(L"WM/Track", L"9"),
        STRING_ENTRY(L"WM/TrackNumber", L"9"),
        STRING_ENTRY(L"WM/Genre", L"Jazz"),
    };
    IWMMetadataEditor *Editor;
    IWMHeaderInfo3 *Info;
    BYTE Tag[128] = "TAG";

    /* Spaces are only removed at the end of a field */
    CopyMemory(Tag + 3, "First ", 6);
    CopyMemory(Tag + 33, "Artist                        ", 30);
    CopyMemory(Tag + 63, "Album", 5);
    CopyMemory(Tag + 93, "2001", 4);
    CopyMemory(Tag + 97, "Text", 4);
    Tag[126] = 9;
    Tag[127] = 8;

    g_TagSize = 0;
    if ((Info = OpenMp3(&Editor, Tag)))
    {
        CheckEntries(Info, OnlyVersion1);
        CloseInfo(Editor, Info);
    }

    StartTag(3, 0);
    AppendText("TALB", "Better");
    FinishTag();
    if ((Info = OpenMp3(&Editor, Tag)))
    {
        CheckEntries(Info, BothVersions);
        CloseInfo(Editor, Info);
    }
}

static void StartObject(const GUID *Id, DWORD *Start)
{
    *Start = g_TagSize;
    Append(Id, sizeof(*Id));
    AppendDword(0);
    AppendDword(0);
}

static void FinishObject(DWORD Start)
{
    *(UNALIGNED DWORD *)(g_Tag + Start + sizeof(GUID)) = g_TagSize - Start;
}

static void AppendAttribute(PCWSTR Name, WORD Type, const void *Value, WORD Size)
{
    const WORD NameSize = (lstrlenW(Name) + 1) * sizeof(WCHAR);

    AppendWord(NameSize);
    Append(Name, NameSize);
    AppendWord(Type);
    AppendWord(Size);
    Append(Value, Size);
}

static void Test_Asf(void)
{
    static const GUID ContentDescription = { 0x75b22633, 0x668e, 0x11cf, { 0xa6, 0xd9, 0x00, 0xaa, 0x00, 0x62, 0xce, 0x6c } };
    static const GUID ExtendedDescription = { 0xd2d0a440, 0xe307, 0x11d2, { 0x97, 0xf0, 0x00, 0xa0, 0xc9, 0x5e, 0xa8, 0x50 } };
    static const GUID Properties = { 0x8cabdca1, 0xa947, 0x11cf, { 0x8e, 0xe4, 0x00, 0xc0, 0x0c, 0x20, 0x53, 0x65 } };
    static const BYTE PictureHeader[] = { 3, 4, 0, 0, 0 };
    static const DWORD Four = 4, One = 1;
    static const QWORD Large = 0x123456789ULL;
    static const WORD Five = 5;
    static const EXPECTED Expected[] =
    {
        STRING_ENTRY(L"Title", L"Song"),
        STRING_ENTRY(L"Author", L""),
        STRING_ENTRY(L"Description", L"Text"),
        STRING_ENTRY(L"WM/AlbumTitle", L"Album"),
        { L"WM/TrackNumber", WMT_TYPE_DWORD, &Four, sizeof(Four) },
        { L"Flag", WMT_TYPE_BOOL, &One, sizeof(One) },
        { L"Large", WMT_TYPE_QWORD, &Large, sizeof(Large) },
        { L"Short", WMT_TYPE_WORD, &Five, sizeof(Five) },
        { L"Data", WMT_TYPE_BINARY, "abc", 3 },
        { L"title", WMT_TYPE_STRING, L"Other", 6 * sizeof(WCHAR), TRUE },
        { L"WM/Picture", WMT_TYPE_BINARY, NULL, SIZE_ONLY | (sizeof(WM_PICTURE) + 14 * sizeof(WCHAR) + 4) },
        { L"WM/Text", WMT_TYPE_BINARY, NULL, SIZE_ONLY | (sizeof(WM_USER_TEXT) + 4 * sizeof(WCHAR)) },
    };
    DWORD FileSize, HeaderSize, NewHeaderSize, Position, ObjectSize, ObjectCount = 0, Start;
    const BYTE *File = GetFileData(2, &FileSize);
    IWMMetadataEditor *Editor;
    IWMHeaderInfo3 *Info;
    BYTE Picture[64];

    /* Replace the descriptions in the header of a file */
    HeaderSize = *(const UNALIGNED DWORD *)(File + 16);
    g_TagSize = 0;
    Append(File, 30);
    for (Position = 30; Position + 24 <= HeaderSize; Position += ObjectSize)
    {
        ObjectSize = *(const UNALIGNED DWORD *)(File + Position + 16);
        if (ObjectSize < 24)
            break;
        if (!memcmp(File + Position, &ContentDescription, sizeof(GUID)) ||
            !memcmp(File + Position, &ExtendedDescription, sizeof(GUID)))
            continue;
        Append(File + Position, ObjectSize);
        ++ObjectCount;
    }

    /* It is listed second, although it comes first */
    StartObject(&ExtendedDescription, &Start);
    AppendWord(9);
    AppendAttribute(L"WM/AlbumTitle", 0, L"Album", sizeof(L"Album"));
    AppendAttribute(L"WM/TrackNumber", 3, &Four, sizeof(Four));
    AppendAttribute(L"Flag", 2, &One, sizeof(One));
    AppendAttribute(L"Large", 4, &Large, sizeof(Large));
    AppendAttribute(L"Short", 5, &Five, sizeof(Five));
    AppendAttribute(L"Data", 1, "abc", 3);
    AppendAttribute(L"title", 0, L"Other", sizeof(L"Other"));
    CopyMemory(Picture, PictureHeader, 5);
    CopyMemory(Picture + 5, L"image/png", sizeof(L"image/png"));
    CopyMemory(Picture + 25, L"pic", sizeof(L"pic"));
    CopyMemory(Picture + 33, "DATA", 4);
    AppendAttribute(L"WM/Picture", 1, Picture, 37);
    AppendAttribute(L"WM/Text", 1, L"a\0b", sizeof(L"a\0b"));
    FinishObject(Start);

    StartObject(&ContentDescription, &Start);
    AppendWord(sizeof(L"Song"));
    AppendWord(sizeof(L""));
    AppendWord(0);
    AppendWord(sizeof(L"Text"));
    AppendWord(0);
    Append(L"Song", sizeof(L"Song"));
    Append(L"", sizeof(L""));
    Append(L"Text", sizeof(L"Text"));
    FinishObject(Start);

    NewHeaderSize = g_TagSize;
    *(UNALIGNED DWORD *)(g_Tag + 16) = NewHeaderSize;
    *(UNALIGNED DWORD *)(g_Tag + 24) = ObjectCount + 2;
    for (Position = 30; Position + 48 <= NewHeaderSize; Position += *(UNALIGNED DWORD *)(g_Tag + Position + 16))
    {
        if (!memcmp(g_Tag + Position, &Properties, sizeof(GUID)))
            *(UNALIGNED DWORD *)(g_Tag + Position + 40) = NewHeaderSize + FileSize - HeaderSize;
    }

    if (!WriteTestFile(L"wmvattr.wmv", g_Tag, g_TagSize, File + HeaderSize, FileSize - HeaderSize, NULL, 0))
    {
        skip("Cannot write the test file\n");
        return;
    }
    if (!(Info = OpenInfo(&Editor)))
        return;
    CheckEntries(Info, Expected);
    CheckPicture(Info, FIRST_STORED + 10, 3, L"image/png", L"pic", "DATA", 4);
    CheckStringPair(Info, FIRST_STORED + 11, L"a", L"b");
    ok(GetFlag(Info, L"HasAttachedImages") == FALSE, "There is a picture\n");
    CloseInfo(Editor, Info);
}

/* Native refuses a file with a broken tag, which is no reason not to play it */
static void Test_BrokenTags(void)
{
    static const EXPECTED Expected[] = { STRING_ENTRY(L"Title", L"Good") };
    IWMMetadataEditor *Editor;
    IWMHeaderInfo3 *Info;

    if (!is_reactos())
    {
        skip("Native does not open the file\n");
        return;
    }

    StartTag(3, 0);
    AppendText("TIT2", "Good");
    AppendText("TALB", "Bad");
    g_Tag[g_TagSize - 4 - 5] = 0x7f;
    FinishTag();
    if ((Info = OpenMp3(&Editor, NULL)))
    {
        CheckEntries(Info, Expected);
        CloseInfo(Editor, Info);
    }
}

START_TEST(MediaAttributes)
{
    CoInitializeEx(NULL, COINIT_MULTITHREADED);

    Test_Version3();
    Test_LargePicture();
    Test_OtherVersions();
    Test_Version1();
    Test_Asf();
    Test_BrokenTags();

    CoUninitialize();
}
