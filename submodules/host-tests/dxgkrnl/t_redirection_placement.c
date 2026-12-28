/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A redirection surface reports where a window Blt into it lands, and a picture is kept only in spare room
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/vidpn.c"
#include <hostrt.h>

static DXGKRNL_ADAPTER TheAdapter;
static DXGKRNL_MINIPORT_CONTEXT TheMiniport;
static DXGKVMM_ALLOCATION TheAllocation;
static DXGKVMM_RESOURCE TheResource;
static ULONG TheBits[8 * 8];
static D3DKMDT_GDISURFACETYPE LastType;
static BOOLEAN HasRoom, Keeps, LastShareable;
static ULONG Creates, Destroys, Evictions, RoomQueries;

static NTSTATUS APIENTRY
FakeGetStandardAllocationDriverData(const HANDLE hAdapter, DXGKARG_GETSTANDARDALLOCATIONDRIVERDATA *Args)
{
    (void)hAdapter;
    HOST_CHECK(Args->StandardAllocationType == DXGK_STDALLOCATION_GDISURFACE);
    LastType = Args->pCreateGdiSurfaceData->Type;
    Args->AllocationPrivateDriverDataSize = 0;
    Args->ResourcePrivateDriverDataSize = 0;
    return STATUS_SUCCESS;
}

static BOOLEAN UserModeDriver = TRUE;

BOOLEAN DxgkAdapterHasUserModeDriver(PDXGKRNL_ADAPTER Adapter) { HOST_CHECK(Adapter == &TheAdapter); return UserModeDriver; }
BOOLEAN DxgkVidMmKeepPicture(PDXGKVMM_ALLOCATION Allocation) { HOST_CHECK(Allocation == &TheAllocation); return Keeps; }

BOOLEAN
DxgkVidMmHasRoomForPicture(PDXGKRNL_ADAPTER Adapter, SIZE_T Bytes)
{
    HOST_CHECK(Adapter == &TheAdapter && Bytes == sizeof(TheBits));
    RoomQueries++;
    return HasRoom;
}

NTSTATUS
DxgkVidMmMakeResident(PDXGKVMM_ALLOCATION Allocation, PDXGKRNL_ADAPTER Adapter)
{
    HOST_CHECK(Allocation == &TheAllocation && Adapter == &TheAdapter);
    Evictions++;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkpVidMmDestroyResourceWrapper(PDXGKRNL_ADAPTER Adapter, PDXGKVMM_RESOURCE Resource)
{
    HOST_CHECK(Adapter == &TheAdapter && Resource == &TheResource);
    Destroys++;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkVidMmDestroyAllocation(PDXGKRNL_ADAPTER Adapter, HANDLE Handle)
{
    HOST_CHECK(Adapter == &TheAdapter && Handle == (HANDLE)(ULONG_PTR)0x40000040);
    Destroys++;
    return STATUS_SUCCESS;
}
BOOLEAN DxgkIsDisplayAdapter(PDXGKRNL_ADAPTER Adapter) { return Adapter == &TheAdapter; }
BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER Adapter) { return Adapter == &TheAdapter; }
VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER Adapter) { HOST_CHECK(Adapter == &TheAdapter); }
VOID DxgkVidMmDereferenceResource(PDXGKVMM_RESOURCE Resource) { HOST_CHECK(Resource == &TheResource); }

NTSTATUS
DxgkVidMmReferenceResource(D3DKMT_HANDLE Handle, BOOLEAN IsGlobalShare, PDXGKRNL_DEVICE ExpectedDevice, PDXGKVMM_RESOURCE *OutResource)
{
    (void)ExpectedDevice;
    HOST_CHECK(Handle == 0x40000002 && !IsGlobalShare);
    *OutResource = &TheResource;
    return STATUS_SUCCESS;
}

VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION Allocation) { HOST_CHECK(Allocation == &TheAllocation); }
NTSTATUS DxgkVidMmAttachAllocationToResource(PDXGKVMM_RESOURCE Resource, PDXGKVMM_ALLOCATION Allocation)
{
    HOST_CHECK(Resource == &TheResource && Allocation == &TheAllocation);
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkVidMmCreateAllocation(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_DEVICE Device, DXGK_ALLOCATIONINFO *AllocInfo,
                          CONST VOID *CreatePrivateDriverData, UINT CreatePrivateDriverDataSize,
                          HANDLE ResourceHandle, DXGK_CREATEALLOCATIONFLAGS CreateFlags,
                          D3DDDI_VIDEO_PRESENT_SOURCE_ID PrimaryVidPnSourceId,
                          PHANDLE OutHandle, PHANDLE OutResourceHandle)
{
    (void)Device; (void)CreatePrivateDriverData; (void)CreatePrivateDriverDataSize;
    (void)ResourceHandle; (void)CreateFlags; (void)PrimaryVidPnSourceId;
    HOST_CHECK(Adapter == &TheAdapter && AllocInfo->Size <= sizeof(TheBits));
    Creates++;
    *OutHandle = (HANDLE)(ULONG_PTR)0x40000040;
    if (OutResourceHandle != NULL)
        *OutResourceHandle = NULL;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkVidMmReferenceAllocation(HANDLE Handle, PDXGKRNL_ADAPTER ExpectedAdapter, PDXGKRNL_DEVICE ExpectedDevice,
                             PDXGKVMM_ALLOCATION *OutAllocation)
{
    (void)ExpectedDevice;
    HOST_CHECK(Handle == (HANDLE)(ULONG_PTR)0x40000040 && ExpectedAdapter == &TheAdapter);
    *OutAllocation = &TheAllocation;
    return STATUS_SUCCESS;
}

PDXGKVMM_RESOURCE
DxgkVidMmCreateResourceWrapper(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_DEVICE Device, HANDLE MiniportHandle,
                               D3DKMT_HANDLE GlobalShareHandle, BOOLEAN Shareable,
                               CONST VOID *PrivateRuntimeData, UINT PrivateRuntimeDataSize,
                               CONST VOID *ResourcePrivateDriverData, UINT ResourcePrivateDriverDataSize)
{
    (void)Device; (void)MiniportHandle; (void)GlobalShareHandle; (void)PrivateRuntimeData;
    (void)PrivateRuntimeDataSize; (void)ResourcePrivateDriverData; (void)ResourcePrivateDriverDataSize;
    HOST_CHECK(Adapter == &TheAdapter);
    LastShareable = Shareable;
    return &TheResource;
}

NTSTATUS
DxgkVidMmMapAllocationCpu(PDXGKVMM_ALLOCATION Allocation, PVOID *OutVa)
{
    HOST_CHECK(Allocation == &TheAllocation);
    *OutVa = TheBits;
    return STATUS_SUCCESS;
}

static ULONG
CreateFor(BOOLEAN SoftwareDeviceBitmaps, BOOLEAN GdiHardwareAcceleration, D3DKMDT_GDISURFACETYPE ExpectedType)
{
    DXGK_REDIRECTION_SURFACE_CREATE Create;

    TheAdapter.SupportSoftwareDeviceBitmaps = SoftwareDeviceBitmaps;
    TheAdapter.GdiHardwareAcceleration = GdiHardwareAcceleration;
    LastType = D3DKMDT_GDISURFACE_INVALID;
    RtlZeroMemory(&Create, sizeof(Create));
    Create.StructSize = sizeof(Create);
    Create.Width = 8;
    Create.Height = 8;
    Create.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    HOST_CHECK(NT_SUCCESS(DxgkCreateRedirectionSurface(&TheAdapter, NULL, &Create)));
    HOST_CHECK(LastType == ExpectedType);
    HOST_CHECK(Create.CpuAddress == (ULONGLONG)(ULONG_PTR)TheBits && Create.GlobalShare == TheResource.GlobalShareHandle);
    HOST_CHECK(LastShareable);
    return Create.Flags;
}

static NTSTATUS
CreatePicture(PDXGK_REDIRECTION_SURFACE_CREATE Create)
{
    Creates = Destroys = Evictions = RoomQueries = 0;
    LastShareable = TRUE;
    TheAdapter.SupportSoftwareDeviceBitmaps = FALSE;
    TheAdapter.GdiHardwareAcceleration = FALSE;
    RtlZeroMemory(Create, sizeof(*Create));
    Create->StructSize = sizeof(*Create);
    Create->Flags = DXGK_REDIRECTION_SURFACE_PICTURE;
    Create->Width = 8;
    Create->Height = 8;
    Create->Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    return DxgkCreateRedirectionSurface(&TheAdapter, NULL, Create);
}

static void
Pictures(void)
{
    DXGK_REDIRECTION_SURFACE_CREATE Create;
    DXGKRNL_DEVICE Device = { 0 };

    UserModeDriver = FALSE;
    TheMiniport.IsBasicDisplayFallback = TRUE;
    TheAllocation.SupportedWriteSegmentSet = 1;
    HasRoom = Keeps = TRUE;
    HOST_CHECK_MSG(NT_SUCCESS(CreatePicture(&Create)), "the software adapter keeps a picture");
    HOST_CHECK(Create.CpuAddress == (ULONGLONG)(ULONG_PTR)TheBits && Create.Pitch == 8 * sizeof(ULONG) && Create.Flags == 0);
    HOST_CHECK(LastType == D3DKMDT_GDISURFACE_STAGING_CPUVISIBLE && Creates == 1 && Destroys == 0);
    HOST_CHECK_MSG(!LastShareable, "no other process can open a picture");

    HasRoom = FALSE;
    HOST_CHECK_MSG(CreatePicture(&Create) == STATUS_GRAPHICS_NO_VIDEO_MEMORY && Creates == 0, "nothing is created without spare room");
    HasRoom = TRUE;

    Keeps = FALSE;
    HOST_CHECK_MSG(CreatePicture(&Create) == STATUS_GRAPHICS_NO_VIDEO_MEMORY, "a picture that cannot stay is refused");
    HOST_CHECK(Creates == 1 && Destroys == 1);
    TheAllocation.Resident = FALSE;
    HOST_CHECK(!NT_SUCCESS(CreatePicture(&Create)) && Destroys == 1);
    HOST_CHECK_MSG(Evictions == 0, "a picture never pushes anything out");
    TheAllocation.Resident = TRUE;
    Keeps = TRUE;

    TheMiniport.IsDisplayOnlyDriver = TRUE;
    HOST_CHECK_MSG(!NT_SUCCESS(CreatePicture(&Create)) && Creates == 0, "a display-only driver makes no pictures");
    TheMiniport.IsDisplayOnlyDriver = FALSE;

    RtlZeroMemory(&Create, sizeof(Create));
    Create.StructSize = sizeof(Create);
    Create.Flags = DXGK_REDIRECTION_SURFACE_PICTURE;
    Create.Width = Create.Height = 8;
    Create.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    Device.Adapter = &TheAdapter;
    Creates = 0;
    HOST_CHECK_MSG(!NT_SUCCESS(DxgkCreateRedirectionSurface(&TheAdapter, &Device, &Create)) && Creates == 0, "a program cannot ask for a picture");
    Create.Flags = 0;
    HOST_CHECK_MSG(!NT_SUCCESS(DxgkCreateRedirectionSurface(&TheAdapter, NULL, &Create)) && Creates == 0,
                   "the software adapter still makes no window surfaces");
}

static void
DestroysPicture(void)
{
    DXGK_REDIRECTION_SURFACE_DESTROY Destroy = { sizeof(Destroy) };

    TheResource.GlobalShareHandle = 0;
    TheResource.Adapter = &TheAdapter;
    TheResource.AllocationCount = 1;
    TheAllocation.Resource = &TheResource;
    KeInitializeMutex(&TheAllocation.ResidencyLock, 0);
    Destroy.AllocationHandle = 0x40000040;
    Destroy.ResourceHandle = 0x40000002;
    Destroys = 0;
    HOST_CHECK_MSG(NT_SUCCESS(DxgkDestroyRedirectionSurface(&TheAdapter, &Destroy)) && Destroys == 1, "a picture without a share is destroyed");
    TheResource.GlobalShareHandle = 0x40000003;
    HOST_CHECK_MSG(!NT_SUCCESS(DxgkDestroyRedirectionSurface(&TheAdapter, &Destroy)) && Destroys == 1, "a shared surface still needs its share");
}

int main(void)
{
    TheAdapter.MiniportContext = &TheMiniport;
    TheMiniport.InitData.s.DxgkDdiGetStandardAllocationDriverData = FakeGetStandardAllocationDriverData;
    TheAllocation.Resident = TRUE;
    TheResource.Handle = 0x40000002;
    TheResource.GlobalShareHandle = 0x40000003;

    HOST_CHECK_MSG(CreateFor(FALSE, FALSE, D3DKMDT_GDISURFACE_STAGING_CPUVISIBLE) == 0,
                   "a staging surface on an adapter without GDI hardware acceleration takes a window Blt in system memory");
    HOST_CHECK_MSG(CreateFor(TRUE, FALSE, D3DKMDT_GDISURFACE_TEXTURE_CPUVISIBLE) == DXGK_REDIRECTION_SURFACE_VIDEO_MEMORY,
                   "a software device bitmap is a texture in video memory");
    HOST_CHECK_MSG(CreateFor(FALSE, TRUE, D3DKMDT_GDISURFACE_STAGING_CPUVISIBLE) == 0,
                   "with GDI hardware acceleration a staging surface still takes a window Blt in system memory");
    Pictures();
    DestroysPicture();
    return HOST_CHECK_DONE();
}
