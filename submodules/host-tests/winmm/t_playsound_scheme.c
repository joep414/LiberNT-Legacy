/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PlaySound opens the sound the user's scheme sets for an event (dll/win32/winmm/playsound.c), under ASan and UBSan
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef int BOOL, INT, LONG;
typedef unsigned int UINT, DWORD, *LPDWORD, FOURCC, MMRESULT;
typedef unsigned short WORD;
typedef unsigned char *LPBYTE;
typedef uintptr_t DWORD_PTR;
typedef wchar_t WCHAR, *LPWSTR;
typedef const wchar_t *LPCWSTR;
typedef char *LPSTR, *HPSTR;
typedef const char *LPCSTR;
typedef void *LPVOID, *HANDLE, *HMODULE, *HRSRC, *HGLOBAL, *HWAVEOUT, *HMMIO;
typedef struct KEY *HKEY;
typedef struct { WCHAR *Buffer; } UNICODE_STRING;
typedef struct { int Held; } CRITICAL_SECTION;
typedef struct { FOURCC ckid; DWORD cksize; FOURCC fccType; DWORD dwDataOffset, dwFlags; } MMCKINFO;
typedef struct { DWORD dwFlags; FOURCC fccIOProc; LONG cchBuffer; HPSTR pchBuffer; } MMIOINFO;
typedef struct { WORD wFormatTag, nChannels; DWORD nSamplesPerSec, nAvgBytesPerSec; WORD nBlockAlign, wBitsPerSample, cbSize; } *LPWAVEFORMATEX;
typedef struct { WORD wFormatTag, nChannels; DWORD nSamplesPerSec, nAvgBytesPerSec; WORD nBlockAlign, wBitsPerSample; } PCMWAVEFORMAT;
typedef struct { LPSTR lpData; DWORD dwBufferLength, dwBytesRecorded; DWORD_PTR dwUser; DWORD dwFlags, dwLoops; } WAVEHDR, *LPWAVEHDR;

#define TRUE 1
#define FALSE 0
#define WINAPI
#define CALLBACK
#define TRACE(...) ((void)0)
#define WARN(...) ((void)0)
#define ERR(...) ((void)0)
#define FIXME(...) ((void)0)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define HIWORD(l) ((WORD)((DWORD_PTR)(l) >> 16))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define MAX_PATH 260
#define INFINITE 0xFFFFFFFF
#define THREAD_PRIORITY_TIME_CRITICAL 15
#define TOKEN_DUPLICATE 2
#define TOKEN_IMPERSONATE 4
#define TOKEN_QUERY 8
#define KEY_READ 0x20019
#define REG_SZ 1
#define REG_EXPAND_SZ 2
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_MORE_DATA 234
#define RRF_RT_REG_SZ 2
#define RRF_RT_REG_EXPAND_SZ 4
#define RRF_NOEXPAND 0x10000000
#define MMSYSERR_NOERROR 0
#define WAVERR_STILLPLAYING 33
#define WAVE_MAPPER ((UINT)-1)
#define CALLBACK_FUNCTION 0x30000
#define WOM_OPEN 0x3BB
#define WOM_CLOSE 0x3BC
#define WOM_DONE 0x3BD
#define MMIO_READ 0
#define MMIO_DENYWRITE 0x20
#define MMIO_ALLOCBUF 0x10000
#define MMIO_FINDCHUNK 0x10
#define mmioFOURCC(a, b, c, d) ((DWORD)(a) | ((DWORD)(b) << 8) | ((DWORD)(c) << 16) | ((DWORD)(d) << 24))
#define FOURCC_RIFF mmioFOURCC('R', 'I', 'F', 'F')
#define FOURCC_MEM mmioFOURCC('M', 'E', 'M', ' ')
#define SND_SYNC 0
#define SND_ASYNC 1
#define SND_NODEFAULT 2
#define SND_MEMORY 4
#define SND_LOOP 8
#define SND_NOSTOP 0x10
#define SND_PURGE 0x40
#define SND_APPLICATION 0x80
#define SND_ALIAS 0x10000
#define SND_FILENAME 0x20000
#define SND_RESOURCE 0x40004
#define SND_ALIAS_ID 0x110000
#define sndAlias(a, b) ((DWORD_PTR)(DWORD)((a) | ((b) << 8)))
#define SND_ALIAS_SYSTEMASTERISK sndAlias('S', '*')
#define SND_ALIAS_SYSTEMDEFAULT sndAlias('S', 'D')
#define SND_ALIAS_SYSTEMEXCLAMATION sndAlias('S', '!')
#define SND_ALIAS_SYSTEMEXIT sndAlias('S', 'E')
#define SND_ALIAS_SYSTEMHAND sndAlias('S', 'H')
#define SND_ALIAS_SYSTEMQUESTION sndAlias('S', '?')
#define SND_ALIAS_SYSTEMSTART sndAlias('S', 'S')
#define SND_ALIAS_SYSTEMWELCOME sndAlias('S', 'W')

#define APPS L"AppEvents\\Schemes\\Apps\\"
#define LONG_DIR L"D:\\0123456789012345678901234567890123456789\\0123456789012345678901234567890123456789\\0123456789012345678901234567890123456789\\"

enum HIVE { SystemHive, UserHive };
struct KEY { enum HIVE Hive; WCHAR Path[256]; };
struct VALUE { enum HIVE Hive; LPCWSTR Key; DWORD Type; LPCWSTR Data; };

static const struct VALUE Registry[] =
{
    { SystemHive, APPS L".Default\\SystemExclamation\\.Current", REG_EXPAND_SZ, L"%SystemRoot%\\media\\Stock.wav" },
    { SystemHive, APPS L".Default\\SystemExclamation\\.Default", REG_EXPAND_SZ, L"%SystemRoot%\\media\\Stock.wav" },
    { UserHive, APPS L".Default\\.Default\\.Current", REG_EXPAND_SZ, L"%SystemRoot%\\media\\Beep.wav" },
    { UserHive, APPS L".Default\\.Default\\.Default", REG_EXPAND_SZ, L"%SystemRoot%\\media\\Beep.wav" },
    { UserHive, APPS L".Default\\SystemExclamation\\.Current", REG_EXPAND_SZ, L"%SystemRoot%\\media\\Chosen.wav" },
    { UserHive, APPS L".Default\\SystemExclamation\\.Default", REG_EXPAND_SZ, L"%SystemRoot%\\media\\Stock.wav" },
    { UserHive, APPS L".Default\\SystemHand\\.Current", REG_EXPAND_SZ, L"%USERPROFILE%\\Own.wav" },
    { UserHive, APPS L".Default\\SystemHand\\.Default", REG_EXPAND_SZ, L"%SystemRoot%\\media\\Stock.wav" },
    { UserHive, APPS L".Default\\SystemQuestion\\.Current", REG_EXPAND_SZ, L"" },
    { UserHive, APPS L".Default\\SystemQuestion\\.Default", REG_EXPAND_SZ, L"%SystemRoot%\\media\\Stock.wav" },
    { UserHive, APPS L".Default\\SystemStart\\.Current", REG_SZ, L"D:\\%SystemRoot%.wav" },
    { UserHive, APPS L".Default\\SystemExit\\.Current", REG_SZ, LONG_DIR L"Long.wav" },
    { UserHive, APPS L"Player\\Track\\.Current", REG_EXPAND_SZ, L"%SystemRoot%\\media\\Chosen.wav" },
};

static const LPCWSTR Files[] =
{
    L"C:\\LiberNT\\media\\Stock.wav", L"C:\\LiberNT\\media\\Beep.wav", L"C:\\LiberNT\\media\\Chosen.wav",
    L"C:\\Users\\Me\\Own.wav", L"D:\\%SystemRoot%.wav", LONG_DIR L"Long.wav",
};

static CRITICAL_SECTION WINMM_cs;
static HANDLE psLastEvent;
static BOOL InWinlogon, Impersonating;
static int OpenKeys, OpenSounds, OpenTokens, Threads, Checks, Failures;
static WCHAR Opened[MAX_PATH];

static enum HIVE ThreadHive(void) { return InWinlogon && !Impersonating ? SystemHive : UserHive; }
static LPCWSTR Profile(BOOL User) { return User ? L"C:\\Users\\Me" : L"C:\\LiberNT\\system32\\config\\systemprofile"; }

static HKEY NewKey(enum HIVE Hive, LPCWSTR Path)
{
    HKEY Key = calloc(1, sizeof(*Key));

    Key->Hive = Hive;
    wcscpy(Key->Path, Path);
    OpenKeys++;
    return Key;
}

#define HKEY_CURRENT_USER ((HKEY)(uintptr_t)0x80000001)

static LONG RegCloseKey(HKEY Key) { OpenKeys--; free(Key); return 0; }
static __attribute__((unused)) LONG RegOpenCurrentUser(DWORD Access, HKEY *Key) { *Key = NewKey(ThreadHive(), L""); return 0; }

static LONG RegOpenKeyW(HKEY Parent, LPCWSTR Name, HKEY *Key)
{
    enum HIVE Hive = Parent == HKEY_CURRENT_USER ? (InWinlogon ? SystemHive : UserHive) : Parent->Hive;
    WCHAR Path[256];
    size_t i, Length;

    swprintf(Path, ARRAY_SIZE(Path), L"%ls%ls%ls", Parent == HKEY_CURRENT_USER ? L"" : Parent->Path,
             Parent == HKEY_CURRENT_USER || !Parent->Path[0] ? L"" : L"\\", Name);
    Length = wcslen(Path);
    for (i = 0; i < ARRAY_SIZE(Registry); i++)
    {
        if (Registry[i].Hive == Hive && !wcsncasecmp(Registry[i].Key, Path, Length) &&
            (!Registry[i].Key[Length] || Registry[i].Key[Length] == L'\\'))
        {
            *Key = NewKey(Hive, Path);
            return 0;
        }
    }
    return ERROR_FILE_NOT_FOUND;
}

static LONG RegQueryValueExW(HKEY Key, LPCWSTR Name, DWORD *Reserved, DWORD *Type, LPBYTE Data, DWORD *Size)
{
    size_t i, Bytes;

    for (i = 0; i < ARRAY_SIZE(Registry); i++)
    {
        if (Registry[i].Hive != Key->Hive || wcscasecmp(Registry[i].Key, Key->Path))
            continue;
        Bytes = (wcslen(Registry[i].Data) + 1) * sizeof(WCHAR);
        if (*Size < Bytes)
        {
            *Size = Bytes;
            return ERROR_MORE_DATA;
        }
        memcpy(Data, Registry[i].Data, Bytes);
        *Size = Bytes;
        *Type = Registry[i].Type;
        return 0;
    }
    return ERROR_FILE_NOT_FOUND;
}

static __attribute__((unused)) LONG RegGetValueW(HKEY Key, LPCWSTR SubKey, LPCWSTR Name, DWORD Flags, DWORD *Type, void *Data, DWORD *Size)
{
    LONG Error;
    HKEY Child;

    if (Flags != (RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND))
        abort();
    if ((Error = RegOpenKeyW(Key, SubKey, &Child)))
        return Error;
    Error = RegQueryValueExW(Child, Name, NULL, Type, Data, Size);
    RegCloseKey(Child);
    return Error;
}

static DWORD Expand(LPCWSTR Source, LPWSTR Target, DWORD Size, BOOL User)
{
    static const LPCWSTR Root = L"%SystemRoot%", Home = L"%USERPROFILE%";
    WCHAR Text[1024];
    int Length;

    if (!wcsncasecmp(Source, Root, wcslen(Root)))
        Length = swprintf(Text, ARRAY_SIZE(Text), L"C:\\LiberNT%ls", Source + wcslen(Root));
    else if (!wcsncasecmp(Source, Home, wcslen(Home)))
        Length = swprintf(Text, ARRAY_SIZE(Text), L"%ls%ls", Profile(User), Source + wcslen(Home));
    else
        Length = swprintf(Text, ARRAY_SIZE(Text), L"%ls", Source);
    if ((DWORD)Length < Size)
        wcscpy(Target, Text);
    return Length + 1;
}

static __attribute__((unused)) DWORD ExpandEnvironmentStringsW(LPCWSTR Source, LPWSTR Target, DWORD Size)
{
    return Expand(Source, Target, Size, !InWinlogon);
}

static __attribute__((unused)) BOOL ExpandEnvironmentStringsForUserW(HANDLE Token, LPCWSTR Source, LPWSTR Target, DWORD Size)
{
    return Expand(Source, Target, Size, Token != NULL) <= Size;
}

static __attribute__((unused)) HANDLE GetCurrentThread(void) { return NULL; }

static __attribute__((unused)) BOOL OpenThreadToken(HANDLE Thread, DWORD Access, BOOL AsSelf, HANDLE *Token)
{
    if (!Impersonating)
        return FALSE;
    *Token = &OpenTokens;
    OpenTokens++;
    return TRUE;
}

static HMMIO mmioOpenW(LPWSTR Name, MMIOINFO *Info, DWORD Flags)
{
    size_t i;

    if (!Name)
        abort();
    for (i = 0; i < ARRAY_SIZE(Files); i++)
    {
        if (!wcscasecmp(Files[i], Name))
        {
            wcscpy(Opened, Name);
            OpenSounds++;
            return &OpenSounds;
        }
    }
    return NULL;
}

static HANDLE CreateThread(void *Security, size_t Stack, DWORD (*Start)(LPVOID), LPVOID Parameter, DWORD Flags, DWORD *Id)
{
    BOOL Caller = Impersonating;

    Impersonating = FALSE;
    Threads++;
    Start(Parameter);
    Impersonating = Caller;
    return &Threads;
}

static BOOL CloseHandle(HANDLE Handle)
{
    if (Handle == &OpenTokens)
        OpenTokens--;
    return TRUE;
}

static DWORD GetModuleFileNameW(HMODULE Module, LPWSTR Name, DWORD Size) { wcscpy(Name, L"C:\\Apps\\Player.exe"); return wcslen(Name); }
static DWORD GetProfileStringW(LPCWSTR Section, LPCWSTR Name, LPCWSTR Default, LPWSTR Text, DWORD Size) { Text[0] = 0; return 0; }
static DWORD SearchPathW(LPCWSTR Path, LPCWSTR Name, LPCWSTR Extension, DWORD Size, LPWSTR Text, LPWSTR *Part) { return 0; }
static int lstrlenW(LPCWSTR Text) { return wcslen(Text); }
static __attribute__((unused)) int lstrcmpiW(LPCWSTR First, LPCWSTR Second) { return wcscasecmp(First, Second); }
static void EnterCriticalSection(CRITICAL_SECTION *Section) { Section->Held++; }
static void LeaveCriticalSection(CRITICAL_SECTION *Section) { Section->Held--; }
static LONG InterlockedIncrement(LONG *Value) { return ++*Value; }
static LONG InterlockedDecrement(LONG *Value) { return --*Value; }
static BOOL SetEvent(HANDLE Event) { return TRUE; }
static BOOL ResetEvent(HANDLE Event) { return TRUE; }
static DWORD WaitForSingleObject(HANDLE Object, DWORD Time);
static BOOL SetThreadPriority(HANDLE Thread, int Priority) { return TRUE; }
static void Sleep(DWORD Time) { abort(); }
static BOOL RtlCreateUnicodeStringFromAsciiz(UNICODE_STRING *Target, LPCSTR Source) { abort(); }
static void RtlFreeUnicodeString(UNICODE_STRING *String) { abort(); }
static HRSRC FindResourceW(HMODULE Module, LPCWSTR Name, LPCWSTR Type) { return NULL; }
static HGLOBAL LoadResource(HMODULE Module, HRSRC Resource) { return NULL; }
static LPVOID LockResource(HGLOBAL Resource) { return NULL; }
static BOOL FreeResource(HGLOBAL Resource) { return TRUE; }
static HANDLE CreateEventW(void *Security, BOOL Manual, BOOL State, LPCWSTR Name) { abort(); }
static MMRESULT mmioDescend(HMMIO Sound, MMCKINFO *Chunk, const MMCKINFO *Parent, UINT Flags) { return 1; }
static MMRESULT mmioAscend(HMMIO Sound, MMCKINFO *Chunk, UINT Flags) { abort(); }
static LONG mmioRead(HMMIO Sound, HPSTR Data, LONG Size) { abort(); }
static LONG mmioSeek(HMMIO Sound, LONG Offset, int Origin) { abort(); }
static MMRESULT mmioClose(HMMIO Sound, UINT Flags) { OpenSounds--; return 0; }
static MMRESULT waveOutOpen(HWAVEOUT *Wave, UINT Device, LPWAVEFORMATEX Format, DWORD_PTR Callback, DWORD_PTR Instance, DWORD Flags) { abort(); }
static MMRESULT waveOutPrepareHeader(HWAVEOUT Wave, WAVEHDR *Header, UINT Size) { abort(); }
static MMRESULT waveOutUnprepareHeader(HWAVEOUT Wave, WAVEHDR *Header, UINT Size) { abort(); }
static MMRESULT waveOutWrite(HWAVEOUT Wave, WAVEHDR *Header, UINT Size) { abort(); }
static MMRESULT waveOutReset(HWAVEOUT Wave) { abort(); }
static MMRESULT waveOutClose(HWAVEOUT Wave) { abort(); }

#include "winmm_playsound_code.h"

static BOOL Stopped;

static DWORD WaitForSingleObject(HANDLE Object, DWORD Time)
{
    Stopped = TRUE;
    PlaySoundCurrent = NULL;
    return 0;
}

static void ExpectWhilePlaying(const char *What, LPCWSTR Sound, DWORD Flags, BOOL Stops)
{
    static WINE_PLAYSOUND Playing;
    BOOL Kept;

    Stopped = FALSE;
    PlaySoundCurrent = &Playing;
    PlaySoundW(Sound, NULL, Flags);
    Kept = PlaySoundCurrent == &Playing;
    PlaySoundCurrent = NULL;
    Checks++;
    if (Stopped != Stops || Kept == Stops || OpenKeys || OpenSounds || WINMM_cs.Held)
    {
        printf("%s: the playing sound was %s\n", What, Stopped || !Kept ? "stopped" : "kept");
        Failures++;
        OpenKeys = OpenSounds = 0;
    }
}

static void Expect(const char *What, LPCWSTR Sound, DWORD Flags, LPCWSTR File)
{
    Opened[0] = 0;
    Threads = 0;
    PlaySoundW(Sound, NULL, Flags);
    Checks++;
    if (wcscmp(Opened, File))
    {
        printf("%s: opened '%ls', expected '%ls'\n", What, Opened, File);
        Failures++;
    }
    Checks++;
    if (OpenKeys || OpenSounds || OpenTokens || WINMM_cs.Held || PlaySoundCurrent || Threads != (File[0] && (Flags & SND_ASYNC)))
    {
        printf("%s: left %d keys, %d sounds, %d tokens open, %d threads\n", What, OpenKeys, OpenSounds, OpenTokens, Threads);
        Failures++;
        OpenKeys = OpenSounds = OpenTokens = 0;
    }
}

int main(void)
{
    static const DWORD Modes[] = { SND_SYNC, SND_ASYNC };
    size_t i;

    for (i = 0; i < ARRAY_SIZE(Modes); i++)
    {
        const DWORD Alias = SND_ALIAS | SND_NODEFAULT | Modes[i];
        const DWORD AliasId = SND_ALIAS_ID | SND_NODEFAULT | Modes[i];

        InWinlogon = Impersonating = FALSE;
        Expect("chosen sound", L"SystemExclamation", Alias, L"C:\\LiberNT\\media\\Chosen.wav");
        Expect("chosen sound by id", (LPCWSTR)SND_ALIAS_SYSTEMEXCLAMATION, AliasId, L"C:\\LiberNT\\media\\Chosen.wav");
        Expect("default beep", L"SystemDefault", Alias, L"C:\\LiberNT\\media\\Beep.wav");
        Expect("default beep by id", (LPCWSTR)SND_ALIAS_SYSTEMDEFAULT, AliasId, L"C:\\LiberNT\\media\\Beep.wav");
        Expect("event set to no sound", L"SystemQuestion", Alias, L"");
        Expect("unknown event", L"Unknown", Alias, L"");
        Expect("path that is not expandable", L"SystemStart", Alias, L"D:\\%SystemRoot%.wav");
        Expect("long path", L"SystemExit", Alias, LONG_DIR L"Long.wav");
        Expect("event of the application", L"Track", Alias | SND_APPLICATION, L"C:\\LiberNT\\media\\Chosen.wav");
        Expect("name without a kind", L"SystemExclamation", SND_NODEFAULT | Modes[i], L"C:\\LiberNT\\media\\Chosen.wav");
        Expect("file", L"C:\\LiberNT\\media\\Stock.wav", SND_FILENAME | SND_NODEFAULT | Modes[i], L"C:\\LiberNT\\media\\Stock.wav");
        Expect("missing file", L"C:\\None.wav", SND_FILENAME | SND_NODEFAULT | Modes[i], L"");
        ExpectWhilePlaying("event with a sound", L"SystemExclamation", Alias, TRUE);
        ExpectWhilePlaying("event with no sound", L"SystemQuestion", Alias, FALSE);
        ExpectWhilePlaying("unknown event while playing", L"Unknown", Alias, FALSE);
        ExpectWhilePlaying("purge", NULL, Modes[i], TRUE);

        InWinlogon = TRUE;
        Expect("no user logged on", L"SystemExclamation", Alias, L"C:\\LiberNT\\media\\Stock.wav");
        Impersonating = TRUE;
        Expect("logged on user", L"SystemExclamation", Alias, L"C:\\LiberNT\\media\\Chosen.wav");
        Expect("profile of the logged on user", L"SystemHand", Alias, L"C:\\Users\\Me\\Own.wav");
    }
    printf("winmm playsound scheme: %d checks, %d failures\n", Checks, Failures);
    fflush(stdout);
    return Failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
