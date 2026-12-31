/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how winmm follows a change of the default audio endpoint
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "waveform.c"

#include <apitest.h>

static const WCHAR FirstId[] = L"{0.0.0.00000000}.{00000000-0000-0000-0000-000000000001}";
static const WCHAR SecondId[] = L"{0.0.0.00000000}.{00000000-0000-0000-0000-000000000002}";

static HRESULT DefaultChanged(EDataFlow Flow, ERole Role, const WCHAR *Id)
{
    return IMMNotificationClient_OnDefaultDeviceChanged(&g_notif, Flow, Role, Id);
}

START_TEST(DefaultDevice)
{
    WINMM_MMDevice Devices[2];

    ok(g_out_map[0] == NULL && g_outmmdevices_count == 0, "render devices already enumerated\n");
    ok(g_in_map[0] == NULL && g_inmmdevices_count == 0, "capture devices already enumerated\n");

    ok_hex(DefaultChanged(eRender, eConsole, FirstId), S_OK);
    ok(g_out_map[0] == NULL && g_outmmdevices_count == 0, "render map %p count %u\n", g_out_map[0], g_outmmdevices_count);
    ok_hex(DefaultChanged(eCapture, eConsole, FirstId), S_OK);
    ok(g_in_map[0] == NULL && g_inmmdevices_count == 0, "capture map %p count %u\n", g_in_map[0], g_inmmdevices_count);
    ok_hex(DefaultChanged(eRender, eConsole, NULL), S_OK);
    ok_hex(DefaultChanged(eRender, eMultimedia, FirstId), S_OK);

    /* The change is kept until the devices are known */
    ok(g_out_startup_default && !wcscmp(g_out_startup_default, FirstId), "render default %S\n", g_out_startup_default);
    ok(g_in_startup_default && !wcscmp(g_in_startup_default, FirstId), "capture default %S\n", g_in_startup_default);

    ZeroMemory(Devices, sizeof(Devices));
    Devices[0].dev_id = (WCHAR *)FirstId;
    Devices[1].dev_id = (WCHAR *)SecondId;
    g_out_map[0] = &Devices[0];
    g_out_map[1] = &Devices[1];
    g_outmmdevices_count = 2;
    g_maps_published = TRUE;

    ok_hex(DefaultChanged(eRender, eConsole, SecondId), S_OK);
    ok(g_out_map[0] == &Devices[1] && g_out_map[1] == &Devices[0], "map %p %p\n", g_out_map[0], g_out_map[1]);
    ok_hex(DefaultChanged(eRender, eCommunications, FirstId), S_OK);
    ok(g_out_map[0] == &Devices[1], "a communications change moved the console default\n");

    g_maps_published = FALSE;
    g_out_map[0] = g_out_map[1] = NULL;
    g_outmmdevices_count = 0;
}
