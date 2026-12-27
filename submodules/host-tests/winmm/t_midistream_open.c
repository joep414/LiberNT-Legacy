/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A MIDI stream that fails to open leaves the list of streams (dll/win32/winmm/winmm.c), under ASan
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int BOOL, INT, LONG;
typedef unsigned int UINT, DWORD, MMRESULT, *LPUINT;
typedef unsigned short WORD;
typedef unsigned char BYTE;
typedef unsigned long long ULONGLONG;
typedef uintptr_t DWORD_PTR;
typedef void *HANDLE, *HMIDIOUT, *HMIDISTRM, *HDRVR, *LPVOID;
typedef struct { struct { DWORD_PTR Spare[2]; } *DebugInfo; int Held; } CRITICAL_SECTION;
typedef struct { DWORD dwStreamID; UINT uDeviceID; } MIDIOPENSTRMID;
typedef struct { UINT uDeviceID; } WINE_MLD;
typedef struct { DWORD_PTR dwCallback, dwInstance; MIDIOPENSTRMID rgIds[1]; } MIDIOPENDESC;
typedef struct { WINE_MLD mld; MIDIOPENDESC mod; } WINE_MIDI, *LPWINE_MIDI;
typedef struct midihdr_tag *LPMIDIHDR;
typedef DWORD (*LPTHREAD_START_ROUTINE)(LPVOID);

#define TRUE 1
#define FALSE 0
#define WM_USER 0x0400
#define WINAPI
#define CALLBACK
#define TRACE(...) ((void)0)
#define HIWORD(l) ((WORD)((l) >> 16))
#define MMSYSERR_NOERROR 0
#define MMSYSERR_BADDEVICEID 2
#define MMSYSERR_NOMEM 7
#define MMSYSERR_INVALPARAM 11
#define CALLBACK_NULL 0
#define MODM_OPEN 3
#define MMDRV_MIDIOUT 2
#define MM_MOM_OPEN 0x3C7
#define INFINITE 0xFFFFFFFF
#define THREAD_PRIORITY_TIME_CRITICAL 15
#define RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO 0

#include <wine/rbtree.h>

static CRITICAL_SECTION WINMM_cs;
static WINE_MIDI Device;
static BOOL OutOfMemory;

static void EnterCriticalSection(CRITICAL_SECTION *Section) { Section->Held++; }
static void LeaveCriticalSection(CRITICAL_SECTION *Section) { Section->Held--; }
static void InitializeCriticalSectionEx(CRITICAL_SECTION *Section, DWORD Spin, DWORD Flags) { abort(); }
static HANDLE CreateEventW(void *Security, BOOL Manual, BOOL State, void *Name) { abort(); }
static HANDLE CreateThread(void *Security, size_t Stack, LPTHREAD_START_ROUTINE Start, void *Parameter, DWORD Flags, DWORD *Id) { abort(); }
static void SetThreadPriority(HANDLE Thread, int Priority) { abort(); }
static void WaitForSingleObject(HANDLE Object, DWORD Time) { abort(); }
static void DriverCallback(DWORD_PTR Callback, UINT Flags, HDRVR Driver, UINT Message, DWORD_PTR User, DWORD_PTR First, DWORD_PTR Second) { abort(); }
static MMRESULT WINMM_CheckCallback(DWORD_PTR Callback, DWORD Flags, BOOL Mixer) { return MMSYSERR_NOERROR; }
static void MMDRV_Free(HANDLE Handle, WINE_MLD *Mld) { }
static DWORD MMDRV_Open(WINE_MLD *Mld, UINT Message, DWORD_PTR Parameter, DWORD Flags) { return MMSYSERR_BADDEVICEID; }
static MMRESULT midiStreamClose(HMIDISTRM Stream) { abort(); }
static DWORD MMSYSTEM_MidiStream_Player(LPVOID Parameter) { abort(); }

static LPWINE_MIDI MIDI_OutAlloc(HMIDIOUT *Handle, DWORD_PTR *Callback, DWORD_PTR *Instance, DWORD *Flags, DWORD Count, MIDIOPENSTRMID *Ids)
{
    *Handle = (HMIDIOUT)0x8000;
    return OutOfMemory ? NULL : &Device;
}

#include "winmm_midistream_code.h"

static struct wine_rb_tree wine_midi_streams = { wine_midi_stream_compare };

int main(void)
{
    HMIDISTRM Stream;
    UINT Id = 0;
    int Failures = 0, i;

    for (i = 0; i < 4; i++)
    {
        OutOfMemory = i & 1;
        if (midiStreamOpen(&Stream, &Id, 1, 0, 0, 0) != (OutOfMemory ? MMSYSERR_NOMEM : MMSYSERR_BADDEVICEID))
            Failures++;
        if (wine_midi_streams.root != NULL)
        {
            fprintf(stderr, "open %d left its stream in the list\n", i);
            Failures++;
            wine_midi_streams.root = NULL;
        }
        if (WINMM_cs.Held != 0)
            Failures++;
    }
    printf("%d failures\n", Failures);
    return Failures != 0;
}
