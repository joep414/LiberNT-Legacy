/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The sound of a client reaches the format of the engine by linear interpolation, whatever the size of its buffers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/audioses/ksbackend.c"
#include <hostcheck.h>

#define FRAMES 4410
#define CHANNELS 8
#define OUTPUT_FRAMES (FRAMES * 24)

static ULONG Seed = 1;
static BYTE Source[FRAMES * CHANNELS * 4];
static float Expected[OUTPUT_FRAMES * CHANNELS], Output[OUTPUT_FRAMES * CHANNELS];

static ULONG Random(void)
{
    Seed = Seed * 1103515245 + 12345;
    return Seed >> 8;
}

static double ReferenceSample(const struct audio_stream *Stream, UINT32 Frame, WORD Channel)
{
    WORD Bytes = Stream->format.Format.wBitsPerSample / 8, Unused = Stream->format.Format.wBitsPerSample - Stream->format.Samples.wValidBitsPerSample, i;
    const BYTE *Data = Source + (Frame * Stream->format.Format.nChannels + Channel) * Bytes;
    ULONG Raw = 0;
    float Sample;

    if (Stream->client_float)
    {
        CopyMemory(&Sample, Data, sizeof(Sample));
        return Sample == Sample ? Sample : 0.0;
    }
    for (i = 0; i < Bytes; ++i)
        Raw |= (ULONG)Data[i] << (32 - 8 * Bytes + 8 * i);
    Raw &= 0xffffffffu << (32 - 8 * Bytes + Unused);
    if (Bytes == 1)
        Raw ^= 0x80000000;
    return (LONG)Raw / 2147483648.0;
}

static double ReferenceFrame(const struct audio_stream *Stream, UINT32 Frame, WORD Channel)
{
    WORD Sources = Stream->format.Format.nChannels, Targets = Stream->device_format.Format.nChannels;

    if (Targets == 1 && Sources >= 2)
        return (ReferenceSample(Stream, Frame, 0) + ReferenceSample(Stream, Frame, 1)) / 2;
    if (Sources == 1 && Channel < 2)
        return ReferenceSample(Stream, Frame, 0);
    return Channel < Sources ? ReferenceSample(Stream, Frame, Channel) : 0;
}

static UINT32 MakeReference(const struct audio_stream *Stream)
{
    UINT64 SourceRate = Stream->format.Format.nSamplesPerSec, TargetRate = Stream->device_format.Format.nSamplesPerSec;
    WORD Targets = Stream->device_format.Format.nChannels, Channel;
    UINT32 Count = (UINT32)(FRAMES * TargetRate / SourceRate), Frame;

    for (Frame = 0; Frame < Count; ++Frame)
    {
        /* The first output frame ends the first step from the first input frame, which counts twice */
        UINT64 Position = (Frame + 1) * SourceRate;
        UINT32 Input = (UINT32)((Position + TargetRate - 1) / TargetRate) - 1;
        double Weight = (double)(Position - Input * TargetRate) / TargetRate;

        for (Channel = 0; Channel < Targets; ++Channel)
        {
            double Current = ReferenceFrame(Stream, Input, Channel), Previous = ReferenceFrame(Stream, Input ? Input - 1 : 0, Channel);

            Expected[Frame * Targets + Channel] = (float)(Previous + (Current - Previous) * Weight);
        }
    }
    return Count;
}

static void Check(UINT32 SourceRate, UINT32 TargetRate, WORD Sources, WORD Targets, WORD Bits, WORD ValidBits, BOOL Float)
{
    static double Frames[2 * CHANNELS];
    struct audio_stream Stream;
    UINT32 Done, Chunk, Count, Total = 0, i, Bad;

    ZeroMemory(&Stream, sizeof(Stream));
    ZeroMemory(Frames, sizeof(Frames));
    Stream.format.Format.nSamplesPerSec = SourceRate;
    Stream.format.Format.nChannels = Sources;
    Stream.format.Format.wBitsPerSample = Bits;
    Stream.format.Samples.wValidBitsPerSample = ValidBits;
    Stream.device_format.Format.nSamplesPerSec = TargetRate;
    Stream.device_format.Format.nChannels = Targets;
    Stream.device_format.Format.wBitsPerSample = Stream.device_format.Samples.wValidBitsPerSample = 32;
    Stream.frame_size = Sources * Bits / 8;
    Stream.device_frame_size = Targets * sizeof(float);
    Stream.client_float = Float;
    Stream.engine_float = TRUE;
    Stream.render_history = Frames;
    Stream.render_frame = Frames + CHANNELS;
    for (i = 0; i < sizeof(Source); ++i)
        Source[i] = (BYTE)Random();
    if (Float)
    {
        for (i = 0; i < (UINT32)FRAMES * Sources; ++i)
        {
            float Sample = Random() % 101 ? (Random() % 65536) / 32768.0f - 1.0f : (float)NAN;

            CopyMemory(Source + i * sizeof(Sample), &Sample, sizeof(Sample));
        }
    }

    Count = MakeReference(&Stream);
    HOST_CHECK(Count <= OUTPUT_FRAMES);
    for (Done = 0; Done < FRAMES; Done += Chunk)
    {
        Chunk = 1 + Random() % 700;
        Chunk = min(Chunk, FRAMES - Done);
        if (SourceRate == TargetRate)
        {
            convert_render_frames(&Stream, Source + Done * Stream.frame_size, Chunk, (BYTE *)(Output + Total * Targets));
            Total += Chunk;
        }
        else
        {
            Total += resample_render_frames(&Stream, Source + Done * Stream.frame_size, Chunk, (BYTE *)(Output + Total * Targets));
        }
    }
    HOST_CHECK_MSG(Total == Count, "%u to %u Hz: %u frames, not %u", SourceRate, TargetRate, Total, Count);
    for (i = Bad = 0; i < Count * Targets; ++i)
        Bad += !(fabs((double)Output[i] - Expected[i]) <= 1.2e-7);
    HOST_CHECK_MSG(!Bad, "%u to %u Hz, %u to %u channels, %u of %u bits%s: %u wrong samples", SourceRate, TargetRate, Sources, Targets,
                   ValidBits, Bits, Float ? " float" : "", Bad);
}

int main(void)
{
    static const UINT32 Rates[][2] = { { 44100, 48000 }, { 48000, 48000 }, { 48000, 44100 }, { 22050, 48000 }, { 8000, 192000 }, { 96000, 48000 }, { 192000, 44100 } };
    static const WORD Formats[][2] = { { 8, 8 }, { 16, 16 }, { 16, 12 }, { 24, 24 }, { 24, 20 }, { 32, 32 }, { 32, 24 } };
    static const WORD ChannelCounts[][2] = { { 2, 2 }, { 1, 2 }, { 2, 1 }, { 6, 2 }, { 2, 8 }, { 1, 1 } };
    UINT32 i, j, k;

    for (i = 0; i < ARRAYSIZE(Rates); ++i)
    {
        for (j = 0; j < ARRAYSIZE(ChannelCounts); ++j)
        {
            for (k = 0; k < ARRAYSIZE(Formats); ++k)
                Check(Rates[i][0], Rates[i][1], ChannelCounts[j][0], ChannelCounts[j][1], Formats[k][0], Formats[k][1], FALSE);
            Check(Rates[i][0], Rates[i][1], ChannelCounts[j][0], ChannelCounts[j][1], 32, 32, TRUE);
        }
    }
    return HOST_CHECK_DONE();
}
