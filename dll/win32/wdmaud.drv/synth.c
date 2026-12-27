/*
 * PROJECT:     LiberNT Multimedia Driver for Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Wavetable synthesizer in integer arithmetic
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <string.h>
#include "synth.h"

/* TODO: filter resonance, reverb and chorus */

#define DRUM_CHANNEL 9
#define DRUM_BANK    128
#define MAX_ZONES    8

/* An envelope level is in tenths of a percent, or centibels above silence, with 16 bits of fraction */
#define LEVEL_FULL   (1000 << 16)
#define LEVEL_SILENT (100 << 16)
#define FAST_RELEASE (LEVEL_FULL / 4)

/* A gain has 15 bits for the volume and 8 more for the steps of a ramp */
#define GAIN_SHIFT   8
#define MIX_SHIFT    10
#define OUTPUT_SHIFT 6

#define MIN_CUTOFF    1500
#define MAX_CUTOFF    13500
#define FILTER_OPEN   2000
#define MAX_INCREMENT (16 << 16)
#define LFO_ONE       1024

/* 65536 * 2 ^ (i / 64) */
static const uint32_t Exp2Table[65] =
{
    65536, 66250, 66971, 67700, 68438, 69183, 69936, 70698, 71468, 72246,
    73032, 73828, 74632, 75444, 76266, 77096, 77936, 78785, 79642, 80510,
    81386, 82273, 83169, 84074, 84990, 85915, 86851, 87796, 88752, 89719,
    90696, 91684, 92682, 93691, 94711, 95743, 96785, 97839, 98905, 99982,
    101070, 102171, 103283, 104408, 105545, 106694, 107856, 109031, 110218, 111418,
    112631, 113858, 115098, 116351, 117618, 118899, 120194, 121502, 122825, 124163,
    125515, 126882, 128263, 129660, 131072,
};

/* 400 * log10(127 / i): the attenuation in centibels for a velocity or a volume */
static const uint16_t LoudnessTable[128] =
{
    960, 842, 721, 651, 601, 562, 530, 503, 480, 460, 442, 425, 410, 396, 383, 371,
    360, 349, 339, 330, 321, 313, 305, 297, 289, 282, 276, 269, 263, 257, 251, 245,
    239, 234, 229, 224, 219, 214, 210, 205, 201, 196, 192, 188, 184, 180, 176, 173,
    169, 165, 162, 158, 155, 152, 149, 145, 142, 139, 136, 133, 130, 127, 125, 122,
    119, 116, 114, 111, 109, 106, 103, 101, 99, 96, 94, 91, 89, 87, 85, 82,
    80, 78, 76, 74, 72, 70, 68, 66, 64, 62, 60, 58, 56, 54, 52, 50,
    49, 47, 45, 43, 42, 40, 38, 36, 35, 33, 31, 30, 28, 27, 25, 23,
    22, 20, 19, 17, 16, 14, 13, 11, 10, 8, 7, 6, 4, 3, 1, 0,
};

/* 32767 * sin(i / 64 * pi / 2) */
static const uint16_t PanTable[65] =
{
    0, 804, 1608, 2410, 3212, 4011, 4808, 5602, 6393, 7179, 7962, 8739,
    9512, 10278, 11039, 11793, 12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
    18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594, 23170, 23731, 24279, 24811,
    25329, 25832, 26319, 26790, 27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971, 32137, 32285, 32412, 32521,
    32609, 32678, 32728, 32757, 32767,
};

/*
 * Coefficients of a one-pole filter for cutoffs from 1500 to 13500 absolute cents in steps of 100: 2048 * (1 - e ^ -w).
 * Two of these poles in a row reach -3 dB at the cutoff, so w is 1.5538 times that of the cutoff.
 */
static const uint16_t CutoffTable[121] =
{
    18, 19, 20, 21, 22, 23, 25, 26, 28, 29, 31, 33, 35, 37,
    39, 42, 44, 47, 49, 52, 55, 58, 62, 66, 69, 73, 78, 82,
    87, 92, 97, 103, 109, 115, 122, 129, 136, 144, 152, 161, 170, 180,
    190, 201, 212, 224, 237, 250, 264, 278, 293, 309, 326, 344, 363, 382,
    402, 424, 446, 469, 493, 518, 545, 572, 601, 630, 661, 693, 726, 759,
    794, 831, 868, 906, 945, 984, 1025, 1066, 1108, 1151, 1194, 1237, 1281, 1324,
    1368, 1411, 1454, 1496, 1537, 1578, 1617, 1655, 1692, 1727, 1761, 1792, 1822, 1850,
    1875, 1899, 1921, 1940, 1957, 1973, 1986, 1998, 2008, 2016, 2023, 2029, 2033, 2037,
    2040, 2042, 2044, 2045, 2046, 2047, 2047, 2048, 2048,
};

static int32_t Clamp(int32_t Value, int32_t Low, int32_t High)
{
    return Value < Low ? Low : Value > High ? High : Value;
}

/* 65536 * 2 ^ (Cents / 1200) */
static uint32_t Exp2(int32_t Cents)
{
    uint32_t Position, Octave, Value;

    Position = (uint32_t)(Clamp(Cents, -16 * 1200, 14 * 1200) + 16 * 1200);
    Octave = Position / 1200;
    Position = ((Position % 1200) * 55924) >> 10;
    Value = Exp2Table[Position >> 10];
    Value += ((Exp2Table[(Position >> 10) + 1] - Value) * (Position & 1023)) >> 10;
    return Octave >= 16 ? Value << (Octave - 16) : Value >> (16 - Octave);
}

/* A time in timecents as blocks with 8 bits of fraction */
static uint32_t Blocks(int32_t Timecents)
{
    return (uint32_t)(((uint64_t)Exp2(Clamp(Timecents, -12000, 8000)) * (SYNTH_RATE * 256 / SYNTH_BLOCK)) >> 16);
}

/* The step that crosses the full level in a time */
static int32_t Rate(int32_t Timecents)
{
    uint32_t Time = Blocks(Timecents);

    return Time <= 256 ? LEVEL_FULL : (int32_t)(((uint64_t)LEVEL_FULL << 8) / Time);
}

static void EnvelopeStart(SYNTH_ENVELOPE *Envelope, const int16_t *Times, const int16_t *KeyScale, int Key)
{
    Envelope->Stage = StageDelay;
    Envelope->Level = 0;
    Envelope->DelayBlocks = Blocks(Times[0]) >> 8;
    Envelope->AttackRate = Rate(Times[1]);
    Envelope->HoldBlocks = Blocks(Times[2] + KeyScale[0] * (60 - Key)) >> 8;
    Envelope->DecayRate = Rate(Times[3] + KeyScale[1] * (60 - Key));
    Envelope->Sustain = (1000 - Clamp(Times[4], 0, 1000)) << 16;
    Envelope->ReleaseRate = Rate(Times[5]);
}

static void EnvelopeStep(SYNTH_ENVELOPE *Envelope)
{
    switch (Envelope->Stage)
    {
        case StageDelay:
            if (Envelope->DelayBlocks != 0)
            {
                Envelope->DelayBlocks--;
                break;
            }
            Envelope->Stage = StageAttack;
            /* fall through */
        case StageAttack:
            Envelope->Level += Envelope->AttackRate;
            if (Envelope->Level >= LEVEL_FULL)
            {
                Envelope->Level = LEVEL_FULL;
                Envelope->Stage = StageHold;
            }
            break;
        case StageHold:
            if (Envelope->HoldBlocks != 0)
            {
                Envelope->HoldBlocks--;
                break;
            }
            Envelope->Stage = StageDecay;
            /* fall through */
        case StageDecay:
            Envelope->Level -= Envelope->DecayRate;
            if (Envelope->Level <= Envelope->Sustain)
            {
                Envelope->Level = Envelope->Sustain;
                Envelope->Stage = StageSustain;
            }
            break;
        case StageRelease:
            Envelope->Level -= Envelope->ReleaseRate;
            if (Envelope->Level <= 0)
            {
                Envelope->Level = 0;
                Envelope->Stage = StageDone;
            }
            break;
        case StageSustain:
        case StageDone:
            break;
    }
    assert(Envelope->Level >= 0);
    assert(Envelope->Level <= LEVEL_FULL);
}

static void LfoStart(SYNTH_LFO *Lfo, int32_t Delay, int32_t Frequency)
{
    Lfo->Phase = 0;
    Lfo->Step = Exp2(Clamp(Frequency, -16000, 4500)) * 1555;
    Lfo->DelayBlocks = Blocks(Delay) >> 8;
}

/* A triangle from -LFO_ONE to LFO_ONE */
static int32_t LfoStep(SYNTH_LFO *Lfo)
{
    int32_t Position = (int32_t)(Lfo->Phase >> 20);

    if (Lfo->DelayBlocks != 0)
    {
        Lfo->DelayBlocks--;
        return 0;
    }
    Lfo->Phase += Lfo->Step;
    return Position < LFO_ONE ? Position : Position < 3 * LFO_ONE ? 2 * LFO_ONE - Position : Position - 4 * LFO_ONE;
}

static void EndVoice(SYNTH *Synth, unsigned Index)
{
    SYNTH_VOICE *Voice = Synth->Active[Index];

    assert(Index < Synth->VoiceCount);
    Synth->VoiceCount--;
    Synth->Active[Index] = Synth->Active[Synth->VoiceCount];
    Synth->Active[Synth->VoiceCount] = Voice;
}

/* The attack of the modulation is convex, the other stages are lines */
static int32_t ModulationLevel(const SYNTH_VOICE *Voice)
{
    int32_t Level = Voice->Modulation.Level >> 16;

    return Voice->Modulation.Stage == StageAttack ? 1000 - LoudnessTable[Level * 127 / 1000] * 25 / 24 : Level;
}

static void ReleaseVoice(SYNTH_VOICE *Voice, int Fast)
{
    int32_t Attack = Voice->Volume.Level >> 16;

    /* The attack is a line in amplitude, the release one in decibels */
    if (Voice->Volume.Stage == StageAttack)
        Voice->Volume.Level = (1000 - LoudnessTable[Attack * 127 / 1000] / 2) << 16;
    if (Voice->Volume.Stage != StageDone)
        Voice->Volume.Stage = StageRelease;
    Voice->Modulation.Level = ModulationLevel(Voice) << 16;
    if (Voice->Modulation.Stage != StageDone)
        Voice->Modulation.Stage = StageRelease;
    if (Fast)
        Voice->Volume.ReleaseRate = FAST_RELEASE;
    if (Voice->LoopUntilRelease)
    {
        Voice->LoopLength = 0;
        Voice->End = Voice->SampleEnd;
    }
    Voice->KeyState = KeyReleased;
}

static int32_t CutoffCoefficient(int32_t Cents)
{
    uint32_t Position = (uint32_t)(Clamp(Cents, MIN_CUTOFF, MAX_CUTOFF - 1) - MIN_CUTOFF), Index = Position / 100;
    int32_t Value = CutoffTable[Index];

    return Value + (CutoffTable[Index + 1] - Value) * (int32_t)(Position % 100) / 100;
}

/* Sets what is constant for the next SYNTH_BLOCK frames. Returns 0 when the voice is over. */
static int StartBlock(SYNTH *Synth, SYNTH_VOICE *Voice, int First)
{
    const SYNTH_CHANNEL *Channel = &Synth->Channels[Voice->Channel];
    int32_t ModulationLfo, Vibrato, Modulation, Cents, Attenuation, Pan, i;
    uint32_t Gain, Increment;

    if (Voice->Ending)
        return 0;
    EnvelopeStep(&Voice->Volume);
    EnvelopeStep(&Voice->Modulation);
    ModulationLfo = LfoStep(&Voice->ModulationLfo);
    Vibrato = LfoStep(&Voice->Vibrato);
    Modulation = ModulationLevel(Voice);

    Cents = Voice->Pitch + Channel->BendCents + Channel->TuneCents + ModulationLfo * Voice->ModulationLfoPitch / LFO_ONE +
            Vibrato * (Voice->VibratoPitch + (Channel->Modulation + Channel->Pressure) * 50 / 127) / LFO_ONE +
            Modulation * Voice->ModulationPitch / 1000;
    Increment = Exp2(Cents);
    Increment = Increment >= 1u << 26 ? MAX_INCREMENT : (uint32_t)(((uint64_t)Voice->RateRatio * Increment) >> 16);
    Voice->Increment = Voice->Volume.Stage == StageDelay ? 0 : Increment > MAX_INCREMENT ? MAX_INCREMENT : Increment;

    Voice->Coefficient = CutoffCoefficient(Voice->Cutoff + ModulationLfo * Voice->ModulationLfoCutoff / LFO_ONE +
                                           Modulation * Voice->ModulationCutoff / 1000);

    Attenuation = Voice->Attenuation + LoudnessTable[Channel->Volume] + LoudnessTable[Channel->Expression] -
                  ModulationLfo * Voice->ModulationLfoVolume / LFO_ONE;
    if (Voice->Volume.Stage > StageAttack)
        Attenuation += 1000 - (Voice->Volume.Level >> 16);
    Attenuation = Clamp(Attenuation, 0, 1440);
    Gain = Exp2(-((Attenuation * 5102) >> 8));
    if (Voice->Volume.Stage == StageDelay)
        Gain = 0;
    else if (Voice->Volume.Stage == StageAttack)
        Gain = (uint32_t)(((uint64_t)Gain * (uint32_t)Voice->Volume.Level) / LEVEL_FULL);
    else if (Voice->Volume.Stage != StageHold && Voice->Volume.Level <= LEVEL_SILENT)
    {
        Gain = 0;
        Voice->Ending = 1;
    }
    Gain = (uint32_t)(((uint64_t)Gain * Synth->DeviceVolume) >> 16);
    Gain = (uint32_t)(((uint64_t)Gain * Synth->MasterVolume) >> 16);
    assert(Gain <= 0x10000);

    Pan = Clamp(Voice->Pan + Channel->Pan, 0, 128);
    Voice->Gain[0] = Voice->Target[0];
    Voice->Gain[1] = Voice->Target[1];
    Voice->Target[0] = (int32_t)((Gain * ((PanTable[(128 - Pan) / 2] + PanTable[(129 - Pan) / 2]) / 2)) >> 16 << GAIN_SHIFT);
    Voice->Target[1] = (int32_t)((Gain * ((PanTable[Pan / 2] + PanTable[(Pan + 1) / 2]) / 2)) >> 16 << GAIN_SHIFT);
    for (i = 0; i < 2; i++)
    {
        /* A sound that starts at once does so without a ramp, which would take the edge off a drum */
        if (First && Voice->Volume.Stage > StageAttack)
            Voice->Gain[i] = Voice->Target[i];
        Voice->GainStep[i] = (Voice->Target[i] - Voice->Gain[i]) / SYNTH_BLOCK;
    }
    Voice->BlockLeft = SYNTH_BLOCK;
    return 1;
}

/* Adds frames that stay inside the sample. The compiler makes one loop for each value of Filtered and Ramp. */
static inline uint32_t MixRun(SYNTH_VOICE *Voice, int32_t *Frames, unsigned Count, int Filtered, int Ramp)
{
    const int16_t *Cursor = Voice->Cursor, *Sound;
    const int32_t *Stop = Frames + 2 * Count;
    int32_t Left = Voice->Gain[0] >> GAIN_SHIFT, Right = Voice->Gain[1] >> GAIN_SHIFT;
    int32_t First = Voice->Filter[0], Second = Voice->Filter[1], Coefficient = Voice->Coefficient, Sample;
    uint32_t Position = Voice->Fraction, Increment = Voice->Increment;

    assert(Count != 0);
    do
    {
        Sound = Cursor + (Position >> 16);
        Sample = Sound[0];
        Sample += ((Sound[1] - Sample) * (int32_t)((Position & 0xFFFF) >> 1)) >> 15;
        Position += Increment;
        if (Filtered)
        {
            First += ((Sample * 8 - First) * Coefficient) >> 11;
            Second += ((First - Second) * Coefficient) >> 11;
            Sample = Second >> 3;
        }
        if (Ramp)
        {
            Left = Voice->Gain[0] >> GAIN_SHIFT;
            Right = Voice->Gain[1] >> GAIN_SHIFT;
            Voice->Gain[0] += Voice->GainStep[0];
            Voice->Gain[1] += Voice->GainStep[1];
        }
        Frames[0] += (Sample * Left) >> MIX_SHIFT;
        Frames[1] += (Sample * Right) >> MIX_SHIFT;
        Frames += 2;
    }
    while (Frames != Stop);
    Voice->Filter[0] = Filtered ? First : Sample * 8;
    Voice->Filter[1] = Filtered ? Second : Sample * 8;
    return Position;
}

/* Adds frames to the mix. Returns 0 at the end of the sample. */
static int Mix(SYNTH_VOICE *Voice, int32_t *Frames, unsigned Count, int Filtered)
{
    int Ramp = (Voice->GainStep[0] | Voice->GainStep[1]) != 0;
    uint32_t Position, Left;
    unsigned Run;

    assert(Count <= SYNTH_BLOCK);
    while (Count != 0)
    {
        assert(Voice->Cursor < Voice->End);
        Left = (uint32_t)(Voice->End - Voice->Cursor);
        Run = Count;
        if ((Voice->Fraction + Voice->Increment * Count) >> 16 >= Left)
            Run = ((Left << 16) - Voice->Fraction + Voice->Increment - 1) / Voice->Increment;
        if (Filtered)
            Position = Ramp ? MixRun(Voice, Frames, Run, 1, 1) : MixRun(Voice, Frames, Run, 1, 0);
        else
            Position = Ramp ? MixRun(Voice, Frames, Run, 0, 1) : MixRun(Voice, Frames, Run, 0, 0);
        Voice->Cursor += Position >> 16;
        Voice->Fraction = Position & 0xFFFF;
        Frames += 2 * Run;
        Count -= Run;
        while (Voice->Cursor >= Voice->End)
        {
            if (Voice->LoopLength == 0)
                return 0;
            Voice->Cursor -= Voice->LoopLength;
        }
    }
    return 1;
}

static int RenderVoice(SYNTH *Synth, SYNTH_VOICE *Voice, int32_t *Frames, unsigned Count)
{
    unsigned Run;

    while (Count != 0)
    {
        if (Voice->BlockLeft == 0 && !StartBlock(Synth, Voice, 0))
            return 0;
        Run = Count < Voice->BlockLeft ? Count : Voice->BlockLeft;
        if (!Mix(Voice, Frames, Run, Voice->Coefficient < FILTER_OPEN))
            return 0;
        Voice->BlockLeft -= Run;
        Frames += 2 * Run;
        Count -= Run;
    }
    return 1;
}

void SynthRender(SYNTH *Synth, int16_t *Frames, unsigned Count)
{
    int32_t Buffer[2 * SYNTH_BLOCK], Value;
    unsigned Run, i;

    while (Count != 0)
    {
        if (Synth->VoiceCount == 0)
        {
            memset(Frames, 0, Count * 2 * sizeof(*Frames));
            return;
        }
        Run = Count < SYNTH_BLOCK ? Count : SYNTH_BLOCK;
        memset(Buffer, 0, Run * 2 * sizeof(*Buffer));
        for (i = Synth->VoiceCount; i-- != 0;)
        {
            if (!RenderVoice(Synth, Synth->Active[i], Buffer, Run))
                EndVoice(Synth, i);
        }
        for (i = 0; i < 2 * Run; i++)
        {
            Value = Buffer[i] >> OUTPUT_SHIFT;
            if (Value != (int16_t)Value)
                Value = Value < 0 ? INT16_MIN : INT16_MAX;
            Frames[i] = (int16_t)Value;
        }
        Frames += 2 * Run;
        Count -= Run;
    }
}

/* Takes the place of the quietest voice, of those with a released key if there are any, when all are in use */
static SYNTH_VOICE *NewVoice(SYNTH *Synth, uint32_t Note)
{
    const SYNTH_VOICE *Voice;
    unsigned i, Best = SYNTH_VOICES;
    int32_t Loudness, Lowest = INT32_MAX;

    if (Synth->VoiceCount == SYNTH_VOICES)
    {
        for (i = 0; i < SYNTH_VOICES; i++)
        {
            Voice = Synth->Active[i];
            if (Voice->Note == Note)
                continue;
            Loudness = Voice->Target[0] + Voice->Target[1] + (Voice->KeyState == KeyReleased ? 0 : 1 << 28);
            if (Loudness < Lowest)
            {
                Lowest = Loudness;
                Best = i;
            }
        }
        if (Best == SYNTH_VOICES)
            return NULL;
        EndVoice(Synth, Best);
    }
    assert(Synth->VoiceCount < SYNTH_VOICES);
    return Synth->Active[Synth->VoiceCount++];
}

static void StartVoice(SYNTH *Synth, const SOUNDFONT_ZONE *Zone, unsigned Channel, unsigned Key, unsigned Velocity, uint32_t Note)
{
    const int16_t *Generators = Zone->Generators, *Samples = Synth->Font->Samples;
    SYNTH_VOICE *Voice = NewVoice(Synth, Note);
    int PlayedKey = Key, Root = Zone->RootKey;

    if (Voice == NULL)
        return;
    assert(Zone->Start < Zone->End);
    assert(Zone->End < Synth->Font->SampleCount);
    memset(Voice, 0, sizeof(*Voice));
    if (Generators[GEN_KEY] >= 0 && Generators[GEN_KEY] <= 127)
        PlayedKey = Generators[GEN_KEY];
    if (Generators[GEN_VELOCITY] > 0 && Generators[GEN_VELOCITY] <= 127)
        Velocity = Generators[GEN_VELOCITY];
    if (Generators[GEN_ROOT_KEY] >= 0 && Generators[GEN_ROOT_KEY] <= 127)
        Root = Generators[GEN_ROOT_KEY];

    Voice->Cursor = Samples + Zone->Start;
    Voice->SampleEnd = Samples + Zone->End;
    Voice->End = Voice->SampleEnd;
    if (Zone->LoopEnd != 0)
    {
        assert(Zone->LoopStart < Zone->LoopEnd);
        assert(Zone->LoopEnd <= Zone->End);
        Voice->End = Samples + Zone->LoopEnd;
        Voice->LoopLength = Zone->LoopEnd - Zone->LoopStart;
        Voice->LoopUntilRelease = (Generators[GEN_SAMPLE_MODES] & 3) == 3;
    }
    Voice->RateRatio = (uint32_t)(((uint64_t)Zone->SampleRate << 16) / SYNTH_RATE);
    Voice->Pitch = (PlayedKey - Root) * Generators[GEN_SCALE_TUNE] + Generators[GEN_COARSE_TUNE] * 100 + Generators[GEN_FINE_TUNE] + Zone->Correction;

    /* SoundFonts are made for hardware that applies 0.4 of the attenuation they ask for */
    Voice->Attenuation = Clamp(Generators[GEN_ATTENUATION], 0, 1440) * 2 / 5 + LoudnessTable[Velocity];
    Voice->Pan = Clamp(Generators[GEN_PAN], -500, 500) * 64 / 500;
    Voice->ModulationLfoPitch = Generators[GEN_MOD_LFO_PITCH];
    Voice->VibratoPitch = Generators[GEN_VIB_LFO_PITCH];
    Voice->ModulationPitch = Generators[GEN_MOD_ENV_PITCH];
    Voice->Cutoff = Generators[GEN_CUTOFF];
    Voice->ModulationLfoCutoff = Generators[GEN_MOD_LFO_CUTOFF];
    Voice->ModulationCutoff = Generators[GEN_MOD_ENV_CUTOFF];
    Voice->ModulationLfoVolume = Generators[GEN_MOD_LFO_VOLUME];
    EnvelopeStart(&Voice->Volume, &Generators[GEN_VOL_ENV], &Generators[GEN_VOL_ENV + 6], PlayedKey);
    EnvelopeStart(&Voice->Modulation, &Generators[GEN_MOD_ENV], &Generators[GEN_MOD_ENV + 6], PlayedKey);
    LfoStart(&Voice->ModulationLfo, Generators[GEN_MOD_LFO_DELAY], Generators[GEN_MOD_LFO_RATE]);
    LfoStart(&Voice->Vibrato, Generators[GEN_VIB_LFO_DELAY], Generators[GEN_VIB_LFO_RATE]);
    Voice->ExclusiveClass = (uint16_t)Generators[GEN_EXCLUSIVE_CLASS];
    Voice->Channel = (uint8_t)Channel;
    Voice->Key = (uint8_t)Key;
    Voice->Note = Note;
    Voice->KeyState = KeyHeld;
    StartBlock(Synth, Voice, 1);
}

static void NoteOff(SYNTH *Synth, unsigned Channel, unsigned Key)
{
    SYNTH_VOICE *Voice;
    unsigned i;

    for (i = 0; i < Synth->VoiceCount; i++)
    {
        Voice = Synth->Active[i];
        if (Voice->Channel != Channel || Voice->Key != Key || Voice->KeyState != KeyHeld)
            continue;
        if (Synth->Channels[Channel].Sustain)
            Voice->KeyState = KeySustained;
        else
            ReleaseVoice(Voice, 0);
    }
}

static int FindPreset(const SYNTH *Synth, unsigned Channel)
{
    const SYNTH_CHANNEL *State = &Synth->Channels[Channel];
    unsigned Bank = Channel == DRUM_CHANNEL ? DRUM_BANK : State->Bank;
    int Preset;

    Preset = SoundFontFindPreset(Synth->Font, Bank, State->Program);
    if (Preset < 0)
        Preset = Bank == DRUM_BANK ? SoundFontFindPreset(Synth->Font, Bank, 0) : SoundFontFindPreset(Synth->Font, 0, State->Program);
    return Preset;
}

static void NoteOn(SYNTH *Synth, unsigned Channel, unsigned Key, unsigned Velocity)
{
    SOUNDFONT_ZONE Zones[MAX_ZONES];
    SYNTH_VOICE *Voice;
    unsigned Count, i, j;
    uint32_t Note = ++Synth->Note;

    if (Synth->Channels[Channel].Preset < 0)
        return;
    Count = SoundFontFindZones(Synth->Font, (unsigned)Synth->Channels[Channel].Preset, Key, Velocity, Zones, MAX_ZONES);
    for (i = 0; i < Synth->VoiceCount; i++)
    {
        Voice = Synth->Active[i];
        if (Voice->Channel != Channel)
            continue;
        if (Voice->Key == Key && Voice->KeyState != KeyReleased)
            ReleaseVoice(Voice, 0);
        for (j = 0; j < Count; j++)
        {
            if (Voice->ExclusiveClass != 0 && Voice->ExclusiveClass == (uint16_t)Zones[j].Generators[GEN_EXCLUSIVE_CLASS])
                ReleaseVoice(Voice, 1);
        }
    }
    for (i = 0; i < Count; i++)
        StartVoice(Synth, &Zones[i], Channel, Key, Velocity, Note);
}

static void SetTuning(SYNTH_CHANNEL *Channel)
{
    int32_t Range = (Channel->BendRange >> 7) * 100 + (Channel->BendRange & 0x7F);

    Channel->BendCents = ((int32_t)Channel->Bend - 0x2000) * Range / 0x2000;
    Channel->TuneCents = ((int32_t)Channel->CoarseTune - 64) * 100 + ((int32_t)Channel->FineTune - 0x2000) * 100 / 0x2000;
}

static void ResetControllers(SYNTH_CHANNEL *Channel)
{
    Channel->Modulation = 0;
    Channel->Pressure = 0;
    Channel->Expression = 127;
    Channel->Sustain = 0;
    Channel->Bend = 0x2000;
    Channel->Parameter = 0x3FFF;
    SetTuning(Channel);
}

static void ReleaseChannel(SYNTH *Synth, unsigned Channel, SYNTH_KEY_STATE Only, int Fast)
{
    SYNTH_VOICE *Voice;
    unsigned i;

    for (i = 0; i < Synth->VoiceCount; i++)
    {
        Voice = Synth->Active[i];
        if (Voice->Channel == Channel && (Fast || Voice->KeyState == Only))
            ReleaseVoice(Voice, Fast);
    }
}

static void AllNotesOff(SYNTH *Synth, unsigned Channel)
{
    unsigned Key;

    if (!Synth->Channels[Channel].Sustain)
    {
        ReleaseChannel(Synth, Channel, KeyHeld, 0);
        return;
    }
    for (Key = 0; Key < 128; Key++)
        NoteOff(Synth, Channel, Key);
}

static void SetParameter(SYNTH_CHANNEL *Channel, unsigned Value, int Low)
{
    switch (Channel->Parameter)
    {
        case 0:
            Channel->BendRange = (uint16_t)(Low ? (Channel->BendRange & 0x3F80) | Value : Value << 7);
            break;
        case 1:
            Channel->FineTune = (uint16_t)(Low ? (Channel->FineTune & 0x3F80) | Value : (Channel->FineTune & 0x7F) | (Value << 7));
            break;
        case 2:
            if (!Low)
                Channel->CoarseTune = (uint8_t)Value;
            break;
        default:
            return;
    }
    SetTuning(Channel);
}

static void Control(SYNTH *Synth, unsigned Number, unsigned Controller, unsigned Value)
{
    SYNTH_CHANNEL *Channel = &Synth->Channels[Number];

    switch (Controller)
    {
        case 0:
            Channel->Bank = (uint8_t)Value;
            break;
        case 1:
            Channel->Modulation = (uint8_t)Value;
            break;
        case 6:
        case 38:
            SetParameter(Channel, Value, Controller == 38);
            break;
        case 7:
            Channel->Volume = (uint8_t)Value;
            break;
        case 10:
            Channel->Pan = (uint8_t)Value;
            break;
        case 11:
            Channel->Expression = (uint8_t)Value;
            break;
        case 64:
            Channel->Sustain = Value >= 64;
            if (!Channel->Sustain)
                ReleaseChannel(Synth, Number, KeySustained, 0);
            break;
        case 98:
        case 99:
            Channel->Parameter = 0x3FFF;
            break;
        case 100:
            Channel->Parameter = (uint16_t)((Channel->Parameter & 0x3F80) | Value);
            break;
        case 101:
            Channel->Parameter = (uint16_t)((Channel->Parameter & 0x7F) | (Value << 7));
            break;
        case 120:
            ReleaseChannel(Synth, Number, KeyHeld, 1);
            break;
        case 121:
            ResetControllers(Channel);
            ReleaseChannel(Synth, Number, KeySustained, 0);
            break;
        case 123:
        case 124:
        case 125:
        case 126:
        case 127:
            AllNotesOff(Synth, Number);
            break;
    }
}

static void ResetState(SYNTH *Synth)
{
    SYNTH_CHANNEL *Channel;
    unsigned i;

    Synth->MasterVolume = SYNTH_FULL_VOLUME;
    for (i = 0; i < SYNTH_CHANNELS; i++)
    {
        Channel = &Synth->Channels[i];
        Channel->Bank = 0;
        Channel->Program = 0;
        Channel->Volume = 100;
        Channel->Pan = 64;
        Channel->BendRange = 2 << 7;
        Channel->FineTune = 0x2000;
        Channel->CoarseTune = 64;
        Channel->Preset = FindPreset(Synth, i);
        ResetControllers(Channel);
    }
}

void SynthInit(SYNTH *Synth, const SOUNDFONT *Font)
{
    unsigned i;

    memset(Synth, 0, sizeof(*Synth));
    Synth->Font = Font;
    Synth->DeviceVolume = SYNTH_FULL_VOLUME;
    for (i = 0; i < SYNTH_VOICES; i++)
        Synth->Active[i] = &Synth->Voices[i];
    ResetState(Synth);
}

void SynthSetVolume(SYNTH *Synth, uint32_t Volume)
{
    assert(Volume <= SYNTH_FULL_VOLUME);
    Synth->DeviceVolume = Volume;
}

void SynthRelease(SYNTH *Synth)
{
    unsigned i;

    for (i = 0; i < SYNTH_CHANNELS; i++)
        Synth->Channels[i].Sustain = 0;
    for (i = 0; i < Synth->VoiceCount; i++)
    {
        if (Synth->Active[i]->KeyState != KeyReleased)
            ReleaseVoice(Synth->Active[i], 0);
    }
}

void SynthSilence(SYNTH *Synth)
{
    Synth->VoiceCount = 0;
}

void SynthEvent(SYNTH *Synth, uint32_t Event)
{
    unsigned Number = Event & 0x0F, First = (Event >> 8) & 0x7F, Second = (Event >> 16) & 0x7F, i;
    SYNTH_CHANNEL *Channel = &Synth->Channels[Number];

    switch (Event & 0xF0)
    {
        case 0x80:
            NoteOff(Synth, Number, First);
            break;
        case 0x90:
            if (Second != 0)
                NoteOn(Synth, Number, First, Second);
            else
                NoteOff(Synth, Number, First);
            break;
        case 0xB0:
            Control(Synth, Number, First, Second);
            break;
        case 0xC0:
            Channel->Program = (uint8_t)First;
            Channel->Preset = FindPreset(Synth, Number);
            break;
        case 0xD0:
            Channel->Pressure = (uint8_t)First;
            break;
        case 0xE0:
            Channel->Bend = (uint16_t)(First | (Second << 7));
            SetTuning(Channel);
            break;
        case 0xF0:
            if ((Event & 0xFF) == SYNTH_EVENT_MASTER_VOLUME)
                Synth->MasterVolume = (First | (Second << 7)) * SYNTH_FULL_VOLUME / 0x3FFF;
            if ((Event & 0xFF) != SYNTH_EVENT_RESET)
                break;
            for (i = 0; i < SYNTH_CHANNELS; i++)
                ReleaseChannel(Synth, i, KeyHeld, 1);
            ResetState(Synth);
            break;
    }
}

unsigned SynthMessageLength(uint8_t Status)
{
    if (Status >= 0xF0)
        return Status == 0xF2 ? 3 : (Status == 0xF1 || Status == 0xF3) ? 2 : 1;
    return (Status & 0xE0) == 0xC0 ? 2 : 3;
}

/* The bytes between F0 and F7 */
static int ParseExclusive(const uint8_t *Data, size_t Length, SYNTH_EMIT Emit, void *Context)
{
    static const uint8_t GsReset[] = {0x42, 0x12, 0x40, 0x00, 0x7F, 0x00, 0x41};

    if (Length == 4 && Data[0] == 0x7E && Data[2] == 0x09 && (Data[3] == 0x01 || Data[3] == 0x03))
        return Emit(Context, SYNTH_EVENT_RESET);
    if (Length == 6 && Data[0] == 0x7F && Data[2] == 0x04 && Data[3] == 0x01)
        return Emit(Context, SYNTH_EVENT_MASTER_VOLUME | ((uint32_t)Data[4] << 8) | ((uint32_t)Data[5] << 16));
    if (Length == 9 && Data[0] == 0x41 && memcmp(Data + 2, GsReset, sizeof(GsReset)) == 0)
        return Emit(Context, SYNTH_EVENT_RESET);
    return 1;
}

int SynthParse(const uint8_t *Data, size_t Length, SYNTH_EMIT Emit, void *Context)
{
    uint8_t Status = 0;
    size_t i = 0, End;
    uint32_t Event;
    unsigned Size, j;

    while (i < Length)
    {
        if (Data[i] == 0xF0)
        {
            for (End = ++i; End < Length && !(Data[End] & 0x80); End++);
            if (End < Length && Data[End] == 0xF7 && !ParseExclusive(Data + i, End - i, Emit, Context))
                return 0;
            i = End;
            Status = 0;
            continue;
        }
        if (Data[i] & 0x80)
        {
            /* A message of one byte may come in the middle of others */
            if (Data[i] < 0xF8)
                Status = Data[i];
            i++;
            if (Status >= 0xF0)
                Status = 0;
            continue;
        }
        if (Status == 0)
        {
            i++;
            continue;
        }
        Size = SynthMessageLength(Status);
        Event = Status;
        for (j = 1; j < Size && i < Length && !(Data[i] & 0x80); j++)
            Event |= (uint32_t)Data[i++] << (8 * j);
        if (j == Size && !Emit(Context, Event))
            return 0;
    }
    return 1;
}
