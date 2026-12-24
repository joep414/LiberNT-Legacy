/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The USB port timer looks after isochronous transfers whose completion raises no interrupt
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include "drivers/usb/usbport/endpoint.c"
#include "drivers/usb/usbport/queue.c"
#include "drivers/usb/usbport/urb.c"
#include "drivers/usb/usbport/usbport.c"
#include <hostrt.h>

static USBPORT_DEVICE_EXTENSION Extension;
static USBPORT_ENDPOINT Endpoint;
static USBPORT_TRANSFER Transfer;
static ULONG Wakeups;

LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    Wakeups += Event == &Extension.WorkerThreadEvent;
    return 0;
}

static VOID Check(const char *Name, ULONG TransferType, ULONG Flags, BOOLEAN Listed, BOOLEAN Expected)
{
    static USBPORT_MINIPORT_INTERFACE Interface;
    static DEVICE_OBJECT Fdo;

    memset(&Extension, 0, sizeof(Extension));
    memset(&Endpoint, 0, sizeof(Endpoint));
    memset(&Transfer, 0, sizeof(Transfer));
    Fdo.DeviceExtension = &Extension;
    Extension.MiniPortInterface = &Interface;
    InitializeListHead(&Extension.EndpointList);
    InitializeListHead(&Extension.WorkerList);
    KeInitializeSpinLock(&Extension.EndpointListSpinLock);
    KeInitializeSpinLock(&Extension.FlushTransferSpinLock);
    KeInitializeSpinLock(&Extension.WorkerThreadEventSpinLock);
    Wakeups = 0;
    Endpoint.FdoDevice = &Fdo;
    Endpoint.EndpointProperties.TransferType = TransferType;
    Endpoint.StateLast = Endpoint.StateNext = USBPORT_ENDPOINT_ACTIVE;
    KeInitializeSpinLock(&Endpoint.EndpointSpinLock);
    KeInitializeSpinLock(&Endpoint.StateChangeSpinLock);
    InitializeListHead(&Endpoint.PendingTransferList);
    InitializeListHead(&Endpoint.TransferList);
    InitializeListHead(&Endpoint.CancelList);
    InsertTailList(&Extension.EndpointList, &Endpoint.EndpointLink);
    Transfer.Endpoint = &Endpoint;
    Transfer.Flags = Flags;
    if (Listed)
        InsertTailList(&Endpoint.TransferList, &Transfer.TransferLink);

    USBPORT_TimeoutAllEndpoints(&Fdo);
    HOST_CHECK_MSG((Extension.WorkerList.Flink == &Endpoint.WorkerLink) == Expected, "%s: the worker %s the endpoint", Name,
                   Expected ? "does not get" : "gets");
    HOST_CHECK_MSG(Wakeups || !Expected, "%s: the worker thread sleeps on", Name);
    HOST_CHECK(Endpoint.TimeoutPin == 0);
    HOST_CHECK(Transfer.Flags == Flags);
}

int main(void)
{
    Check("isochronous transfer at the controller", USBPORT_TRANSFER_TYPE_ISOCHRONOUS, TRANSFER_FLAG_ISO | TRANSFER_FLAG_SUBMITED, TRUE, TRUE);
    Check("isochronous transfer that waits for room", USBPORT_TRANSFER_TYPE_ISOCHRONOUS, TRANSFER_FLAG_ISO, TRUE, TRUE);
    Check("idle isochronous endpoint", USBPORT_TRANSFER_TYPE_ISOCHRONOUS, 0, FALSE, FALSE);
    Check("interrupt transfer without a timeout", USBPORT_TRANSFER_TYPE_INTERRUPT, TRANSFER_FLAG_SUBMITED, TRUE, FALSE);
    return HOST_CHECK_DONE();
}
