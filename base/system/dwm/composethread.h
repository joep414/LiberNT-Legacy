/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Decides when the compositor runs again after it ended
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef enum _DWM_COMPOSE_RESULT
{
    DWM_COMPOSE_ENDED,
    DWM_COMPOSE_DETACHED,
    DWM_COMPOSE_FAILED,
    DWM_COMPOSE_NO_OUTPUT
} DWM_COMPOSE_RESULT;

DWM_COMPOSE_RESULT DwmComposeRun(HANDLE StopEvent);
void DwmComposeUntilStopped(HANDLE StopEvent, HANDLE StartEvent);
