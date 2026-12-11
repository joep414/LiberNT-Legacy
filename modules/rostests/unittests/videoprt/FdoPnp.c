/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The VideoPort FDO passes the PnP requests it does not handle down its stack
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>

#define IRP_MN_START_DEVICE                 0x00
#define IRP_MN_QUERY_REMOVE_DEVICE          0x01
#define IRP_MN_REMOVE_DEVICE                0x02
#define IRP_MN_CANCEL_REMOVE_DEVICE         0x03
#define IRP_MN_STOP_DEVICE                  0x04
#define IRP_MN_QUERY_STOP_DEVICE            0x05
#define IRP_MN_CANCEL_STOP_DEVICE           0x06
#define IRP_MN_QUERY_DEVICE_RELATIONS       0x07
#define IRP_MN_QUERY_INTERFACE              0x08
#define IRP_MN_QUERY_CAPABILITIES           0x09
#define IRP_MN_QUERY_RESOURCES              0x0A
#define IRP_MN_QUERY_RESOURCE_REQUIREMENTS  0x0B
#define IRP_MN_FILTER_RESOURCE_REQUIREMENTS 0x0D
#define IRP_MN_READ_CONFIG                  0x0F
#define IRP_MN_QUERY_ID                     0x13
#define IRP_MN_QUERY_PNP_DEVICE_STATE       0x14
#define IRP_MN_SURPRISE_REMOVAL             0x17

#include <vppnp.h>

START_TEST(FdoPnp)
{
    /* Requests the FDO answers itself */
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_START_DEVICE), TRUE);
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_FILTER_RESOURCE_REQUIREMENTS), TRUE);
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_QUERY_DEVICE_RELATIONS), TRUE);
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_REMOVE_DEVICE), TRUE);
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_QUERY_REMOVE_DEVICE), TRUE);
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_CANCEL_REMOVE_DEVICE), TRUE);
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_SURPRISE_REMOVAL), TRUE);
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_STOP_DEVICE), TRUE);
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_QUERY_STOP_DEVICE), TRUE);
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_CANCEL_STOP_DEVICE), TRUE);

    /* Requests the bus driver answers: the PCI requirements of the adapter come from below */
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_QUERY_RESOURCE_REQUIREMENTS), FALSE);
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_QUERY_RESOURCES), FALSE);
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_QUERY_CAPABILITIES), FALSE);
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_QUERY_INTERFACE), FALSE);
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_READ_CONFIG), FALSE);
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_QUERY_ID), FALSE);
    ok_int(VpFdoHandlesPnpMinor(IRP_MN_QUERY_PNP_DEVICE_STATE), FALSE);
}
