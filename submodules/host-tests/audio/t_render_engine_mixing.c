/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The shared mix reads one client at a time, wakes nobody for nothing and keeps every bit of its output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/audioses/reactos_render_engine.c"
#include <hostcheck.h>
#include "render_engine_pages.h"

#define PERIOD 480
#define RATE 48000
#define STREAMS 3

static struct shared_render_region *Region;
static struct pending_render_chunk Chunks[RENDER_PENDING_CHUNK_CAPACITY];
static struct local_render_endpoint Endpoint;
static HANDLE const Wake = (HANDLE)(ULONG_PTR)0x1000;
static HANDLE const ClientEvent = (HANDLE)(ULONG_PTR)0x2000;
static BYTE Output[PERIOD * RENDER_MAX_FRAME_SIZE], Expected[PERIOD * RENDER_MAX_FRAME_SIZE];
static float Volumes[RENDER_MAX_CHANNELS], ExpectedGain;
static BOOL HardwareVolume;
static ULONG Wakes, ClientWakes, Seed = 1;
static UINT32 Queued;

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Timeout) { return WAIT_OBJECT_0; }
BOOL WINAPI ReleaseMutex(HANDLE Handle) { return TRUE; }
DWORD WINAPI GetCurrentProcessId(void) { return 42; }

BOOL WINAPI SetEvent(HANDLE Handle)
{
    Wakes += Handle == Wake;
    ClientWakes += Handle == ClientEvent;
    return TRUE;
}

static UINT32 Writable(void *Transport) { return PERIOD; }
static UINT32 Period(void *Transport) { return PERIOD; }
static UINT32 LeadPeriods(void *Transport) { return RENDER_PENDING_CHUNK_CAPACITY; }

static BOOL Queue(void *Transport, const BYTE *Data, UINT32 Frames)
{
    CopyMemory(Output, Data, Frames * Endpoint.format.Format.nBlockAlign);
    Queued += Frames;
    return TRUE;
}

static BOOL Gains(void *Transport, float *Gains, WORD Channels)
{
    CopyMemory(Gains, Volumes, Channels * sizeof(*Gains));
    return HardwareVolume;
}

static ULONG Random(void)
{
    Seed = Seed * 1103515245 + 12345;
    return Seed >> 8;
}

static float RandomSample(float Level)
{
    static const ULONG Special[] = { 0x7fc00000, 0xffc00001, 0x7f800000, 0xff800000, 0x49742400, 0x49742401, 0xc9742401,
                                     0x80000000, 0x00000001, 0x3f800000, 0xbf800000, 0x3f7fffff, 0xbf7fffff, 0x30000000, 0xb0000000 };
    float Sample;

    if (Random() % 97 == 0)
    {
        CopyMemory(&Sample, &Special[Random() % ARRAY_SIZE(Special)], sizeof(Sample));
        return Sample;
    }
    return ((float)(Random() % 65536) / 32768.0f - 1.0f) * Level;
}

static void WriteReferenceSample(BYTE *Data, WORD Bits, WORD ValidBits, double Value)
{
    LONG Sample = Value >= 2147483647.0 ? 0x7fffffff : Value <= -2147483648.0 ? -0x7fffffff - 1 : (LONG)Value;
    ULONG Raw = (ULONG)Sample & (0xffffffffu << (32 - ValidBits));
    WORD Byte;

    for (Byte = 0; Byte < Bits / 8; ++Byte)
        Data[Byte] = (BYTE)(Raw >> (32 - Bits + 8 * Byte));
    if (Bits == 8)
        Data[0] ^= 0x80;
}

static void MakeReference(void)
{
    static float Mix[PERIOD * RENDER_MAX_CHANNELS], FrameGains[PERIOD];
    WORD Channels = Endpoint.format.Format.nChannels, Bits = Endpoint.format.Format.wBitsPerSample, Channel;
    float Release = powf(10.0f, 19.0f / (20.0f * RATE)), Attack = powf(10.0f, 20000.0f / (20.0f * RATE));
    UINT32 Frame, Client, i;

    for (Frame = 0; Frame < PERIOD; ++Frame)
    {
        float Peak = 0.0f;

        for (Channel = 0; Channel < Channels; ++Channel)
        {
            float Sum = 0.0f;

            for (Client = 0; Client < RENDER_CLIENT_CAPACITY; ++Client)
            {
                const struct shared_render_slot *Slot = &Region->clients[Client];
                float Sample;

                if (!Slot->occupied || !Slot->started || Frame >= Slot->queued_frames)
                    continue;
                CopyMemory(&Sample, Slot->data + ((Slot->read_frame + Frame) % Slot->capacity_frames * Channels + Channel) * sizeof(Sample),
                           sizeof(Sample));
                Sum += Sample >= -1.0e6f && Sample <= 1.0e6f ? Sample : 0.0f;
            }
            if (!HardwareVolume)
                Sum *= Volumes[Channel];
            Peak = max(Peak, fabsf(Sum));
            Mix[Frame * Channels + Channel] = Sum;
        }
        ExpectedGain = min(ExpectedGain * Release, 1.0f);
        if (Peak * ExpectedGain > 0.985f)
            ExpectedGain = 0.985f / Peak;
        FrameGains[Frame] = ExpectedGain;
    }
    for (Frame = PERIOD - 1; Frame-- > 0;)
        FrameGains[Frame] = min(FrameGains[Frame], FrameGains[Frame + 1] * Attack);
    for (i = 0; i < (UINT32)PERIOD * Channels; ++i)
    {
        float Sample = Mix[i] * FrameGains[i / Channels];

        if (HardwareVolume)
            Sample *= Volumes[i % Channels];
        WriteReferenceSample(Expected + i * (Bits / 8), Bits, Endpoint.format.Samples.wValidBitsPerSample, (double)Sample * 2147483648.0);
    }
}

static void Prepare(WORD Channels, WORD Bits, WORD ValidBits)
{
    UINT32 Client;

    ZeroMemory(Region, sizeof(*Region));
    ZeroMemory(Chunks, sizeof(Chunks));
    ZeroMemory(&Endpoint, sizeof(Endpoint));
    Endpoint.region = Region;
    Endpoint.pending_chunks = Chunks;
    Endpoint.transport = &Endpoint;
    Endpoint.wake_event = Wake;
    Endpoint.transport_ops.writable_frames = Writable;
    Endpoint.transport_ops.period_frames = Period;
    Endpoint.transport_ops.lead_periods = LeadPeriods;
    Endpoint.transport_ops.queue_frames = Queue;
    Endpoint.transport_ops.software_gains = Gains;
    Endpoint.format.Format.nChannels = Channels;
    Endpoint.format.Format.nSamplesPerSec = RATE;
    Endpoint.format.Format.wBitsPerSample = Bits;
    Endpoint.format.Samples.wValidBitsPerSample = ValidBits;
    Endpoint.format.Format.nBlockAlign = Channels * Bits / 8;
    Endpoint.limiter_gain = ExpectedGain = 1.0f;
    Region->owner_process_id = GetCurrentProcessId();
    Region->owner_ready = TRUE;
    HardwareVolume = TRUE;
    for (Client = 0; Client < RENDER_MAX_CHANNELS; ++Client)
        Volumes[Client] = 1.0f;
    for (Client = 0; Client < RENDER_CLIENT_CAPACITY; ++Client)
        Endpoint.client_events[Client] = ClientEvent;
}

static void Finish(void)
{
    free(Endpoint.mix_buffer);
    free(Endpoint.float_buffer);
    free(Endpoint.gain_buffer);
    free(Endpoint.loopback_buffer);
    free(Endpoint.period_sum);
    free(Endpoint.period_loopback);
}

static void Fill(UINT32 Client, UINT32 ReadFrame, UINT32 Frames, float Level)
{
    struct shared_render_slot *Slot = &Region->clients[Client];
    WORD Channels = Endpoint.format.Format.nChannels, Channel;
    UINT32 Frame;

    Slot->occupied = Slot->started = TRUE;
    Slot->token = Endpoint.event_tokens[Client] = Client + 1;
    Slot->capacity_frames = RENDER_RING_FRAMES;
    Slot->read_frame = ReadFrame;
    Slot->queued_frames = Frames;
    Slot->write_frame = (ReadFrame + Frames) % Slot->capacity_frames;
    for (Frame = 0; Frame < Frames; ++Frame)
    {
        for (Channel = 0; Channel < Channels; ++Channel)
        {
            float Sample = RandomSample(Level);

            CopyMemory(Slot->data + ((ReadFrame + Frame) % Slot->capacity_frames * Channels + Channel) * sizeof(Sample), &Sample, sizeof(Sample));
        }
    }
}

static void TestLocality(UINT32 Streams)
{
    UINT32 Client;
    ULONG Switches;

    Prepare(2, 16, 16);
    HOST_CHECK(ensure_mix_buffer(&Endpoint, PERIOD));
    for (Client = 0; Client < Streams; ++Client)
        Fill(Client * 5, 0, PERIOD, .2f);
    WatchPages((char *)Region->clients, sizeof(Region->clients[0]), RENDER_CLIENT_CAPACITY);
    HOST_CHECK(mix_one_chunk(&Endpoint));
    Switches = StopWatchingPages();
    HOST_CHECK_MSG(Switches <= 8 * RENDER_CLIENT_CAPACITY, "%u streams: one period of sound jumps between the slots %lu times", Streams,
                   (unsigned long)Switches);
    HOST_CHECK(Switches >= RENDER_CLIENT_CAPACITY);
    Finish();
}

static void TestWakes(void)
{
    Prepare(2, 16, 16);
    Fill(0, 0, PERIOD, .2f);
    Wakes = ClientWakes = 0;
    HOST_CHECK(mix_one_chunk(&Endpoint));
    HOST_CHECK_MSG(Wakes == 0, "the worker wakes itself %lu times after a period", (unsigned long)Wakes);
    HOST_CHECK(ClientWakes == 1);
    Finish();
}

static void TestOutput(WORD Channels, WORD Bits, WORD ValidBits, float Level, BOOL Hardware, float Volume)
{
    static const UINT32 Reads[STREAMS] = { 0, RENDER_RING_FRAMES - 100, 17 };
    static const UINT32 Lengths[STREAMS] = { PERIOD, PERIOD, 123 };
    UINT32 Round, Client, Streams, Bytes = PERIOD * Channels * Bits / 8, i;

    for (Streams = 0; Streams <= STREAMS; ++Streams)
    {
        Prepare(Channels, Bits, ValidBits);
        HardwareVolume = Hardware;
        for (i = 0; i < Channels; ++i)
            Volumes[i] = i & 1 ? Volume : 1.0f;
        Region->clients[9].occupied = Region->clients[9].started = TRUE;
        Region->clients[9].capacity_frames = RENDER_RING_FRAMES;
        for (Round = 0; Round < 4; ++Round)
        {
            for (Client = 0; Client < Streams; ++Client)
                Fill(Client * 7, Reads[Client] + Round, Lengths[Client], Round == 3 ? .01f : Level);
            MakeReference();
            FillMemory(Output, sizeof(Output), 0xcc);
            Queued = 0;
            HOST_CHECK(mix_one_chunk(&Endpoint));
            HOST_CHECK(Queued == PERIOD);
            for (i = 0; i < Bytes && Output[i] == Expected[i]; ++i);
            HOST_CHECK_MSG(i == Bytes, "%u streams, %u channels, %u of %u bits, level %g, round %u: byte %u is %02x, not %02x", Streams, Channels,
                           ValidBits, Bits, Level, Round, i, Output[i], Expected[i]);
            HOST_CHECK(Endpoint.limiter_gain == ExpectedGain);
            for (Client = 0; Client < Streams; ++Client)
            {
                HOST_CHECK(Region->clients[Client * 7].queued_frames == 0);
                HOST_CHECK(Region->clients[Client * 7].pending_frames == Lengths[Client] * (Round + 1));
                HOST_CHECK(Region->clients[Client * 7].read_frame == (Reads[Client] + Round + Lengths[Client]) % RENDER_RING_FRAMES);
            }
        }
        Finish();
    }
}

static void TestDamagedSlot(void)
{
    static const UINT32 Bad[][3] = { { 0, 0, PERIOD }, { RENDER_RING_FRAMES + 1, 0, PERIOD }, { RENDER_RING_FRAMES, RENDER_RING_FRAMES, PERIOD },
                                     { 100, 0, PERIOD } };
    UINT32 Case, i;

    for (Case = 0; Case < ARRAY_SIZE(Bad); ++Case)
    {
        Prepare(2, 16, 16);
        Fill(0, 0, PERIOD, .2f);
        Region->clients[0].capacity_frames = Bad[Case][0];
        Region->clients[0].read_frame = Bad[Case][1];
        Region->clients[0].queued_frames = Bad[Case][2];
        HOST_CHECK(mix_one_chunk(&Endpoint));
        for (i = 0; i < PERIOD * 4 && !Output[i]; ++i);
        HOST_CHECK_MSG(i == PERIOD * 4, "damaged slot %u is heard", Case);
        Finish();
    }
}

int main(int argc, char **argv)
{
    static const WORD Formats[][2] = { { 8, 8 }, { 16, 16 }, { 16, 12 }, { 24, 24 }, { 24, 20 }, { 32, 32 }, { 32, 24 } };
    static const float Levels[] = { .2f, .98f, 1.5f, 50.0f };
    static const WORD ChannelCounts[] = { 1, 2, 6 };
    UINT32 i, j, k;

    Region = AllocatePages(sizeof(*Region));
    TestLocality(1);
    TestLocality(3);
    TestWakes();
    for (i = 0; i < ARRAY_SIZE(Formats); ++i)
    {
        for (j = 0; j < ARRAY_SIZE(Levels); ++j)
        {
            for (k = 0; k < ARRAY_SIZE(ChannelCounts); ++k)
            {
                TestOutput(ChannelCounts[k], Formats[i][0], Formats[i][1], Levels[j], TRUE, 1.0f);
                TestOutput(ChannelCounts[k], Formats[i][0], Formats[i][1], Levels[j], TRUE, .3f);
                TestOutput(ChannelCounts[k], Formats[i][0], Formats[i][1], Levels[j], FALSE, .3f);
            }
        }
    }
    if (argc < 2)
        TestDamagedSlot();
    return HOST_CHECK_DONE();
}
