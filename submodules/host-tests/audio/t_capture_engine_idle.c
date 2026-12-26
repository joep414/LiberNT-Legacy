/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The loopback ring takes sound only while a client is there to read it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/audioses/reactos_capture_engine.c"
#include <hostcheck.h>

#define FRAMES 480

static ULONG Signals, Locks;

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Timeout) { Locks++; return WAIT_OBJECT_0; }
BOOL WINAPI ReleaseMutex(HANDLE Handle) { Locks--; return TRUE; }
BOOL WINAPI SetEvent(HANDLE Handle) { Signals++; return TRUE; }
DWORD WINAPI GetCurrentProcessId(void) { return 42; }
void WINAPI EnterCriticalSection(CRITICAL_SECTION *Section) { }
void WINAPI LeaveCriticalSection(CRITICAL_SECTION *Section) { }

static struct shared_capture_region Region;
static struct reactos_shared_capture_sink Endpoint = { .region = &Region };

int main(void)
{
    struct reactos_shared_capture_client Client = { &Endpoint, 3 };
    struct reactos_shared_capture_read_result Result;
    static BYTE Sound[FRAMES * 8], Read[FRAMES * 8], Silence[CAPTURE_RING_FRAMES * 8];
    UINT32 Round;

    Endpoint.format.Format.nBlockAlign = 8;
    FillMemory(Sound, sizeof(Sound), 0x5a);
    Endpoint.client_events[3] = &Client;
    Endpoint.client_event_process_ids[3] = 42;

    Region.write_position = CAPTURE_RING_FRAMES - 100;
    reactos_shared_capture_write(&Endpoint, Sound, FRAMES);
    HOST_CHECK(Region.write_position == CAPTURE_RING_FRAMES - 100 + FRAMES);
    HOST_CHECK_MSG(!memcmp(Region.data, Silence, sizeof(Silence)), "sound is copied although no client can read it");
    HOST_CHECK(!Signals && !Locks);

    Region.clients[3].occupied = TRUE;
    Region.clients[3].process_id = 42;
    Region.write_position = 2 * CAPTURE_RING_FRAMES - 100;
    HOST_CHECK(reactos_shared_capture_start(&Client) == S_OK);
    HOST_CHECK(reactos_shared_capture_read(&Client, Read, FRAMES, &Result) == 0);
    for (Round = 0; Round < 3; ++Round)
    {
        FillMemory(Sound, sizeof(Sound), 0x11 * (Round + 1));
        reactos_shared_capture_write(&Endpoint, Sound, FRAMES);
        HOST_CHECK(Signals == Round + 1);
        HOST_CHECK(reactos_shared_capture_read(&Client, Read, FRAMES, &Result) == FRAMES);
        HOST_CHECK(!memcmp(Read, Sound, sizeof(Sound)) && !Result.discontinuity && !Result.lost_frames);
    }

    Region.clients[3].started = FALSE;
    FillMemory(Sound, sizeof(Sound), 0x77);
    reactos_shared_capture_write(&Endpoint, Sound, FRAMES);
    HOST_CHECK(Signals == 3);
    HOST_CHECK(reactos_shared_capture_read(&Client, Read, FRAMES, &Result) == FRAMES && !memcmp(Read, Sound, sizeof(Sound)));
    HOST_CHECK(!Locks);
    return HOST_CHECK_DONE();
}
