/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The MIDI mapper sends messages without a status byte to their port (dll/win32/winmm/midimap/midimap.c)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef int BOOL, LONG;
typedef unsigned int DWORD, MMRESULT;
typedef unsigned short WORD, WCHAR;
typedef unsigned char BYTE, *LPBYTE;
typedef uintptr_t DWORD_PTR;
typedef void *HMIDIOUT;
typedef struct { DWORD_PTR dwCallback, dwInstance; } MIDIOPENDESC;

#define TRUE 1
#define FALSE 0
#define MAXPNAMELEN 32
#define MMSYSERR_NOERROR 0
#define MMSYSERR_ERROR 1
#define LOWORD(l) ((WORD)(l))
#define LOBYTE(w) ((BYTE)(w))
#define HIBYTE(w) ((BYTE)((w) >> 8))
#define TRACE(...) ((void)0)
#define FIXME(...) ((void)0)

static unsigned Checks, Failures, Sent;
static struct { HMIDIOUT Port; DWORD Message; } Log[32];

static BOOL IsBadReadPtr(const void *Pointer, size_t Size) { return Pointer == NULL || Size == 0; }

static MMRESULT midiOutShortMsg(HMIDIOUT Port, DWORD Message)
{
    Log[Sent].Port = Port;
    Log[Sent++].Message = Message;
    return MMSYSERR_NOERROR;
}

#include "winmm_midimap_code.h"

static MIDIOUTPORT Ports[2];
static MIDIMAPDATA Map;

static void Start(void)
{
    unsigned Channel;

    memset(&Map, 0, sizeof(Map));
    Map.self = &Map;
    for (Channel = 0; Channel < 16; Channel++)
    {
        Ports[0].aChn[Channel] = Ports[1].aChn[Channel] = Channel;
        Map.ChannelMap[Channel] = &Ports[Channel == 9];
    }
    Ports[0].hMidi = &Ports[0];
    Ports[1].hMidi = &Ports[1];
    Sent = 0;
}

static void Expect(int Line, unsigned Index, unsigned Port, DWORD Message)
{
    Checks++;
    if (Index < Sent && Log[Index].Port == &Ports[Port] && (Log[Index].Message & 0xFFFFFF) == Message)
        return;
    Failures++;
    if (Index < Sent)
        printf("line %d: message %u is %x\n", Line, Index, Log[Index].Message);
    else
        printf("line %d: message %u was not sent\n", Line, Index);
}

static void ExpectCount(int Line, unsigned Count)
{
    Checks++;
    if (Sent == Count)
        return;
    Failures++;
    printf("line %d: %u messages were sent, not %u\n", Line, Sent, Count);
}

int main(void)
{
    Start();
    modData(&Map, 0x403C90);
    modData(&Map, 0x403E);
    modData(&Map, 0x3E);
    Expect(__LINE__, 0, 0, 0x403C90);
    Expect(__LINE__, 1, 0, 0x403E90);
    Expect(__LINE__, 2, 0, 0x003E90);
    ExpectCount(__LINE__, 3);

    Start();
    modData(&Map, 0x7F2499);
    modData(&Map, 0x7F26);
    modData(&Map, 0x05C3);
    modData(&Map, 0x07);
    Expect(__LINE__, 1, 1, 0x7F2699);
    Expect(__LINE__, 3, 0, 0x0007C3);
    ExpectCount(__LINE__, 4);

    /* A real-time message keeps the status, a system common message ends it */
    Start();
    modData(&Map, 0x403C91);
    modData(&Map, 0xF8);
    modData(&Map, 0x403E);
    Expect(__LINE__, 1, 0, 0xF8);
    Expect(__LINE__, 2, 1, 0xF8);
    Expect(__LINE__, 3, 0, 0x403E91);
    modData(&Map, 0xF6);
    ExpectCount(__LINE__, 6);
    modData(&Map, 0x403E);
    ExpectCount(__LINE__, 6);

    Start();
    modData(&Map, 0x403E);
    ExpectCount(__LINE__, 0);

    /* The status counts even when its own channel has no port */
    Start();
    Map.ChannelMap[4] = NULL;
    modData(&Map, 0x403C90);
    modData(&Map, 0x403C94);
    modData(&Map, 0x403E);
    ExpectCount(__LINE__, 1);

    /* A message for the whole system does not depend on the channel its low bits would name */
    Start();
    Map.ChannelMap[8] = NULL;
    modData(&Map, 0xF8);
    ExpectCount(__LINE__, 2);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
