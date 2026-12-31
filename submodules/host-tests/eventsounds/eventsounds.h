/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A PlaySoundW that records what it is asked for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include "hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

typedef int BOOL, INT, HRESULT;
typedef unsigned int UINT, DWORD, *PDWORD;
typedef unsigned short WORD;
typedef unsigned char BYTE, *PBYTE;
typedef uintptr_t WPARAM;
typedef intptr_t LPARAM;
typedef wchar_t WCHAR, *PWSTR;
typedef const wchar_t *PCWSTR, *LPCWSTR;
typedef void *HWND, *HICON, *HMODULE, *HANDLE, *PVOID;
#define VOID void
#define WINAPI
#define TRUE 1
#define FALSE 0
#define UNICODE_NULL L'\0'
#define MAX_PATH 260
#define _In_
#define TRACE(...) ((void)0)
#define ERR(...) ((void)0)
#define FAILED(hr) ((hr) < 0)
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#define SND_ASYNC 1
#define SND_NODEFAULT 2
#define SND_APPLICATION 0x80
#define SND_ALIAS 0x10000

static WCHAR Played[64];
static int Plays;
static DWORD PlayFlags;

static inline BOOL PlaySoundW(LPCWSTR Name, HMODULE Module, DWORD Flags)
{
    wcscpy(Played, Name);
    PlayFlags = Flags;
    Plays++;
    return TRUE;
}

static inline void Expect(const char *What, PCWSTR Name, DWORD Flags = SND_ALIAS | SND_ASYNC | SND_NODEFAULT)
{
    HOST_CHECK_MSG(!wcscmp(Played, Name) && Plays == !!Name[0] && (!Plays || PlayFlags == Flags),
                   "%s: played %d sounds, last '%ls'", What, Plays, Played);
    Played[0] = 0;
    Plays = 0;
}
