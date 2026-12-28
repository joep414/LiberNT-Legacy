/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DirectSound mixes plain sounds for a stereo device in one pass on a CPU without SSE, with the same result
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <immintrin.h>
/* Choose the resampler at run time, as the i386 build does */
#undef __SSE__
#define DSOUND_HAVE_SSE
/* The C library of the host has no control word functions */
#define _DN_FLUSH 0
#define _MCW_DN 0
#define _controlfp_s(Current, New, Mask) ((void)0)
#include "dll/directx/wine/dsound/mixer.c"
#include <hostcheck.h>

#define CHUNK 480
#define CHUNKS 12
#define FRAMES 3000
#define GUARD 16
#define DEVICE_RATE 48000

typedef struct _SOUND
{
    DWORD Rate;
    WORD Channels, Bits;
    DWORD Flags, PlayFlags, Left, Right;
    LONG Volume, Pan;
    BOOL Committed;
} SOUND;

typedef struct _RESULT
{
    float Mix[CHUNK * CHUNKS * 2 + GUARD];
    DWORD Position[CHUNKS], Accumulator[CHUNKS], State[CHUNKS], CommittedPosition[CHUNKS];
    BOOL UseCommitted[CHUNKS];
    ULONG Puts;
} RESULT;

static BOOL Sse;
static ULONG Puts;
static BYTE Source[FRAMES * 4], Committed[FRAMES * 4];
static RESULT Expected, Actual;

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function,
                const int Line, const char *Format, ...)
{
    return 0;
}

BOOL WINAPI IsProcessorFeaturePresent(DWORD Feature)
{
    HOST_CHECK(Feature == PF_XMMI_INSTRUCTIONS_AVAILABLE);
    return Sse;
}

BOOL secondarybuffer_is_audible(IDirectSoundBufferImpl *This)
{
    return This->volpan.dwTotalAmpFactor[0] || This->volpan.dwTotalAmpFactor[1];
}

void putieee32(const IDirectSoundBufferImpl *Dsb, DWORD Position, DWORD Channel, float Value)
{
    ++Puts;
    *(float *)((BYTE *)Dsb->device->tmp_buffer + Position + sizeof(float) * Channel) = Value;
}

void put_mono2stereo(const IDirectSoundBufferImpl *Dsb, DWORD Position, DWORD Channel, float Value)
{
    Dsb->put_aux(Dsb, Position, 0, Value);
    Dsb->put_aux(Dsb, Position, 1, Value);
}

void mixieee32(float *Input, float *Output, unsigned Samples)
{
    while (Samples--)
        *Output++ += *Input++;
}

/* A filter without an object changes nothing, but its sound has to take the general path */
static void Play(const SOUND *Sound, BOOL Filter, RESULT *Result)
{
    static IDirectSoundBufferImpl Buffer;
    static DirectSoundDevice Device;
    WAVEFORMATEX SourceFormat = { WAVE_FORMAT_PCM }, DeviceFormat = { WAVE_FORMAT_IEEE_FLOAT };
    BufferMemory Memory = { 0 };
    DSFilter NoObject = { { 0 } };
    ULONG Chunk, Index;

    memset(&Buffer, 0, sizeof(Buffer));
    memset(&Device, 0, sizeof(Device));
    SourceFormat.nChannels = Sound->Channels;
    SourceFormat.wBitsPerSample = Sound->Bits;
    SourceFormat.nBlockAlign = Sound->Channels * Sound->Bits / 8;
    SourceFormat.nSamplesPerSec = Sound->Rate;
    DeviceFormat.nChannels = 2;
    DeviceFormat.wBitsPerSample = 32;
    DeviceFormat.nBlockAlign = 8;
    DeviceFormat.nSamplesPerSec = DEVICE_RATE;
    Device.pwfx = &DeviceFormat;
    Memory.memory = Source;
    Buffer.device = &Device;
    Buffer.pwfx = &SourceFormat;
    Buffer.buffer = &Memory;
    Buffer.freq = Sound->Rate;
    Buffer.buflen = FRAMES * SourceFormat.nBlockAlign;
    Buffer.playflags = Sound->PlayFlags;
    Buffer.state = STATE_PLAYING;
    Buffer.dsbd.dwFlags = Sound->Flags;
    DSOUND_RecalcFormat(&Buffer);
    Buffer.volpan.dwTotalAmpFactor[0] = Sound->Left;
    Buffer.volpan.dwTotalAmpFactor[1] = Sound->Right;
    Buffer.volpan.lVolume = Sound->Volume;
    Buffer.volpan.lPan = Sound->Pan;
    if (Sound->Committed)
    {
        Buffer.use_committed = TRUE;
        Buffer.committedbuff = Committed;
    }
    Buffer.num_filters = Filter;
    Buffer.filters = &NoObject;

    for (Index = 0; Index < sizeof(Result->Mix) / sizeof(float); ++Index)
        Result->Mix[Index] = (float)(Index % 101) / 128.0f - 0.375f;
    Puts = 0;
    for (Chunk = 0; Chunk < CHUNKS; ++Chunk)
    {
        if (Buffer.state != STATE_STOPPED)
            HOST_CHECK(DSOUND_MixInBuffer(&Buffer, &Result->Mix[Chunk * CHUNK * 2], CHUNK) == CHUNK);
        Result->Position[Chunk] = Buffer.sec_mixpos;
        Result->Accumulator[Chunk] = Buffer.freqAccNum;
        Result->State[Chunk] = Buffer.state;
        Result->UseCommitted[Chunk] = Buffer.use_committed;
        Result->CommittedPosition[Chunk] = Buffer.committed_mixpos;
    }
    Result->Puts = Puts;
    free(Device.tmp_buffer);
    free(Device.cp_buffer);
}

static void Compare(const SOUND *Sound, BOOL OnePass)
{
    ULONG Index;

    Play(Sound, TRUE, &Expected);
    Play(Sound, FALSE, &Actual);
    for (Index = 0; Index < sizeof(Actual.Mix) / sizeof(float); ++Index)
        HOST_CHECK(fabs(Actual.Mix[Index] - Expected.Mix[Index]) < 1e-6);
    for (Index = 0; Index < CHUNKS; ++Index)
    {
        HOST_CHECK(Actual.Position[Index] == Expected.Position[Index]);
        HOST_CHECK(Actual.Accumulator[Index] == Expected.Accumulator[Index]);
        HOST_CHECK(Actual.State[Index] == Expected.State[Index]);
        HOST_CHECK(Actual.UseCommitted[Index] == Expected.UseCommitted[Index]);
        HOST_CHECK(!Actual.UseCommitted[Index] || Actual.CommittedPosition[Index] == Expected.CommittedPosition[Index]);
    }
    HOST_CHECK((Actual.Puts == 0) == OnePass);
}

int main(void)
{
    static const DWORD Rates[] = { 8000, 12753, 22050, 44100, 48000, 96000 };
    static const DWORD Controls = DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN;
    ULONG Rate, Channels, Bits, Index;
    SOUND Sound;

    for (Index = 0; Index < sizeof(Source); ++Index)
    {
        Source[Index] = (BYTE)((Index * 7919) >> 3);
        Committed[Index] = (BYTE)((Index * 104729) >> 4);
    }

    for (Rate = 0; Rate < ARRAYSIZE(Rates); ++Rate)
    {
        for (Channels = 1; Channels <= 2; ++Channels)
        {
            for (Bits = 8; Bits <= 16; Bits += 8)
            {
                SOUND Sounds[] =
                {
                    { Rates[Rate], Channels, Bits, Controls, DSBPLAY_LOOPING, 0x4255, 0x98eb, -446, 300, FALSE },
                    { Rates[Rate], Channels, Bits, Controls, DSBPLAY_LOOPING, 0, 0x7, -7904, 10, FALSE },
                    { Rates[Rate], Channels, Bits, Controls, 0, 0x3ce5, 0x3ce5, -1243, 0, FALSE },
                    { Rates[Rate], Channels, Bits, Controls, DSBPLAY_LOOPING, 0xffff, 0xffff, 0, 0, TRUE },
                    { Rates[Rate], Channels, Bits, 0, DSBPLAY_LOOPING, 0x8000, 0x4000, -600, 0, FALSE },
                    { Rates[Rate], Channels, Bits, DSBCAPS_CTRL3D, DSBPLAY_LOOPING, 0x8000, 0x4000, 0, 0, TRUE },
                };

                for (Index = 0; Index < ARRAYSIZE(Sounds); ++Index)
                {
                    Sse = FALSE;
                    Compare(&Sounds[Index], TRUE);
                }
                Sse = TRUE;
                Compare(&Sounds[0], FALSE);
            }
        }
    }

    /* A sound nobody hears moves on without being mixed */
    Sse = FALSE;
    Sound = (SOUND){ 22050, 1, 16, Controls, DSBPLAY_LOOPING, 0, 0, DSBVOLUME_MIN, 0, FALSE };
    Compare(&Sound, TRUE);
    return HOST_CHECK_DONE();
}
