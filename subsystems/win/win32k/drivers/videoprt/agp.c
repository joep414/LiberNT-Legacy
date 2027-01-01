/*
 * VideoPort driver
 *
 * Copyright (C) 2002, 2003, 2004 ReactOS Team
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 */

#include "videoprt.h"

#define NDEBUG
#include <debug.h>

/* PRIVATE FUNCTIONS **********************************************************/

NTSTATUS
IopInitiatePnpIrp(
  PDEVICE_OBJECT DeviceObject,
  PIO_STATUS_BLOCK IoStatusBlock,
  UCHAR MinorFunction,
  PIO_STACK_LOCATION Stack OPTIONAL)
{
  PDEVICE_OBJECT TopDeviceObject;
  PIO_STACK_LOCATION IrpSp;
  NTSTATUS Status;
  KEVENT Event;
  PIRP Irp;

  /* Always call the top of the device stack */
  TopDeviceObject = IoGetAttachedDeviceReference(DeviceObject);

  KeInitializeEvent(
    &Event,
    NotificationEvent,
    FALSE);

  Irp = IoBuildSynchronousFsdRequest(
    IRP_MJ_PNP,
    TopDeviceObject,
    NULL,
    0,
    NULL,
    &Event,
    IoStatusBlock);
  if (!Irp)
  {
    ObDereferenceObject(TopDeviceObject);
    return STATUS_INSUFFICIENT_RESOURCES;
  }

  /* PNP IRPs are always initialized with a status code of
     STATUS_NOT_SUPPORTED */
  Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
  Irp->IoStatus.Information = 0;

  IrpSp = IoGetNextIrpStackLocation(Irp);
  IrpSp->MinorFunction = MinorFunction;

  if (Stack)
  {
    RtlMoveMemory(
      &IrpSp->Parameters,
      &Stack->Parameters,
      sizeof(Stack->Parameters));
  }

  Status = IoCallDriver(TopDeviceObject, Irp);
  if (Status == STATUS_PENDING)
    {
      KeWaitForSingleObject(
        &Event,
        Executive,
        KernelMode,
        FALSE,
        NULL);
      Status = IoStatusBlock->Status;
    }

  ObDereferenceObject(TopDeviceObject);

  return Status;
}


BOOLEAN NTAPI
IntAgpCommitPhysical(
   IN PVOID HwDeviceExtension,
   IN PVOID PhysicalContext,
   IN ULONG Pages,
   IN ULONG Offset)
{
   PVIDEO_PORT_DEVICE_EXTENSION DeviceExtension;
   PAGP_BUS_INTERFACE_STANDARD AgpBusInterface;
   PHYSICAL_ADDRESS MappingAddr = {{0, 0}};
   PVIDEO_PORT_AGP_MAPPING AgpMapping;
   NTSTATUS Status;

   TRACE_(VIDEOPRT, "AgpCommitPhysical - PhysicalContext: 0x%x Pages: %d, Offset: 0x%x\n",
          PhysicalContext, Pages, Offset);

   DeviceExtension = VIDEO_PORT_GET_DEVICE_EXTENSION(HwDeviceExtension);
   AgpBusInterface = &DeviceExtension->AgpInterface;
   AgpMapping = (PVIDEO_PORT_AGP_MAPPING)PhysicalContext;

   Status = AgpBusInterface->CommitMemory(AgpBusInterface->AgpContext,
                                          AgpMapping->MapHandle, Pages, Offset,
                                          NULL, &MappingAddr);

   if (!NT_SUCCESS(Status))
   {
      WARN_(VIDEOPRT, "Warning: AgpBusInterface->CommitMemory failed (Status = 0x%x)\n",
              Status);
   }
   return NT_SUCCESS(Status);
}

VOID NTAPI
IntAgpFreePhysical(
   IN PVOID HwDeviceExtension,
   IN PVOID PhysicalContext,
   IN ULONG Pages,
   IN ULONG Offset)
{
   PVIDEO_PORT_DEVICE_EXTENSION DeviceExtension;
   PAGP_BUS_INTERFACE_STANDARD AgpBusInterface;
   PVIDEO_PORT_AGP_MAPPING AgpMapping;
   NTSTATUS Status;

   TRACE_(VIDEOPRT, "AgpFreePhysical - PhysicalContext: 0x%x Pages: %d, Offset: 0x%x\n",
          PhysicalContext, Pages, Offset);

   DeviceExtension = VIDEO_PORT_GET_DEVICE_EXTENSION(HwDeviceExtension);
   AgpBusInterface = &DeviceExtension->AgpInterface;
   AgpMapping = (PVIDEO_PORT_AGP_MAPPING)PhysicalContext;

   Status = AgpBusInterface->FreeMemory(AgpBusInterface->AgpContext,
                                        AgpMapping->MapHandle, Pages, Offset);
   if (!NT_SUCCESS(Status))
   {
      WARN_(VIDEOPRT, "Warning: AgpBusInterface->FreeMemory failed (Status = 0x%x)\n",
              Status);
   }
}

VOID NTAPI
IntAgpReleasePhysical(
   IN PVOID HwDeviceExtension,
   IN PVOID PhysicalContext)
{
   PVIDEO_PORT_DEVICE_EXTENSION DeviceExtension;
   PAGP_BUS_INTERFACE_STANDARD AgpBusInterface;
   PVIDEO_PORT_AGP_MAPPING AgpMapping;
   NTSTATUS Status;

   TRACE_(VIDEOPRT, "AgpReleasePhysical - PhysicalContext: 0x%x\n", PhysicalContext);

   DeviceExtension = VIDEO_PORT_GET_DEVICE_EXTENSION(HwDeviceExtension);
   AgpBusInterface = &DeviceExtension->AgpInterface;
   AgpMapping = (PVIDEO_PORT_AGP_MAPPING)PhysicalContext;

   /* Release memory */
   Status = AgpBusInterface->ReleaseMemory(AgpBusInterface->AgpContext,
                                           AgpMapping->MapHandle);
   if (!NT_SUCCESS(Status))
   {
      WARN_(VIDEOPRT, "Warning: AgpBusInterface->ReleaseMemory failed (Status = 0x%x)\n",
              Status);
   }

   /* Free resources */
   ExFreePoolWithTag(AgpMapping, TAG_VIDEO_PORT);
}

PHYSICAL_ADDRESS NTAPI
IntAgpReservePhysical(
   IN  PVOID HwDeviceExtension,
   IN  ULONG Pages,
   IN  VIDEO_PORT_CACHE_TYPE Caching,
   OUT PVOID *PhysicalContext)
{
   PHYSICAL_ADDRESS ZeroAddress = {{0, 0}};
   PVIDEO_PORT_DEVICE_EXTENSION DeviceExtension;
   PAGP_BUS_INTERFACE_STANDARD AgpBusInterface;
   MEMORY_CACHING_TYPE MemCachingType;
   PVIDEO_PORT_AGP_MAPPING AgpMapping;
   NTSTATUS Status;

   TRACE_(VIDEOPRT, "AgpReservePhysical - Pages: %d, Caching: 0x%x\n", Pages, Caching);

   DeviceExtension = VIDEO_PORT_GET_DEVICE_EXTENSION(HwDeviceExtension);
   AgpBusInterface = &DeviceExtension->AgpInterface;
   *PhysicalContext = NULL;

   /* Translate memory caching type */
   if (Caching == VpNonCached)
     MemCachingType = MmNonCached;
   else if (Caching == VpCached)
     MemCachingType = MmCached;
   else if (Caching == VpWriteCombined)
     MemCachingType = MmWriteCombined;
   else
   {
      WARN_(VIDEOPRT, "Invalid caching type %d!\n", Caching);
      return ZeroAddress;
   }

   /* Allocate an AGP mapping structure */
   AgpMapping = ExAllocatePoolWithTag(PagedPool,
                                      sizeof(VIDEO_PORT_AGP_MAPPING),
                                      TAG_VIDEO_PORT);
   if (AgpMapping == NULL)
   {
      WARN_(VIDEOPRT, "Out of memory! Couldn't allocate AGP mapping structure!\n");
      return ZeroAddress;
   }
   RtlZeroMemory(AgpMapping, sizeof(VIDEO_PORT_AGP_MAPPING));

   /* Reserve memory for the AGP bus */
   Status = AgpBusInterface->ReserveMemory(AgpBusInterface->AgpContext,
                                           Pages,
                                           MemCachingType,
                                           &AgpMapping->MapHandle,
                                           &AgpMapping->PhysicalAddress);
   if (!NT_SUCCESS(Status) || AgpMapping->MapHandle == NULL)
   {
      ExFreePoolWithTag(AgpMapping, TAG_VIDEO_PORT);
      WARN_(VIDEOPRT, "Warning: AgpBusInterface->ReserveMemory failed (Status = 0x%x)\n",
              Status);
      return ZeroAddress;
   }

   /* Fill the rest of the AGP mapping */
   AgpMapping->NumberOfPages = Pages;
   AgpMapping->CacheType = MemCachingType;

   *PhysicalContext = (PVOID)AgpMapping;
   return AgpMapping->PhysicalAddress;
}


PVOID NTAPI
IntAgpCommitVirtual(
   IN PVOID HwDeviceExtension,
   IN PVOID VirtualContext,
   IN ULONG Pages,
   IN ULONG Offset)
{
   PVIDEO_PORT_AGP_VIRTUAL_MAPPING VirtualMapping = VirtualContext;

   TRACE_(VIDEOPRT, "AgpCommitVirtual - VirtualContext: 0x%p Pages: %lu, Offset: 0x%lx\n",
          VirtualContext, Pages, Offset);

   if (Pages == 0 ||
       Offset >= VirtualMapping->NumberOfPages ||
       Pages > VirtualMapping->NumberOfPages - Offset)
   {
      WARN_(VIDEOPRT, "Range outside of the reservation of %lu pages\n", VirtualMapping->NumberOfPages);
      return NULL;
   }

   return (PUCHAR)VirtualMapping->MappedAddress + ((SIZE_T)Offset << PAGE_SHIFT);
}

VOID NTAPI
IntAgpFreeVirtual(
   IN PVOID HwDeviceExtension,
   IN PVOID VirtualContext,
   IN ULONG Pages,
   IN ULONG Offset)
{
   TRACE_(VIDEOPRT, "AgpFreeVirtual - VirtualContext: 0x%p Pages: %lu, Offset: 0x%lx\n",
          VirtualContext, Pages, Offset);
}

VOID NTAPI
IntAgpReleaseVirtual(
   IN PVOID HwDeviceExtension,
   IN PVOID VirtualContext)
{
   PVIDEO_PORT_AGP_VIRTUAL_MAPPING VirtualMapping = VirtualContext;
   HANDLE ProcessHandle;
   NTSTATUS Status;

   TRACE_(VIDEOPRT, "AgpReleaseVirtual - VirtualContext: 0x%p\n", VirtualContext);

   if (VirtualMapping->Process == NULL)
   {
      MmUnmapIoSpace(VirtualMapping->MappedAddress, (SIZE_T)VirtualMapping->NumberOfPages << PAGE_SHIFT);
   }
   else
   {
      Status = ObOpenObjectByPointer(VirtualMapping->Process,
                                     OBJ_KERNEL_HANDLE,
                                     NULL,
                                     PROCESS_ALL_ACCESS,
                                     *PsProcessType,
                                     KernelMode,
                                     &ProcessHandle);
      if (NT_SUCCESS(Status))
      {
         Status = ZwUnmapViewOfSection(ProcessHandle, VirtualMapping->MappedAddress);
         ZwClose(ProcessHandle);
      }
      if (!NT_SUCCESS(Status))
         WARN_(VIDEOPRT, "The view at 0x%p was not unmapped (Status = 0x%x)\n", VirtualMapping->MappedAddress, Status);
      ObDereferenceObject(VirtualMapping->Process);
   }

   ExFreePoolWithTag(VirtualMapping, TAG_VIDEO_PORT);
}

PVOID NTAPI
IntAgpReserveVirtual(
   IN  PVOID HwDeviceExtension,
   IN  HANDLE ProcessHandle,
   IN  PVOID PhysicalContext,
   OUT PVOID *VirtualContext)
{
   PVIDEO_PORT_DEVICE_EXTENSION DeviceExtension = VIDEO_PORT_GET_DEVICE_EXTENSION(HwDeviceExtension);
   PVIDEO_PORT_AGP_MAPPING AgpMapping = PhysicalContext;
   PVIDEO_PORT_AGP_VIRTUAL_MAPPING VirtualMapping;
   ULONG Size = AgpMapping->NumberOfPages << PAGE_SHIFT;
   NTSTATUS Status;

   TRACE_(VIDEOPRT, "AgpReserveVirtual - ProcessHandle: 0x%p PhysicalContext: 0x%p\n",
          ProcessHandle, PhysicalContext);

   *VirtualContext = NULL;
   ASSERT((ULONG64)AgpMapping->NumberOfPages << PAGE_SHIFT == Size);

   if (!(DeviceExtension->AgpInterface.Capabilities & AGP_CAPABILITIES_MAP_PHYSICAL))
   {
      WARN_(VIDEOPRT, "The chipset does not let the processor use the aperture\n");
      return NULL;
   }

   VirtualMapping = ExAllocatePoolWithTag(PagedPool,
                                          sizeof(VIDEO_PORT_AGP_VIRTUAL_MAPPING),
                                          TAG_VIDEO_PORT);
   if (VirtualMapping == NULL)
      return NULL;
   RtlZeroMemory(VirtualMapping, sizeof(VIDEO_PORT_AGP_VIRTUAL_MAPPING));
   VirtualMapping->NumberOfPages = AgpMapping->NumberOfPages;

   if (ProcessHandle == NULL)
   {
      VirtualMapping->MappedAddress = MmMapIoSpace(AgpMapping->PhysicalAddress, Size, AgpMapping->CacheType);
   }
   else
   {
      Status = ObReferenceObjectByHandle(ProcessHandle,
                                         PROCESS_ALL_ACCESS,
                                         *PsProcessType,
                                         KernelMode,
                                         (PVOID *)&VirtualMapping->Process,
                                         NULL);
      if (!NT_SUCCESS(Status))
      {
         VirtualMapping->Process = NULL;
      }
      else
      {
         Status = IntVideoPortMapPhysicalMemory(ProcessHandle,
                                                AgpMapping->PhysicalAddress,
                                                Size,
                                                PAGE_READWRITE |
                                                (AgpMapping->CacheType == MmWriteCombined ? PAGE_WRITECOMBINE : PAGE_NOCACHE),
                                                &VirtualMapping->MappedAddress);
         if (!NT_SUCCESS(Status))
            VirtualMapping->MappedAddress = NULL;
      }
   }

   if (VirtualMapping->MappedAddress == NULL)
   {
      WARN_(VIDEOPRT, "%lu pages of the aperture could not be mapped\n", AgpMapping->NumberOfPages);
      if (VirtualMapping->Process != NULL)
         ObDereferenceObject(VirtualMapping->Process);
      ExFreePoolWithTag(VirtualMapping, TAG_VIDEO_PORT);
      return NULL;
   }

   *VirtualContext = VirtualMapping;
   return VirtualMapping->MappedAddress;
}


BOOLEAN NTAPI
IntAgpSetRate(
   IN PVOID HwDeviceExtension,
   IN ULONG Rate)
{
   PVIDEO_PORT_DEVICE_EXTENSION DeviceExtension;
   PAGP_BUS_INTERFACE_STANDARD AgpBusInterface;

   TRACE_(VIDEOPRT, "AgpSetRate - Rate: %d\n", Rate);

   DeviceExtension = VIDEO_PORT_GET_DEVICE_EXTENSION(HwDeviceExtension);
   AgpBusInterface = &DeviceExtension->AgpInterface;

   return NT_SUCCESS(AgpBusInterface->SetRate(AgpBusInterface->AgpContext, Rate));
}


static
VOID NTAPI
IntAgpInterfaceReference(
   IN PVOID Context)
{
   PAGP_BUS_INTERFACE_STANDARD Bus = &VIDEO_PORT_GET_DEVICE_EXTENSION(Context)->AgpInterface;

   ASSERT(Bus->Size != 0);
   Bus->InterfaceReference(Bus->AgpContext);
}

static
VOID NTAPI
IntAgpInterfaceDereference(
   IN PVOID Context)
{
   PAGP_BUS_INTERFACE_STANDARD Bus = &VIDEO_PORT_GET_DEVICE_EXTENSION(Context)->AgpInterface;

   ASSERT(Bus->Size != 0);
   Bus->InterfaceDereference(Bus->AgpContext);
}

VOID
IntAgpReleaseInterface(
   IN PVIDEO_PORT_DEVICE_EXTENSION DeviceExtension)
{
   AGP_BUS_INTERFACE_STANDARD Bus = DeviceExtension->AgpInterface;

   RtlZeroMemory(&DeviceExtension->AgpInterface, sizeof(DeviceExtension->AgpInterface));
   if (Bus.Size != 0)
      Bus.InterfaceDereference(Bus.AgpContext);
}

static
NTSTATUS
IntAgpQueryBusInterface(
   IN PVIDEO_PORT_DEVICE_EXTENSION DeviceExtension)
{
   static const struct { USHORT Version; USHORT Size; } Versions[] =
   {
      { AGP_BUS_INTERFACE_V2, AGP_BUS_INTERFACE_V2_SIZE },
      { AGP_BUS_INTERFACE_V1, AGP_BUS_INTERFACE_V1_SIZE },
   };
   AGP_BUS_INTERFACE_STANDARD Bus;
   IO_STATUS_BLOCK IoStatusBlock;
   IO_STACK_LOCATION IoStack;
   NTSTATUS Status = STATUS_NOT_SUPPORTED;
   ULONG i;

   if (DeviceExtension->AgpInterface.Size != 0)
      return STATUS_SUCCESS;
   if (DeviceExtension->NextDeviceObject == NULL)
      return STATUS_UNSUCCESSFUL;

   for (i = 0; i < RTL_NUMBER_OF(Versions); i++)
   {
      RtlZeroMemory(&Bus, sizeof(Bus));
      Bus.Size = Versions[i].Size;
      Bus.Version = Versions[i].Version;
      RtlZeroMemory(&IoStack, sizeof(IoStack));
      IoStack.Parameters.QueryInterface.Size = Bus.Size;
      IoStack.Parameters.QueryInterface.Version = Bus.Version;
      IoStack.Parameters.QueryInterface.Interface = (PINTERFACE)&Bus;
      IoStack.Parameters.QueryInterface.InterfaceType = &GUID_AGP_BUS_INTERFACE_STANDARD;
      Status = IopInitiatePnpIrp(DeviceExtension->NextDeviceObject, &IoStatusBlock, IRP_MN_QUERY_INTERFACE, &IoStack);
      if (NT_SUCCESS(Status))
      {
         Bus.Size = Versions[i].Size;
         DeviceExtension->AgpInterface = Bus;
         INFO_(VIDEOPRT, "Got AGP bus interface version %u\n", Bus.Version);
         return STATUS_SUCCESS;
      }
   }

   WARN_(VIDEOPRT, "No AGP bus interface (Status 0x%x)\n", Status);
   return Status;
}

NTSTATUS NTAPI
IntAgpGetInterface(
   IN PVOID HwDeviceExtension,
   IN OUT PINTERFACE Interface)
{
   PVIDEO_PORT_DEVICE_EXTENSION DeviceExtension = VIDEO_PORT_GET_DEVICE_EXTENSION(HwDeviceExtension);
   PVIDEO_PORT_AGP_INTERFACE_2 AgpInterface = (PVIDEO_PORT_AGP_INTERFACE_2)Interface;
   NTSTATUS Status;

   ASSERT((Interface->Version == VIDEO_PORT_AGP_INTERFACE_VERSION_2 && Interface->Size >= sizeof(VIDEO_PORT_AGP_INTERFACE_2)) ||
          (Interface->Version == VIDEO_PORT_AGP_INTERFACE_VERSION_1 && Interface->Size >= sizeof(VIDEO_PORT_AGP_INTERFACE)));

   Status = IntAgpQueryBusInterface(DeviceExtension);
   if (!NT_SUCCESS(Status))
      return Status;
   if (Interface->Version >= VIDEO_PORT_AGP_INTERFACE_VERSION_2 && DeviceExtension->AgpInterface.SetRate == NULL)
      return STATUS_NOT_SUPPORTED;

   AgpInterface->Context = HwDeviceExtension;
   AgpInterface->InterfaceReference = IntAgpInterfaceReference;
   AgpInterface->InterfaceDereference = IntAgpInterfaceDereference;
   AgpInterface->AgpReservePhysical = IntAgpReservePhysical;
   AgpInterface->AgpReleasePhysical = IntAgpReleasePhysical;
   AgpInterface->AgpCommitPhysical = IntAgpCommitPhysical;
   AgpInterface->AgpFreePhysical = IntAgpFreePhysical;
   AgpInterface->AgpReserveVirtual = IntAgpReserveVirtual;
   AgpInterface->AgpReleaseVirtual = IntAgpReleaseVirtual;
   AgpInterface->AgpCommitVirtual = IntAgpCommitVirtual;
   AgpInterface->AgpFreeVirtual = IntAgpFreeVirtual;
   AgpInterface->AgpAllocationLimit = (ULONGLONG)SharedUserData->NumberOfPhysicalPages * PAGE_SIZE / 8;
   if (Interface->Version >= VIDEO_PORT_AGP_INTERFACE_VERSION_2)
      AgpInterface->AgpSetRate = IntAgpSetRate;

   IntAgpInterfaceReference(HwDeviceExtension);
   return STATUS_SUCCESS;
}
