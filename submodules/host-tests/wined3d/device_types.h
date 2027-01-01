/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D 8 and 9 offer the HAL device only when wined3d renders on it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcheck.h>

#define CREATED ((HRESULT)0x8007000e)

static int Wined3d, Adapter, Output;
static BOOL bRenders;
static HRESULT hrCaps;
static int cCreated, cLocked, cReached;
static DWORD VertexVersion, PixelVersion;
static BOOL bCreates;

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
void WINAPI InitializeSRWLock(PSRWLOCK p) { p->Ptr = NULL; }
void WINAPI wined3d_mutex_lock(void) { cLocked++; }
void WINAPI wined3d_mutex_unlock(void) { cLocked--; }
struct wined3d * CDECL wined3d_create(uint32_t Flags) { return (struct wined3d *)&Wined3d; }
ULONG CDECL wined3d_decref(struct wined3d *p) { return 0; }
UINT CDECL wined3d_get_adapter_count(const struct wined3d *p) { return 1; }
struct wined3d_adapter * CDECL wined3d_get_adapter(const struct wined3d *p, unsigned int i) { return (struct wined3d_adapter *)&Adapter; }
unsigned int CDECL wined3d_adapter_get_output_count(const struct wined3d_adapter *p) { return 1; }
struct wined3d_output * CDECL wined3d_adapter_get_output(const struct wined3d_adapter *p, unsigned int i) { return (struct wined3d_output *)&Output; }
struct wined3d_adapter * CDECL wined3d_output_get_adapter(const struct wined3d_output *p) { return (struct wined3d_adapter *)&Adapter; }
HRESULT CDECL wined3d_output_get_desc(const struct wined3d_output *p, struct wined3d_output_desc *pDesc) { memset(pDesc, 0, sizeof(*pDesc)); return S_OK; }

HRESULT CDECL wined3d_get_device_caps(const struct wined3d_adapter *p, enum wined3d_device_type Type, struct wined3d_caps *pCaps)
{
    HOST_CHECK(p == (struct wined3d_adapter *)&Adapter && cLocked == 1);
    cReached++;
    memset(pCaps, 0, sizeof(*pCaps));
    if (bRenders || Type != WINED3D_DEVICE_TYPE_HAL)
        pCaps->ddraw_caps.caps = WINEDDCAPS_3D;
    pCaps->VertexShaderVersion = VertexVersion;
    pCaps->PixelShaderVersion = PixelVersion;
    pCaps->MaxVertexShaderConst = 96;
    return hrCaps;
}

HRESULT CDECL wined3d_device_get_device_caps(const struct wined3d_device *p, struct wined3d_caps *pCaps)
{
    HRESULT hr = wined3d_get_device_caps((struct wined3d_adapter *)&Adapter, WINED3D_DEVICE_TYPE_HAL, pCaps);

    HOST_CHECK(p == (struct wined3d_device *)&Wined3d);
    pCaps->MaxVertexShaderConst = 256;
    return hr;
}

struct wined3d_device_context * CDECL wined3d_device_get_immediate_context(struct wined3d_device *p) { return NULL; }
ULONG CDECL wined3d_device_decref(struct wined3d_device *p) { return 0; }
HRESULT CDECL wined3d_stateblock_create(struct wined3d_device *p, const struct wined3d_stateblock *s,
                                        enum wined3d_stateblock_type t, struct wined3d_stateblock **ppBlock) { return E_FAIL; }

HRESULT CDECL wined3d_check_device_type(const struct wined3d *p, struct wined3d_output *o, enum wined3d_device_type Type,
                                        enum wined3d_format_id d, enum wined3d_format_id b, BOOL w) { cReached++; return S_OK; }
HRESULT CDECL wined3d_check_device_format(const struct wined3d *p, const struct wined3d_adapter *a, enum wined3d_device_type Type,
                                          enum wined3d_format_id f, uint32_t u, unsigned int b, enum wined3d_resource_type r,
                                          enum wined3d_format_id c) { cReached++; return S_OK; }
HRESULT CDECL wined3d_check_device_multisample_type(const struct wined3d_adapter *a, enum wined3d_device_type Type, enum wined3d_format_id f,
                                                    BOOL w, enum wined3d_multisample_type m, unsigned int *q) { cReached++; return S_OK; }
HRESULT CDECL wined3d_check_depth_stencil_match(const struct wined3d_adapter *a, enum wined3d_device_type Type, enum wined3d_format_id f,
                                                enum wined3d_format_id r, enum wined3d_format_id d) { cReached++; return S_OK; }
HRESULT CDECL wined3d_check_device_format_conversion(const struct wined3d_output *o, enum wined3d_device_type Type,
                                                     enum wined3d_format_id s, enum wined3d_format_id d) { cReached++; return S_OK; }

HRESULT CDECL wined3d_device_create(struct wined3d *p, struct wined3d_adapter *a, enum wined3d_device_type Type, HWND Window, unsigned int Flags,
                                    BYTE Alignment, const enum wined3d_feature_level *pLevels, unsigned int cLevels,
                                    struct wined3d_device_parent *pParent, struct wined3d_device **ppDevice)
{
    cCreated++;
    *ppDevice = (struct wined3d_device *)&Wined3d;
    return bCreates ? S_OK : CREATED;
}

#define EXPECT(e, Reached) do { cReached = 0; HOST_CHECK_MSG((e) == Want && !cLocked && (!!cReached == ((Reached) && Want == S_OK)), \
                                "%s, type %d, %d calls", What, Type, cReached); } while (0)

static void TestTypes(const char *What, BOOL bHal)
{
    D3DPRESENT_PARAMETERS Parameters = { .Windowed = TRUE };
    struct RUNTIME Runtime = {0};
    struct RUNTIME_DEVICE Device;
    IRUNTIME *p = &Runtime.RUNTIME_IFACE;
    RUNTIME_CAPS Caps;
    D3DDEVTYPE Type;
    HRESULT Want;

    HOST_CHECK(RUNTIME_INIT(&Runtime) && Runtime.wined3d_output_count == 1 && !cLocked);
    for (Type = D3DDEVTYPE_HAL; Type <= RUNTIME_LAST_TYPE; Type++)
    {
        Want = Type != D3DDEVTYPE_HAL || bHal ? S_OK : D3DERR_NOTAVAILABLE;
        if (hrCaps == S_OK)
            EXPECT(p->lpVtbl->GetDeviceCaps(p, 0, Type, &Caps), TRUE);
        EXPECT(p->lpVtbl->CheckDeviceType(p, 0, Type, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8, TRUE), TRUE);
        EXPECT(p->lpVtbl->CheckDeviceFormat(p, 0, Type, D3DFMT_X8R8G8B8, 0, D3DRTYPE_TEXTURE, D3DFMT_X8R8G8B8), TRUE);
        EXPECT(CHECK_MULTISAMPLE(p, Type), TRUE);
        EXPECT(p->lpVtbl->CheckDepthStencilMatch(p, 0, Type, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8, D3DFMT_D24S8), TRUE);
#ifdef RUNTIME_CONVERSION
        EXPECT(p->lpVtbl->CheckDeviceFormatConversion(p, 0, Type, D3DFMT_X8R8G8B8, D3DFMT_R5G6B5), TRUE);
        EXPECT(p->lpVtbl->CheckDeviceFormatConversion(p, 0, Type, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8), FALSE);
#endif
        if (Type == D3DDEVTYPE_SW)
            continue;
        cCreated = 0;
        memset(&Device, 0, sizeof(Device));
        Want = Want == S_OK ? CREATED : Want;
        HOST_CHECK_MSG(DEVICE_INIT(&Device, &Runtime, 0, Type, &Parameters) == Want && cCreated == (Want == CREATED) && !cLocked,
                       "%s, type %d", What, Type);
    }
    cCreated = 0;
    HOST_CHECK(p->lpVtbl->GetDeviceCaps(p, 1, D3DDEVTYPE_HAL, &Caps) == D3DERR_INVALIDCALL);
    HOST_CHECK(DEVICE_INIT(&Device, &Runtime, 1, D3DDEVTYPE_HAL, &Parameters) == D3DERR_INVALIDCALL && !cCreated && !cLocked);
    free(Runtime.wined3d_outputs);
}

static void TestVersions(void)
{
    static const struct { DWORD Vertex, Pixel, ExpectVertex, ExpectPixel; } Versions[] = { RUNTIME_VERSIONS };
    D3DPRESENT_PARAMETERS Parameters = { .Windowed = TRUE };
    struct RUNTIME Runtime = {0};
    struct RUNTIME_DEVICE Device = {0};
    IRUNTIME *p = &Runtime.RUNTIME_IFACE;
    RUNTIME_CAPS Caps;
    unsigned int i;

    HOST_CHECK(RUNTIME_INIT(&Runtime));
    for (i = 0; i < sizeof(Versions) / sizeof(Versions[0]); i++)
    {
        VertexVersion = Versions[i].Vertex;
        PixelVersion = Versions[i].Pixel;
        HOST_CHECK(p->lpVtbl->GetDeviceCaps(p, 0, D3DDEVTYPE_HAL, &Caps) == S_OK);
        HOST_CHECK_MSG(Caps.VertexShaderVersion == Versions[i].ExpectVertex && Caps.PixelShaderVersion == Versions[i].ExpectPixel,
                       "case %u: %#x %#x", i, Caps.VertexShaderVersion, Caps.PixelShaderVersion);
    }
    VertexVersion = PixelVersion = 0;
    bCreates = TRUE;
    HOST_CHECK(DEVICE_INIT(&Device, &Runtime, 0, D3DDEVTYPE_HAL, &Parameters) == E_FAIL && !cLocked);
    HOST_CHECK_MSG(Device.vs_uniform_count == 256, "%u constants", Device.vs_uniform_count);
    bCreates = FALSE;
    free(Runtime.wined3d_outputs);
}

int main(void)
{
    bRenders = TRUE; hrCaps = S_OK;
    TestTypes("a display wined3d renders on", TRUE);
    TestVersions();
    bRenders = FALSE;
    TestTypes("a display wined3d does not render on", FALSE);
    bRenders = TRUE; hrCaps = E_FAIL;
    TestTypes("a display without capabilities", FALSE);
    return HOST_CHECK_DONE();
}
