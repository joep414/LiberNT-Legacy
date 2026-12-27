/*
 * PROJECT:     LiberNT Multimedia Driver for Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Instruments of a SoundFont 2 file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

/* Generators, by their numbers in the SoundFont 2.04 specification */
enum
{
    GEN_START_OFFSET = 0,
    GEN_END_OFFSET = 1,
    GEN_LOOP_START_OFFSET = 2,
    GEN_LOOP_END_OFFSET = 3,
    GEN_START_COARSE = 4,
    GEN_MOD_LFO_PITCH = 5,
    GEN_VIB_LFO_PITCH = 6,
    GEN_MOD_ENV_PITCH = 7,
    GEN_CUTOFF = 8,
    GEN_MOD_LFO_CUTOFF = 10,
    GEN_MOD_ENV_CUTOFF = 11,
    GEN_END_COARSE = 12,
    GEN_MOD_LFO_VOLUME = 13,
    GEN_PAN = 17,
    GEN_MOD_LFO_DELAY = 21,
    GEN_MOD_LFO_RATE = 22,
    GEN_VIB_LFO_DELAY = 23,
    GEN_VIB_LFO_RATE = 24,
    GEN_MOD_ENV = 25,
    GEN_VOL_ENV = 33,
    GEN_INSTRUMENT = 41,
    GEN_KEY_RANGE = 43,
    GEN_VELOCITY_RANGE = 44,
    GEN_LOOP_START_COARSE = 45,
    GEN_KEY = 46,
    GEN_VELOCITY = 47,
    GEN_ATTENUATION = 48,
    GEN_LOOP_END_COARSE = 50,
    GEN_COARSE_TUNE = 51,
    GEN_FINE_TUNE = 52,
    GEN_SAMPLE = 53,
    GEN_SAMPLE_MODES = 54,
    GEN_SCALE_TUNE = 56,
    GEN_EXCLUSIVE_CLASS = 57,
    GEN_ROOT_KEY = 58,
    GEN_COUNT = 61
};

typedef struct _SOUNDFONT_TABLE
{
    const uint8_t *Records;
    uint32_t Count;
} SOUNDFONT_TABLE;

/* Points into the file, which the caller keeps */
typedef struct _SOUNDFONT
{
    const int16_t *Samples;
    uint32_t SampleCount;
    SOUNDFONT_TABLE Presets;
    SOUNDFONT_TABLE PresetBags;
    SOUNDFONT_TABLE PresetGenerators;
    SOUNDFONT_TABLE Instruments;
    SOUNDFONT_TABLE InstrumentBags;
    SOUNDFONT_TABLE InstrumentGenerators;
    SOUNDFONT_TABLE SampleHeaders;
} SOUNDFONT;

/* What one voice plays. End and LoopEnd are below SampleCount, and LoopEnd is 0 without a usable loop. */
typedef struct _SOUNDFONT_ZONE
{
    uint32_t Start;
    uint32_t End;
    uint32_t LoopStart;
    uint32_t LoopEnd;
    uint32_t SampleRate;
    uint8_t RootKey;
    int8_t Correction;
    int16_t Generators[GEN_COUNT];
} SOUNDFONT_ZONE;

/* Fails for a file that is damaged or has no 16-bit samples */
int SoundFontOpen(SOUNDFONT *Font, const void *Data, size_t Size);

/* Reads every page of a mapped file, so that playing does not wait for the disk. Ends early once Stop is set. */
void SoundFontPreload(const void *Data, size_t Size, const volatile int *Stop);

/* Returns -1 when the font has no such preset */
int SoundFontFindPreset(const SOUNDFONT *Font, unsigned Bank, unsigned Program);

/* Returns the number of zones that a note starts, at most MaxZones */
unsigned SoundFontFindZones(const SOUNDFONT *Font, unsigned Preset, unsigned Key, unsigned Velocity, SOUNDFONT_ZONE *Zones, unsigned MaxZones);
