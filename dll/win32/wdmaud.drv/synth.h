/*
 * PROJECT:     LiberNT Multimedia Driver for Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Wavetable synthesizer in integer arithmetic
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "soundfont.h"

#define SYNTH_RATE     22050
#define SYNTH_VOICES   32
#define SYNTH_CHANNELS 16
#define SYNTH_BLOCK    64

#define SYNTH_FULL_VOLUME 0x10000

/* Events are short MIDI messages, and these two */
#define SYNTH_EVENT_RESET         0xFF
#define SYNTH_EVENT_MASTER_VOLUME 0xF4

typedef enum _SYNTH_STAGE
{
    StageDelay,
    StageAttack,
    StageHold,
    StageDecay,
    StageSustain,
    StageRelease,
    StageDone
} SYNTH_STAGE;

typedef struct _SYNTH_ENVELOPE
{
    SYNTH_STAGE Stage;
    int32_t Level;
    int32_t Sustain;
    int32_t AttackRate;
    int32_t DecayRate;
    int32_t ReleaseRate;
    uint32_t DelayBlocks;
    uint32_t HoldBlocks;
} SYNTH_ENVELOPE;

typedef struct _SYNTH_LFO
{
    uint32_t Phase;
    uint32_t Step;
    uint32_t DelayBlocks;
} SYNTH_LFO;

typedef enum _SYNTH_KEY_STATE
{
    KeyHeld,
    KeySustained,
    KeyReleased
} SYNTH_KEY_STATE;

typedef struct _SYNTH_VOICE
{
    /* What the inner loop uses */
    const int16_t *Cursor;
    const int16_t *End;
    uint32_t LoopLength;
    uint32_t Fraction;
    uint32_t Increment;
    int32_t Gain[2];
    int32_t GainStep[2];
    int32_t Filter[2];
    int32_t Coefficient;
    uint32_t BlockLeft;

    /* What a new block uses */
    int32_t Target[2];
    uint32_t RateRatio;
    int32_t Pitch;
    int32_t Attenuation;
    int32_t Pan;
    SYNTH_ENVELOPE Volume;
    SYNTH_ENVELOPE Modulation;
    SYNTH_LFO ModulationLfo;
    SYNTH_LFO Vibrato;
    int16_t ModulationLfoPitch;
    int16_t VibratoPitch;
    int16_t ModulationPitch;
    int16_t Cutoff;
    int16_t ModulationLfoCutoff;
    int16_t ModulationCutoff;
    int16_t ModulationLfoVolume;

    const int16_t *SampleEnd;
    uint32_t Note;
    SYNTH_KEY_STATE KeyState;
    uint16_t ExclusiveClass;
    uint8_t Channel;
    uint8_t Key;
    uint8_t LoopUntilRelease;
    uint8_t Ending;
} SYNTH_VOICE;

typedef struct _SYNTH_CHANNEL
{
    int Preset;
    int32_t BendCents;
    int32_t TuneCents;
    uint16_t Bend;
    uint16_t BendRange;
    uint16_t FineTune;
    uint16_t Parameter;
    uint8_t CoarseTune;
    uint8_t Bank;
    uint8_t Program;
    uint8_t Modulation;
    uint8_t Pressure;
    uint8_t Volume;
    uint8_t Expression;
    uint8_t Pan;
    uint8_t Sustain;
} SYNTH_CHANNEL;

typedef struct _SYNTH
{
    const SOUNDFONT *Font;
    uint32_t DeviceVolume;
    uint32_t MasterVolume;
    uint32_t Note;
    unsigned VoiceCount;
    SYNTH_VOICE *Active[SYNTH_VOICES];
    SYNTH_VOICE Voices[SYNTH_VOICES];
    SYNTH_CHANNEL Channels[SYNTH_CHANNELS];
} SYNTH;

typedef int (*SYNTH_EMIT)(void *Context, uint32_t Event);

void SynthInit(SYNTH *Synth, const SOUNDFONT *Font);

/* Volume is at most SYNTH_FULL_VOLUME */
void SynthSetVolume(SYNTH *Synth, uint32_t Volume);

/* Takes a message with its status byte */
void SynthEvent(SYNTH *Synth, uint32_t Event);

/* Lets go of every key and pedal */
void SynthRelease(SYNTH *Synth);

/* Ends every voice at once */
void SynthSilence(SYNTH *Synth);

/* Writes stereo frames */
void SynthRender(SYNTH *Synth, int16_t *Frames, unsigned Count);

/* The number of bytes of a message, by its status byte */
unsigned SynthMessageLength(uint8_t Status);

/* Gives the events of a buffer of MIDI bytes to Emit until that returns 0, and returns 0 in this case */
int SynthParse(const uint8_t *Data, size_t Length, SYNTH_EMIT Emit, void *Context);
