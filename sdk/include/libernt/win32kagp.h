/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AGP services of the video port for the DirectDraw heaps of Win32k
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <videoagp.h>

#define IOCTL_VIDEO_GET_WIN32K_AGP_SERVICES \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x930, METHOD_BUFFERED, FILE_ANY_ACCESS)

typedef struct _WIN32K_AGP_SERVICES
{
    PVOID Context;
    PINTERFACE_REFERENCE Reference;
    PINTERFACE_DEREFERENCE Dereference;
    VIDEO_PORT_AGP_SERVICES Agp;
} WIN32K_AGP_SERVICES, *PWIN32K_AGP_SERVICES;
