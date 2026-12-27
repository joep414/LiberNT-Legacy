/*
 * PROJECT:     LiberNT Multimedia Driver for Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Events on their way to the synthesizer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "synth.h"

#define SYNTH_QUEUE_SIZE 1024

typedef struct _SYNTH_QUEUE
{
    unsigned First;
    unsigned Count;
    struct
    {
        uint32_t Event;
        uint32_t Time;
    } Events[SYNTH_QUEUE_SIZE];
} SYNTH_QUEUE;

/* Times count frames and may wrap. Returns 0 when the queue is full. */
int SynthQueuePut(SYNTH_QUEUE *Queue, uint32_t Event, uint32_t Time);

/* Moves all events. When the target is full, the synthesizer gets the oldest ones ahead of their time. */
void SynthQueueMove(SYNTH_QUEUE *Target, SYNTH_QUEUE *Source, SYNTH *Synth);

/*
 * Renders frames, with every event on the frame of its time. Position is the time of the next frame, and moves on.
 * It is set back for an event that comes too late, so that the ones after it keep their distance, and set forward
 * when more than MaxDelay frames would pass before an event.
 */
void SynthQueueRender(SYNTH_QUEUE *Queue, SYNTH *Synth, uint32_t *Position, uint32_t MaxDelay, int16_t *Frames, unsigned Count);

/* Drops the notes and the sustain pedal, and keeps the other events */
void SynthQueueReset(SYNTH_QUEUE *Queue);

/* Keeps the effect of the events on the channels, without a sound */
void SynthQueueDiscard(SYNTH_QUEUE *Queue, SYNTH *Synth);
