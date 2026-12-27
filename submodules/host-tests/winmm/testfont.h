/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A small SoundFont in memory, and checks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) \
    do \
    { \
        Checks++; \
        if (!(cond)) \
        { \
            Failures++; \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

static int Checks, Failures;

#define WAVE_PERIOD 50
#define WAVE_LENGTH 5000
#define WAVE_LEVEL  16000

typedef struct { unsigned Generator; int Value; } GENERATOR;
typedef struct { unsigned Instrument; const GENERATOR *Generators; unsigned Count; } ZONE;
typedef struct { unsigned Program, Bank; const ZONE *Zones; unsigned Count; } INSTRUMENT;

typedef struct
{
    unsigned char *Data;
    size_t Size;
    size_t Presets, PresetBags, PresetGenerators, Instruments, InstrumentBags, InstrumentGenerators, Samples;
} TEST_FONT;

static void Put16(TEST_FONT *Font, unsigned Value)
{
    Font->Data[Font->Size++] = (unsigned char)Value;
    Font->Data[Font->Size++] = (unsigned char)(Value >> 8);
}

static void Put32(TEST_FONT *Font, unsigned Value)
{
    Put16(Font, Value & 0xFFFF);
    Put16(Font, Value >> 16);
}

static void PutName(TEST_FONT *Font, const char *Name)
{
    memset(Font->Data + Font->Size, 0, 20);
    strcpy((char *)Font->Data + Font->Size, Name);
    Font->Size += 20;
}

static size_t Begin(TEST_FONT *Font, const char *Tag, const char *Type)
{
    memcpy(Font->Data + Font->Size, Tag, 4);
    Font->Size += 8;
    if (Type != NULL)
    {
        memcpy(Font->Data + Font->Size, Type, 4);
        Font->Size += 4;
        return Font->Size - 4;
    }
    return Font->Size;
}

static void End(TEST_FONT *Font, size_t Start)
{
    size_t Size = Font->Size;

    Font->Size = Start - 4;
    Put32(Font, (unsigned)(Size - Start));
    Font->Size = Size;
}

/* One preset for each instrument. Sample 0 is a sine of 441 Hz on key 69 that loops, sample 1 is silence of 100 samples, sample 2 has a loop out of order. */
static __attribute__((unused)) TEST_FONT MakeFont(const INSTRUMENT *Instruments, unsigned Count)
{
    static const char Tables[][5] = {"phdr", "pbag", "pmod", "pgen", "inst", "ibag", "imod", "igen", "shdr"};
    TEST_FONT Font = {0};
    size_t Riff, List, Table;
    unsigned i, j, k, t, Bags, Generators;

    Font.Data = calloc(1, 65536);
    Riff = Begin(&Font, "RIFF", "sfbk");
    List = Begin(&Font, "LIST", "sdta");
    Table = Begin(&Font, "smpl", NULL);
    for (i = 0; i < WAVE_LENGTH + 46 + 100 + 46; i++)
        Put16(&Font, i <= WAVE_LENGTH ? (unsigned)(int)lrint(WAVE_LEVEL * sin(2 * M_PI * i / WAVE_PERIOD)) : 0);
    End(&Font, Table);
    End(&Font, List);
    List = Begin(&Font, "LIST", "pdta");
    for (t = 0; t < 9; t++)
    {
        Table = Begin(&Font, Tables[t], NULL);
        Bags = Generators = 0;
        switch (t)
        {
            case 0:
                Font.Presets = Table;
                for (i = 0; i <= Count; i++)
                {
                    PutName(&Font, i == Count ? "EOP" : "Preset");
                    Put16(&Font, i == Count ? 0 : Instruments[i].Program);
                    Put16(&Font, i == Count ? 0 : Instruments[i].Bank);
                    Put16(&Font, i);
                    Put32(&Font, 0);
                    Put32(&Font, 0);
                    Put32(&Font, 0);
                }
                break;
            case 1:
                Font.PresetBags = Table;
                for (i = 0; i <= Count; i++)
                {
                    Put16(&Font, i);
                    Put16(&Font, 0);
                }
                break;
            case 3:
                Font.PresetGenerators = Table;
                for (i = 0; i <= Count; i++)
                {
                    Put16(&Font, i == Count ? 0 : 41);
                    Put16(&Font, i == Count ? 0 : i);
                }
                break;
            case 4:
                Font.Instruments = Table;
                for (i = 0; i <= Count; i++)
                {
                    PutName(&Font, i == Count ? "EOI" : "Instrument");
                    Put16(&Font, Bags);
                    Bags += i == Count ? 0 : Instruments[i].Count;
                }
                break;
            case 5:
                Font.InstrumentBags = Table;
                for (i = 0; i < Count; i++)
                {
                    for (j = 0; j < Instruments[i].Count; j++)
                    {
                        Put16(&Font, Generators);
                        Put16(&Font, 0);
                        Generators += Instruments[i].Zones[j].Count;
                    }
                }
                Put16(&Font, Generators);
                Put16(&Font, 0);
                break;
            case 7:
                Font.InstrumentGenerators = Table;
                for (i = 0; i < Count; i++)
                {
                    for (j = 0; j < Instruments[i].Count; j++)
                    {
                        for (k = 0; k < Instruments[i].Zones[j].Count; k++)
                        {
                            Put16(&Font, Instruments[i].Zones[j].Generators[k].Generator);
                            Put16(&Font, (unsigned)Instruments[i].Zones[j].Generators[k].Value & 0xFFFF);
                        }
                    }
                }
                Put32(&Font, 0);
                break;
            case 8:
                Font.Samples = Table;
                for (i = 0; i < 4; i++)
                {
                    PutName(&Font, i == 3 ? "EOS" : "Sample");
                    Put32(&Font, i == 1 ? WAVE_LENGTH + 46 : 0);
                    Put32(&Font, i == 3 ? 0 : i == 1 ? WAVE_LENGTH + 146 : WAVE_LENGTH);
                    Put32(&Font, i == 0 ? WAVE_PERIOD : i == 2 ? 400 : 0);
                    Put32(&Font, i == 0 ? WAVE_LENGTH - WAVE_PERIOD : i == 2 ? 300 : 0);
                    Put32(&Font, 22050);
                    Put16(&Font, 69);
                    Put16(&Font, 0);
                    Put16(&Font, 1);
                }
                break;
            default:
                memset(Font.Data + Font.Size, 0, 10);
                Font.Size += 10;
                break;
        }
        End(&Font, Table);
    }
    End(&Font, List);
    End(&Font, Riff);
    /* An allocation of the exact size lets ASan see a read past the end */
    Font.Data = realloc(Font.Data, Font.Size);
    return Font;
}
