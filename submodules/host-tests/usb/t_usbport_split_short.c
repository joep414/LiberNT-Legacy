/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A short packet in one part of a split USB transfer ends the parts that were not sent yet
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include "drivers/usb/usbport/usbport.c"
#include <hostrt.h>
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>

#define PARTS 4
#define PART_LENGTH 4096

static USBPORT_DEVICE_EXTENSION Extension;
static DEVICE_OBJECT Fdo = { .DeviceExtension = &Extension };
static USBPORT_ENDPOINT Endpoint;
static USBPORT_TRANSFER Parent, Part[PARTS];

PLIST_ENTRY NTAPI ExInterlockedInsertTailList(PLIST_ENTRY ListHead, PLIST_ENTRY ListEntry, PKSPIN_LOCK Lock)
{
    PLIST_ENTRY Last = ListHead->Blink;

    InsertTailList(ListHead, ListEntry);
    return Last == ListHead ? NULL : Last;
}

static void Hung(int Signal)
{
    static const char Text[] = "FAIL: the completion of a short part never returns\n";

    (void)!write(STDERR_FILENO, Text, sizeof(Text) - 1);
    _exit(1);
}

static VOID Split(ULONG Submitted)
{
    ULONG i;

    RtlZeroMemory(&Parent, sizeof(Parent));
    RtlZeroMemory(Part, sizeof(Part));
    InitializeListHead(&Extension.DoneTransferList);
    InitializeListHead(&Parent.SplitTransfersList);
    Endpoint.FdoDevice = &Fdo;
    for (i = 0; i < PARTS; i++)
    {
        Part[i].Flags = TRANSFER_FLAG_SPLITED | (i < Submitted ? TRANSFER_FLAG_SUBMITED : 0);
        Part[i].FdoDevice = &Fdo;
        Part[i].Endpoint = &Endpoint;
        Part[i].ParentTransfer = &Parent;
        Part[i].TransferParameters.TransferBufferLength = PART_LENGTH;
        Part[i].USBDStatus = USBD_STATUS_PENDING;
        InsertTailList(&Parent.SplitTransfersList, &Part[i].SplitLink);
    }
}

static ULONG Done(VOID)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    for (Entry = Extension.DoneTransferList.Flink; Entry != &Extension.DoneTransferList; Entry = Entry->Flink)
        Count++;
    return Count;
}

int main(void)
{
    ULONG i;

    signal(SIGALRM, Hung);
    alarm(5);

    Split(1);
    USBPORT_MiniportCompleteTransfer(NULL, NULL, &Part[0].TransferParameters, USBD_STATUS_SUCCESS, PART_LENGTH);
    HOST_CHECK_MSG(Done() == 1, "a full part completes alone, not with %u others", (unsigned)Done() - 1);
    HOST_CHECK(!(Part[1].Flags & TRANSFER_FLAG_COMPLETED));

    Split(1);
    USBPORT_MiniportCompleteTransfer(NULL, NULL, &Part[0].TransferParameters, USBD_STATUS_SUCCESS, 100);
    HOST_CHECK_MSG(Done() == PARTS, "a short part completes %u of %u parts", (unsigned)Done(), PARTS);
    HOST_CHECK(Part[0].CompletedTransferLen == 100);
    for (i = 1; i < PARTS; i++)
    {
        HOST_CHECK_MSG(Part[i].Flags & TRANSFER_FLAG_COMPLETED, "part %u would still be sent", (unsigned)i);
        HOST_CHECK(Part[i].CompletedTransferLen == 0 && Part[i].USBDStatus == USBD_STATUS_SUCCESS);
    }

    Split(3);
    USBPORT_MiniportCompleteTransfer(NULL, NULL, &Part[1].TransferParameters, USBD_STATUS_STALL_PID, 0);
    HOST_CHECK_MSG(Done() == 2, "a failed part completes itself and the part not sent, not %u", (unsigned)Done());
    HOST_CHECK(Part[1].USBDStatus == USBD_STATUS_STALL_PID);
    HOST_CHECK_MSG(!(Part[0].Flags & TRANSFER_FLAG_COMPLETED) && !(Part[2].Flags & TRANSFER_FLAG_COMPLETED),
                   "a part the controller still holds is left to the controller");
    HOST_CHECK(Part[3].Flags & TRANSFER_FLAG_COMPLETED);

    return HOST_CHECK_DONE();
}
