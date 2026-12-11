/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     VideoPort opens an adapter only after its miniport found it
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <vpstate.h>

START_TEST(AdapterState)
{
    /* AddDevice published the adapter, but no start reached HwFindAdapter */
    ok_int(VpAdapterMayOpen(VpAdapterAdded), FALSE);

    /* HwFindAdapter rejected the adapter */
    ok_int(VpAdapterStateAfterFindAdapter(VpAdapterAdded, FALSE), VpAdapterAdded);
    ok_int(VpAdapterMayOpen(VpAdapterStateAfterFindAdapter(VpAdapterAdded, FALSE)), FALSE);

    /* HwFindAdapter found the adapter */
    ok_int(VpAdapterStateAfterFindAdapter(VpAdapterAdded, TRUE), VpAdapterStarted);
    ok_int(VpAdapterMayOpen(VpAdapterStateAfterFindAdapter(VpAdapterAdded, TRUE)), TRUE);

    /* A restart keeps a found adapter usable */
    ok_int(VpAdapterStateAfterFindAdapter(VpAdapterStarted, TRUE), VpAdapterStarted);

    /* A removed adapter is never found again nor opened */
    ok_int(VpAdapterStateAfterFindAdapter(VpAdapterRemoved, TRUE), VpAdapterRemoved);
    ok_int(VpAdapterMayOpen(VpAdapterRemoved), FALSE);

    /* Removal deletes the device of an adapter that never started */
    ok_int(VpAdapterRemoveDeletesDevice(VpAdapterAdded), TRUE);
    ok_int(VpAdapterRemoveDeletesDevice(VpAdapterStarted), FALSE);
    ok_int(VpAdapterRemoveDeletesDevice(VpAdapterRemoved), FALSE);

    /* Only a found adapter publishes the display adapter interface */
    ok_int(VpAdapterPublishesDisplayInterface(VpAdapterAdded), FALSE);
    ok_int(VpAdapterPublishesDisplayInterface(VpAdapterStarted), TRUE);
    ok_int(VpAdapterPublishesDisplayInterface(VpAdapterRemoved), FALSE);
}
