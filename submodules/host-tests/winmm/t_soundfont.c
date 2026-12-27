/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SoundFont files, whole and damaged (dll/win32/wdmaud.drv/soundfont.c), under ASan and UBSan
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>
#include "testfont.h"
#include "soundfont.c"

#define RANGE(Low, High) ((Low) | ((High) << 8))

static const GENERATOR Global[] = {{GEN_PAN, 100}, {GEN_COARSE_TUNE, 1}};
static const GENERATOR Low[] = {{GEN_KEY_RANGE, RANGE(0, 59)}, {GEN_COARSE_TUNE, 3}, {GEN_SAMPLE_MODES, 1}, {GEN_SAMPLE, 0}};
static const GENERATOR High[] = {{GEN_KEY_RANGE, RANGE(60, 127)}, {GEN_VELOCITY_RANGE, RANGE(64, 127)}, {GEN_SAMPLE, 0}};
static const GENERATOR Broken[] = {{GEN_SAMPLE_MODES, 1}, {GEN_SAMPLE, 2}};
static const GENERATOR Outside[] = {{GEN_END_COARSE, 100}, {GEN_SAMPLE, 0}};
static const GENERATOR Backwards[] = {{GEN_START_COARSE, 1}, {GEN_SAMPLE, 0}};
static const ZONE Split[] = {{0, Global, 2}, {0, Low, 4}, {0, High, 3}};
static const ZONE BrokenLoop[] = {{0, Broken, 2}};
static const ZONE OutsideZone[] = {{0, Outside, 2}, {0, Backwards, 2}};
static const INSTRUMENT Set[] = {{5, 0, Split, 3}, {6, 0, BrokenLoop, 1}, {7, 0, OutsideZone, 2}, {0, 128, NULL, 0}};

static void Set16(TEST_FONT *Font, size_t Offset, unsigned Value)
{
    Font->Data[Offset] = (unsigned char)Value;
    Font->Data[Offset + 1] = (unsigned char)(Value >> 8);
}

static void TestLookup(void)
{
    TEST_FONT File = MakeFont(Set, 4);
    SOUNDFONT Font;
    SOUNDFONT_ZONE Zones[4];
    unsigned Preset;

    CHECK(SoundFontOpen(&Font, File.Data, File.Size));
    CHECK(SoundFontFindPreset(&Font, 0, 5) == 0);
    CHECK(SoundFontFindPreset(&Font, 128, 0) == 3);
    CHECK(SoundFontFindPreset(&Font, 0, 0) == -1);

    CHECK(SoundFontFindZones(&Font, 0, 59, 1, Zones, 4) == 1);
    CHECK(Zones[0].Generators[GEN_COARSE_TUNE] == 3);
    CHECK(Zones[0].Generators[GEN_PAN] == 100);
    CHECK(Zones[0].Generators[GEN_CUTOFF] == 13500);
    CHECK(Zones[0].RootKey == 69);
    CHECK(Zones[0].Start == 0 && Zones[0].End == WAVE_LENGTH);
    CHECK(Zones[0].LoopStart == WAVE_PERIOD && Zones[0].LoopEnd == WAVE_LENGTH - WAVE_PERIOD);

    CHECK(SoundFontFindZones(&Font, 0, 60, 63, Zones, 4) == 0);
    CHECK(SoundFontFindZones(&Font, 0, 60, 64, Zones, 4) == 1);
    CHECK(Zones[0].Generators[GEN_COARSE_TUNE] == 1);
    CHECK(Zones[0].LoopEnd == 0);

    /* A loop that ends before it starts is no loop */
    CHECK(SoundFontFindZones(&Font, 1, 60, 64, Zones, 4) == 1);
    CHECK(Zones[0].LoopEnd == 0);

    /* An end past the samples is cut, and a sample that starts past its end is left out */
    CHECK(SoundFontFindZones(&Font, 2, 60, 64, Zones, 4) == 1);
    CHECK(Zones[0].End == Font.SampleCount - 1);
    CHECK(SoundFontFindZones(&Font, 2, 60, 64, Zones, 0) == 0);

    Preset = (unsigned)SoundFontFindPreset(&Font, 128, 0);
    CHECK(SoundFontFindZones(&Font, Preset, 60, 64, Zones, 4) == 0);
    free(File.Data);
}

static void TestTruncated(void)
{
    TEST_FONT File = MakeFont(Set, 4);
    unsigned char *Copy;
    SOUNDFONT Font;
    size_t Size;
    int Opened = 0;

    for (Size = 0; Size < File.Size; Size += Size < File.Presets - 64 && Size > 64 ? 97 : 1)
    {
        Copy = malloc(Size + 1);
        memcpy(Copy, File.Data, Size);
        Opened += SoundFontOpen(&Font, Copy, Size);
        free(Copy);
    }
    CHECK(Opened == 0);
    free(File.Data);
}

static void TestDamaged(size_t Offset, unsigned Value)
{
    SOUNDFONT Font;
    TEST_FONT File = MakeFont(Set, 4);

    Set16(&File, Offset, Value);
    CHECK(!SoundFontOpen(&Font, File.Data, File.Size));
    free(File.Data);
}

/* Whatever two bytes of the tables hold, a font that opens can be used */
static void TestAnyValue(void)
{
    static const unsigned Values[] = {0, 1, 0x7FFF, 0x8000, 0xFFFF};
    TEST_FONT File = MakeFont(Set, 4);
    SOUNDFONT_ZONE Zones[4];
    SOUNDFONT Font;
    size_t Offset;
    unsigned i, Preset, Key, Old, Count, Bad = 0, z;

    for (Offset = File.Presets; Offset + 2 <= File.Size; Offset += 2)
    {
        Old = File.Data[Offset] | (File.Data[Offset + 1] << 8);
        for (i = 0; i < 5; i++)
        {
            Set16(&File, Offset, Values[i]);
            if (!SoundFontOpen(&Font, File.Data, File.Size))
                continue;
            for (Preset = 0; Preset + 1 < Font.Presets.Count; Preset++)
            {
                for (Key = 0; Key < 128; Key += 59)
                {
                    Count = SoundFontFindZones(&Font, Preset, Key, 100, Zones, 4);
                    for (z = 0; z < Count; z++)
                        Bad += Zones[z].Start >= Zones[z].End || Zones[z].End >= Font.SampleCount || Zones[z].LoopEnd > Zones[z].End;
                }
            }
        }
        Set16(&File, Offset, Old);
    }
    CHECK(Bad == 0);
    free(File.Data);
}

static unsigned char *Pages;
static size_t PageSize;
static unsigned Touched[8], TouchCount;
static volatile int StopPreload;
static unsigned StopAfter;

static void OnFault(int Signal, siginfo_t *Info, void *Context)
{
    size_t Page = ((uintptr_t)Info->si_addr - (uintptr_t)Pages) / PageSize;

    (void)Context;
    if ((uintptr_t)Info->si_addr < (uintptr_t)Pages || Page >= 8)
    {
        signal(Signal, SIG_DFL);
        return;
    }
    Touched[Page]++;
    if (++TouchCount == StopAfter)
        StopPreload = 1;
    mprotect(Pages + Page * PageSize, PageSize, PROT_READ);
}

static void Preload(size_t Size, unsigned Limit)
{
    memset(Touched, 0, sizeof(Touched));
    TouchCount = 0;
    StopPreload = 0;
    StopAfter = Limit;
    mprotect(Pages, 8 * PageSize, PROT_NONE);
    SoundFontPreload(Pages, Size, &StopPreload);
}

/* Each access to a page that is not there yet is a fault, and is counted */
static void TestPreload(void)
{
    struct sigaction Action = {0}, Old;
    unsigned i;

    PageSize = (size_t)sysconf(_SC_PAGESIZE);
    Pages = mmap(NULL, 8 * PageSize, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(Pages != MAP_FAILED);
    Action.sa_sigaction = OnFault;
    Action.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &Action, &Old);

    Preload(6 * PageSize + 1, 0);
    for (i = 0; i < 7 && Touched[i] == 1; i++);
    CHECK(i == 7);
    CHECK(Touched[7] == 0);
    Preload(6 * PageSize, 0);
    CHECK(Touched[5] == 1 && Touched[6] == 0);
    Preload(0, 0);
    CHECK(TouchCount == 0);
    Preload(8 * PageSize, 3);
    CHECK(TouchCount == 3 && Touched[2] == 1);

    sigaction(SIGSEGV, &Old, NULL);
    munmap(Pages, 8 * PageSize);
}

int main(void)
{
    TEST_FONT File = MakeFont(Set, 4);

    TestLookup();
    TestTruncated();
    TestDamaged(0, 0);
    TestDamaged(File.Presets + PRESET_SIZE + 24, 0xFFFF);
    TestDamaged(File.Presets + 2 * PRESET_SIZE + 24, 0);
    TestDamaged(File.PresetBags + BAG_SIZE, 100);
    TestDamaged(File.PresetGenerators + 2, 4);
    TestDamaged(File.Instruments + 20, 9);
    TestDamaged(File.InstrumentBags + BAG_SIZE, 0x8000);
    TestDamaged(File.InstrumentGenerators + (2 + 3) * GENERATOR_SIZE + 2, 3);
    TestAnyValue();
    TestPreload();
    free(File.Data);
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
