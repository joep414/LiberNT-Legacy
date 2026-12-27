/*
 * PROJECT:     LiberNT Multimedia Driver for Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Instruments of a SoundFont 2 file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <string.h>
#include "soundfont.h"

#define PRESET_SIZE     38
#define INSTRUMENT_SIZE 22
#define BAG_SIZE        4
#define GENERATOR_SIZE  4
#define SAMPLE_SIZE     46

#define SAMPLE_TYPE_ROM 0x8000

/* No system has smaller pages */
#define PAGE_STEP 4096

#define TAG(a, b, c, d) ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))

/* The records are only aligned to 2 bytes */
static uint16_t Read16(const uint8_t *Data)
{
    return (uint16_t)(Data[0] | (Data[1] << 8));
}

static uint32_t Read32(const uint8_t *Data)
{
    return Read16(Data) | ((uint32_t)Read16(Data + 2) << 16);
}

static const uint8_t *Record(const SOUNDFONT_TABLE *Table, uint32_t Index, uint32_t Size)
{
    assert(Index < Table->Count);
    return Table->Records + Index * Size;
}

/* Finds a chunk among those that fill Data. For a list, Tag is the type of the list. */
static const uint8_t *FindChunk(const uint8_t *Data, size_t Size, int List, uint32_t Tag, size_t *ChunkSize)
{
    size_t Length;

    while (Size >= 8)
    {
        Length = Read32(Data + 4);
        if (Length > Size - 8)
            return NULL;
        if (!List && Read32(Data) == Tag)
        {
            *ChunkSize = Length;
            return Data + 8;
        }
        if (List && Read32(Data) == TAG('L', 'I', 'S', 'T') && Length >= 4 && Read32(Data + 8) == Tag)
        {
            *ChunkSize = Length - 4;
            return Data + 12;
        }
        Length += Length & 1;
        if (Length > Size - 8)
            return NULL;
        Data += 8 + Length;
        Size -= 8 + Length;
    }
    return NULL;
}

static int FindTable(SOUNDFONT_TABLE *Table, const uint8_t *Data, size_t Size, uint32_t Tag, uint32_t RecordSize)
{
    size_t Length;

    Table->Records = FindChunk(Data, Size, 0, Tag, &Length);
    if (Table->Records == NULL || Length % RecordSize != 0 || Length / RecordSize < 1)
        return 0;
    Table->Count = (uint32_t)(Length / RecordSize);
    return 1;
}

/* Every table ends with a record whose only purpose is to end the range of the record before it */
static int CheckRanges(const SOUNDFONT_TABLE *Table, uint32_t RecordSize, uint32_t FieldOffset, const SOUNDFONT_TABLE *Target)
{
    uint32_t i, Value, Last = 0;

    for (i = 0; i < Table->Count; i++)
    {
        Value = Read16(Record(Table, i, RecordSize) + FieldOffset);
        if (Value < Last || Value >= Target->Count)
            return 0;
        Last = Value;
    }
    return 1;
}

static int CheckLinks(const SOUNDFONT_TABLE *Generators, unsigned Generator, const SOUNDFONT_TABLE *Target)
{
    const uint8_t *Data;
    uint32_t i;

    for (i = 0; i < Generators->Count; i++)
    {
        Data = Record(Generators, i, GENERATOR_SIZE);
        if (Read16(Data) == Generator && (uint32_t)Read16(Data + 2) + 1 >= Target->Count)
            return 0;
    }
    return 1;
}

int SoundFontOpen(SOUNDFONT *Font, const void *Data, size_t Size)
{
    const uint8_t *File = Data, *List, *Samples;
    size_t Length;

    memset(Font, 0, sizeof(*Font));
    if (Size < 12 || Read32(File) != TAG('R', 'I', 'F', 'F') || Read32(File + 8) != TAG('s', 'f', 'b', 'k'))
        return 0;
    Length = Read32(File + 4);
    if (Length < 4 || Length > Size - 8)
        return 0;
    File += 12;
    Size = Length - 4;

    List = FindChunk(File, Size, 1, TAG('s', 'd', 't', 'a'), &Length);
    if (List == NULL)
        return 0;
    Samples = FindChunk(List, Length, 0, TAG('s', 'm', 'p', 'l'), &Length);
    if (Samples == NULL || Length < 2 * sizeof(int16_t) || Length % sizeof(int16_t) != 0 || (uintptr_t)Samples % sizeof(int16_t) != 0)
        return 0;
    Font->Samples = (const int16_t *)Samples;
    Font->SampleCount = (uint32_t)(Length / sizeof(int16_t));

    List = FindChunk(File, Size, 1, TAG('p', 'd', 't', 'a'), &Length);
    if (List == NULL)
        return 0;
    return FindTable(&Font->Presets, List, Length, TAG('p', 'h', 'd', 'r'), PRESET_SIZE) &&
           FindTable(&Font->PresetBags, List, Length, TAG('p', 'b', 'a', 'g'), BAG_SIZE) &&
           FindTable(&Font->PresetGenerators, List, Length, TAG('p', 'g', 'e', 'n'), GENERATOR_SIZE) &&
           FindTable(&Font->Instruments, List, Length, TAG('i', 'n', 's', 't'), INSTRUMENT_SIZE) &&
           FindTable(&Font->InstrumentBags, List, Length, TAG('i', 'b', 'a', 'g'), BAG_SIZE) &&
           FindTable(&Font->InstrumentGenerators, List, Length, TAG('i', 'g', 'e', 'n'), GENERATOR_SIZE) &&
           FindTable(&Font->SampleHeaders, List, Length, TAG('s', 'h', 'd', 'r'), SAMPLE_SIZE) &&
           CheckRanges(&Font->Presets, PRESET_SIZE, 24, &Font->PresetBags) &&
           CheckRanges(&Font->PresetBags, BAG_SIZE, 0, &Font->PresetGenerators) &&
           CheckRanges(&Font->Instruments, INSTRUMENT_SIZE, 20, &Font->InstrumentBags) &&
           CheckRanges(&Font->InstrumentBags, BAG_SIZE, 0, &Font->InstrumentGenerators) &&
           CheckLinks(&Font->PresetGenerators, GEN_INSTRUMENT, &Font->Instruments) &&
           CheckLinks(&Font->InstrumentGenerators, GEN_SAMPLE, &Font->SampleHeaders);
}

int SoundFontFindPreset(const SOUNDFONT *Font, unsigned Bank, unsigned Program)
{
    const uint8_t *Data;
    uint32_t i;

    for (i = 0; i + 1 < Font->Presets.Count; i++)
    {
        Data = Record(&Font->Presets, i, PRESET_SIZE);
        if (Read16(Data + 20) == Program && Read16(Data + 22) == Bank)
            return (int)i;
    }
    return -1;
}

static void SetDefaults(int16_t *Generators)
{
    static const uint8_t Times[] = {GEN_MOD_LFO_DELAY, GEN_VIB_LFO_DELAY, GEN_MOD_ENV, GEN_MOD_ENV + 1, GEN_MOD_ENV + 2, GEN_MOD_ENV + 3,
                                    GEN_MOD_ENV + 5, GEN_VOL_ENV, GEN_VOL_ENV + 1, GEN_VOL_ENV + 2, GEN_VOL_ENV + 3, GEN_VOL_ENV + 5};
    unsigned i;

    memset(Generators, 0, GEN_COUNT * sizeof(*Generators));
    for (i = 0; i < sizeof(Times); i++)
        Generators[Times[i]] = -12000;
    Generators[GEN_CUTOFF] = 13500;
    Generators[GEN_KEY] = -1;
    Generators[GEN_VELOCITY] = -1;
    Generators[GEN_SCALE_TUNE] = 100;
    Generators[GEN_ROOT_KEY] = -1;
}

/* These describe the sample or the note, so a preset may not add to them */
static int IsInstrumentOnly(unsigned Generator)
{
    switch (Generator)
    {
        case GEN_START_OFFSET:
        case GEN_END_OFFSET:
        case GEN_LOOP_START_OFFSET:
        case GEN_LOOP_END_OFFSET:
        case GEN_START_COARSE:
        case GEN_END_COARSE:
        case GEN_LOOP_START_COARSE:
        case GEN_LOOP_END_COARSE:
        case GEN_INSTRUMENT:
        case GEN_KEY_RANGE:
        case GEN_VELOCITY_RANGE:
        case GEN_KEY:
        case GEN_VELOCITY:
        case GEN_SAMPLE:
        case GEN_SAMPLE_MODES:
        case GEN_EXCLUSIVE_CLASS:
        case GEN_ROOT_KEY:
            return 1;
        default:
            return 0;
    }
}

/*
 * Reads the generators of a bag over those in Generators. Returns the link to an instrument or a sample, -1 when the
 * bag has none, and -2 when the note is out of its ranges.
 */
static int ReadBag(const SOUNDFONT_TABLE *Bags, const SOUNDFONT_TABLE *Table, uint32_t Bag, unsigned Link, unsigned Key, unsigned Velocity, int16_t *Generators)
{
    uint32_t i = Read16(Record(Bags, Bag, BAG_SIZE)), End = Read16(Record(Bags, Bag + 1, BAG_SIZE));
    const uint8_t *Data;
    unsigned Generator;

    for (; i < End; i++)
    {
        Data = Record(Table, i, GENERATOR_SIZE);
        Generator = Read16(Data);
        if (Generator == GEN_KEY_RANGE && (Key < Data[2] || Key > Data[3]))
            return -2;
        if (Generator == GEN_VELOCITY_RANGE && (Velocity < Data[2] || Velocity > Data[3]))
            return -2;
        if (Generator == Link)
            return Read16(Data + 2);
        if (Generator < GEN_COUNT)
            Generators[Generator] = (int16_t)Read16(Data + 2);
    }
    return -1;
}

static int64_t Offset(const int16_t *Generators, unsigned Fine, unsigned Coarse)
{
    return Generators[Fine] + (int64_t)Generators[Coarse] * 32768;
}

static int SetSample(const SOUNDFONT *Font, SOUNDFONT_ZONE *Zone, unsigned Sample)
{
    const uint8_t *Data = Record(&Font->SampleHeaders, Sample, SAMPLE_SIZE);
    const int16_t *Generators = Zone->Generators;
    int64_t Start, End, LoopStart, LoopEnd;

    if (Read16(Data + 44) & SAMPLE_TYPE_ROM)
        return 0;
    Start = Read32(Data + 20) + Offset(Generators, GEN_START_OFFSET, GEN_START_COARSE);
    End = Read32(Data + 24) + Offset(Generators, GEN_END_OFFSET, GEN_END_COARSE);
    LoopStart = Read32(Data + 28) + Offset(Generators, GEN_LOOP_START_OFFSET, GEN_LOOP_START_COARSE);
    LoopEnd = Read32(Data + 32) + Offset(Generators, GEN_LOOP_END_OFFSET, GEN_LOOP_END_COARSE);
    Zone->SampleRate = Read32(Data + 36);

    /* Interpolation reads one sample past the end */
    if (End > (int64_t)Font->SampleCount - 1)
        End = (int64_t)Font->SampleCount - 1;
    if (Start < 0 || Start >= End || Zone->SampleRate < 400 || Zone->SampleRate > 192000)
        return 0;
    Zone->Start = (uint32_t)Start;
    Zone->End = (uint32_t)End;
    Zone->LoopStart = Zone->LoopEnd = 0;
    if ((Generators[GEN_SAMPLE_MODES] & 1) && LoopStart >= Start && LoopStart < LoopEnd && LoopEnd <= End)
    {
        Zone->LoopStart = (uint32_t)LoopStart;
        Zone->LoopEnd = (uint32_t)LoopEnd;
    }
    Zone->RootKey = Data[40] <= 127 ? Data[40] : 60;
    Zone->Correction = (int8_t)Data[41];
    return 1;
}

static unsigned FindInstrumentZones(const SOUNDFONT *Font, unsigned Instrument, unsigned Key, unsigned Velocity, const int16_t *Added,
                                    SOUNDFONT_ZONE *Zones, unsigned MaxZones)
{
    uint32_t First = Read16(Record(&Font->Instruments, Instrument, INSTRUMENT_SIZE) + 20);
    uint32_t End = Read16(Record(&Font->Instruments, Instrument + 1, INSTRUMENT_SIZE) + 20), Bag;
    int16_t Global[GEN_COUNT];
    unsigned Count = 0, i;
    int Sample, Sum;

    SetDefaults(Global);
    for (Bag = First; Bag < End && Count < MaxZones; Bag++)
    {
        SOUNDFONT_ZONE *Zone = &Zones[Count];

        memcpy(Zone->Generators, Global, sizeof(Global));
        Sample = ReadBag(&Font->InstrumentBags, &Font->InstrumentGenerators, Bag, GEN_SAMPLE, Key, Velocity, Zone->Generators);
        if (Sample == -1 && Bag == First)
            memcpy(Global, Zone->Generators, sizeof(Global));
        if (Sample < 0)
            continue;
        for (i = 0; i < GEN_COUNT; i++)
        {
            if (Added[i] == 0 || IsInstrumentOnly(i))
                continue;
            Sum = Zone->Generators[i] + Added[i];
            Zone->Generators[i] = (int16_t)(Sum < INT16_MIN ? INT16_MIN : Sum > INT16_MAX ? INT16_MAX : Sum);
        }
        if (SetSample(Font, Zone, (unsigned)Sample))
            Count++;
    }
    return Count;
}

unsigned SoundFontFindZones(const SOUNDFONT *Font, unsigned Preset, unsigned Key, unsigned Velocity, SOUNDFONT_ZONE *Zones, unsigned MaxZones)
{
    uint32_t First = Read16(Record(&Font->Presets, Preset, PRESET_SIZE) + 24);
    uint32_t End = Read16(Record(&Font->Presets, Preset + 1, PRESET_SIZE) + 24), Bag;
    int16_t Global[GEN_COUNT], Added[GEN_COUNT];
    unsigned Count = 0;
    int Instrument;

    memset(Global, 0, sizeof(Global));
    for (Bag = First; Bag < End && Count < MaxZones; Bag++)
    {
        memcpy(Added, Global, sizeof(Added));
        Instrument = ReadBag(&Font->PresetBags, &Font->PresetGenerators, Bag, GEN_INSTRUMENT, Key, Velocity, Added);
        if (Instrument == -1 && Bag == First)
            memcpy(Global, Added, sizeof(Global));
        if (Instrument >= 0)
            Count += FindInstrumentZones(Font, (unsigned)Instrument, Key, Velocity, Added, Zones + Count, MaxZones - Count);
    }
    assert(Count <= MaxZones);
    return Count;
}

void SoundFontPreload(const void *Data, size_t Size, const volatile int *Stop)
{
    const volatile uint8_t *Bytes = Data;
    size_t i;

    for (i = 0; i < Size && !*Stop; i += PAGE_STEP)
        (void)Bytes[i];
}
