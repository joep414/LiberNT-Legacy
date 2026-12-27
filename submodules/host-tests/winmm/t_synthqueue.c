/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The event queue of the software synthesizer (dll/win32/wdmaud.drv/synthqueue.c)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "testfont.h"
#include "../../../dll/win32/wdmaud.drv/synthqueue.c"

static unsigned Rendered, EventCount, Silences;
static struct { uint32_t Event; unsigned Frame; } Seen[2 * SYNTH_QUEUE_SIZE];

void SynthEvent(SYNTH *Synth, uint32_t Event)
{
    (void)Synth;
    Seen[EventCount].Event = Event;
    Seen[EventCount++].Frame = Rendered;
}

void SynthRender(SYNTH *Synth, int16_t *Frames, unsigned Count)
{
    (void)Synth;
    while (Count-- != 0)
    {
        *Frames++ = (int16_t)Rendered;
        *Frames++ = (int16_t)Rendered++;
    }
}

void SynthSilence(SYNTH *Synth)
{
    (void)Synth;
    Silences++;
}

static SYNTH_QUEUE Queue, Other;
static SYNTH Synth;

static void Reset(void)
{
    memset(&Queue, 0, sizeof(Queue));
    memset(&Other, 0, sizeof(Other));
    Rendered = EventCount = Silences = 0;
}

static void Render(uint32_t *Position, uint32_t MaxDelay, unsigned Count)
{
    int16_t *Frames = malloc(Count * 4);
    unsigned i, First = Rendered;

    SynthQueueRender(&Queue, &Synth, Position, MaxDelay, Frames, Count);
    CHECK(Rendered == First + Count);
    for (i = 0; i < Count && Frames[2 * i] == (int16_t)(First + i) && Frames[2 * i + 1] == (int16_t)(First + i); i++);
    CHECK(i == Count);
    free(Frames);
}

static void TestFrames(uint32_t Start)
{
    uint32_t Position = Start;

    Reset();
    SynthQueuePut(&Queue, 1, Start);
    SynthQueuePut(&Queue, 2, Start + 10);
    SynthQueuePut(&Queue, 3, Start + 10);
    SynthQueuePut(&Queue, 4, Start + 100);
    SynthQueuePut(&Queue, 5, Start + 130);
    Render(&Position, 1000, 100);
    CHECK(Position == Start + 100 && EventCount == 3);
    Render(&Position, 1000, 100);
    CHECK(Position == Start + 200 && EventCount == 5 && Queue.Count == 0);
    CHECK(Seen[0].Event == 1 && Seen[0].Frame == 0);
    CHECK(Seen[1].Event == 2 && Seen[1].Frame == 10);
    CHECK(Seen[2].Event == 3 && Seen[2].Frame == 10);
    CHECK(Seen[3].Event == 4 && Seen[3].Frame == 100);
    CHECK(Seen[4].Event == 5 && Seen[4].Frame == 130);
}

static void TestLate(void)
{
    uint32_t Position = 500;

    Reset();
    SynthQueuePut(&Queue, 1, 480);
    SynthQueuePut(&Queue, 2, 530);
    Render(&Position, 1000, 100);
    CHECK(Seen[0].Frame == 0 && Seen[1].Frame == 50);
    CHECK(Position == 580);
}

static void TestEarly(void)
{
    uint32_t Position = 0;

    Reset();
    SynthQueuePut(&Queue, 1, 200);
    Render(&Position, 200, 201);
    CHECK(EventCount == 1 && Seen[0].Frame == 200);

    Reset();
    Position = 0;
    SynthQueuePut(&Queue, 1, 5000);
    SynthQueuePut(&Queue, 2, 5020);
    Render(&Position, 200, 300);
    CHECK(EventCount == 2 && Seen[0].Frame == 200 && Seen[1].Frame == 220);
}

static void TestFull(void)
{
    unsigned i, Put = 0;

    Reset();
    for (i = 0; i < 7; i++)
        SynthQueuePut(&Other, i, i);
    SynthQueueDiscard(&Other, &Synth);
    CHECK(EventCount == 7 && Silences == 1 && Other.Count == 0);

    EventCount = 0;
    for (i = 0; i < SYNTH_QUEUE_SIZE; i++)
        Put += SynthQueuePut(&Other, i, 0);
    CHECK(Put == SYNTH_QUEUE_SIZE);
    CHECK(!SynthQueuePut(&Other, 9999, 0));
    for (i = 0; i < 10; i++)
        SynthQueuePut(&Queue, 10000 + i, 0);

    /* The oldest events make room, so that none is lost */
    SynthQueueMove(&Queue, &Other, &Synth);
    CHECK(Queue.Count == SYNTH_QUEUE_SIZE && Other.Count == 0 && EventCount == 10);
    SynthQueueDiscard(&Queue, &Synth);
    CHECK(EventCount == SYNTH_QUEUE_SIZE + 10);
    for (i = 0; i < 10 && Seen[i].Event == 10000 + i; i++);
    CHECK(i == 10);
    for (i = 0; i < SYNTH_QUEUE_SIZE && Seen[10 + i].Event == i; i++);
    CHECK(i == SYNTH_QUEUE_SIZE);
}

/* A reset ends the notes. What it finds in the queue for the channels still counts, in its order. */
static void TestReset(void)
{
    static const uint32_t Before[] = {0x05C0, 0x643C90, 0x5007B0, 0x7F40B0, 0x4000E0, 0x003C80, 0x0AD0, SYNTH_EVENT_RESET, 0x3412F4, 0x0040B0, 0x07C9};
    static const uint32_t Kept[] = {0x05C0, 0x5007B0, 0x4000E0, 0x0AD0, SYNTH_EVENT_RESET, 0x3412F4, 0x07C9};
    uint32_t Position = 0;
    unsigned i;

    Reset();
    Queue.First = SYNTH_QUEUE_SIZE - 3;
    for (i = 0; i < sizeof(Before) / sizeof(Before[0]); i++)
        SynthQueuePut(&Queue, Before[i], i);
    SynthQueueReset(&Queue);
    CHECK(Queue.Count == sizeof(Kept) / sizeof(Kept[0]));
    SynthQueuePut(&Queue, 0x644090, 20);
    Render(&Position, 1000, 30);
    CHECK(EventCount == sizeof(Kept) / sizeof(Kept[0]) + 1);
    for (i = 0; i < sizeof(Kept) / sizeof(Kept[0]) && Seen[i].Event == Kept[i]; i++);
    CHECK(i == sizeof(Kept) / sizeof(Kept[0]));
    CHECK(Seen[0].Frame == 0 && Seen[1].Frame == 2 && Seen[6].Frame == 10);
    CHECK(Seen[7].Event == 0x644090 && Seen[7].Frame == 20);

    Reset();
    for (i = 0; i < SYNTH_QUEUE_SIZE; i++)
        SynthQueuePut(&Queue, i % 2 ? 0x643C90 : 0x05C0, i);
    SynthQueueReset(&Queue);
    CHECK(Queue.Count == SYNTH_QUEUE_SIZE / 2);
    SynthQueueReset(&Queue);
    CHECK(Queue.Count == SYNTH_QUEUE_SIZE / 2);
}

int main(void)
{
    TestFrames(1000);
    TestFrames(0xFFFFFFF0);
    TestLate();
    TestEarly();
    TestFull();
    TestReset();
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
