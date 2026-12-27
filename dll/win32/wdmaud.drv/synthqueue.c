/*
 * PROJECT:     LiberNT Multimedia Driver for Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Events on their way to the synthesizer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include "synthqueue.h"

int SynthQueuePut(SYNTH_QUEUE *Queue, uint32_t Event, uint32_t Time)
{
    unsigned Index = (Queue->First + Queue->Count) % SYNTH_QUEUE_SIZE;

    assert(Queue->Count <= SYNTH_QUEUE_SIZE);
    if (Queue->Count == SYNTH_QUEUE_SIZE)
        return 0;
    Queue->Events[Index].Event = Event;
    Queue->Events[Index].Time = Time;
    Queue->Count++;
    return 1;
}

static uint32_t Take(SYNTH_QUEUE *Queue)
{
    uint32_t Event = Queue->Events[Queue->First].Event;

    assert(Queue->Count != 0);
    Queue->First = (Queue->First + 1) % SYNTH_QUEUE_SIZE;
    Queue->Count--;
    return Event;
}

void SynthQueueMove(SYNTH_QUEUE *Target, SYNTH_QUEUE *Source, SYNTH *Synth)
{
    while (Source->Count != 0)
    {
        if (Target->Count == SYNTH_QUEUE_SIZE)
            SynthEvent(Synth, Take(Target));
        SynthQueuePut(Target, Source->Events[Source->First].Event, Source->Events[Source->First].Time);
        Take(Source);
    }
}

void SynthQueueRender(SYNTH_QUEUE *Queue, SYNTH *Synth, uint32_t *Position, uint32_t MaxDelay, int16_t *Frames, unsigned Count)
{
    uint32_t Time;
    int32_t Delay;
    unsigned Run;

    while (Count != 0)
    {
        Run = Count;
        if (Queue->Count != 0)
        {
            Time = Queue->Events[Queue->First].Time;
            Delay = (int32_t)(Time - *Position);
            if (Delay < 0)
                *Position = Time;
            else if ((uint32_t)Delay > MaxDelay)
                *Position = Time - MaxDelay;
            Delay = (int32_t)(Time - *Position);
            if (Delay == 0)
            {
                SynthEvent(Synth, Take(Queue));
                continue;
            }
            if ((uint32_t)Delay < Run)
                Run = (unsigned)Delay;
        }
        SynthRender(Synth, Frames, Run);
        Frames += 2 * Run;
        Count -= Run;
        *Position += Run;
    }
}

void SynthQueueDiscard(SYNTH_QUEUE *Queue, SYNTH *Synth)
{
    while (Queue->Count != 0)
        SynthEvent(Synth, Take(Queue));
    SynthSilence(Synth);
}

void SynthQueueReset(SYNTH_QUEUE *Queue)
{
    unsigned Left = Queue->Count;
    uint32_t Event, Time;

    while (Left-- != 0)
    {
        Time = Queue->Events[Queue->First].Time;
        Event = Take(Queue);
        if ((Event & 0xE0) != 0x80 && (Event & 0x7FF0) != (0xB0 | (64 << 8)))
            SynthQueuePut(Queue, Event, Time);
    }
}
