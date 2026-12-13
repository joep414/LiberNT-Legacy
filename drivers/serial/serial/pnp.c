/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         Serial port driver
 * FILE:            drivers/dd/serial/pnp.c
 * PURPOSE:         Serial IRP_MJ_PNP operations
 *
 * PROGRAMMERS:     Hervé Poussineau (hpoussin@reactos.org)
 */
/* FIXME: call IoAcquireRemoveLock/IoReleaseRemoveLock around each I/O operation */

#include "serial.h"

#include <stdio.h>
#include <ndk/haltypes.h>
#include <debug.h>

NTSTATUS NTAPI
SerialAddDeviceInternal(
	IN PDRIVER_OBJECT DriverObject,
	IN PDEVICE_OBJECT Pdo,
	IN UART_TYPE UartType,
	IN PULONG pComPortNumber OPTIONAL,
	OUT PDEVICE_OBJECT* pFdo OPTIONAL)
{
	PDEVICE_OBJECT Fdo = NULL;
	PSERIAL_DEVICE_EXTENSION DeviceExtension = NULL;
	NTSTATUS Status;
	WCHAR DeviceNameBuffer[32];
	UNICODE_STRING DeviceName;

	TRACE_(SERIAL, "SerialAddDeviceInternal()\n");

	ASSERT(DriverObject);
	ASSERT(Pdo);

	/* Create new device object */
	_swprintf(DeviceNameBuffer, L"\\Device\\Serial%lu", IoGetConfigurationInformation()->SerialCount);
	RtlInitUnicodeString(&DeviceName, DeviceNameBuffer);
	Status = IoCreateDevice(DriverObject,
	                        sizeof(SERIAL_DEVICE_EXTENSION),
	                        &DeviceName,
	                        FILE_DEVICE_SERIAL_PORT,
	                        FILE_DEVICE_SECURE_OPEN,
	                        FALSE,
	                        &Fdo);
	if (!NT_SUCCESS(Status))
	{
		WARN_(SERIAL, "IoCreateDevice() failed with status 0x%08x\n", Status);
		Fdo = NULL;
		goto ByeBye;
	}
	DeviceExtension = (PSERIAL_DEVICE_EXTENSION)Fdo->DeviceExtension;
	RtlZeroMemory(DeviceExtension, sizeof(SERIAL_DEVICE_EXTENSION));

	/* Register device interface */
	Status = IoRegisterDeviceInterface(Pdo, &GUID_DEVINTERFACE_COMPORT, NULL, &DeviceExtension->SerialInterfaceName);
	if (!NT_SUCCESS(Status))
	{
		WARN_(SERIAL, "IoRegisterDeviceInterface() failed with status 0x%08x\n", Status);
		goto ByeBye;
	}

	DeviceExtension->SerialPortNumber = IoGetConfigurationInformation()->SerialCount++;
	if (pComPortNumber == NULL)
		DeviceExtension->ComPort = DeviceExtension->SerialPortNumber + 1;
	else
		DeviceExtension->ComPort = *pComPortNumber;
	DeviceExtension->Pdo = Pdo;
	DeviceExtension->PnpState = dsStopped;
	DeviceExtension->HandFlow.ControlHandShake = SERIAL_DTR_CONTROL;
	DeviceExtension->HandFlow.FlowReplace = SERIAL_RTS_CONTROL;
	DeviceExtension->HandFlow.XonLimit = SERIAL_DEFAULT_RX_QUEUE_SIZE / 2;
	DeviceExtension->HandFlow.XoffLimit = SERIAL_DEFAULT_RX_QUEUE_SIZE / 8;
	DeviceExtension->SpecialChars.XonChar = SERIAL_DEFAULT_XON_CHAR;
	DeviceExtension->SpecialChars.XoffChar = SERIAL_DEFAULT_XOFF_CHAR;
	DeviceExtension->PendingFlowChar = -1;
	DeviceExtension->UartType = UartType;
	Status = InitializeCircularBuffer(&DeviceExtension->InputBuffer, SERIAL_DEFAULT_RX_QUEUE_SIZE);
	if (!NT_SUCCESS(Status)) goto ByeBye;
	IoInitializeRemoveLock(&DeviceExtension->RemoveLock, SERIAL_TAG, 0, 0);
	KeInitializeSpinLock(&DeviceExtension->InputBufferLock);
	InitializeListHead(&DeviceExtension->ReadList);
	KeInitializeSpinLock(&DeviceExtension->OutputBufferLock);
	InitializeListHead(&DeviceExtension->WriteQueue);
	KeInitializeTimer(&DeviceExtension->WriteTimer);
	KeInitializeDpc(&DeviceExtension->WriteTimeoutDpc, SerialWriteTimeout, DeviceExtension);
	KeInitializeEvent(&DeviceExtension->InputBufferNotEmpty, NotificationEvent, FALSE);
	KeInitializeDpc(&DeviceExtension->ReceivedByteDpc, SerialReceiveByte, DeviceExtension);
	KeInitializeDpc(&DeviceExtension->SendByteDpc, SerialSendByte, DeviceExtension);
	KeInitializeDpc(&DeviceExtension->CompleteIrpDpc, SerialCompleteWait, DeviceExtension);
	Status = IoAttachDeviceToDeviceStackSafe(Fdo, Pdo, &DeviceExtension->LowerDevice);
	if (!NT_SUCCESS(Status))
	{
		WARN_(SERIAL, "IoAttachDeviceToDeviceStackSafe() failed with status 0x%08x\n", Status);
		goto ByeBye;
	}
	if (DeviceExtension->LowerDevice->Flags & DO_POWER_PAGABLE)
		Fdo->Flags |= DO_POWER_PAGABLE;
	if (DeviceExtension->LowerDevice->Flags & DO_BUFFERED_IO)
		Fdo->Flags |= DO_BUFFERED_IO;
	if (DeviceExtension->LowerDevice->Flags & DO_DIRECT_IO)
		Fdo->Flags |= DO_DIRECT_IO;

	/* Choose default strategy */
	if ((Fdo->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO)) == 0)
		Fdo->Flags |= DO_BUFFERED_IO;

	Fdo->Flags &= ~DO_DEVICE_INITIALIZING;
	if (pFdo)
	{
		*pFdo = Fdo;
	}

	return STATUS_SUCCESS;

ByeBye:
	if (Fdo)
	{
		FreeCircularBuffer(&DeviceExtension->InputBuffer);
		IoDeleteDevice(Fdo);
	}
	return Status;
}

static NTSTATUS
SerialQueryPortNumber(
	IN PDEVICE_OBJECT Pdo,
	OUT PULONG pComPortNumber)
{
	UCHAR Buffer[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + 17 * sizeof(WCHAR)];
	PKEY_VALUE_PARTIAL_INFORMATION Information = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
	UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"PortName");
	UNICODE_STRING Number;
	HANDLE Key;
	ULONG Length;
	ULONG Value;
	PWSTR Name;
	NTSTATUS Status;

	Status = IoOpenDeviceRegistryKey(Pdo, PLUGPLAY_REGKEY_DEVICE, KEY_QUERY_VALUE, &Key);
	if (!NT_SUCCESS(Status))
		return Status;

	Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Information, sizeof(Buffer) - sizeof(WCHAR), &Length);
	ZwClose(Key);
	if (!NT_SUCCESS(Status))
		return Status;

	if (Information->Type != REG_SZ || Information->DataLength < 4 * sizeof(WCHAR))
		return STATUS_OBJECT_TYPE_MISMATCH;

	Name = (PWSTR)Information->Data;
	Name[Information->DataLength / sizeof(WCHAR)] = UNICODE_NULL;
	if (_wcsnicmp(Name, L"COM", 3) != 0)
		return STATUS_OBJECT_NAME_INVALID;

	RtlInitUnicodeString(&Number, Name + 3);
	Status = RtlUnicodeStringToInteger(&Number, 10, &Value);
	if (!NT_SUCCESS(Status) || Value == 0)
		return STATUS_OBJECT_NAME_INVALID;

	*pComPortNumber = Value;
	return STATUS_SUCCESS;
}

NTSTATUS NTAPI
SerialAddDevice(
	IN PDRIVER_OBJECT DriverObject,
	IN PDEVICE_OBJECT Pdo)
{
	ULONG ComPortNumber;

	/* Serial.sys is a legacy driver. AddDevice is called once
	 * with a NULL Pdo just after the driver initialization.
	 * Detect this case and return success.
	 */
	if (Pdo == NULL)
		return STATUS_SUCCESS;

	/* We have here a PDO not null. It represents a real serial
	 * port. So call the internal AddDevice function.
	 */
	return SerialAddDeviceInternal(DriverObject,
	                               Pdo,
	                               UartUnknown,
	                               NT_SUCCESS(SerialQueryPortNumber(Pdo, &ComPortNumber)) ? &ComPortNumber : NULL,
	                               NULL);
}

static ULONG
SerialQueryDeviceDword(
	IN HANDLE Key,
	IN PCWSTR Name,
	IN ULONG Default)
{
	UCHAR Buffer[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG)];
	PKEY_VALUE_PARTIAL_INFORMATION Information = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
	UNICODE_STRING ValueName;
	ULONG Length;

	RtlInitUnicodeString(&ValueName, Name);
	if (!NT_SUCCESS(ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Information, sizeof(Buffer), &Length)) ||
	    Information->Type != REG_DWORD || Information->DataLength != sizeof(ULONG))
	{
		return Default;
	}
	return *(PULONG)Information->Data;
}

static VOID
SerialQueryUartParameters(
	IN PSERIAL_DEVICE_EXTENSION DeviceExtension)
{
	ULONG ClockRate = SERIAL_DEFAULT_CLOCK_RATE;
	ULONG RegisterShift = 0;
	HANDLE Key;

	if (NT_SUCCESS(IoOpenDeviceRegistryKey(DeviceExtension->Pdo, PLUGPLAY_REGKEY_DEVICE, KEY_QUERY_VALUE, &Key)))
	{
		ClockRate = SerialQueryDeviceDword(Key, L"ClockRate", SERIAL_DEFAULT_CLOCK_RATE);
		RegisterShift = SerialQueryDeviceDword(Key, L"RegisterShift", 0);
		ZwClose(Key);
	}
	if (ClockRate < SERIAL_CLOCKS_PER_BIT)
	{
		WARN_(SERIAL, "Ignoring clock rate %lu\n", ClockRate);
		ClockRate = SERIAL_DEFAULT_CLOCK_RATE;
	}
	if (RegisterShift > SERIAL_MAX_REGISTER_SHIFT)
	{
		WARN_(SERIAL, "Ignoring register shift %lu\n", RegisterShift);
		RegisterShift = 0;
	}
	DeviceExtension->ClockRate = ClockRate;
	DeviceExtension->Uart.RegisterShift = (UCHAR)RegisterShift;
}

static NTSTATUS
SerialMapUart(
	IN PSERIAL_DEVICE_EXTENSION DeviceExtension,
	IN PCM_PARTIAL_RESOURCE_DESCRIPTOR Translated)
{
	PSERIAL_UART Uart = &DeviceExtension->Uart;
	ULONG Span = SerialUartSpan(Uart->RegisterShift);

	ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
	ASSERT(Uart->Base == NULL);

	if (Translated->Type == CmResourceTypePort)
	{
		if (Translated->u.Port.Length + 1 < Span)
			return STATUS_INSUFFICIENT_RESOURCES;
		Uart->Base = (PUCHAR)(ULONG_PTR)Translated->u.Port.Start.QuadPart;
		Uart->Memory = FALSE;
		return Uart->Base != NULL ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
	}

	if (Translated->Type != CmResourceTypeMemory || Translated->u.Memory.Length < Span)
		return STATUS_INSUFFICIENT_RESOURCES;
	Uart->Base = MmMapIoSpace(Translated->u.Memory.Start, Span, MmNonCached);
	if (Uart->Base == NULL)
		return STATUS_INSUFFICIENT_RESOURCES;
	Uart->Length = Span;
	Uart->Memory = TRUE;
	return STATUS_SUCCESS;
}

static VOID
SerialUnmapUart(
	IN PSERIAL_DEVICE_EXTENSION DeviceExtension)
{
	PSERIAL_UART Uart = &DeviceExtension->Uart;

	ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
	ASSERT(DeviceExtension->Interrupt == NULL);

	if (Uart->Memory && Uart->Base != NULL)
		MmUnmapIoSpace(Uart->Base, Uart->Length);
	Uart->Base = NULL;
	Uart->Length = 0;
	Uart->Memory = FALSE;
}

static BOOLEAN
SerialUsedByDebugger(
	IN PCM_PARTIAL_RESOURCE_DESCRIPTOR Translated)
{
	BOOLEAN DebuggerMemory;
	ULONGLONG DebuggerAddress;

	if (KdComPortInUse == NULL)
		return FALSE;

	DebuggerMemory = (ULONG_PTR)KdComPortInUse >= (ULONG_PTR)MmSystemRangeStart;
	DebuggerAddress = DebuggerMemory ? (ULONGLONG)MmGetPhysicalAddress(KdComPortInUse).QuadPart
	                                 : (ULONGLONG)(ULONG_PTR)KdComPortInUse;
	INFO_(SERIAL, "Comparing addresses: KdComPortInUse: %p, physical %I64x\n", KdComPortInUse, DebuggerAddress);
	if (Translated->Type == CmResourceTypeMemory)
	{
		return SerialPortUsedByDebugger(TRUE, Translated->u.Memory.Start.QuadPart, Translated->u.Memory.Length,
		                                DebuggerMemory, DebuggerAddress);
	}
	return SerialPortUsedByDebugger(FALSE, Translated->u.Port.Start.QuadPart, Translated->u.Port.Length,
	                                DebuggerMemory, DebuggerAddress);
}

NTSTATUS NTAPI
SerialPnpStartDevice(
	IN PDEVICE_OBJECT DeviceObject,
	IN PCM_RESOURCE_LIST ResourceList,
	IN PCM_RESOURCE_LIST ResourceListTranslated)
{
	PSERIAL_DEVICE_EXTENSION DeviceExtension;
	WCHAR DeviceNameBuffer[32];
	UNICODE_STRING DeviceName;
	WCHAR LinkNameBuffer[32];
	UNICODE_STRING LinkName;
	WCHAR ComPortBuffer[32];
	UNICODE_STRING ComPort;
	ULONG Vector = 0;
	ULONG i;
	UCHAR IER;
	KIRQL Dirql;
	KAFFINITY Affinity = 0;
	KINTERRUPT_MODE InterruptMode = Latched;
	BOOLEAN ShareInterrupt = TRUE;
	OBJECT_ATTRIBUTES objectAttributes;
	PSERIAL_UART Uart;
	PCM_PARTIAL_RESOURCE_DESCRIPTOR Registers = NULL;
	UNICODE_STRING KeyName;
	HANDLE hKey;
	NTSTATUS Status;

	DeviceExtension = (PSERIAL_DEVICE_EXTENSION)DeviceObject->DeviceExtension;

	ASSERT(DeviceExtension);

	if (!ResourceList)
	{
		WARN_(SERIAL, "No allocated resources sent to driver\n");
		return STATUS_INSUFFICIENT_RESOURCES;
	}
	if (ResourceList->Count != 1)
	{
		WARN_(SERIAL, "Wrong number of allocated resources sent to driver\n");
		return STATUS_INSUFFICIENT_RESOURCES;
	}
	if (ResourceList->List[0].PartialResourceList.Version != 1
	 || ResourceList->List[0].PartialResourceList.Revision != 1
	 || ResourceListTranslated->List[0].PartialResourceList.Version != 1
	 || ResourceListTranslated->List[0].PartialResourceList.Revision != 1)
	{
		WARN_(SERIAL, "Revision mismatch: %u.%u != 1.1 or %u.%u != 1.1\n",
			ResourceList->List[0].PartialResourceList.Version,
			ResourceList->List[0].PartialResourceList.Revision,
			ResourceListTranslated->List[0].PartialResourceList.Version,
			ResourceListTranslated->List[0].PartialResourceList.Revision);
		return STATUS_REVISION_MISMATCH;
	}

	DeviceExtension->BaudRate = 1200;
	RtlZeroMemory(&DeviceExtension->Uart, sizeof(DeviceExtension->Uart));
	SerialQueryUartParameters(DeviceExtension);
	i = SerialFindRegisterResource(&ResourceList->List[0].PartialResourceList);
	if (i != SERIAL_NO_REGISTERS)
		Registers = &ResourceListTranslated->List[0].PartialResourceList.PartialDescriptors[i];
	Dirql = 0;
	for (i = 0; i < ResourceList->List[0].PartialResourceList.Count; i++)
	{
		PCM_PARTIAL_RESOURCE_DESCRIPTOR PartialDescriptor = &ResourceList->List[0].PartialResourceList.PartialDescriptors[i];
		PCM_PARTIAL_RESOURCE_DESCRIPTOR PartialDescriptorTranslated = &ResourceListTranslated->List[0].PartialResourceList.PartialDescriptors[i];
		switch (PartialDescriptor->Type)
		{
			case CmResourceTypeInterrupt:
				Dirql = (KIRQL)PartialDescriptorTranslated->u.Interrupt.Level;
				Vector = PartialDescriptorTranslated->u.Interrupt.Vector;
				Affinity = PartialDescriptorTranslated->u.Interrupt.Affinity;
				if (PartialDescriptorTranslated->Flags & CM_RESOURCE_INTERRUPT_LATCHED)
					InterruptMode = Latched;
				else
					InterruptMode = LevelSensitive;
				ShareInterrupt = (PartialDescriptorTranslated->ShareDisposition == CmResourceShareShared);
				break;
		}
	}
	if (Registers == NULL)
		return STATUS_INSUFFICIENT_RESOURCES;
	if (!Dirql)
		return STATUS_INSUFFICIENT_RESOURCES;
	Status = SerialMapUart(DeviceExtension, Registers);
	if (!NT_SUCCESS(Status))
		return Status;
	Uart = &DeviceExtension->Uart;
	INFO_(SERIAL, "New COM port. Base = %p, Memory = %u, Shift = %u, Clock = %lu, Irql = %u\n",
		Uart->Base, Uart->Memory, Uart->RegisterShift, DeviceExtension->ClockRate, Dirql);

	/* Test if we are trying to start the serial port used for debugging */
	if (SerialUsedByDebugger(Registers))
	{
		INFO_(SERIAL, "Failing IRP_MN_START_DEVICE as this serial port is used for debugging\n");
		Status = STATUS_INSUFFICIENT_RESOURCES;
		goto Unmap;
	}

	if (DeviceExtension->UartType == UartUnknown)
		DeviceExtension->UartType = SerialDetectUartType(Uart);

	/* Get current settings */
	DeviceExtension->MCR = SerialReadUart(Uart, SER_MCR);
	DeviceExtension->MSR = SerialReadUart(Uart, SER_MSR);
	DeviceExtension->WaitMask = 0;

	/* Set baud rate */
	Status = SerialSetBaudRate(DeviceExtension, DeviceExtension->BaudRate);
	if (!NT_SUCCESS(Status))
	{
		WARN_(SERIAL, "SerialSetBaudRate() failed with status 0x%08x\n", Status);
		goto Unmap;
	}

	/* Set line control */
	DeviceExtension->SerialLineControl.StopBits = STOP_BIT_1;
	DeviceExtension->SerialLineControl.Parity = NO_PARITY;
	DeviceExtension->SerialLineControl.WordLength = 7;
	Status = SerialSetLineControl(DeviceExtension, &DeviceExtension->SerialLineControl);
	if (!NT_SUCCESS(Status))
	{
		WARN_(SERIAL, "SerialSetLineControl() failed with status 0x%08x\n", Status);
		goto Unmap;
	}

	/* Clear receive/transmit buffers */
	if (DeviceExtension->UartType >= Uart16550A)
	{
		/* 16550 UARTs also have FIFO queues, but they are unusable due to a bug */
		SerialWriteUart(Uart, SER_FCR,
			SR_FCR_CLEAR_RCVR | SR_FCR_CLEAR_XMIT);
	}

	/* Create link \DosDevices\COMX -> \Device\SerialX */
	_swprintf(DeviceNameBuffer, L"\\Device\\Serial%lu", DeviceExtension->SerialPortNumber);
	_swprintf(LinkNameBuffer, L"\\DosDevices\\COM%lu", DeviceExtension->ComPort);
	_swprintf(ComPortBuffer, L"COM%lu", DeviceExtension->ComPort);
	RtlInitUnicodeString(&DeviceName, DeviceNameBuffer);
	RtlInitUnicodeString(&LinkName, LinkNameBuffer);
	RtlInitUnicodeString(&ComPort, ComPortBuffer);
	Status = IoCreateSymbolicLink(&LinkName, &DeviceName);
	if (!NT_SUCCESS(Status))
	{
		WARN_(SERIAL, "IoCreateSymbolicLink() failed with status 0x%08x\n", Status);
		goto Unmap;
	}

	/* Connect interrupt and enable them */
	Status = IoConnectInterrupt(
		&DeviceExtension->Interrupt, SerialInterruptService,
		DeviceObject, NULL,
		Vector, Dirql, Dirql,
		InterruptMode, ShareInterrupt,
		Affinity, FALSE);
	if (!NT_SUCCESS(Status))
	{
		WARN_(SERIAL, "IoConnectInterrupt() failed with status 0x%08x\n", Status);
		if (!NT_SUCCESS(IoSetDeviceInterfaceState(&DeviceExtension->SerialInterfaceName, FALSE)))
		    WARN_(SERIAL, "IoSetDeviceInterfaceState(%wZ) failed\n", &DeviceExtension->SerialInterfaceName);
		IoDeleteSymbolicLink(&LinkName);
		goto Unmap;
	}

	/* Write an entry value under HKLM\HARDWARE\DeviceMap\SERIALCOMM */
	/* This step is not mandatory, so don't exit in case of error */
	RtlInitUnicodeString(&KeyName, L"\\Registry\\Machine\\HARDWARE\\DeviceMap\\SERIALCOMM");
	InitializeObjectAttributes(&objectAttributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
	Status = ZwCreateKey(&hKey, KEY_SET_VALUE, &objectAttributes, 0, NULL, REG_OPTION_VOLATILE, NULL);
	if (NT_SUCCESS(Status))
	{
		/* Key = \Device\Serialx, Value = COMx */
		ZwSetValueKey(hKey, &DeviceName, 0, REG_SZ, ComPortBuffer, ComPort.Length + sizeof(WCHAR));
		ZwClose(hKey);
	}

	DeviceExtension->PnpState = dsStarted;

	/* Activate interrupt modes */
	IER = SerialReadUart(Uart, SER_IER);
	IER |= SR_IER_DATA_RECEIVED | SR_IER_THR_EMPTY | SR_IER_LSR_CHANGE | SR_IER_MSR_CHANGE;
	SerialWriteUart(Uart, SER_IER, IER);

	/* Activate DTR, RTS */
	DeviceExtension->MCR |= SR_MCR_DTR | SR_MCR_RTS;
	SerialWriteUart(Uart, SER_MCR, DeviceExtension->MCR);

	/* Activate serial interface */
	if (!NT_SUCCESS(IoSetDeviceInterfaceState(&DeviceExtension->SerialInterfaceName, TRUE)))
	    WARN_(SERIAL, "IoSetDeviceInterfaceState(%wZ) failed\n", &DeviceExtension->SerialInterfaceName);
	/* We don't really care if the call succeeded or not... */

	return STATUS_SUCCESS;

Unmap:
	SerialUnmapUart(DeviceExtension);
	return Status;
}

static VOID
SerialReleaseHardware(
	IN PSERIAL_DEVICE_EXTENSION DeviceExtension)
{
	WCHAR LinkNameBuffer[32];
	WCHAR DeviceNameBuffer[32];
	UNICODE_STRING LinkName;
	UNICODE_STRING DeviceName;
	UNICODE_STRING KeyName;
	OBJECT_ATTRIBUTES ObjectAttributes;
	HANDLE hKey;

	if (!NT_SUCCESS(IoSetDeviceInterfaceState(&DeviceExtension->SerialInterfaceName, FALSE)))
		WARN_(SERIAL, "IoSetDeviceInterfaceState() failed\n");

	if (DeviceExtension->Interrupt)
	{
		SerialWriteUart(&DeviceExtension->Uart, SER_IER, 0);
		IoDisconnectInterrupt(DeviceExtension->Interrupt);
		DeviceExtension->Interrupt = NULL;
	}

	_swprintf(LinkNameBuffer, L"\\DosDevices\\COM%lu", DeviceExtension->ComPort);
	RtlInitUnicodeString(&LinkName, LinkNameBuffer);
	IoDeleteSymbolicLink(&LinkName);

	_swprintf(DeviceNameBuffer, L"\\Device\\Serial%lu", DeviceExtension->SerialPortNumber);
	RtlInitUnicodeString(&DeviceName, DeviceNameBuffer);
	RtlInitUnicodeString(&KeyName, L"\\Registry\\Machine\\HARDWARE\\DeviceMap\\SERIALCOMM");
	InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

	if (NT_SUCCESS(ZwOpenKey(&hKey, KEY_SET_VALUE, &ObjectAttributes)))
	{
		ZwDeleteValueKey(hKey, &DeviceName);
		ZwClose(hKey);
	}
}

NTSTATUS NTAPI
SerialPnp(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp)
{
	PSERIAL_DEVICE_EXTENSION DeviceExtension;
	ULONG MinorFunction;
	PIO_STACK_LOCATION Stack;
	ULONG_PTR Information = 0;
	NTSTATUS Status;

	Stack = IoGetCurrentIrpStackLocation(Irp);
	MinorFunction = Stack->MinorFunction;

	switch (MinorFunction)
	{
		/* FIXME: do all these minor functions
		IRP_MN_QUERY_REMOVE_DEVICE 0x1
		IRP_MN_REMOVE_DEVICE 0x2
		{
			TRACE_(SERIAL, "IRP_MJ_PNP / IRP_MN_REMOVE_DEVICE\n");
			IoAcquireRemoveLock
			IoReleaseRemoveLockAndWait
			pass request to DeviceExtension-LowerDriver
			disable interface
			IoDeleteDevice(Fdo) and/or IoDetachDevice
			break;
		}
		IRP_MN_CANCEL_REMOVE_DEVICE 0x3
		IRP_MN_STOP_DEVICE 0x4
		IRP_MN_QUERY_STOP_DEVICE 0x5
		IRP_MN_CANCEL_STOP_DEVICE 0x6
		IRP_MN_QUERY_DEVICE_RELATIONS / BusRelations (optional) 0x7
		IRP_MN_QUERY_DEVICE_RELATIONS / RemovalRelations (optional) 0x7
		IRP_MN_QUERY_INTERFACE (optional) 0x8
		IRP_MN_QUERY_CAPABILITIES (optional) 0x9
		IRP_MN_FILTER_RESOURCE_REQUIREMENTS (optional) 0xd
		IRP_MN_QUERY_PNP_DEVICE_STATE (optional) 0x14
		IRP_MN_DEVICE_USAGE_NOTIFICATION (required or optional) 0x16
		*/
		case IRP_MN_START_DEVICE: /* 0x0 */
		{
			TRACE_(SERIAL, "IRP_MJ_PNP / IRP_MN_START_DEVICE\n");

			/* Call lower driver */
			DeviceExtension = DeviceObject->DeviceExtension;
			Status = STATUS_UNSUCCESSFUL;

			ASSERT(DeviceExtension->PnpState == dsStopped);

			if (IoForwardIrpSynchronously(DeviceExtension->LowerDevice, Irp))
			{
				Status = Irp->IoStatus.Status;
				if (NT_SUCCESS(Status))
				{
					Status = SerialPnpStartDevice(
						DeviceObject,
						Stack->Parameters.StartDevice.AllocatedResources,
						Stack->Parameters.StartDevice.AllocatedResourcesTranslated);
				}
			}

			break;
		}
		case IRP_MN_QUERY_DEVICE_RELATIONS: /* (optional) 0x7 */
		{
			switch (Stack->Parameters.QueryDeviceRelations.Type)
			{
				case BusRelations:
				{
					TRACE_(SERIAL, "IRP_MJ_PNP / IRP_MN_QUERY_DEVICE_RELATIONS / BusRelations\n");
					return ForwardIrpAndForget(DeviceObject, Irp);
				}
				case RemovalRelations:
				{
					TRACE_(SERIAL, "IRP_MJ_PNP / IRP_MN_QUERY_DEVICE_RELATIONS / RemovalRelations\n");
					return ForwardIrpAndForget(DeviceObject, Irp);
				}
				default:
					TRACE_(SERIAL, "IRP_MJ_PNP / IRP_MN_QUERY_DEVICE_RELATIONS / Unknown type 0x%lx\n",
						Stack->Parameters.QueryDeviceRelations.Type);
					return ForwardIrpAndForget(DeviceObject, Irp);
			}
			break;
		}
		case IRP_MN_FILTER_RESOURCE_REQUIREMENTS: /* (optional) 0xd */
		{
			TRACE_(SERIAL, "IRP_MJ_PNP / IRP_MN_FILTER_RESOURCE_REQUIREMENTS\n");
			return ForwardIrpAndForget(DeviceObject, Irp);
		}
		case IRP_MN_SURPRISE_REMOVAL: /* 0x17 */
		{
			TRACE_(SERIAL, "IRP_MJ_PNP / IRP_MN_SURPRISE_REMOVAL\n");

			DeviceExtension = DeviceObject->DeviceExtension;
			if (DeviceExtension->PnpState == dsStarted)
				SerialReleaseHardware(DeviceExtension);
			DeviceExtension->PnpState = dsSurpriseRemoved;

			Irp->IoStatus.Status = STATUS_SUCCESS;
			return ForwardIrpAndForget(DeviceObject, Irp);
		}
		case IRP_MN_QUERY_REMOVE_DEVICE:
		{
			TRACE_(SERIAL, "IRP_MJ_PNP / IRP_MN_QUERY_REMOVE_DEVICE\n");

			DeviceExtension = DeviceObject->DeviceExtension;
			if (DeviceExtension->IsOpened)
			{
				Status = STATUS_DEVICE_BUSY;
				break;
			}
			Irp->IoStatus.Status = STATUS_SUCCESS;
			return ForwardIrpAndForget(DeviceObject, Irp);
		}
		case IRP_MN_CANCEL_REMOVE_DEVICE:
		{
			TRACE_(SERIAL, "IRP_MJ_PNP / IRP_MN_CANCEL_REMOVE_DEVICE\n");
			Irp->IoStatus.Status = STATUS_SUCCESS;
			return ForwardIrpAndForget(DeviceObject, Irp);
		}
		case IRP_MN_REMOVE_DEVICE:
		{
			PDEVICE_OBJECT LowerDevice;

			TRACE_(SERIAL, "IRP_MJ_PNP / IRP_MN_REMOVE_DEVICE\n");

			DeviceExtension = DeviceObject->DeviceExtension;
			LowerDevice = DeviceExtension->LowerDevice;
			IoAcquireRemoveLock(&DeviceExtension->RemoveLock, Irp);
			if (DeviceExtension->PnpState == dsStarted)
				SerialReleaseHardware(DeviceExtension);
			DeviceExtension->PnpState = dsRemoved;
			SerialCancelWrites(DeviceExtension);
			SerialAbortReads(DeviceExtension);
			SerialCancelWaitOnMask(DeviceExtension);
			IoReleaseRemoveLockAndWait(&DeviceExtension->RemoveLock, Irp);
			KeCancelTimer(&DeviceExtension->WriteTimer);
			KeFlushQueuedDpcs();
			SerialUnmapUart(DeviceExtension);

			Irp->IoStatus.Status = STATUS_SUCCESS;
			IoSkipCurrentIrpStackLocation(Irp);
			Status = IoCallDriver(LowerDevice, Irp);

			IoDetachDevice(LowerDevice);
			FreeCircularBuffer(&DeviceExtension->InputBuffer);
			RtlFreeUnicodeString(&DeviceExtension->SerialInterfaceName);
			IoDeleteDevice(DeviceObject);
			return Status;
		}
		default:
		{
			TRACE_(SERIAL, "Unknown minor function 0x%x\n", MinorFunction);
			return ForwardIrpAndForget(DeviceObject, Irp);
		}
	}

	Irp->IoStatus.Information = Information;
	Irp->IoStatus.Status = Status;
	IoCompleteRequest(Irp, IO_NO_INCREMENT);
	return Status;
}
