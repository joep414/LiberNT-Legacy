/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Decides when the compositor runs again after it ended
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>

#include "composethread.h"
#include "gpuretry.h"

void
DwmComposeUntilStopped(HANDLE StopEvent, HANDLE StartEvent)
{
    HANDLE Events[2] = {StopEvent, StartEvent};
    DWM_COMPOSE_RESULT Result;
    ULONG Failures = 0;

    do
    {
        ResetEvent(StartEvent);
        Result = DwmComposeRun(StopEvent);
        if (Result == DWM_COMPOSE_NO_OUTPUT)
        {
            Failures = 0;
            if (WaitForMultipleObjects(ARRAYSIZE(Events), Events, FALSE, INFINITE) != WAIT_OBJECT_0 + 1)
                break;
        }
        else if (Result != DWM_COMPOSE_FAILED)
        {
            Failures = 0;
        }
        else if (WaitForSingleObject(StopEvent, DwmGpuRetryDelay(Failures)) == WAIT_OBJECT_0)
        {
            break;
        }
        else if (Failures < DWM_GPU_RETRY_MAX_DOUBLINGS)
        {
            ++Failures;
        }
    } while (Result != DWM_COMPOSE_ENDED && WaitForSingleObject(StopEvent, 0) != WAIT_OBJECT_0);
}
