/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Serial debug port described by the ACPI DBG2 table
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include "winload.h"

#define OSL_DBG2_SIGNATURE          0x32474244
#define OSL_ACPI_HEADER_SIZE        36
#define OSL_DBG2_TABLE_SIZE         (OSL_ACPI_HEADER_SIZE + 8)
#define OSL_DBG2_DEVICE_SIZE        22
#define OSL_DBG2_PORT_SERIAL        0x8000
#define OSL_DBG2_16550_FULL         0x0000
#define OSL_DBG2_16550_SUBSET       0x0001
#define OSL_DBG2_16550_GAS          0x0012
#define OSL_GAS_SIZE                12
#define OSL_GAS_MEMORY              0
#define OSL_GAS_IO                  1

static PDEBUG_DEVICE_DESCRIPTOR OslDebugDevice;
static ULONGLONG OslDebugDevicePhysical;

static
ULONG
OslGetLe16(
    _In_reads_(2) const UCHAR *Data)
{
    return Data[0] | ((ULONG)Data[1] << 8);
}

static
ULONG
OslGetLe32(
    _In_reads_(4) const UCHAR *Data)
{
    return OslGetLe16(Data) | (OslGetLe16(Data + 2) << 16);
}

static
ULONGLONG
OslGetLe64(
    _In_reads_(8) const UCHAR *Data)
{
    return OslGetLe32(Data) | ((ULONGLONG)OslGetLe32(Data + 4) << 32);
}

static
PVOID
OslAcpiAddress(
    _In_ ULONGLONG Address)
{
    return (Address != 0 && Address == (ULONG_PTR)Address) ? (PVOID)(ULONG_PTR)Address : NULL;
}

static
const UCHAR *
OslFindAcpiTable(
    _In_ ULONG Signature)
{
    PRSDP Rsdp = FwGetAcpiRootPointer();
    PDESCRIPTION_HEADER Root, Table;
    ULONGLONG Address;
    ULONG Entry, Count, i;

    if (!Rsdp)
        return NULL;

    if (Rsdp->Revision >= 2 && Rsdp->XsdtAddress.QuadPart != 0)
    {
        Root = OslAcpiAddress(Rsdp->XsdtAddress.QuadPart);
        Entry = sizeof(ULONGLONG);
    }
    else
    {
        Root = OslAcpiAddress(Rsdp->RsdtAddress);
        Entry = sizeof(ULONG);
    }

    if (!Root || Root->Length < sizeof(*Root))
        return NULL;

    Count = (Root->Length - sizeof(*Root)) / Entry;
    for (i = 0; i < Count; i++)
    {
        if (Entry == sizeof(ULONGLONG))
            Address = ((PXSDT)Root)->Tables[i].QuadPart;
        else
            Address = ((PRSDT)Root)->Tables[i];

        Table = OslAcpiAddress(Address);
        if (Table && Table->Signature == Signature && Table->Length >= OSL_ACPI_HEADER_SIZE)
            return (const UCHAR *)Table;
    }

    return NULL;
}

static
BOOLEAN
OslDbg2SerialSupported(
    _In_ ULONG Subtype)
{
    return Subtype == OSL_DBG2_16550_FULL ||
           Subtype == OSL_DBG2_16550_SUBSET ||
           Subtype == OSL_DBG2_16550_GAS;
}

VOID
OslPrepareDebugDevice(
    _Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PLOADER_PARAMETER_EXTENSION Extension = LoaderBlock->Extension;
    PDEBUG_DEVICE_DESCRIPTOR Device;
    const UCHAR *Table, *Entry, *Gas;
    ULONG TableLength, Offset, Count, Length, Index, Subtype, AddressOffset, SizeOffset;
    ULONGLONG Address;

    ASSERT(OslDebugDevice == NULL);

    if (!Extension ||
        Extension->Size < RTL_SIZEOF_THROUGH_FIELD(LOADER_PARAMETER_EXTENSION, KdDebugDevice))
    {
        return;
    }

    Table = OslFindAcpiTable(OSL_DBG2_SIGNATURE);
    if (!Table)
        return;

    TableLength = OslGetLe32(Table + 4);
    if (TableLength < OSL_DBG2_TABLE_SIZE)
        return;

    Offset = OslGetLe32(Table + OSL_ACPI_HEADER_SIZE);
    Count = OslGetLe32(Table + OSL_ACPI_HEADER_SIZE + 4);
    for (Index = 0; Index < Count; Index++)
    {
        if (Offset > TableLength || TableLength - Offset < OSL_DBG2_DEVICE_SIZE)
            return;

        Entry = Table + Offset;
        Length = OslGetLe16(Entry + 1);
        if (Length < OSL_DBG2_DEVICE_SIZE || Length > TableLength - Offset)
            return;

        Offset += Length;
        Subtype = OslGetLe16(Entry + 14);
        AddressOffset = OslGetLe16(Entry + 18);
        SizeOffset = OslGetLe16(Entry + 20);
        if (OslGetLe16(Entry + 12) != OSL_DBG2_PORT_SERIAL || !OslDbg2SerialSupported(Subtype) ||
            !Entry[3] || AddressOffset > Length || Length - AddressOffset < OSL_GAS_SIZE)
        {
            continue;
        }

        Gas = Entry + AddressOffset;
        Address = OslGetLe64(Gas + 4);
        if ((Gas[0] != OSL_GAS_MEMORY && Gas[0] != OSL_GAS_IO) || Address == 0 ||
            (Gas[0] == OSL_GAS_IO && Address > MAXUSHORT))
        {
            continue;
        }

        Device = MmAllocateMemoryWithType(sizeof(*Device), LoaderMemoryData);
        if (!Device)
            return;

        RtlZeroMemory(Device, sizeof(*Device));
        Device->NameSpace = KdNameSpaceACPI;
        Device->PortType = OSL_DBG2_PORT_SERIAL;
        Device->PortSubtype = (USHORT)Subtype;
        Device->Dbg2TableIndex = Index;
        Device->BaseAddress[0].Type = (Gas[0] == OSL_GAS_IO) ? CmResourceTypePort : CmResourceTypeMemory;
        Device->BaseAddress[0].BitWidth = Gas[1];
        Device->BaseAddress[0].AccessSize = Gas[3];
        if (SizeOffset <= Length && Length - SizeOffset >= sizeof(ULONG))
            Device->BaseAddress[0].Length = OslGetLe32(Entry + SizeOffset);

        if (Gas[0] == OSL_GAS_IO)
        {
            Device->BaseAddress[0].TranslatedAddress = (PUCHAR)(ULONG_PTR)Address;
            Device->BaseAddress[0].Valid = TRUE;
        }

        OslDebugDevice = Device;
        OslDebugDevicePhysical = Address;
        Extension->KdDebugDevice = PaToVa(Device);
        OslTrace("OS loader: DBG2 serial port %lu, subtype 0x%04lx, %s 0x%I64x, %u-bit registers",
                 Index,
                 Subtype,
                 Gas[0] == OSL_GAS_IO ? "port" : "memory",
                 Address,
                 Gas[1]);
        return;
    }
}

VOID
OslMapDebugDevice(VOID)
{
    PDEBUG_DEVICE_ADDRESS Bar;
    ULONGLONG Virtual, Page;
    ULONG Length;

    if (!OslDebugDevice || OslDebugDevice->BaseAddress[0].Type != CmResourceTypeMemory)
        return;

    Bar = &OslDebugDevice->BaseAddress[0];
    ASSERT(!Bar->Valid);

    Length = Bar->Length ? Bar->Length : MM_PAGE_SIZE;
    Page = OslDebugDevicePhysical & ~(ULONGLONG)MM_PAGE_MASK;
    if (!OslArchMapDebugDevice(Page,
                               MM_SIZE_TO_PAGES((OslDebugDevicePhysical - Page) + Length),
                               &Virtual))
    {
        OslTrace("OS loader: the DBG2 serial port at 0x%I64x could not be mapped", OslDebugDevicePhysical);
        return;
    }

    Bar->TranslatedAddress = (PUCHAR)(ULONG_PTR)(Virtual + (OslDebugDevicePhysical - Page));
    Bar->Valid = TRUE;
    OslDebugDevice->DbgBarsMapped = TRUE;
}
