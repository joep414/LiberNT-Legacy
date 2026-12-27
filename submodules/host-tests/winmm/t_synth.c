/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The wavetable synthesizer (dll/win32/wdmaud.drv/synth.c), under ASan and UBSan
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "testfont.h"
#include "soundfont.c"
#include "synth.c"

#define FRAMES 22050

#define ON(Channel, Key, Velocity) (0x90 | (Channel) | ((Key) << 8) | ((Velocity) << 16))
#define OFF(Channel, Key) (0x80 | (Channel) | ((Key) << 8))
#define CC(Channel, Number, Value) (0xB0 | (Channel) | ((Number) << 8) | ((Value) << 16))
#define PROGRAM(Channel, Number) (0xC0 | (Channel) | ((Number) << 8))
#define BEND(Channel, Value) (0xE0 | (Channel) | (((Value) & 0x7F) << 8) | (((Value) >> 7) << 16))

static const GENERATOR Plain[] = {{GEN_SAMPLE_MODES, 1}, {GEN_SAMPLE, 0}};
static const GENERATOR Once[] = {{GEN_SAMPLE, 0}};
static const GENERATOR Slow[] = {{GEN_VOL_ENV + 1, 0}, {GEN_VOL_ENV + 5, 0}, {GEN_SAMPLE_MODES, 1}, {GEN_SAMPLE, 0}};
static const GENERATOR Dark[] = {{GEN_CUTOFF, 4500}, {GEN_SAMPLE_MODES, 1}, {GEN_SAMPLE, 0}};
static const GENERATOR Fading[] = {{GEN_VOL_ENV + 3, -1200}, {GEN_VOL_ENV + 4, 1000}, {GEN_SAMPLE_MODES, 1}, {GEN_SAMPLE, 0}};
static const GENERATOR OpenHat[] = {{GEN_KEY_RANGE, 46 | (46 << 8)}, {GEN_EXCLUSIVE_CLASS, 1}, {GEN_SAMPLE_MODES, 1}, {GEN_SAMPLE, 0}};
static const GENERATOR ClosedHat[] = {{GEN_KEY_RANGE, 42 | (42 << 8)}, {GEN_EXCLUSIVE_CLASS, 1}, {GEN_SAMPLE_MODES, 1}, {GEN_SAMPLE, 0}};
static const GENERATOR Snare[] = {{GEN_KEY_RANGE, 38 | (38 << 8)}, {GEN_SAMPLE_MODES, 1}, {GEN_SAMPLE, 0}};
static const GENERATOR Late[] = {{GEN_VOL_ENV, -1200}, {GEN_SAMPLE_MODES, 1}, {GEN_SAMPLE, 0}};
static const GENERATOR LoopHeld[] = {{GEN_VOL_ENV + 5, 2400}, {GEN_SAMPLE_MODES, 3}, {GEN_SAMPLE, 0}};
static const GENERATOR Rising[] = {{GEN_MOD_ENV_PITCH, 1200}, {GEN_MOD_ENV + 1, 0}, {GEN_MOD_ENV + 5, 6000}, {GEN_VOL_ENV + 5, 6000}, {GEN_SAMPLE_MODES, 1}, {GEN_SAMPLE, 0}};
static const ZONE Zones[] = {{0, Plain, 2}, {0, Once, 1}, {0, Slow, 4}, {0, Dark, 3}, {0, Fading, 4}, {0, Late, 3}, {0, LoopHeld, 3}, {0, Rising, 6}};
static const ZONE Kit[] = {{0, OpenHat, 4}, {0, ClosedHat, 4}, {0, Snare, 3}};
static const INSTRUMENT Set[] = {{0, 0, &Zones[0], 1}, {1, 0, &Zones[1], 1}, {2, 0, &Zones[2], 1}, {3, 0, &Zones[3], 1},
                                 {4, 0, &Zones[4], 1}, {5, 0, &Zones[5], 1}, {6, 0, &Zones[6], 1}, {7, 0, &Zones[7], 1}, {0, 128, Kit, 3}, {0, 8, &Zones[3], 1}};

static TEST_FONT File;
static SOUNDFONT Font;
static SYNTH Synth;
static int16_t Output[2 * FRAMES * 2];

static void Start(void)
{
    SynthInit(&Synth, &Font);
    memset(Output, 0x55, sizeof(Output));
}

static int Peak(const int16_t *Frames, unsigned Count, unsigned Side)
{
    int Highest = 0;
    unsigned i;

    for (i = 0; i < Count; i++)
        Highest = abs(Frames[2 * i + Side]) > Highest ? abs(Frames[2 * i + Side]) : Highest;
    return Highest;
}

/* The number of times the left side rises through zero */
static int Cycles(const int16_t *Frames, unsigned Count)
{
    int Total = 0;
    unsigned i;

    for (i = 1; i < Count; i++)
        Total += Frames[2 * i - 2] < 0 && Frames[2 * i] >= 0;
    return Total;
}

static int Near(int Value, int Wanted, int Tolerance)
{
    if (abs(Value - Wanted) <= Tolerance)
        return 1;
    fprintf(stderr, "got %d, wanted %d\n", Value, Wanted);
    return 0;
}

static int CyclesOf(unsigned Key)
{
    SynthEvent(&Synth, ON(0, Key, 127));
    SynthRender(&Synth, Output, FRAMES);
    SynthSilence(&Synth);
    return Cycles(Output, FRAMES);
}

static void TestTables(void)
{
    int Cents, Bad = 0;

    for (Cents = -12000; Cents < 14 * 1200; Cents++)
        Bad += fabs(Exp2(Cents) / (65536 * pow(2, Cents / 1200.0)) - 1) > (Cents < -3600 ? 0.02 : 0.0005);
    CHECK(Bad == 0);
    CHECK(Exp2(0) == 65536);
    CHECK(Exp2(INT32_MIN) == 1 && Exp2(INT32_MAX) == 65536u << 14);
    CHECK(Blocks(0) == 88200);
}

static void TestPitch(void)
{
    Start();
    CHECK(Near(CyclesOf(69), 441, 1));
    CHECK(Near(CyclesOf(81), 882, 1));
    CHECK(Near(CyclesOf(57), 220, 1));
    CHECK(Near(CyclesOf(70), 467, 1));

    /* Two semitones is the range of the wheel until a parameter changes it */
    SynthEvent(&Synth, BEND(0, 0x3FFF));
    CHECK(Near(CyclesOf(69), 495, 1));
    SynthEvent(&Synth, CC(0, 101, 0));
    SynthEvent(&Synth, CC(0, 100, 0));
    SynthEvent(&Synth, CC(0, 6, 12));
    CHECK(Near(CyclesOf(69), 882, 2));
    SynthEvent(&Synth, BEND(0, 0));
    CHECK(Near(CyclesOf(69), 220, 1));
    SynthEvent(&Synth, CC(0, 121, 0));
    CHECK(Near(CyclesOf(69), 441, 1));

    SynthEvent(&Synth, CC(0, 101, 0));
    SynthEvent(&Synth, CC(0, 100, 2));
    SynthEvent(&Synth, CC(0, 6, 76));
    CHECK(Near(CyclesOf(69), 882, 1));
    SynthEvent(&Synth, SYNTH_EVENT_RESET);
    SynthSilence(&Synth);
    CHECK(Near(CyclesOf(69), 441, 1));
}

/* A note starts on the frame it was asked for, and the size of the buffers changes nothing */
static void TestExactFrames(void)
{
    static int16_t Whole[2 * 1000];
    unsigned i, Run, Size;
    int First = -1;

    Start();
    SynthRender(&Synth, Whole, 333);
    SynthEvent(&Synth, ON(0, 69, 127));
    SynthRender(&Synth, Whole + 2 * 333, 667);
    for (i = 0; i < 1000 && First < 0; i++)
        First = Whole[2 * i] != 0 ? (int)i : -1;
    CHECK(First == 334);

    for (Size = 1; Size < 200; Size += 33)
    {
        Start();
        SynthRender(&Synth, Output, 333);
        SynthEvent(&Synth, ON(0, 69, 127));
        for (i = 333; i < 1000; i += Run)
        {
            Run = Size < 1000 - i ? Size : 1000 - i;
            SynthRender(&Synth, Output + 2 * i, Run);
        }
        CHECK(memcmp(Output, Whole, sizeof(Whole)) == 0);
    }
}

static void TestLevels(void)
{
    int Full, Half;

    Start();
    SynthEvent(&Synth, CC(0, 7, 127));
    SynthEvent(&Synth, ON(0, 69, 127));
    SynthRender(&Synth, Output, 4096);
    Full = Peak(Output + 4096, 2048, 0);
    CHECK(Full > 1000);
    CHECK(Near(Peak(Output + 4096, 2048, 1), Full, 1));
    SynthSetVolume(&Synth, SYNTH_FULL_VOLUME / 2);
    SynthRender(&Synth, Output, 4096);
    CHECK(Near(Peak(Output + 4096, 2048, 0), Full / 2, Full / 50));
    SynthSetVolume(&Synth, SYNTH_FULL_VOLUME);
    SynthEvent(&Synth, SYNTH_EVENT_MASTER_VOLUME | (0x7F << 8) | (0x1F << 16));
    SynthRender(&Synth, Output, 4096);
    CHECK(Near(Peak(Output + 4096, 2048, 0), Full / 4, Full / 50));
    SynthEvent(&Synth, SYNTH_EVENT_MASTER_VOLUME | (0x7F << 8) | (0x7F << 16));
    SynthEvent(&Synth, CC(0, 11, 64));
    SynthRender(&Synth, Output, 4096);
    Half = Peak(Output + 4096, 2048, 0);
    CHECK(Near(Half, Full / 4, Full / 50));
    SynthEvent(&Synth, CC(0, 11, 0));
    SynthRender(&Synth, Output, 4096);
    CHECK(Peak(Output + 4096, 2048, 0) == 0);
    SynthEvent(&Synth, CC(0, 11, 127));

    SynthEvent(&Synth, CC(0, 10, 0));
    SynthRender(&Synth, Output, 4096);
    CHECK(Near(Peak(Output + 4096, 2048, 0), Full * 1414 / 1000, Full / 50));
    CHECK(Peak(Output + 4096, 2048, 1) == 0);
    SynthEvent(&Synth, CC(0, 10, 127));
    SynthRender(&Synth, Output, 4096);
    CHECK(Peak(Output + 4096, 2048, 0) < Full / 40);

    /* Every voice at once at full level stays inside 16 bits without a wrap */
    Start();
    SynthEvent(&Synth, CC(0, 7, 127));
    for (Half = 0; Half < SYNTH_VOICES; Half++)
    {
        Synth.Note++;
        SynthEvent(&Synth, ON(Half % 8, 60 + Half / 8, 127));
        SynthEvent(&Synth, CC(Half % 8, 7, 127));
    }
    SynthRender(&Synth, Output, FRAMES);
    CHECK(Peak(Output, FRAMES, 0) >= 32767);
    for (Half = 1, Full = 0; Half < FRAMES; Half++)
        Full += abs(Output[2 * Half] - Output[2 * Half - 2]) > 60000;
    CHECK(Full == 0);
}

static void TestKeys(void)
{
    Start();
    SynthEvent(&Synth, ON(0, 69, 100));
    CHECK(Synth.VoiceCount == 1);
    SynthEvent(&Synth, ON(0, 70, 0));
    SynthEvent(&Synth, OFF(1, 69));
    SynthRender(&Synth, Output, FRAMES);
    CHECK(Synth.VoiceCount == 1);
    SynthEvent(&Synth, OFF(0, 69));
    SynthRender(&Synth, Output, FRAMES);
    CHECK(Synth.VoiceCount == 0);
    CHECK(Peak(Output + FRAMES, FRAMES / 2, 0) == 0);

    /* The pedal keeps a note until it is up */
    SynthEvent(&Synth, CC(0, 64, 127));
    SynthEvent(&Synth, ON(0, 69, 100));
    SynthEvent(&Synth, OFF(0, 69));
    SynthRender(&Synth, Output, FRAMES);
    CHECK(Synth.VoiceCount == 1);
    SynthEvent(&Synth, CC(0, 123, 0));
    SynthRender(&Synth, Output, FRAMES);
    CHECK(Synth.VoiceCount == 1);
    SynthEvent(&Synth, CC(0, 64, 0));
    SynthRender(&Synth, Output, FRAMES);
    CHECK(Synth.VoiceCount == 0);

    SynthEvent(&Synth, CC(0, 64, 127));
    SynthEvent(&Synth, ON(0, 69, 100));
    SynthEvent(&Synth, ON(5, 69, 100));
    SynthRelease(&Synth);
    SynthRender(&Synth, Output, FRAMES);
    CHECK(Synth.VoiceCount == 0);

    /* The same key again lets go of the first note */
    SynthEvent(&Synth, ON(0, 69, 100));
    SynthRender(&Synth, Output, 100);
    SynthEvent(&Synth, ON(0, 69, 100));
    SynthRender(&Synth, Output, FRAMES);
    CHECK(Synth.VoiceCount == 1);
}

/* The loop joins without a step: every period is the same, also across the ends of the loop */
static void TestLoop(void)
{
    unsigned i, Different = 0;

    Start();
    SynthEvent(&Synth, ON(0, 69, 127));
    SynthRender(&Synth, Output, FRAMES);
    for (i = 1000; i + WAVE_PERIOD < FRAMES; i++)
        Different += Output[2 * i] != Output[2 * (i + WAVE_PERIOD)];
    CHECK(Different == 0);
}

static void TestEnds(void)
{
    /* A sample without a loop ends by itself, as does an envelope that falls to silence */
    Start();
    SynthEvent(&Synth, PROGRAM(0, 1));
    SynthEvent(&Synth, ON(0, 69, 127));
    SynthRender(&Synth, Output, WAVE_LENGTH - 1);
    CHECK(Synth.VoiceCount == 1);
    SynthRender(&Synth, Output, 2);
    CHECK(Synth.VoiceCount == 0);
    SynthEvent(&Synth, PROGRAM(0, 4));
    SynthEvent(&Synth, ON(0, 69, 127));
    SynthRender(&Synth, Output, FRAMES);
    CHECK(Synth.VoiceCount == 0);

    /* A loop for as long as the key is down */
    SynthEvent(&Synth, PROGRAM(0, 6));
    SynthEvent(&Synth, ON(0, 69, 127));
    SynthRender(&Synth, Output, FRAMES);
    CHECK(Synth.VoiceCount == 1);
    SynthEvent(&Synth, OFF(0, 69));
    SynthRender(&Synth, Output, WAVE_LENGTH + 1);
    CHECK(Synth.VoiceCount == 0);
}

static void TestEnvelope(void)
{
    int Full, Early;

    Start();
    SynthEvent(&Synth, PROGRAM(0, 2));
    SynthEvent(&Synth, ON(0, 69, 127));
    SynthRender(&Synth, Output, 2 * FRAMES);
    Full = Peak(Output + 2 * (FRAMES + 2000), 2000, 0);
    Early = Peak(Output + 2 * (FRAMES / 2 - 25), 50, 0);
    CHECK(Near(Early, Full / 2, Full / 20));

    /* The release falls 100 dB in its time: a tenth of a second is 10 dB */
    SynthEvent(&Synth, OFF(0, 69));
    SynthRender(&Synth, Output, FRAMES);
    CHECK(Near(Peak(Output + 2 * (FRAMES / 10 - 25), 50, 0), Full * 316 / 1000, Full / 25));

    Start();
    SynthEvent(&Synth, PROGRAM(0, 5));
    SynthEvent(&Synth, ON(0, 69, 127));
    SynthRender(&Synth, Output, FRAMES);
    CHECK(Peak(Output, FRAMES / 2 - 128, 0) == 0);
    CHECK(Peak(Output + FRAMES, FRAMES / 2, 0) > 1000);
}

/* The attack of the modulation is convex: after half of its time it is at 1 - 400 / 960 * log10(2), or 87 percent */
static void TestModulationAttack(void)
{
    Start();
    SynthEvent(&Synth, PROGRAM(0, 7));
    SynthEvent(&Synth, ON(0, 69, 127));
    SynthRender(&Synth, Output, FRAMES);
    CHECK(Near(Cycles(Output + 2 * (FRAMES * 9 / 20), FRAMES / 10), 81, 2));
    SynthSilence(&Synth);

    SynthEvent(&Synth, ON(0, 69, 127));
    SynthRender(&Synth, Output, FRAMES / 2);
    SynthEvent(&Synth, OFF(0, 69));
    SynthRender(&Synth, Output, FRAMES / 10);
    CHECK(Near(Cycles(Output, FRAMES / 10), 80, 2));
    SynthSilence(&Synth);
}

static void TestFilter(void)
{
    int Open, Low, High;

    /* 4500 cents are 110 Hz, two octaves under the sine: the two poles take off about 21 dB */
    Start();
    SynthEvent(&Synth, ON(0, 69, 127));
    SynthRender(&Synth, Output, FRAMES);
    Open = Peak(Output + FRAMES, FRAMES / 4, 0);
    SynthSilence(&Synth);
    SynthEvent(&Synth, PROGRAM(0, 3));
    SynthEvent(&Synth, ON(0, 69, 127));
    SynthRender(&Synth, Output, FRAMES);
    High = Peak(Output + FRAMES, FRAMES / 4, 0);
    CHECK(High * 20 > Open && High * 5 < Open);
    SynthSilence(&Synth);
    SynthEvent(&Synth, ON(0, 33, 127));
    SynthRender(&Synth, Output, FRAMES);
    Low = Peak(Output + FRAMES, FRAMES / 4, 0);
    CHECK(Low * 100 > Open * 75);
}

static void TestDrums(void)
{
    Start();
    SynthEvent(&Synth, PROGRAM(9, 25));
    SynthEvent(&Synth, ON(9, 46, 127));
    SynthEvent(&Synth, ON(9, 38, 127));
    CHECK(Synth.VoiceCount == 2);
    SynthRender(&Synth, Output, 1000);
    CHECK(Synth.VoiceCount == 2);
    SynthEvent(&Synth, ON(9, 42, 127));
    SynthRender(&Synth, Output, 1000);
    CHECK(Synth.VoiceCount == 2);
    CHECK(Synth.Active[0]->Key != 46 && Synth.Active[1]->Key != 46);

    /* A bank without the program falls back to the first one */
    SynthEvent(&Synth, CC(0, 0, 8));
    SynthEvent(&Synth, PROGRAM(0, 2));
    CHECK(Synth.Channels[0].Preset == 2);
    SynthEvent(&Synth, PROGRAM(0, 0));
    CHECK(Synth.Channels[0].Preset == 9);
    SynthEvent(&Synth, PROGRAM(0, 90));
    CHECK(Synth.Channels[0].Preset == -1);
    SynthSilence(&Synth);
    SynthEvent(&Synth, ON(0, 69, 127));
    CHECK(Synth.VoiceCount == 0);
}

static void TestStealing(void)
{
    unsigned i, Loud = 0;

    Start();
    for (i = 0; i < SYNTH_VOICES; i++)
        SynthEvent(&Synth, ON(i % 4, 40 + i, i == 7 ? 20 : 100));
    CHECK(Synth.VoiceCount == SYNTH_VOICES);
    SynthEvent(&Synth, ON(5, 100, 100));
    CHECK(Synth.VoiceCount == SYNTH_VOICES);
    for (i = 0; i < SYNTH_VOICES; i++)
        Loud += Synth.Active[i]->Key == 47;
    CHECK(Loud == 0);

    /* A released note goes first, even if it is louder */
    SynthEvent(&Synth, ON(6, 1, 1));
    SynthEvent(&Synth, OFF(0, 48));
    SynthEvent(&Synth, ON(5, 101, 100));
    for (i = 0, Loud = 0; i < SYNTH_VOICES; i++)
        Loud += Synth.Active[i]->Key == 48 ? 100 : Synth.Active[i]->Key == 1;
    CHECK(Loud == 1);
}

static uint32_t Events[16];
static unsigned EventCount, EventLimit;

static int Store(void *Context, uint32_t Event)
{
    CHECK(Context == &EventCount);
    if (EventCount == EventLimit)
        return 0;
    Events[EventCount++] = Event;
    return 1;
}

static int Parse(const char *Data, size_t Length)
{
    EventCount = 0;
    return SynthParse((const uint8_t *)Data, Length, Store, &EventCount);
}

static void TestParse(void)
{
    EventLimit = 16;
    CHECK(Parse("\x90\x3C\x40\x3E\x41\xF8\xC1\x05", 8) && EventCount == 3);
    CHECK(Events[0] == 0x403C90 && Events[1] == 0x413E90 && Events[2] == 0x05C1);
    CHECK(Parse("\xF0\x7E\x7F\x09\x01\xF7", 6) && EventCount == 1 && Events[0] == SYNTH_EVENT_RESET);
    CHECK(Parse("\xF0\x41\x10\x42\x12\x40\x00\x7F\x00\x41\xF7", 11) && EventCount == 1 && Events[0] == SYNTH_EVENT_RESET);
    CHECK(Parse("\xF0\x7F\x7F\x04\x01\x12\x34\xF7", 8) && EventCount == 1 && Events[0] == 0x3412F4);
    CHECK(Parse("\xF0\x7E\x7F\x09\x01", 5) && EventCount == 0);
    CHECK(Parse("\xF0\x43\x10\xF7\x3C\x40\x80\x01\x02", 9) && EventCount == 1 && Events[0] == 0x020180);
    CHECK(Parse("\x90\x3C", 2) && EventCount == 0);
    CHECK(Parse("", 0) && EventCount == 0);
    EventLimit = 1;
    CHECK(!Parse("\x90\x3C\x40\x3E\x41", 5) && EventCount == 1);
}

/* Any stream of messages keeps the state valid: the assertions of the synthesizer and the sanitizers do the checking */
static void TestAnything(void)
{
    uint32_t Random = 1, Event;
    unsigned i;

    Start();
    for (i = 0; i < 20000; i++)
    {
        Random = Random * 1103515245 + 12345;
        Event = Random >> 8;
        SynthEvent(&Synth, Event | 0x80);
        SynthRender(&Synth, Output, (Random >> 24) % 40);
        if (Synth.VoiceCount > SYNTH_VOICES)
            break;
    }
    CHECK(i == 20000);
}

/* The plain form of what Mix does, one frame after the other */
static int MixSlowly(SYNTH_VOICE *Voice, int32_t *Frames, unsigned Count, int Filtered)
{
    int32_t Sample;
    unsigned i, Side;

    for (i = 0; i < Count; i++)
    {
        Sample = Voice->Cursor[0] + (((Voice->Cursor[1] - Voice->Cursor[0]) * (int32_t)(Voice->Fraction >> 1)) >> 15);
        if (Filtered)
        {
            Voice->Filter[0] += ((Sample * 8 - Voice->Filter[0]) * Voice->Coefficient) >> 11;
            Voice->Filter[1] += ((Voice->Filter[0] - Voice->Filter[1]) * Voice->Coefficient) >> 11;
            Sample = Voice->Filter[1] >> 3;
        }
        else
        {
            Voice->Filter[0] = Voice->Filter[1] = Sample * 8;
        }
        for (Side = 0; Side < 2; Side++)
        {
            Frames[2 * i + Side] += (Sample * (Voice->Gain[Side] >> GAIN_SHIFT)) >> MIX_SHIFT;
            Voice->Gain[Side] += Voice->GainStep[Side];
        }
        Voice->Fraction += Voice->Increment;
        Voice->Cursor += Voice->Fraction >> 16;
        Voice->Fraction &= 0xFFFF;
        while (Voice->Cursor >= Voice->End)
        {
            if (Voice->LoopLength == 0)
                return 0;
            Voice->Cursor -= Voice->LoopLength;
        }
    }
    return 1;
}

static void TestMix(void)
{
    static const uint32_t Increments[] = {0, 1, 0x8000, 0xFFFF, 0x10000, 0x10001, 0x2A3B5, MAX_INCREMENT - 1, MAX_INCREMENT};
    static const uint32_t Loops[] = {0, 1, 2, 3, 50, 999, 1000};
    static int16_t Samples[1001];
    int32_t Fast[2 * SYNTH_BLOCK], Slow[2 * SYNTH_BLOCK];
    SYNTH_VOICE First, Second;
    uint32_t Random = 1;
    unsigned i, Speed, Loop, Case, Count, Bad = 0, Ended = 0;
    int FirstResult, SecondResult;

    for (i = 0; i < 1001; i++)
    {
        Random = Random * 1103515245 + 12345;
        Samples[i] = i % 97 == 0 ? INT16_MIN : i % 89 == 0 ? INT16_MAX : (int16_t)(Random >> 16);
    }
    for (Speed = 0; Speed < sizeof(Increments) / sizeof(Increments[0]); Speed++)
    {
        for (Loop = 0; Loop < sizeof(Loops) / sizeof(Loops[0]); Loop++)
        {
            for (Case = 0; Case < 400; Case++)
            {
                memset(&First, 0, sizeof(First));
                Random = Random * 1103515245 + 12345;
                First.End = Samples + 1000;
                First.Cursor = Samples + (Case % 4 == 0 ? 999 : (Random >> 16) % 1000);
                First.LoopLength = Loops[Loop];
                First.Increment = Increments[Speed];
                Random = Random * 1103515245 + 12345;
                First.Fraction = Case % 5 == 0 ? 0xFFFF : Random >> 16;
                First.Coefficient = 18 + (Random >> 8) % 2031;
                First.Gain[0] = (int32_t)(Random % 32768) << GAIN_SHIFT;
                First.Gain[1] = Case % 3 == 0 ? First.Gain[0] : (int32_t)((Random >> 12) % 32768) << GAIN_SHIFT;
                if (Case & 2)
                {
                    First.GainStep[0] = -First.Gain[0] / SYNTH_BLOCK;
                    First.GainStep[1] = ((32767 << GAIN_SHIFT) - First.Gain[1]) / SYNTH_BLOCK;
                }
                First.Filter[0] = Samples[Case] * 8;
                First.Filter[1] = Samples[Case + 1] * 8;
                Second = First;
                Count = Case % 7 == 0 ? SYNTH_BLOCK : 1 + (Random >> 20) % SYNTH_BLOCK;
                for (i = 0; i < 2 * SYNTH_BLOCK; i++)
                    Fast[i] = Slow[i] = (int32_t)i * 1000;
                FirstResult = Mix(&First, Fast, Count, Case & 1);
                SecondResult = MixSlowly(&Second, Slow, Count, Case & 1);
                Bad += FirstResult != SecondResult || memcmp(Fast, Slow, sizeof(Fast)) != 0;
                Bad += FirstResult && memcmp(&First, &Second, sizeof(First)) != 0;
                Ended += !FirstResult;
            }
        }
    }
    CHECK(Bad == 0);
    CHECK(Ended > 100);
}

int main(void)
{
    File = MakeFont(Set, sizeof(Set) / sizeof(Set[0]));
    CHECK(SoundFontOpen(&Font, File.Data, File.Size));
    TestTables();
    TestPitch();
    TestExactFrames();
    TestLevels();
    TestKeys();
    TestLoop();
    TestEnds();
    TestEnvelope();
    TestModulationAttack();
    TestFilter();
    TestDrums();
    TestStealing();
    TestParse();
    TestAnything();
    TestMix();
    free(File.Data);
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
