/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DirectSound resamples with the filter where the CPU has SSE and with two samples an output where it has not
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

#define CHANNELS 2
#define CHUNK 480
#define CHUNKS 8
#define FRAMES 200000

static BOOL Sse;
static float Source[FRAMES][CHANNELS], Output[CHUNK][CHANNELS], Expected[2 * FIR_WIDTH + CHUNK];
static ULONG Fetched;
static WAVEFORMATEX SourceFormat, DeviceFormat;
static DirectSoundDevice Device;
static IDirectSoundBufferImpl Buffer;
static BufferMemory Memory;

BOOL secondarybuffer_is_audible(IDirectSoundBufferImpl *This) { return TRUE; }

BOOL WINAPI IsProcessorFeaturePresent(DWORD Feature)
{
    HOST_CHECK(Feature == PF_XMMI_INSTRUCTIONS_AVAILABLE);
    return Sse;
}

static void Get(const IDirectSoundBufferImpl *Dsb, BYTE *Base, float *Samples, unsigned Count, DWORD Channel)
{
    unsigned Index;

    for (Index = 0; Index < Count; ++Index)
        Samples[Index] = ((const float (*)[CHANNELS])Base)[Index][Channel];
    Fetched += Count;
}

static void Put(const IDirectSoundBufferImpl *Dsb, DWORD Position, DWORD Channel, float Value)
{
    HOST_CHECK(Position < sizeof(Output));
    Output[Position / sizeof(Output[0])][Channel] = Value;
}

static void Start(DWORD SourceRate, DWORD DeviceRate)
{
    SourceFormat.nChannels = DeviceFormat.nChannels = CHANNELS;
    SourceFormat.nBlockAlign = DeviceFormat.nBlockAlign = sizeof(Source[0]);
    SourceFormat.nSamplesPerSec = SourceRate;
    DeviceFormat.nSamplesPerSec = DeviceRate;
    Device.pwfx = &DeviceFormat;
    Memory.memory = (BYTE *)Source;
    Buffer.device = &Device;
    Buffer.pwfx = &SourceFormat;
    Buffer.buffer = &Memory;
    Buffer.buflen = sizeof(Source);
    Buffer.writelead = SourceRate / 100 * sizeof(Source[0]);
    Buffer.playflags = DSBPLAY_LOOPING;
    Buffer.mix_channels = CHANNELS;
    Buffer.freqAdjustNum = SourceRate;
    Buffer.freqAdjustDen = DeviceRate;
    Buffer.firgain = min(1.0f, DeviceRate / (float)SourceRate);
    Buffer.get = Get;
    Buffer.put = Put;
    Buffer.sec_mixpos = 0;
    Buffer.freqAccNum = 0;
}

/* A straight line stays the same line at any rate, across chunks, and each output costs at most its own input */
static void TestLinear(DWORD SourceRate, DWORD DeviceRate)
{
    ULONG Chunk, Index, Channel, Needed;

    Sse = FALSE;
    Start(SourceRate, DeviceRate);
    for (Index = 0; Index < FRAMES; ++Index)
    {
        Source[Index][0] = Index / 65536.0f;
        Source[Index][1] = -2.0f * Index / 65536.0f;
    }
    Needed = (ULONG)((ULONG64)(CHUNK - 1) * SourceRate / DeviceRate) + 3;
    for (Chunk = 0; Chunk < CHUNKS; ++Chunk)
    {
        Fetched = 0;
        cp_fields(&Buffer, CHUNK, &Buffer.freqAccNum, NULL);
        HOST_CHECK(Fetched <= Needed * CHANNELS);
        for (Index = 0; Index < CHUNK; ++Index)
        {
            double Position = (double)(Chunk * CHUNK + Index) * SourceRate / DeviceRate / 65536.0;

            for (Channel = 0; Channel < CHANNELS; ++Channel)
                HOST_CHECK(fabs(Output[Index][Channel] - Position * (Channel ? -2.0 : 1.0)) < 1e-5);
        }
    }
    HOST_CHECK(Buffer.sec_mixpos / sizeof(Source[0]) == (ULONG64)CHUNKS * CHUNK * SourceRate / DeviceRate);
}

/* An output between two inputs lies between their values, with no ringing around a step */
static void TestStep(void)
{
    ULONG Index;

    Sse = FALSE;
    Start(44100, 48000);
    for (Index = 0; Index < FRAMES; ++Index)
        Source[Index][0] = Source[Index][1] = Index < 100 ? 0.0f : 1.0f;
    cp_fields(&Buffer, CHUNK, &Buffer.freqAccNum, NULL);
    for (Index = 0; Index < CHUNK; ++Index)
    {
        HOST_CHECK(Output[Index][0] >= 0.0f);
        HOST_CHECK(Output[Index][0] <= 1.0f);
        HOST_CHECK(Index * 147 / 160 >= 99 || Output[Index][0] == 0.0f);
        HOST_CHECK(Index * 147 / 160 < 100 || Output[Index][0] == 1.0f);
    }
}

/* With SSE every bit still comes from the filter */
static void TestFilter(void)
{
    static float Input[FRAMES];
    DWORD Step = (DWORD)(((LONG64)44100 << FREQ_ADJUST_SHIFT) / 48000) & (~0u << (FREQ_ADJUST_SHIFT - 23 - FIR_STEP_SHIFT));
    ULONG Index;

    Sse = TRUE;
    Start(44100, 48000);
    for (Index = 0; Index < FRAMES; ++Index)
        Input[Index] = Source[Index][0] = Source[Index][1] = (float)((Index * 7919) % 2001) / 1000.0f - 1.0f;
    cp_fields(&Buffer, CHUNK, &Buffer.freqAccNum, NULL);
    upsample_sse(0, Step, 0.0f, FIXED_0_32_TO_FLOAT(Step << FIR_STEP_SHIFT), CHUNK, Input, Expected);
    for (Index = 0; Index < CHUNK; ++Index)
    {
        HOST_CHECK(!memcmp(&Output[Index][0], &Expected[Index], sizeof(float)));
        HOST_CHECK(!memcmp(&Output[Index][1], &Expected[Index], sizeof(float)));
    }
}

int main(void)
{
    TestLinear(44100, 48000);
    TestLinear(48000, 44100);
    TestLinear(22050, 48000);
    TestLinear(8000, 48000);
    TestLinear(96000, 48000);
    TestLinear(DSBFREQUENCY_MAX, 48000);
    TestStep();
    TestFilter();
    return HOST_CHECK_DONE();
}
