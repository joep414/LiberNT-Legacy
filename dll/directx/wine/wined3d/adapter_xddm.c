/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Adapter for the 3D hardware behind an XDDM display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define COBJMACROS
#define DIRECT3D_VERSION 0x0900
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <assert.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <objbase.h>
#include <d3d9types.h>
#include <d3d9caps.h>
#include <ddraw.h>
#include <ddrawi.h>
#include <d3dhal.h>

#include "xddm_state.h"
#include "xddm_kernel.h"
#include "xddm_mipmap.h"
#include "xddm_shadow.h"
#include "libernt/wined3d_xddm.h"

WINE_DEFAULT_DEBUG_CHANNEL(d3d);

#define XDDM_COMMAND_SIZE 0x10000
#define XDDM_VERTEX_SIZE 0x80000
#define XDDM_INDEX_COUNT 0x8000
#define XDDM_CONTEXT_LEVEL 9
#define XDDM_DECLARATIONS 256
#define XDDM_CLEAR_RECTS 16
#define XDDM_RENDER_OPERATIONS (D3DFORMAT_OP_OFFSCREEN_RENDERTARGET | D3DFORMAT_OP_SAME_FORMAT_RENDERTARGET \
        | D3DFORMAT_OP_SAME_FORMAT_UP_TO_ALPHA_RENDERTARGET)
#define XDDM_DEPTH_OPERATIONS (D3DFORMAT_OP_ZSTENCIL | D3DFORMAT_OP_ZSTENCIL_WITH_ARBITRARY_COLOR_DEPTH)

struct wined3d_adapter_xddm
{
    struct wined3d_adapter a;
    struct wined3d_adapter_ops ops;
    struct wined3d_shader_backend_ops shader_ops;
    struct xddm_device *kernel;
    unsigned int level;
};

struct xddm_storage
{
    unsigned int refcount;
    struct wined3d_device_xddm *device;
    struct xddm_resource *resource;
    DWORD batch, colour_key;
    BOOL has_colour_key, exclusive, shared;
};

struct wined3d_texture_xddm
{
    struct wined3d_texture t;
    struct list entry;
    struct xddm_storage *storage;
    unsigned int base;
    DWORD draw;
};

struct wined3d_buffer_xddm
{
    struct wined3d_buffer b;
    struct list entry;
    struct xddm_shadow *shadow;
    BOOL failed;
};

struct xddm_shader
{
    struct list entry;
    enum xddm_shader_type type;
    struct xddm_program *program;
    struct xddm_shader_info info;
    const DWORD *code;
    DWORD *translated, size;
    BOOL created, failed;
};

struct xddm_declaration
{
    struct list entry;
    const struct xddm_shader *shader;
    struct xddm_vertex_layout layout;
};

struct xddm_direct_range
{
    struct wined3d_buffer_xddm *buffer;
    DWORD start, end;
};

struct xddm_direct_draw
{
    struct xddm_vertex_layout layout;
    struct xddm_buffer_draw draw;
    struct xddm_source sources[XDDM_SOURCES];
    struct xddm_direct_range ranges[XDDM_SOURCES + 1];
    unsigned int range_count;
};

struct xddm_known_patch
{
    struct wine_rb_entry entry;
    DWORD handle;
    struct xddm_vertex_layout layout;
};

struct wined3d_device_xddm
{
    struct wined3d_device_no3d n;
    struct xddm_device *kernel;
    struct xddm_context *context;
    struct xddm_stream stream;
    struct xddm_vertex_pipe pipe;
    xddm_vertex_draw_func draw_vertices;
    BYTE *vertices;
    struct list textures, buffers, shaders[XDDM_SHADER_TYPES], declarations, queries;
    DWORD declaration_handles[XDDM_DECLARATIONS / 32];
    struct wine_rb_tree patches;
    struct xddm_storage *primary;
    struct xddm_sample_texture vertex_samples[XDDM_VERTEX_STAGES];
    DWORD batch, draw, mode;
    BOOL lost, drawing;
};

struct xddm_query
{
    struct wined3d_query q;
    struct list entry;
    DWORD id, batch;
    UINT64 samples;
    BOOL signalled, active, created, pending;
};

#define XDDM_SAMPLE_FILTERS (D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MIPFPOINT \
        | D3DPTFILTERCAPS_MIPFLINEAR | D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR)
#define XDDM_PATCH_CAPS (D3DDEVCAPS_RTPATCHES | D3DDEVCAPS_QUINTICRTPATCHES | D3DDEVCAPS_RTPATCHHANDLEZERO | D3DDEVCAPS_NPATCHES)

static const struct wined3d_adapter_ops *no3d_ops;

static struct wined3d_adapter_xddm *adapter_xddm(const struct wined3d_adapter *adapter)
{
    return CONTAINING_RECORD(adapter, struct wined3d_adapter_xddm, a);
}

static struct wined3d_device_xddm *device_xddm(struct wined3d_device *device)
{
    return CONTAINING_RECORD(wined3d_device_no3d(device), struct wined3d_device_xddm, n);
}

static struct wined3d_texture_xddm *texture_xddm(struct wined3d_texture *texture)
{
    return CONTAINING_RECORD(texture, struct wined3d_texture_xddm, t);
}

static struct wined3d_buffer_xddm *buffer_xddm(struct wined3d_buffer *buffer)
{
    return CONTAINING_RECORD(buffer, struct wined3d_buffer_xddm, b);
}

static struct xddm_query *query_xddm(struct wined3d_query *query)
{
    return CONTAINING_RECORD(query, struct xddm_query, q);
}

static int compare_patches(const void *key, const struct wine_rb_entry *entry)
{
    const DWORD handle = *(const DWORD *)key, other = WINE_RB_ENTRY_VALUE(entry, struct xddm_known_patch, entry)->handle;

    return handle < other ? -1 : handle > other;
}

static void free_patch(struct wine_rb_entry *entry, void *context)
{
    free(WINE_RB_ENTRY_VALUE(entry, struct xddm_known_patch, entry));
}

static BOOL succeeded(struct wined3d_device_xddm *device, HRESULT hr)
{
    if (hr == DDERR_SURFACELOST || hr == DDERR_WRONGMODE)
        device->lost = TRUE;
    return SUCCEEDED(hr);
}

static HRESULT submit_batch(void *owner, const struct xddm_batch *batch, DWORD *error_offset)
{
    struct wined3d_device_xddm *device = owner;
    HRESULT hr = xddm_context_submit(device->context, batch, error_offset);

    if (hr != DDERR_WASSTILLDRAWING)
        ++device->batch;
    if (!succeeded(device, hr) && hr != DDERR_WASSTILLDRAWING)
        WARN("The display driver failed a batch with %#lx at %#lx.\n", hr, *error_offset);
    return hr;
}

static void flush_stream(struct wined3d_device_xddm *device)
{
    if (device->context)
        xddm_stream_flush(&device->stream);
}

static void finish_storage(struct wined3d_device_xddm *device, const struct xddm_storage *storage)
{
    if (storage->batch == device->batch)
        flush_stream(device);
}

static void release_storage(struct wined3d_device_xddm *device, struct xddm_storage *storage)
{
    unsigned int stage;

    assert(storage->refcount);
    if (--storage->refcount)
        return;
    finish_storage(device, storage);
    if (device->context)
    {
        xddm_stream_forget_targets(&device->stream);
        for (stage = 0; stage < XDDM_STAGES + XDDM_VERTEX_STAGES; ++stage)
            xddm_stream_forget_stage_state(&device->stream, stage, 0);
    }
    xddm_resource_destroy(storage->resource);
    if (storage->exclusive)
        xddm_device_set_exclusive(device->kernel, FALSE);
    free(storage);
}

static void set_storage(struct wined3d_texture_xddm *texture, struct xddm_storage *storage, unsigned int base)
{
    assert(!texture->storage);
    ++storage->refcount;
    texture->storage = storage;
    texture->base = base;
    list_add_head(&device_xddm(texture->t.resource.device)->textures, &texture->entry);
}

static void drop_storage(struct wined3d_texture_xddm *texture)
{
    struct xddm_storage *storage = texture->storage;

    if (!storage)
        return;
    texture->storage = NULL;
    list_remove(&texture->entry);
    release_storage(device_xddm(texture->t.resource.device), storage);
}

static void discard_gpu_contents(struct wined3d_texture *texture)
{
    unsigned int count = texture->layer_count * texture->level_count, i;
    DWORD location = texture->resource.draw_binding;

    for (i = 0; i < count; ++i)
    {
        if (!(texture->sub_resources[i].locations & location))
            continue;
        if (!(texture->sub_resources[i].locations & ~location))
            wined3d_texture_validate_location(texture, i, WINED3D_LOCATION_DISCARDED);
        wined3d_texture_invalidate_location(texture, i, location);
    }
}

static void destroy_context(struct wined3d_device_xddm *device)
{
    struct xddm_declaration *declaration, *next;
    struct xddm_shader *shader;
    struct xddm_query *query;
    unsigned int type;

    if (!device->context)
        return;
    for (type = 0; type < XDDM_SHADER_TYPES; ++type)
    {
        LIST_FOR_EACH_ENTRY(shader, &device->shaders[type], struct xddm_shader, entry)
            shader->created = FALSE;
    }
    LIST_FOR_EACH_ENTRY_SAFE(declaration, next, &device->declarations, struct xddm_declaration, entry)
        free(declaration);
    list_init(&device->declarations);
    memset(device->declaration_handles, 0, sizeof(device->declaration_handles));
    LIST_FOR_EACH_ENTRY(query, &device->queries, struct xddm_query, entry)
        query->created = query->pending = FALSE;
    wine_rb_destroy(&device->patches, free_patch, NULL);
    wine_rb_init(&device->patches, compare_patches);
    xddm_context_destroy(device->context);
    device->context = NULL;
}

static void release_primary(struct wined3d_device_xddm *device)
{
    struct xddm_storage *primary = device->primary;

    device->primary = NULL;
    if (primary)
        release_storage(device, primary);
}

static void drop_shadow(struct wined3d_device_xddm *device, struct wined3d_buffer_xddm *buffer)
{
    struct xddm_shadow *shadow = buffer->shadow;

    if (!shadow)
        return;
    if (device->context && (xddm_stream_release_buffer(&device->stream, shadow->storage->id)
            || shadow->batch == device->batch))
        flush_stream(device);
    buffer->shadow = NULL;
    list_remove(&buffer->entry);
    xddm_shadow_destroy(shadow);
}

static void release_everything(struct wined3d_device_xddm *device)
{
    struct wined3d_texture_xddm *texture, *next;
    struct wined3d_buffer_xddm *buffer, *next_buffer;

    destroy_context(device);
    LIST_FOR_EACH_ENTRY_SAFE(buffer, next_buffer, &device->buffers, struct wined3d_buffer_xddm, entry)
        drop_shadow(device, buffer);
    LIST_FOR_EACH_ENTRY_SAFE(texture, next, &device->textures, struct wined3d_texture_xddm, entry)
    {
        if (texture->storage->shared)
            continue;
        discard_gpu_contents(&texture->t);
        drop_storage(texture);
    }
    release_primary(device);
}

static BOOL recover(struct wined3d_device_xddm *device)
{
    if (!device->lost && device->mode == device->kernel->mode)
        return TRUE;
    release_everything(device);
    if (FAILED(xddm_device_restore(device->kernel, NULL)))
        return FALSE;
    device->mode = device->kernel->mode;
    device->lost = FALSE;
    return TRUE;
}

static HRESULT create_storage(struct wined3d_device_xddm *device, const struct xddm_resource_desc *desc,
        struct xddm_storage **out)
{
    struct xddm_storage *storage;
    HRESULT hr;

    *out = NULL;
    if (!(storage = calloc(1, sizeof(*storage))))
        return E_OUTOFMEMORY;
    storage->device = device;
    if (!succeeded(device, hr = xddm_resource_create(device->kernel, desc, &storage->resource)))
    {
        free(storage);
        return hr;
    }
    storage->batch = device->batch - 1;
    *out = storage;
    return DD_OK;
}

static BOOL evict_texture(struct wined3d_device_xddm *device)
{
    struct wined3d_context *context = &device->n.context_no3d;
    struct wined3d_texture_xddm *texture;
    unsigned int count, i;

    LIST_FOR_EACH_ENTRY_REV(texture, &device->textures, struct wined3d_texture_xddm, entry)
    {
        if (!(texture->t.resource.usage & WINED3DUSAGE_MANAGED) || (device->drawing && texture->draw == device->draw))
            continue;
        TRACE("Evicting texture %p.\n", texture);
        count = texture->t.layer_count * texture->t.level_count;
        for (i = 0; i < count; ++i)
            wined3d_texture_load_location(&texture->t, i, context, WINED3D_LOCATION_SYSMEM);
        discard_gpu_contents(&texture->t);
        drop_storage(texture);
        return TRUE;
    }
    return FALSE;
}

static HRESULT make_storage(struct wined3d_device_xddm *device, const struct xddm_resource_desc *desc,
        struct xddm_storage **storage)
{
    HRESULT hr;

    do
    {
        hr = create_storage(device, desc, storage);
    }
    while (hr == DDERR_OUTOFVIDEOMEMORY && evict_texture(device));
    return hr;
}

static DWORD d3d_format(enum wined3d_format_id id)
{
    static const struct
    {
        enum wined3d_format_id id;
        D3DFORMAT format;
    }
    formats[] =
    {
        { WINED3DFMT_B8G8R8_UNORM, D3DFMT_R8G8B8 },
        { WINED3DFMT_B8G8R8A8_UNORM, D3DFMT_A8R8G8B8 },
        { WINED3DFMT_B8G8R8X8_UNORM, D3DFMT_X8R8G8B8 },
        { WINED3DFMT_B5G6R5_UNORM, D3DFMT_R5G6B5 },
        { WINED3DFMT_B5G5R5X1_UNORM, D3DFMT_X1R5G5B5 },
        { WINED3DFMT_B5G5R5A1_UNORM, D3DFMT_A1R5G5B5 },
        { WINED3DFMT_B4G4R4A4_UNORM, D3DFMT_A4R4G4B4 },
        { WINED3DFMT_B2G3R3_UNORM, D3DFMT_R3G3B2 },
        { WINED3DFMT_A8_UNORM, D3DFMT_A8 },
        { WINED3DFMT_B2G3R3A8_UNORM, D3DFMT_A8R3G3B2 },
        { WINED3DFMT_B4G4R4X4_UNORM, D3DFMT_X4R4G4B4 },
        { WINED3DFMT_R10G10B10A2_UNORM, D3DFMT_A2B10G10R10 },
        { WINED3DFMT_R8G8B8A8_UNORM, D3DFMT_A8B8G8R8 },
        { WINED3DFMT_R8G8B8X8_UNORM, D3DFMT_X8B8G8R8 },
        { WINED3DFMT_R16G16_UNORM, D3DFMT_G16R16 },
        { WINED3DFMT_B10G10R10A2_UNORM, D3DFMT_A2R10G10B10 },
        { WINED3DFMT_R16G16B16A16_UNORM, D3DFMT_A16B16G16R16 },
        { WINED3DFMT_L8_UNORM, D3DFMT_L8 },
        { WINED3DFMT_L8A8_UNORM, D3DFMT_A8L8 },
        { WINED3DFMT_L4A4_UNORM, D3DFMT_A4L4 },
        { WINED3DFMT_L16_UNORM, D3DFMT_L16 },
        { WINED3DFMT_R8G8_SNORM, D3DFMT_V8U8 },
        { WINED3DFMT_R5G5_SNORM_L6_UNORM, D3DFMT_L6V5U5 },
        { WINED3DFMT_R8G8_SNORM_L8X8_UNORM, D3DFMT_X8L8V8U8 },
        { WINED3DFMT_R8G8B8A8_SNORM, D3DFMT_Q8W8V8U8 },
        { WINED3DFMT_R16G16_SNORM, D3DFMT_V16U16 },
        { WINED3DFMT_R16G16B16A16_SNORM, D3DFMT_Q16W16V16U16 },
        { WINED3DFMT_R10G10B10_SNORM_A2_UNORM, D3DFMT_A2W10V10U10 },
        { WINED3DFMT_R8G8_SNORM_Cx, D3DFMT_CxV8U8 },
        { WINED3DFMT_D16_LOCKABLE, D3DFMT_D16_LOCKABLE },
        { WINED3DFMT_D16_UNORM, D3DFMT_D16 },
        { WINED3DFMT_S1_UINT_D15_UNORM, D3DFMT_D15S1 },
        { WINED3DFMT_D24_UNORM_S8_UINT, D3DFMT_D24S8 },
        { WINED3DFMT_X8D24_UNORM, D3DFMT_D24X8 },
        { WINED3DFMT_S4X4_UINT_D24_UNORM, D3DFMT_D24X4S4 },
        { WINED3DFMT_S8_UINT_D24_FLOAT, D3DFMT_D24FS8 },
        { WINED3DFMT_D32_UNORM, D3DFMT_D32 },
        { WINED3DFMT_D32_FLOAT, D3DFMT_D32F_LOCKABLE },
        { WINED3DFMT_R16_FLOAT, D3DFMT_R16F },
        { WINED3DFMT_R16G16_FLOAT, D3DFMT_G16R16F },
        { WINED3DFMT_R16G16B16A16_FLOAT, D3DFMT_A16B16G16R16F },
        { WINED3DFMT_R32_FLOAT, D3DFMT_R32F },
        { WINED3DFMT_R32G32_FLOAT, D3DFMT_G32R32F },
        { WINED3DFMT_R32G32B32A32_FLOAT, D3DFMT_A32B32G32R32F },
        { WINED3DFMT_DXT1, D3DFMT_DXT1 },
        { WINED3DFMT_DXT2, D3DFMT_DXT2 },
        { WINED3DFMT_DXT3, D3DFMT_DXT3 },
        { WINED3DFMT_DXT4, D3DFMT_DXT4 },
        { WINED3DFMT_DXT5, D3DFMT_DXT5 },
        { WINED3DFMT_UYVY, D3DFMT_UYVY },
        { WINED3DFMT_YUY2, D3DFMT_YUY2 },
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(formats); ++i)
    {
        if (formats[i].id == id)
            return formats[i].format;
    }
    return D3DFMT_UNKNOWN;
}

static const struct xddm_format *driver_format(const struct wined3d_adapter *adapter, enum wined3d_format_id id)
{
    DWORD format = d3d_format(id);

    return format == D3DFMT_UNKNOWN ? NULL : xddm_device_format(adapter_xddm(adapter)->kernel, format);
}

static BOOL card_reads_vertex_textures(const struct wined3d_adapter_xddm *adapter)
{
    return adapter->level >= 9 && D3DSHADER_VERSION_MAJOR(adapter->kernel->info.caps.VertexShaderVersion) >= 3;
}

static void describe_format(const struct wined3d_adapter *adapter, struct wined3d_format *format)
{
    const struct wined3d_adapter_xddm *adapter_x = adapter_xddm(adapter);
    const struct xddm_format *entry;
    unsigned int colour = 0, sample = 0;
    DWORD operations;

    switch (format->id)
    {
        case WINED3DFMT_R32_FLOAT:
        case WINED3DFMT_R32G32_FLOAT:
        case WINED3DFMT_R32G32B32_FLOAT:
        case WINED3DFMT_R32G32B32A32_FLOAT:
        case WINED3DFMT_B8G8R8A8_UNORM:
        case WINED3DFMT_R8G8B8A8_UNORM:
        case WINED3DFMT_R8G8B8A8_UINT:
        case WINED3DFMT_R16G16_SINT:
        case WINED3DFMT_R16G16B16A16_SINT:
        case WINED3DFMT_R16G16_SNORM:
        case WINED3DFMT_R16G16B16A16_SNORM:
        case WINED3DFMT_R16G16_UNORM:
        case WINED3DFMT_R16G16B16A16_UNORM:
        case WINED3DFMT_R16G16_FLOAT:
        case WINED3DFMT_R16G16B16A16_FLOAT:
            format->caps[WINED3D_GL_RES_TYPE_BUFFER] |= WINED3D_FORMAT_CAP_VERTEX_ATTRIBUTE;
            break;
        default:
            break;
    }

    if (xddm_sample_supported(format))
        format->attrs |= WINED3D_FORMAT_ATTR_SOFTWARE_VTF;
    if (!(entry = driver_format(adapter, format->id)))
        return;
    operations = entry->operations;
    if (operations & XDDM_RENDER_OPERATIONS)
        colour = WINED3D_FORMAT_CAP_RENDERTARGET
                | (operations & D3DFORMAT_OP_NOALPHABLEND ? 0 : WINED3D_FORMAT_CAP_POSTPIXELSHADER_BLENDING);
    if (operations & XDDM_DEPTH_OPERATIONS)
        colour |= WINED3D_FORMAT_CAP_DEPTH_STENCIL;
    sample = WINED3D_FORMAT_CAP_TEXTURE | (operations & D3DFORMAT_OP_NOFILTER ? 0 : WINED3D_FORMAT_CAP_FILTERING)
            | (xddm_mipmap_supported(format) ? WINED3D_FORMAT_CAP_GEN_MIPMAP : 0);
    if (adapter_x->level >= 9)
    {
        sample |= operations & D3DFORMAT_OP_SRGBREAD ? WINED3D_FORMAT_CAP_SRGB_READ : 0;
        colour |= operations & D3DFORMAT_OP_SRGBWRITE ? WINED3D_FORMAT_CAP_SRGB_WRITE : 0;
        if ((operations & D3DFORMAT_OP_VERTEXTEXTURE) && card_reads_vertex_textures(adapter_x))
            sample |= WINED3D_FORMAT_CAP_VTF;
    }
    format->caps[WINED3D_GL_RES_TYPE_RB] |= colour | WINED3D_FORMAT_CAP_BLIT;
    format->caps[WINED3D_GL_RES_TYPE_TEX_2D] |= colour | WINED3D_FORMAT_CAP_BLIT;
    if (operations & D3DFORMAT_OP_TEXTURE)
        format->caps[WINED3D_GL_RES_TYPE_TEX_2D] |= sample;
    if (operations & D3DFORMAT_OP_CUBETEXTURE)
        format->caps[WINED3D_GL_RES_TYPE_TEX_CUBE] |= sample | colour;
    if ((operations & D3DFORMAT_OP_VOLUMETEXTURE) && adapter_x->level >= 8)
        format->caps[WINED3D_GL_RES_TYPE_TEX_3D] |= sample;
    if (adapter_x->level >= 8)
        format->multisample_types = entry->blt_samples & ~1u;
}

static BOOL same_format_up_to_alpha(const struct wined3d_format *a, const struct wined3d_format *b)
{
    return a->byte_count == b->byte_count && a->red_size == b->red_size && a->green_size == b->green_size
            && a->blue_size == b->blue_size && a->red_offset == b->red_offset && a->green_offset == b->green_offset
            && a->blue_offset == b->blue_offset;
}

static BOOL adapter_xddm_check_format(const struct wined3d_adapter *adapter,
        const struct wined3d_format *adapter_format, const struct wined3d_format *rt_format,
        const struct wined3d_format *ds_format)
{
    const struct xddm_format *entry;

    if (rt_format)
    {
        if (!(entry = driver_format(adapter, rt_format->id)) || !(entry->operations & XDDM_RENDER_OPERATIONS))
            return FALSE;
        if (adapter_format && !(entry->operations & D3DFORMAT_OP_OFFSCREEN_RENDERTARGET)
                && !((entry->operations & D3DFORMAT_OP_SAME_FORMAT_RENDERTARGET) && rt_format == adapter_format)
                && !((entry->operations & D3DFORMAT_OP_SAME_FORMAT_UP_TO_ALPHA_RENDERTARGET)
                && same_format_up_to_alpha(rt_format, adapter_format)))
            return FALSE;
    }
    if (ds_format)
    {
        if (!(entry = driver_format(adapter, ds_format->id)) || !(entry->operations & XDDM_DEPTH_OPERATIONS))
            return FALSE;
        if (rt_format && !(entry->operations & D3DFORMAT_OP_ZSTENCIL_WITH_ARBITRARY_COLOR_DEPTH)
                && rt_format->byte_count != ds_format->byte_count)
            return FALSE;
    }
    return TRUE;
}

static void get_level9_caps(const D3DCAPS9 *driver, struct wined3d_caps *caps)
{
    unsigned int major = D3DSHADER_VERSION_MAJOR(driver->PixelShaderVersion);

    if (major >= 2)
    {
        caps->PS20Caps.caps = driver->PS20Caps.Caps;
        caps->PS20Caps.dynamic_flow_control_depth = driver->PS20Caps.DynamicFlowControlDepth;
        caps->PS20Caps.temp_count = driver->PS20Caps.NumTemps;
        caps->PS20Caps.static_flow_control_depth = driver->PS20Caps.StaticFlowControlDepth;
        caps->PS20Caps.instruction_slot_count = driver->PS20Caps.NumInstructionSlots;
        caps->MaxPShaderInstructionsExecuted = driver->MaxPShaderInstructionsExecuted;
    }
    if (major >= 3)
        caps->MaxPixelShader30InstructionSlots = driver->MaxPixelShader30InstructionSlots;
    major = D3DSHADER_VERSION_MAJOR(driver->VertexShaderVersion);
    if (major >= 2)
    {
        caps->VS20Caps.caps = driver->VS20Caps.Caps;
        caps->VS20Caps.dynamic_flow_control_depth = driver->VS20Caps.DynamicFlowControlDepth;
        caps->VS20Caps.temp_count = driver->VS20Caps.NumTemps;
        caps->VS20Caps.static_flow_control_depth = driver->VS20Caps.StaticFlowControlDepth;
        caps->MaxVShaderInstructionsExecuted = driver->MaxVShaderInstructionsExecuted;
    }
    if (major >= 3)
        caps->MaxVertexShader30InstructionSlots = driver->MaxVertexShader30InstructionSlots;
    caps->DevCaps2 |= driver->DevCaps2 & (D3DDEVCAPS2_ADAPTIVETESSRTPATCH | D3DDEVCAPS2_ADAPTIVETESSNPATCH);
    caps->DeclTypes = D3DDTCAPS_UBYTE4 | D3DDTCAPS_UBYTE4N | D3DDTCAPS_SHORT2N | D3DDTCAPS_SHORT4N | D3DDTCAPS_USHORT2N
            | D3DDTCAPS_USHORT4N | D3DDTCAPS_FLOAT16_2 | D3DDTCAPS_FLOAT16_4;
}

static void adapter_xddm_get_wined3d_caps(const struct wined3d_adapter *adapter, struct wined3d_caps *caps)
{
    const struct wined3d_adapter_xddm *adapter_x = adapter_xddm(adapter);
    const struct xddm_info *info = &adapter_x->kernel->info;
    const D3DCAPS9 *driver = &info->caps;
    DWORD volume_caps = adapter_x->level >= 8 ? 0 : D3DPTEXTURECAPS_VOLUMEMAP | D3DPTEXTURECAPS_MIPVOLUMEMAP
            | D3DPTEXTURECAPS_VOLUMEMAP_POW2;
    DWORD misc_caps = D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW | D3DPMISCCAPS_CULLCCW;
    DWORD raster_caps = D3DPRASTERCAPS_MULTISAMPLE_TOGGLE;

    if (adapter_x->level >= 8)
        misc_caps |= D3DPMISCCAPS_COLORWRITEENABLE | D3DPMISCCAPS_TSSARGTEMP | D3DPMISCCAPS_BLENDOP;
    if (adapter_x->level >= 9)
        misc_caps |= D3DPMISCCAPS_INDEPENDENTWRITEMASKS | D3DPMISCCAPS_PERSTAGECONSTANT
                | D3DPMISCCAPS_FOGANDSPECULARALPHA | D3DPMISCCAPS_SEPARATEALPHABLEND
                | D3DPMISCCAPS_MRTINDEPENDENTBITDEPTHS | D3DPMISCCAPS_MRTPOSTPIXELSHADERBLENDING
                | D3DPMISCCAPS_FOGVERTEXCLAMPED;
    else
        raster_caps |= D3DPRASTERCAPS_SCISSORTEST | D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS | D3DPRASTERCAPS_DEPTHBIAS;
    caps->Caps |= driver->Caps & D3DCAPS_READ_SCANLINE;
    if (!(driver->Caps2 & D3DCAPS2_FULLSCREENGAMMA) && info->level > 7)
        caps->Caps2 &= ~WINED3DCAPS2_FULLSCREENGAMMA;
    caps->Caps2 |= WINED3DCAPS2_CANGENMIPMAP;
    caps->DevCaps = (caps->DevCaps & ~(WINED3DDEVCAPS_HWTRANSFORMANDLIGHT | WINED3DDEVCAPS_PUREDEVICE))
            | (driver->DevCaps & (D3DDEVCAPS_HWTRANSFORMANDLIGHT | D3DDEVCAPS_TEXTURENONLOCALVIDMEM
            | (adapter_x->level >= 8 ? XDDM_PATCH_CAPS : 0)));
    if (adapter_x->level >= 8 && (driver->DevCaps & D3DDEVCAPS_NPATCHES))
        caps->MaxNpatchTessellationLevel = driver->MaxNpatchTessellationLevel;
    else
        caps->MaxNpatchTessellationLevel = 0.0f;
    caps->PrimitiveMiscCaps = (driver->PrimitiveMiscCaps & misc_caps) | D3DPMISCCAPS_CLIPTLVERTS;
    caps->RasterCaps = (driver->RasterCaps & ~raster_caps) | D3DPRASTERCAPS_FOGVERTEX;
    caps->ZCmpCaps = driver->ZCmpCaps;
    caps->SrcBlendCaps = driver->SrcBlendCaps;
    caps->DestBlendCaps = driver->DestBlendCaps;
    caps->AlphaCmpCaps = driver->AlphaCmpCaps;
    caps->ShadeCaps = driver->ShadeCaps;
    caps->TextureCaps = driver->TextureCaps & ~volume_caps;
    caps->TextureFilterCaps = driver->TextureFilterCaps;
    caps->CubeTextureFilterCaps = driver->CubeTextureFilterCaps;
    caps->TextureAddressCaps = driver->TextureAddressCaps;
    if (adapter_x->level >= 8)
    {
        caps->VolumeTextureFilterCaps = driver->VolumeTextureFilterCaps;
        caps->VolumeTextureAddressCaps = driver->VolumeTextureAddressCaps;
        caps->MaxVolumeExtent = driver->MaxVolumeExtent;
    }
    caps->MaxTextureWidth = driver->MaxTextureWidth;
    caps->MaxTextureHeight = driver->MaxTextureHeight;
    caps->MaxTextureRepeat = driver->MaxTextureRepeat;
    caps->MaxTextureAspectRatio = driver->MaxTextureAspectRatio;
    caps->MaxAnisotropy = driver->MaxAnisotropy;
    caps->MaxVertexW = driver->MaxVertexW;
    caps->GuardBandLeft = driver->GuardBandLeft;
    caps->GuardBandTop = driver->GuardBandTop;
    caps->GuardBandRight = driver->GuardBandRight;
    caps->GuardBandBottom = driver->GuardBandBottom;
    caps->ExtentsAdjust = driver->ExtentsAdjust;
    caps->StencilCaps = driver->StencilCaps & ~(adapter_x->level >= 9 ? 0 : D3DSTENCILCAPS_TWOSIDED);
    caps->FVFCaps = WINED3D_MAX_FFP_TEXTURES | (driver->FVFCaps & D3DFVFCAPS_PSIZE);
    caps->TextureOpCaps = driver->TextureOpCaps;
    caps->MaxTextureBlendStages = driver->MaxTextureBlendStages;
    caps->MaxSimultaneousTextures = driver->MaxSimultaneousTextures;
    caps->VertexProcessingCaps = D3DVTXPCAPS_TEXGEN | D3DVTXPCAPS_MATERIALSOURCE7 | D3DVTXPCAPS_DIRECTIONALLIGHTS
            | D3DVTXPCAPS_POSITIONALLIGHTS | D3DVTXPCAPS_LOCALVIEWER;
    caps->MaxActiveLights = WINED3D_MAX_ACTIVE_LIGHTS;
    caps->MaxUserClipPlanes = XDDM_CLIP_PLANES;
    caps->MaxVertexBlendMatrices = adapter->d3d_info.limits.ffp_vertex_blend_matrices;
    caps->MaxPointSize = adapter->d3d_info.limits.pointsize_max;
    if (adapter->d3d_info.limits.ps_version > 1)
        caps->PixelShaderVersion = D3DPS_VERSION(adapter->d3d_info.limits.ps_version, 0);
    else if (adapter->d3d_info.limits.ps_version)
        caps->PixelShaderVersion = D3DPS_VERSION(1, adapter->d3d_info.limits.ps_1x_minor_version);
    caps->MaxPrimitiveCount = driver->MaxPrimitiveCount;
    caps->MaxVertexIndex = driver->MaxVertexIndex;
    caps->NumSimultaneousRTs = adapter->d3d_info.limits.max_rt_count;
    caps->VertexTextureFilterCaps = XDDM_SAMPLE_FILTERS;
    if (card_reads_vertex_textures(adapter_x))
        caps->VertexTextureFilterCaps = driver->VertexTextureFilterCaps & XDDM_SAMPLE_FILTERS;
    if (adapter_x->level >= 9)
        get_level9_caps(driver, caps);
    caps->ddraw_caps.caps |= WINEDDCAPS_3D;
    caps->ddraw_caps.dds_caps |= WINEDDSCAPS_3DDEVICE | WINEDDSCAPS_BACKBUFFER | WINEDDSCAPS_COMPLEX
            | WINEDDSCAPS_FRONTBUFFER | WINEDDSCAPS_OWNDC;
}

static void insert_shader(struct wined3d_device_xddm *device, struct xddm_shader *shader)
{
    struct xddm_shader *other;
    DWORD handle = 1;

    LIST_FOR_EACH_ENTRY(other, &device->shaders[shader->type], struct xddm_shader, entry)
    {
        if (other->info.handle != handle)
            break;
        handle += 2;
    }
    shader->info.handle = handle;
    list_add_before(&other->entry, &shader->entry);
}

static void describe_shader(const struct wined3d_shader *shader, struct xddm_shader_info *info)
{
    const struct wined3d_shader_reg_maps *reg_maps = &shader->reg_maps;
    const struct wined3d_shader_lconst *constant;
    unsigned int i;

    for (i = 0; i < info->constant_count; ++i)
        info->used[i / 32] |= (reg_maps->usesrelconstF ? 1u << (i % 32) : reg_maps->constf[i / 32] & (1u << (i % 32)));
    LIST_FOR_EACH_ENTRY(constant, &shader->constantsF, struct wined3d_shader_lconst, entry)
    {
        if (constant->idx < info->constant_count)
            info->defined[constant->idx / 32] |= 1u << (constant->idx % 32);
    }
    info->integers = reg_maps->integer_constants;
    info->booleans = reg_maps->boolean_constants;
    info->defined_integers = reg_maps->local_int_consts;
    info->defined_booleans = reg_maps->local_bool_consts;
}

static void describe_pixel_shader(const struct wined3d_shader *shader, struct xddm_shader_info *info)
{
    const struct wined3d_shader_reg_maps *reg_maps = &shader->reg_maps;
    const struct wined3d_shader_signature_element *input;
    unsigned int i;

    info->constant_count = min(shader->device->adapter->d3d_info.limits.ps_uniform_count, XDDM_PIXEL_CONSTANTS);
    describe_shader(shader, info);
    info->coordinates = reg_maps->texcoord;
    if (reg_maps->shader_version.major >= 3)
    {
        info->coordinates = 0;
        for (i = 0; i < shader->input_signature.element_count; ++i)
        {
            input = &shader->input_signature.elements[i];
            if (input->semantic_idx < WINED3D_MAX_FFP_TEXTURES && !strcmp(input->semantic_name, "TEXCOORD"))
                info->coordinates |= 1u << input->semantic_idx;
        }
    }
    info->projects = reg_maps->shader_version.major == 1 && reg_maps->shader_version.minor < 4;
    for (i = 0; i < XDDM_STAGES; ++i)
    {
        if (reg_maps->resource_info[i].type)
            info->samplers |= 1u << i;
    }
}

static BOOL card_runs_shader(const struct wined3d_shader *shader)
{
    const struct wined3d_adapter_xddm *adapter = adapter_xddm(shader->device->adapter);
    const struct wined3d_shader_reg_maps *reg_maps = &shader->reg_maps;
    const D3DCAPS9 *caps = &adapter->kernel->info.caps;
    unsigned int i;

    if (adapter->level < 8 || reg_maps->shader_version.major > D3DSHADER_VERSION_MAJOR(caps->VertexShaderVersion))
        return FALSE;
    for (i = card_reads_vertex_textures(adapter) && caps->VertexTextureFilterCaps ? XDDM_VERTEX_STAGES : 0;
            i < ARRAY_SIZE(reg_maps->resource_info); ++i)
    {
        if (reg_maps->resource_info[i].type)
            return FALSE;
    }
    for (i = caps->MaxVertexShaderConst; i < XDDM_VERTEX_CONSTANTS; ++i)
    {
        if (reg_maps->constf[i / 32] & (1u << (i % 32)))
            return FALSE;
    }
    return TRUE;
}

static BOOL init_vertex_shader(const struct wined3d_shader *shader, struct xddm_shader *object)
{
    const struct wined3d_adapter_xddm *adapter = adapter_xddm(shader->device->adapter);
    const D3DCAPS9 *caps = &adapter->kernel->info.caps;
    BOOL declare = adapter->level >= 9;
    unsigned int i;

    for (i = 0; i < XDDM_VERTEX_STAGES; ++i)
        object->info.samplers |= shader->reg_maps.resource_info[i].type ? 1u << i : 0;
    if (!(object->program = xddm_program_create(shader->frontend, shader->function, shader->functionLength)))
        return FALSE;
    if (!card_runs_shader(shader))
        return TRUE;
    object->size = xddm_program_code(object->program, shader->function, shader->functionLength, declare, NULL);
    if (!(object->translated = malloc(object->size)))
        return TRUE;
    xddm_program_code(object->program, shader->function, shader->functionLength, declare, object->translated);
    object->code = object->translated;
    object->info.constant_count = min(caps->MaxVertexShaderConst, XDDM_VERTEX_CONSTANTS);
    describe_shader(shader, &object->info);
    return TRUE;
}

static void shader_xddm_precompile(void *shader_priv, struct wined3d_shader *shader)
{
    struct xddm_shader *object;

    if (!(object = calloc(1, sizeof(*object))))
        return;
    if (shader->reg_maps.shader_version.type == WINED3D_SHADER_TYPE_PIXEL)
    {
        object->type = XDDM_PIXEL_SHADER;
        object->code = shader->function;
        object->size = shader->functionLength;
        describe_pixel_shader(shader, &object->info);
    }
    else
    {
        object->type = XDDM_VERTEX_SHADER;
        if (!init_vertex_shader(shader, object))
        {
            WARN("Failed to translate shader %p.\n", shader);
            free(object);
            return;
        }
    }
    if (object->code)
        insert_shader(device_xddm(shader->device), object);
    shader->backend_data = object;
}

static void remove_declaration(struct wined3d_device_xddm *device, struct xddm_declaration *declaration)
{
    DWORD handle = declaration->layout.handle;

    if (handle)
    {
        if (declaration->shader)
            xddm_stream_delete_shader(&device->stream, XDDM_VERTEX_SHADER, handle);
        else
            xddm_stream_delete_declaration(&device->stream, handle);
        device->declaration_handles[handle / 64] &= ~(1u << (handle / 2 % 32));
    }
    list_remove(&declaration->entry);
    free(declaration);
}

static void shader_xddm_destroy(struct wined3d_shader *shader)
{
    struct wined3d_device_xddm *device = device_xddm(shader->device);
    struct xddm_shader *object = shader->backend_data;
    struct xddm_declaration *declaration, *next;

    if (!object)
        return;
    shader->backend_data = NULL;
    LIST_FOR_EACH_ENTRY_SAFE(declaration, next, &device->declarations, struct xddm_declaration, entry)
    {
        if (declaration->shader == object)
            remove_declaration(device, declaration);
    }
    if (object->code)
    {
        if (object->created)
            xddm_stream_delete_shader(&device->stream, object->type, object->info.handle);
        list_remove(&object->entry);
    }
    xddm_program_destroy(object->program);
    free(object->translated);
    free(object);
}

static void shader_xddm_get_caps(const struct wined3d_adapter *adapter, struct shader_caps *caps)
{
    const D3DCAPS9 *driver = &adapter_xddm(adapter)->kernel->info.caps;

    memset(caps, 0, sizeof(*caps));
    if (adapter_xddm(adapter)->level < 8)
        return;
    caps->vs_version = min(D3DSHADER_VERSION_MAJOR(driver->VertexShaderVersion),
            adapter_xddm(adapter)->level >= 9 ? 3 : 1);
    caps->vs_uniform_count = caps->vs_version ? min(driver->MaxVertexShaderConst, WINED3D_MAX_VS_CONSTS_F) : 0;
    caps->ps_version = adapter->d3d_info.limits.ps_version;
    caps->ps_uniform_count = adapter->d3d_info.limits.ps_uniform_count;
    caps->ps_1x_max_value = driver->PixelShader1xMaxValue;
}

static void init_shader_ops(struct wined3d_adapter_xddm *adapter)
{
    adapter->shader_ops = none_shader_backend;
    adapter->shader_ops.shader_precompile = shader_xddm_precompile;
    adapter->shader_ops.shader_destroy = shader_xddm_destroy;
    adapter->shader_ops.shader_get_caps = shader_xddm_get_caps;
    adapter->a.shader_backend = &adapter->shader_ops;
}

static void describe_texture(const struct wined3d_texture_xddm *texture, struct xddm_resource_desc *desc)
{
    const struct wined3d_resource *resource = &texture->t.resource;

    memset(desc, 0, sizeof(*desc));
    if (resource->bind_flags & WINED3D_BIND_SHADER_RESOURCE)
        desc->caps |= DDSCAPS_TEXTURE;
    if (resource->bind_flags & WINED3D_BIND_RENDER_TARGET)
        desc->caps |= DDSCAPS_3DDEVICE;
    if (resource->bind_flags & WINED3D_BIND_DEPTH_STENCIL)
        desc->caps |= DDSCAPS_ZBUFFER;
    if (!(desc->caps & (DDSCAPS_TEXTURE | DDSCAPS_ZBUFFER)))
        desc->caps |= DDSCAPS_OFFSCREENPLAIN;
    if (resource->usage & WINED3DUSAGE_LEGACY_CUBEMAP)
        desc->caps2 |= DDSCAPS2_CUBEMAP;
    if (resource->type == WINED3D_RTYPE_TEXTURE_3D)
        desc->caps2 |= DDSCAPS2_VOLUME;
    desc->width = resource->width;
    desc->height = resource->height;
    desc->depth = resource->depth;
    desc->levels = texture->t.level_count;
    desc->layers = texture->t.layer_count;
    desc->buffers = 1;
    desc->samples = wined3d_resource_get_sample_count(resource);
    desc->format = driver_format(resource->device->adapter, resource->format->id);
}

static BOOL create_chain(struct wined3d_device_xddm *device, struct wined3d_swapchain *swapchain)
{
    const struct wined3d_swapchain_desc *swapchain_desc = &swapchain->state.desc;
    const struct xddm_info *info = &device->kernel->info;
    struct xddm_resource_desc desc;
    struct xddm_storage *storage;
    unsigned int i;

    if (swapchain_desc->windowed || swapchain->composition || swapchain_desc->multisample_type || !swapchain->front_buffer
            || !swapchain->back_buffers || texture_xddm(swapchain->front_buffer)->storage
            || swapchain_desc->backbuffer_width != info->width || swapchain_desc->backbuffer_height != info->height
            || d3d_format(swapchain_desc->backbuffer_format) != info->display_format)
        return FALSE;
    for (i = 0; i < swapchain_desc->backbuffer_count; ++i)
    {
        if (!swapchain->back_buffers[i] || texture_xddm(swapchain->back_buffers[i])->storage)
            return FALSE;
    }

    memset(&desc, 0, sizeof(desc));
    desc.caps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_3DDEVICE;
    desc.width = info->width;
    desc.height = info->height;
    desc.depth = desc.levels = desc.layers = 1;
    desc.buffers = swapchain_desc->backbuffer_count + 1;
    if (!(desc.format = driver_format(device->n.d.adapter, swapchain_desc->backbuffer_format)))
        return FALSE;
    release_primary(device);
    if (!succeeded(device, xddm_device_set_exclusive(device->kernel, TRUE)))
        return FALSE;
    if (FAILED(create_storage(device, &desc, &storage)))
    {
        xddm_device_set_exclusive(device->kernel, FALSE);
        return FALSE;
    }
    storage->exclusive = TRUE;
    set_storage(texture_xddm(swapchain->front_buffer), storage, 0);
    for (i = 0; i < swapchain_desc->backbuffer_count; ++i)
        set_storage(texture_xddm(swapchain->back_buffers[i]), storage, i + 1);
    return TRUE;
}

static HRESULT prepare_storage(struct wined3d_texture_xddm *texture)
{
    struct wined3d_device_xddm *device = device_xddm(texture->t.resource.device);
    struct xddm_resource_desc desc;
    struct xddm_storage *storage;
    HRESULT hr;

    if (texture->storage)
        return DD_OK;
    if (!(texture->t.resource.access & WINED3D_RESOURCE_ACCESS_GPU))
        return DDERR_INVALIDPARAMS;
    if (texture->t.swapchain && create_chain(device, texture->t.swapchain))
        return DD_OK;
    describe_texture(texture, &desc);
    if (!desc.format)
        return DDERR_INVALIDPIXELFORMAT;
    if (SUCCEEDED(hr = make_storage(device, &desc, &storage)))
        set_storage(texture, storage, 0);
    else
        WARN("Failed to place texture %p, hr %#lx.\n", texture, hr);
    return hr;
}

static const struct xddm_surface *texture_surface(const struct wined3d_texture_xddm *texture, unsigned int idx)
{
    return &texture->storage->resource->surfaces[texture->base + idx];
}

static BOOL access_surface(struct wined3d_device_xddm *device, const struct wined3d_format *format,
        struct xddm_resource *resource, unsigned int index, const struct wined3d_box *box,
        BYTE *memory, unsigned int row_pitch, unsigned int slice_pitch, BOOL upload)
{
    struct xddm_mapping mapping;
    BYTE *surface;

    if (!succeeded(device, xddm_resource_lock(resource, index, NULL,
            upload ? DDLOCK_WRITEONLY : DDLOCK_READONLY, &mapping)))
        return FALSE;
    surface = (BYTE *)mapping.data + box->front * mapping.slice_pitch
            + box->top / format->block_height * mapping.pitch
            + box->left / format->block_width * format->block_byte_count;
    if (upload)
        wined3d_format_copy_data(format, memory, row_pitch, slice_pitch, surface, mapping.pitch, mapping.slice_pitch,
                box->right - box->left, box->bottom - box->top, box->back - box->front);
    else
        wined3d_format_copy_data(format, surface, mapping.pitch, mapping.slice_pitch, memory, row_pitch, slice_pitch,
                box->right - box->left, box->bottom - box->top, box->back - box->front);
    xddm_resource_unlock(resource, index);
    return TRUE;
}

static BOOL transfer(struct wined3d_texture_xddm *texture, unsigned int idx, const struct wined3d_box *box,
        BYTE *memory, unsigned int row_pitch, unsigned int slice_pitch, BOOL upload)
{
    struct wined3d_device_xddm *device = device_xddm(texture->t.resource.device);
    const RECT rect = {box->left, box->top, box->right, box->bottom};
    const struct wined3d_format *format = texture->t.resource.format;
    struct xddm_resource *resource = texture->storage->resource;
    unsigned int index = texture->base + idx;
    struct xddm_resource_desc desc;
    struct xddm_storage *copy;
    BOOL result;

    finish_storage(device, texture->storage);
    if (!resource->desc.samples)
        return access_surface(device, format, resource, index, box, memory, row_pitch, slice_pitch, upload);

    desc = resource->desc;
    desc.samples = 0;
    if (FAILED(create_storage(device, &desc, &copy)))
        return FALSE;
    copy->refcount = 1;
    if (upload)
        result = access_surface(device, format, copy->resource, 0, box, memory, row_pitch, slice_pitch, TRUE)
                && succeeded(device, xddm_resource_copy(resource, index, &rect, copy->resource, 0, &rect, NULL));
    else
        result = succeeded(device, xddm_resource_copy(copy->resource, 0, &rect, resource, index, &rect, NULL))
                && access_surface(device, format, copy->resource, 0, box, memory, row_pitch, slice_pitch, FALSE);
    release_storage(device, copy);
    return result;
}

static BOOL transfer_sysmem(struct wined3d_texture_xddm *texture, unsigned int idx, BOOL upload)
{
    unsigned int level = idx % texture->t.level_count, row_pitch, slice_pitch;
    struct wined3d_bo_address data;
    struct wined3d_box box;

    wined3d_texture_get_level_box(&texture->t, level, &box);
    wined3d_texture_get_pitch(&texture->t, level, &row_pitch, &slice_pitch);
    wined3d_texture_get_bo_address(&texture->t, idx, &data, WINED3D_LOCATION_SYSMEM);
    return transfer(texture, idx, &box, data.addr, row_pitch, slice_pitch, upload);
}

static BOOL transfer_screen(struct wined3d_texture *texture, BOOL to_screen)
{
    struct wined3d_swapchain *swapchain = texture->swapchain;
    unsigned int width = texture->resource.width, height = texture->resource.height, slice_pitch;
    D3DKMT_DESTROYDCFROMMEMORY destroy;
    D3DKMT_CREATEDCFROMMEMORY create;
    struct wined3d_bo_address data;
    BOOL result;

    if (!swapchain || !swapchain->dc || !texture->resource.format->ddi_format)
        return FALSE;
    memset(&create, 0, sizeof(create));
    wined3d_texture_get_bo_address(texture, 0, &data, WINED3D_LOCATION_SYSMEM);
    wined3d_texture_get_pitch(texture, 0, &create.Pitch, &slice_pitch);
    create.pMemory = data.addr;
    create.Format = texture->resource.format->ddi_format;
    create.Width = width;
    create.Height = height;
    create.hDeviceDc = CreateCompatibleDC(NULL);
    result = !D3DKMTCreateDCFromMemory(&create);
    DeleteDC(create.hDeviceDc);
    if (!result)
        return FALSE;
    result = to_screen ? BitBlt(swapchain->dc, 0, 0, width, height, create.hDc, 0, 0, SRCCOPY)
            : BitBlt(create.hDc, 0, 0, width, height, swapchain->dc, 0, 0, SRCCOPY);
    GdiFlush();
    destroy.hDc = create.hDc;
    destroy.hBitmap = create.hBitmap;
    D3DKMTDestroyDCFromMemory(&destroy);
    return result;
}

static BOOL fill_cleared(struct wined3d_texture_xddm *texture, unsigned int idx)
{
    const struct wined3d_texture_sub_resource *sub_resource = &texture->t.sub_resources[idx];
    struct wined3d_device_xddm *device = device_xddm(texture->t.resource.device);
    const struct wined3d_format *format = texture->t.resource.format;
    const struct xddm_surface *surface = texture_surface(texture, idx);
    struct wined3d_color colour;
    DWORD value[4];
    RECT rect;

    if (format->byte_count > sizeof(DWORD) || format->block_width != 1 || surface->depth != 1)
        return FALSE;
    if (format->depth_size || format->stencil_size)
    {
        colour.r = sub_resource->clear_value.depth;
        colour.g = sub_resource->clear_value.stencil;
        colour.b = colour.a = 0.0f;
    }
    else
    {
        colour = sub_resource->clear_value.colour;
    }
    wined3d_format_convert_from_float(format, &colour, value);
    rect.left = rect.top = 0;
    rect.right = surface->width;
    rect.bottom = surface->height;
    finish_storage(device, texture->storage);
    return succeeded(device, xddm_resource_fill(texture->storage->resource, texture->base + idx, &rect, value[0]))
            || (texture->storage->resource->desc.samples && !device->lost);
}

static BOOL texture_xddm_prepare_location(struct wined3d_texture *texture, unsigned int sub_resource_idx,
        struct wined3d_context *context, unsigned int location)
{
    struct wined3d_device_xddm *device = device_xddm(texture->resource.device);

    if (location == WINED3D_LOCATION_SYSMEM)
        return texture->sub_resources[sub_resource_idx].user_memory
                || wined3d_resource_prepare_sysmem(&texture->resource);
    if (location == WINED3D_LOCATION_DRAWABLE)
        return TRUE;
    if (!device->drawing && !recover(device))
        return FALSE;
    return SUCCEEDED(prepare_storage(texture_xddm(texture)));
}

static BOOL texture_xddm_load_location(struct wined3d_texture *texture, unsigned int sub_resource_idx,
        struct wined3d_context *context, uint32_t location)
{
    struct wined3d_texture_xddm *texture_x = texture_xddm(texture);
    DWORD *locations = &texture->sub_resources[sub_resource_idx].locations;

    if (location == WINED3D_LOCATION_SYSMEM)
    {
        if (!texture_xddm_prepare_location(texture, sub_resource_idx, context, location))
            return FALSE;
        if (*locations & WINED3D_LOCATION_DRAWABLE)
            return transfer_screen(texture, FALSE);
        return texture_x->storage && transfer_sysmem(texture_x, sub_resource_idx, FALSE);
    }
    if (location == WINED3D_LOCATION_DRAWABLE)
        return wined3d_texture_load_location(texture, sub_resource_idx, context, WINED3D_LOCATION_SYSMEM)
                && transfer_screen(texture, TRUE);

    if (!texture_xddm_prepare_location(texture, sub_resource_idx, context, location))
        return FALSE;
    if ((*locations & WINED3D_LOCATION_CLEARED) && fill_cleared(texture_x, sub_resource_idx))
        return TRUE;
    return wined3d_texture_load_location(texture, sub_resource_idx, context, WINED3D_LOCATION_SYSMEM)
            && transfer_sysmem(texture_x, sub_resource_idx, TRUE);
}

static void texture_xddm_unload_location(struct wined3d_texture *texture, struct wined3d_context *context,
        unsigned int location)
{
    if (location == texture->resource.draw_binding && location != WINED3D_LOCATION_SYSMEM)
        drop_storage(texture_xddm(texture));
}

static void texture_xddm_upload_data(struct wined3d_context *context,
        const struct wined3d_const_bo_address *src_bo_addr, const struct wined3d_format *src_format,
        const struct wined3d_box *src_box, unsigned int src_row_pitch, unsigned int src_slice_pitch,
        struct wined3d_texture *dst_texture, unsigned int dst_sub_resource_idx, unsigned int dst_location,
        unsigned int dst_x, unsigned int dst_y, unsigned int dst_z)
{
    unsigned int level = dst_sub_resource_idx % dst_texture->level_count, row_pitch, slice_pitch;
    const struct wined3d_format *format = dst_texture->resource.format;
    struct wined3d_bo_address dst;
    struct wined3d_box dst_box;
    BYTE *src;

    if (src_bo_addr->buffer_object || src_format->id != format->id)
    {
        FIXME("Unhandled upload from %s.\n", debug_d3dformat(src_format->id));
        return;
    }
    src = (BYTE *)src_bo_addr->addr + src_box->front * src_slice_pitch
            + src_box->top / format->block_height * src_row_pitch
            + src_box->left / format->block_width * format->block_byte_count;
    dst_box.left = dst_x;
    dst_box.top = dst_y;
    dst_box.front = dst_z;
    dst_box.right = dst_x + src_box->right - src_box->left;
    dst_box.bottom = dst_y + src_box->bottom - src_box->top;
    dst_box.back = dst_z + src_box->back - src_box->front;
    if (dst_location != WINED3D_LOCATION_SYSMEM)
    {
        if (!texture_xddm(dst_texture)->storage || !transfer(texture_xddm(dst_texture), dst_sub_resource_idx,
                &dst_box, src, src_row_pitch, src_slice_pitch, TRUE))
            WARN("Failed to upload to texture %p.\n", dst_texture);
        return;
    }
    wined3d_texture_get_pitch(dst_texture, level, &row_pitch, &slice_pitch);
    wined3d_texture_get_bo_address(dst_texture, dst_sub_resource_idx, &dst, WINED3D_LOCATION_SYSMEM);
    wined3d_format_copy_data(format, src, src_row_pitch, src_slice_pitch, dst.addr + dst_z * slice_pitch
            + dst_y / format->block_height * row_pitch + dst_x / format->block_width * format->block_byte_count,
            row_pitch, slice_pitch, dst_box.right - dst_box.left, dst_box.bottom - dst_box.top,
            dst_box.back - dst_box.front);
}

static void texture_xddm_download_data(struct wined3d_context *context,
        struct wined3d_texture *src_texture, unsigned int src_sub_resource_idx, unsigned int src_location,
        const struct wined3d_box *src_box, const struct wined3d_bo_address *dst_bo_addr,
        const struct wined3d_format *dst_format, unsigned int dst_x, unsigned int dst_y, unsigned int dst_z,
        unsigned int dst_row_pitch, unsigned int dst_slice_pitch)
{
    const struct wined3d_format *format = src_texture->resource.format;
    BYTE *dst = dst_bo_addr->addr + dst_z * dst_slice_pitch + dst_y / format->block_height * dst_row_pitch
            + dst_x / format->block_width * format->block_byte_count;

    if (dst_bo_addr->buffer_object || dst_format->id != format->id || src_location == WINED3D_LOCATION_SYSMEM
            || !texture_xddm(src_texture)->storage)
    {
        FIXME("Unhandled download from %s.\n", wined3d_debug_location(src_location));
        return;
    }
    if (!transfer(texture_xddm(src_texture), src_sub_resource_idx, src_box, dst, dst_row_pitch, dst_slice_pitch, FALSE))
        WARN("Failed to download from texture %p.\n", src_texture);
}

static const struct wined3d_texture_ops texture_xddm_ops =
{
    texture_xddm_prepare_location,
    texture_xddm_load_location,
    texture_xddm_unload_location,
    texture_xddm_upload_data,
    texture_xddm_download_data,
};

static BOOL texture_size_supported(const D3DCAPS9 *caps, const struct wined3d_resource_desc *desc,
        unsigned int level_count)
{
    BOOL power = !(desc->width & (desc->width - 1)) && !(desc->height & (desc->height - 1));
    unsigned int wide = max(desc->width, desc->height), narrow = min(desc->width, desc->height);

    if (!(desc->bind_flags & WINED3D_BIND_SHADER_RESOURCE) || !(desc->access & WINED3D_RESOURCE_ACCESS_GPU))
        return TRUE;
    if (desc->resource_type == WINED3D_RTYPE_TEXTURE_3D)
        return max(wide, desc->depth) <= caps->MaxVolumeExtent
                && (!(caps->TextureCaps & D3DPTEXTURECAPS_VOLUMEMAP_POW2)
                || (power && !(desc->depth & (desc->depth - 1))));
    if (desc->width > caps->MaxTextureWidth || desc->height > caps->MaxTextureHeight)
        return FALSE;
    if (!power && (caps->TextureCaps & D3DPTEXTURECAPS_POW2)
            && (level_count > 1 || !(caps->TextureCaps & D3DPTEXTURECAPS_NONPOW2CONDITIONAL)))
        return FALSE;
    if (wide != narrow && (caps->TextureCaps & D3DPTEXTURECAPS_SQUAREONLY))
        return FALSE;
    return !caps->MaxTextureAspectRatio || wide / narrow <= caps->MaxTextureAspectRatio;
}

static HRESULT adapter_xddm_create_texture(struct wined3d_device *device, const struct wined3d_resource_desc *desc,
        unsigned int layer_count, unsigned int level_count, uint32_t flags, void *parent,
        const struct wined3d_parent_ops *parent_ops, struct wined3d_texture **texture)
{
    const D3DCAPS9 *caps = &adapter_xddm(device->adapter)->kernel->info.caps;
    struct wined3d_texture_xddm *texture_x;
    HRESULT hr;

    if (!texture_size_supported(caps, desc, level_count))
    {
        WARN("The display driver has no %ux%u textures.\n", desc->width, desc->height);
        return WINED3DERR_INVALIDCALL;
    }
    if (!(texture_x = wined3d_texture_allocate_object_memory(sizeof(*texture_x), level_count, layer_count)))
        return E_OUTOFMEMORY;
    if (FAILED(hr = wined3d_texture_init(&texture_x->t, desc, layer_count, level_count, flags, device, parent,
            parent_ops, &texture_x[1], &texture_xddm_ops)))
    {
        free(texture_x);
        return hr;
    }
    if (desc->usage & (WINED3DUSAGE_MANAGED | WINED3DUSAGE_DYNAMIC))
        texture_x->t.resource.pin_sysmem = 1;
    *texture = &texture_x->t;
    if (!(desc->usage & WINED3DUSAGE_VIDMEM_ACCOUNTING) || (desc->usage & WINED3DUSAGE_MANAGED)
            || !(desc->access & WINED3D_RESOURCE_ACCESS_GPU) || !device->d3d_initialized)
        return WINED3D_OK;
    if (recover(device_xddm(device)) && prepare_storage(texture_x) == DDERR_OUTOFVIDEOMEMORY)
    {
        *texture = NULL;
        wined3d_texture_sub_resources_destroyed(&texture_x->t);
        wined3d_texture_cleanup(&texture_x->t);
        wined3d_cs_destroy_object(device->cs, free, texture_x);
        return WINED3DERR_OUTOFVIDEOMEMORY;
    }
    return WINED3D_OK;
}

static void destroy_texture_object(void *object)
{
    struct wined3d_texture_xddm *texture = object;

    drop_storage(texture);
    free(texture);
}

static void adapter_xddm_destroy_texture(struct wined3d_texture *texture)
{
    struct wined3d_device *device = texture->resource.device;
    unsigned int swapchain_count = device->swapchain_count;

    if (swapchain_count)
        wined3d_device_incref(device);
    wined3d_texture_sub_resources_destroyed(texture);
    texture->resource.parent_ops->wined3d_object_destroyed(texture->resource.parent);
    wined3d_texture_cleanup(texture);
    wined3d_cs_destroy_object(device->cs, destroy_texture_object, texture_xddm(texture));
    if (swapchain_count)
        wined3d_device_decref(device);
}

static HRESULT adapter_xddm_create_buffer(struct wined3d_device *device, const struct wined3d_buffer_desc *desc,
        const struct wined3d_sub_resource_data *data, void *parent, const struct wined3d_parent_ops *parent_ops,
        struct wined3d_buffer **buffer)
{
    struct wined3d_buffer_desc system_desc = *desc;
    struct wined3d_buffer_xddm *object;
    HRESULT hr;

    /* The data stays in system memory. The display driver accounts for the copies it makes of it. */
    system_desc.usage &= ~WINED3DUSAGE_VIDMEM_ACCOUNTING;
    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;
    if (FAILED(hr = wined3d_buffer_xddm_init(&object->b, device, &system_desc, data, parent, parent_ops)))
    {
        WARN("Failed to initialise a buffer, hr %#lx.\n", hr);
        free(object);
        return hr;
    }
    *buffer = &object->b;
    return WINED3D_OK;
}

static void destroy_buffer_object(void *object)
{
    struct wined3d_buffer_xddm *buffer = object;

    drop_shadow(device_xddm(buffer->b.resource.device), buffer);
    free(buffer);
}

static void adapter_xddm_destroy_buffer(struct wined3d_buffer *buffer)
{
    struct wined3d_device *device = buffer->resource.device;
    unsigned int swapchain_count = device->swapchain_count;

    if (swapchain_count)
        wined3d_device_incref(device);
    wined3d_buffer_cleanup(buffer);
    wined3d_cs_destroy_object(device->cs, destroy_buffer_object, buffer_xddm(buffer));
    if (swapchain_count)
        wined3d_device_decref(device);
}

void wined3d_buffer_xddm_changed(struct wined3d_buffer *buffer, unsigned int offset, unsigned int size, uint32_t flags)
{
    struct xddm_shadow *shadow = buffer_xddm(buffer)->shadow;

    if (shadow)
        xddm_shadow_change(shadow, offset, size, !!(flags & WINED3D_MAP_NOOVERWRITE));
}

static HRESULT adapter_xddm_create_sampler(struct wined3d_device *device, const struct wined3d_sampler_desc *desc,
        void *parent, const struct wined3d_parent_ops *parent_ops, struct wined3d_sampler **sampler)
{
    struct wined3d_sampler *object;

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;
    wined3d_sampler_xddm_init(object, device, desc, parent, parent_ops);
    *sampler = object;
    return WINED3D_OK;
}

static void adapter_xddm_destroy_sampler(struct wined3d_sampler *sampler)
{
    wined3d_cs_destroy_object(sampler->device->cs, free, sampler);
}

static void describe_level(struct wined3d_texture *texture, unsigned int idx, struct xddm_mipmap_level *level)
{
    unsigned int index = idx % texture->level_count;
    struct wined3d_bo_address data;

    wined3d_texture_get_bo_address(texture, idx, &data, WINED3D_LOCATION_SYSMEM);
    wined3d_texture_get_pitch(texture, index, &level->row_pitch, &level->slice_pitch);
    level->data = data.addr;
    level->width = wined3d_texture_get_level_width(texture, index);
    level->height = wined3d_texture_get_level_height(texture, index);
    level->depth = wined3d_texture_get_level_depth(texture, index);
}

static void adapter_xddm_generate_mipmap(struct wined3d_context *context, struct wined3d_shader_resource_view *view)
{
    struct wined3d_texture *texture = texture_from_resource(view->resource);
    const struct wined3d_format *format = texture->resource.format;
    const struct wined3d_view_desc *desc = &view->desc;
    struct xddm_mipmap_level from, to;
    unsigned int layer, level, idx;

    if (!xddm_mipmap_supported(format))
    {
        WARN("No mipmap generation for %s.\n", debug_d3dformat(format->id));
        return;
    }
    for (layer = 0; layer < desc->u.texture.layer_count; ++layer)
    {
        idx = (desc->u.texture.layer_idx + layer) * texture->level_count + desc->u.texture.level_idx;
        if (!wined3d_texture_load_location(texture, idx, context, WINED3D_LOCATION_SYSMEM))
            return;
        for (level = 1; level < desc->u.texture.level_count; ++level)
        {
            if (!wined3d_texture_prepare_location(texture, ++idx, context, WINED3D_LOCATION_SYSMEM))
                return;
            describe_level(texture, idx - 1, &from);
            describe_level(texture, idx, &to);
            xddm_mipmap_shrink(format, &from, &to);
            wined3d_texture_validate_location(texture, idx, WINED3D_LOCATION_SYSMEM);
            wined3d_texture_invalidate_location(texture, idx, ~WINED3D_LOCATION_SYSMEM);
        }
    }
}

static void begin_query(struct wined3d_device_xddm *device, struct xddm_query *query)
{
    if (!query->created)
        xddm_stream_create_query(&device->stream, query->id, query->q.type);
    query->created = TRUE;
    if (query->active)
        xddm_stream_issue_query(&device->stream, query->id, D3DISSUE_BEGIN);
}

static void restart_query(struct wined3d_device_xddm *device, struct xddm_query *query)
{
    BOOL used = query->active || query->pending;

    query->active = query->pending = FALSE;
    if (!query->created || !used)
        return;
    xddm_stream_delete_query(&device->stream, query->id);
    query->created = FALSE;
}

static BOOL issue_query(struct wined3d_query *q, uint32_t flags)
{
    struct wined3d_device_xddm *device = device_xddm(q->device);
    struct xddm_query *query = query_xddm(q);
    BOOL counts = q->type == WINED3D_QUERY_TYPE_OCCLUSION;

    if (flags & WINED3DISSUE_BEGIN)
    {
        restart_query(device, query);
        query->active = TRUE;
        query->samples = 0;
        if (device->context)
            begin_query(device, query);
    }
    if (flags & WINED3DISSUE_END)
    {
        if (!counts)
            restart_query(device, query);
        if (device->context && !device->lost && (query->active || !counts))
        {
            if (!query->created)
                begin_query(device, query);
            xddm_stream_issue_query(&device->stream, query->id, D3DISSUE_END);
            query->pending = TRUE;
            query->batch = device->batch;
        }
        query->active = FALSE;
    }
    return FALSE;
}

static BOOL poll_query(struct wined3d_query *q, uint32_t flags)
{
    struct wined3d_device_xddm *device = device_xddm(q->device);
    struct xddm_query *query = query_xddm(q);
    HRESULT hr = DD_OK;

    if (query->pending && query->batch != device->batch)
        hr = xddm_stream_poll(&device->stream);
    else if (query->pending && (flags & WINED3DGETDATA_FLUSH))
        hr = xddm_stream_flush(&device->stream);
    if (FAILED(hr))
        query->pending = FALSE;
    return query->signalled = !query->pending;
}

static const struct wined3d_query_ops query_xddm_ops =
{
    poll_query,
    issue_query,
};

static void answer_query(void *owner, DWORD id, const void *data, DWORD size)
{
    struct wined3d_device_xddm *device = owner;
    struct xddm_query *query;
    DWORD value;

    if (size < sizeof(value))
        return;
    memcpy(&value, data, sizeof(value));
    LIST_FOR_EACH_ENTRY(query, &device->queries, struct xddm_query, entry)
    {
        if (query->id != id || !query->pending)
            continue;
        if (query->q.type == WINED3D_QUERY_TYPE_OCCLUSION)
            query->samples = value;
        query->pending = query->q.type == WINED3D_QUERY_TYPE_EVENT && !value;
        return;
    }
}

static HRESULT adapter_xddm_create_query(struct wined3d_device *device, enum wined3d_query_type type, void *parent,
        const struct wined3d_parent_ops *parent_ops, struct wined3d_query **query)
{
    const struct wined3d_adapter_xddm *adapter = adapter_xddm(device->adapter);
    const struct xddm_info *info = &adapter->kernel->info;
    BOOL counts = type == WINED3D_QUERY_TYPE_OCCLUSION;
    struct xddm_query *object, *other;
    unsigned int i;
    DWORD id = 1;

    for (i = 0; i < info->query_count && info->queries[i] != type; ++i);
    if (adapter->level < 9 || i == info->query_count || (type != WINED3D_QUERY_TYPE_EVENT && !counts))
    {
        WARN("The display driver has no query type %#x.\n", type);
        return WINED3DERR_NOTAVAILABLE;
    }
    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;
    wined3d_query_init(&object->q, device, type, counts ? (const void *)&object->samples : &object->signalled,
            counts ? sizeof(object->samples) : sizeof(object->signalled), &query_xddm_ops, parent, parent_ops);
    LIST_FOR_EACH_ENTRY(other, &device_xddm(device)->queries, struct xddm_query, entry)
    {
        if (other->id != id)
            break;
        ++id;
    }
    object->id = id;
    list_add_before(&other->entry, &object->entry);
    *query = &object->q;
    return WINED3D_OK;
}

static void destroy_query_object(void *object)
{
    struct xddm_query *query = object;

    if (query->created)
        xddm_stream_delete_query(&device_xddm(query->q.device)->stream, query->id);
    list_remove(&query->entry);
    free(query);
}

static void adapter_xddm_destroy_query(struct wined3d_query *query)
{
    wined3d_cs_destroy_object(query->device->cs, destroy_query_object, query_xddm(query));
}

static BOOL begin_3d(struct wined3d_device_xddm *device, const struct xddm_surface *colour,
        const struct xddm_surface *depth)
{
    unsigned int level = adapter_xddm(device->n.d.adapter)->level;
    BOOL buffers = level >= 8;
    struct xddm_query *query;
    HRESULT hr;

    if (device->context)
        return TRUE;
    if (!device->vertices && !(device->vertices = malloc(XDDM_VERTEX_SIZE)))
        return FALSE;
    if (!succeeded(device, hr = xddm_context_create(device->kernel, level < 8 ? 3 : level < 9 ? 4 : 5, colour, depth,
            XDDM_COMMAND_SIZE, buffers ? XDDM_INDEX_COUNT : 0, &device->context)))
    {
        WARN("Failed to create a context, hr %#lx.\n", hr);
        device->context = NULL;
        return FALSE;
    }
    xddm_stream_init(&device->stream, device->context->commands, device->context->command_capacity,
            device->vertices, XDDM_VERTEX_SIZE, submit_batch, device);
    xddm_stream_limit_vertices(&device->stream, device->kernel->info.max_vertex_count);
    if (buffers)
        xddm_stream_use_buffers(&device->stream, device->context->indices, device->context->index_capacity,
                device->context->index_id);
    if (level < 9)
        return TRUE;
    xddm_stream_use_declarations(&device->stream);
    device->context->response = answer_query;
    device->context->response_owner = device;
    LIST_FOR_EACH_ENTRY(query, &device->queries, struct xddm_query, entry)
    {
        if (query->active)
            begin_query(device, query);
    }
    return TRUE;
}

static struct wined3d_texture_xddm *view_texture(const struct wined3d_rendertarget_view *view)
{
    return view ? texture_xddm(texture_from_resource(view->resource)) : NULL;
}

static BOOL load_view(struct wined3d_rendertarget_view *view, struct wined3d_context *context, BOOL load)
{
    struct wined3d_texture *texture = texture_from_resource(view->resource);
    DWORD location = texture->resource.draw_binding;

    if (!(texture->resource.access & WINED3D_RESOURCE_ACCESS_GPU) || location == WINED3D_LOCATION_DRAWABLE)
        return FALSE;
    if (load)
        return wined3d_texture_load_location(texture, view->sub_resource_idx, context, location);
    return wined3d_texture_prepare_location(texture, view->sub_resource_idx, context, location);
}

static void written_view(struct wined3d_device_xddm *device, struct wined3d_rendertarget_view *view)
{
    struct wined3d_texture *texture = texture_from_resource(view->resource);
    DWORD location = texture->resource.draw_binding;

    texture_xddm(texture)->storage->batch = device->batch;
    wined3d_texture_validate_location(texture, view->sub_resource_idx, location);
    wined3d_texture_invalidate_location(texture, view->sub_resource_idx, ~location);
}

static BOOL load_texture(struct wined3d_device_xddm *device, struct wined3d_context *context,
        struct wined3d_shader_resource_view *view, BOOL key_enabled, struct xddm_texture_state *state)
{
    struct wined3d_texture_xddm *texture = texture_xddm(texture_from_resource(view->resource));
    unsigned int count = texture->t.layer_count * texture->t.level_count, i;
    struct xddm_storage *storage;
    DWORD key;

    if (!(texture->t.resource.access & WINED3D_RESOURCE_ACCESS_GPU))
        return FALSE;
    texture->draw = device->draw;
    for (i = 0; i < count; ++i)
    {
        if (!wined3d_texture_load_location(&texture->t, i, context, texture->t.resource.draw_binding))
            return FALSE;
    }
    storage = texture->storage;
    if (storage->shared && !(storage->resource->desc.caps & DDSCAPS_TEXTURE))
    {
        WARN("Surface %p is no texture.\n", texture);
        return FALSE;
    }
    if (list_head(&device->textures) != &texture->entry)
    {
        list_remove(&texture->entry);
        list_add_head(&device->textures, &texture->entry);
    }
    state->colour_key = !!(texture->t.async.color_key_flags & WINED3D_CKEY_SRC_BLT);
    if (state->colour_key && key_enabled)
    {
        key = texture->t.async.src_blt_color_key.color_space_low_value;
        if (!storage->has_colour_key || storage->colour_key != key)
        {
            finish_storage(device, storage);
            storage->has_colour_key = succeeded(device, xddm_resource_colour_key(storage->resource, &key));
            storage->colour_key = key;
        }
        state->colour_key = storage->has_colour_key;
    }
    state->id = storage->resource->surfaces[texture->base].id;
    state->components = texture->t.resource.type == WINED3D_RTYPE_TEXTURE_3D
            || (texture->t.resource.usage & WINED3DUSAGE_LEGACY_CUBEMAP) ? 3 : 2;
    state->mipmapped = texture->t.level_count > 1;
    state->lod = texture->t.lod;
    return TRUE;
}

static BOOL load_vertex_textures(struct wined3d_device_xddm *device, struct wined3d_context *context,
        const struct wined3d_state *state, DWORD samplers, struct xddm_texture_state *textures)
{
    struct wined3d_shader_resource_view *view;
    unsigned int i;

    for (i = 0; i < XDDM_VERTEX_STAGES; ++i)
    {
        if ((samplers & (1u << i)) && (view = state->shader_resource_view[WINED3D_SHADER_TYPE_VERTEX][i])
                && !load_texture(device, context, view, FALSE, &textures[i]) && device->lost)
            return FALSE;
    }
    return TRUE;
}

static BOOL load_sample(struct wined3d_context *context, struct wined3d_texture *texture,
        struct xddm_sample_texture *sample)
{
    unsigned int count = texture->layer_count * texture->level_count, i;

    if (texture->layer_count > XDDM_SAMPLE_FACES || texture->level_count > XDDM_SAMPLE_LEVELS
            || !xddm_sample_supported(texture->resource.format))
        return FALSE;
    for (i = 0; i < count; ++i)
    {
        if (!wined3d_texture_load_location(texture, i, context, WINED3D_LOCATION_SYSMEM))
            return FALSE;
        describe_level(texture, i, &sample->levels[i / texture->level_count][i % texture->level_count]);
    }
    sample->face_count = texture->layer_count;
    sample->level_count = texture->level_count;
    return TRUE;
}

static const struct xddm_sample_texture *load_samples(struct wined3d_device_xddm *device,
        struct wined3d_context *context, const struct wined3d_state *state, DWORD samplers)
{
    const struct wined3d_shader_resource_view *view;
    const struct wined3d_sampler *sampler;
    struct xddm_sample_texture *sample;
    struct wined3d_texture *texture;
    unsigned int i;

    for (i = 0; i < XDDM_VERTEX_STAGES; ++i)
    {
        sample = &device->vertex_samples[i];
        sample->format = NULL;
        view = state->shader_resource_view[WINED3D_SHADER_TYPE_VERTEX][i];
        sampler = state->sampler[WINED3D_SHADER_TYPE_VERTEX][i];
        if (!(samplers & (1u << i)) || !view || !sampler)
            continue;
        texture = texture_from_resource(view->resource);
        if (!load_sample(context, texture, sample))
            continue;
        sample->desc = sampler->desc;
        sample->desc.mip_base_level = max(sample->desc.mip_base_level, texture->lod);
        sample->format = texture->resource.format;
    }
    return device->vertex_samples;
}

static const void *load_constants(struct wined3d_device_xddm *device, struct wined3d_context *context,
        enum wined3d_push_constants type)
{
    static const struct wined3d_vec4 zero[max(WINED3D_MAX_VS_CONSTS_F, WINED3D_MAX_PS_CONSTS_F)];
    struct wined3d_buffer *buffer = device->n.d.push_constants[type];
    const void *data = buffer ? wined3d_buffer_load_sysmem(buffer, context) : NULL;

    return data ? data : zero;
}

static BOOL prepare_shader(struct wined3d_device_xddm *device, struct xddm_shader *object)
{
    if (object->created)
        return TRUE;
    if (object->failed)
        return FALSE;
    flush_stream(device);
    if (device->lost)
        return FALSE;
    object->created = SUCCEEDED(xddm_stream_create_shader(&device->stream, object->type, object->info.handle,
            object->code, object->size));
    object->failed = !object->created && !device->lost;
    return object->created;
}

static HRESULT create_declaration(struct wined3d_device_xddm *device, const struct xddm_declaration *declaration,
        const DWORD *tokens, unsigned int token_count)
{
    const struct xddm_vertex_layout *layout = &declaration->layout;
    const struct xddm_shader *shader = declaration->shader;

    flush_stream(device);
    if (device->lost)
        return DDERR_SURFACELOST;
    if (shader)
        return xddm_stream_create_declared_shader(&device->stream, layout->handle, tokens,
                token_count * sizeof(*tokens), shader->code, shader->size);
    return xddm_stream_create_declaration(&device->stream, layout->handle, layout->elements, layout->count);
}

static DWORD allocate_declaration(struct wined3d_device_xddm *device)
{
    unsigned int index = 0, free_handles;

    while (index < ARRAY_SIZE(device->declaration_handles) && !~device->declaration_handles[index])
        ++index;
    while (index == ARRAY_SIZE(device->declaration_handles))
    {
        remove_declaration(device, LIST_ENTRY(list_tail(&device->declarations), struct xddm_declaration, entry));
        for (index = 0; index < ARRAY_SIZE(device->declaration_handles) && !~device->declaration_handles[index];)
            ++index;
    }
    free_handles = ~device->declaration_handles[index];
    return 2 * (32 * index + wined3d_bit_scan(&free_handles)) + 1;
}

static BOOL prepare_declaration(struct wined3d_device_xddm *device, struct xddm_shader *object,
        struct xddm_vertex_layout *layout, BOOL direct)
{
    const struct xddm_shader *shader = adapter_xddm(device->n.d.adapter)->level < 9 ? object : NULL;
    struct xddm_declaration *declaration;
    DWORD tokens[XDDM_LAYOUT_TOKENS];
    unsigned int count = 0;

    LIST_FOR_EACH_ENTRY(declaration, &device->declarations, struct xddm_declaration, entry)
    {
        if (declaration->shader == shader && declaration->layout.count == layout->count
                && !memcmp(declaration->layout.elements, layout->elements, layout->count * sizeof(*layout->elements)))
        {
            list_remove(&declaration->entry);
            list_add_head(&device->declarations, &declaration->entry);
            layout->handle = declaration->layout.handle;
            return !!layout->handle;
        }
    }
    if ((shader && !(count = xddm_vertex_layout_tokens(layout, tokens, ARRAY_SIZE(tokens))))
            || !(declaration = malloc(sizeof(*declaration))))
        return FALSE;
    layout->handle = allocate_declaration(device);
    declaration->shader = shader;
    declaration->layout = *layout;
    if (FAILED(create_declaration(device, declaration, tokens, count)))
    {
        layout->handle = declaration->layout.handle = 0;
        if (!direct || device->lost)
        {
            if (object)
                object->failed = !device->lost;
            free(declaration);
            return FALSE;
        }
    }
    else
    {
        device->declaration_handles[layout->handle / 64] |= 1u << (layout->handle / 2 % 32);
    }
    list_add_head(&device->declarations, &declaration->entry);
    return !!layout->handle;
}

static struct xddm_shadow *prepare_shadow(struct wined3d_device_xddm *device, struct wined3d_buffer_xddm *buffer,
        BOOL indices)
{
    const DWORD usage = buffer->b.resource.usage;
    DWORD hints = 0;

    if (buffer->shadow)
        return !buffer->shadow->scan_count == !indices ? buffer->shadow : NULL;
    if (buffer->failed)
        return NULL;
    if (usage & WINED3DUSAGE_POINTS)
        hints |= DDSCAPS2_POINTS;
    if (usage & WINED3DUSAGE_RTPATCHES)
        hints |= DDSCAPS2_RTPATCHES;
    if (usage & WINED3DUSAGE_NPATCHES)
        hints |= DDSCAPS2_NPATCHES;
    if (!succeeded(device, xddm_shadow_create(device->kernel, indices, hints, buffer->b.resource.size, &buffer->shadow)))
    {
        buffer->failed = !device->lost;
        return NULL;
    }
    list_add_head(&device->buffers, &buffer->entry);
    return buffer->shadow;
}

static BOOL is_dynamic(const struct wined3d_buffer_xddm *buffer)
{
    return !!(buffer->b.resource.usage & WINED3DUSAGE_DYNAMIC);
}

static BOOL is_readable(const struct wined3d_buffer_xddm *buffer, UINT64 end)
{
    return !buffer->b.resource.map_count && end <= buffer->b.resource.size;
}

static void add_direct_range(struct xddm_direct_draw *direct, struct wined3d_buffer_xddm *buffer, DWORD start, DWORD end)
{
    struct xddm_direct_range *range = &direct->ranges[direct->range_count++];

    range->buffer = buffer;
    range->start = start;
    range->end = end;
}

static BOOL prepare_direct_indices(struct wined3d_device_xddm *device, const struct wined3d_state *state,
        unsigned int start_index, struct xddm_direct_draw *direct, DWORD *low, DWORD *high)
{
    struct wined3d_buffer_xddm *buffer = buffer_xddm(state->index_buffer);
    const DWORD size = state->index_format == WINED3DFMT_R16_UINT ? 2 : 4;
    const DWORD count = xddm_primitive_vertices(direct->draw.primitive, direct->draw.count);
    const UINT64 start = (UINT64)state->index_offset + (UINT64)start_index * size, end = start + (UINT64)count * size;
    const DWORD limit = device->kernel->info.caps.MaxVertexIndex;
    const BOOL list = direct->draw.primitive == XDDM_LINE_LIST || direct->draw.primitive == XDDM_TRIANGLE_LIST;
    const BOOL copy_only = adapter_xddm(device->n.d.adapter)->level < 8;
    const BOOL fits = count <= xddm_stream_index_limit(&device->stream) || (copy_only && list);
    const BYTE *data = buffer->b.resource.heap_memory;
    struct xddm_shadow *shadow = NULL;

    if (direct->draw.primitive == XDDM_POINT_LIST || start % size || !is_readable(buffer, end)
            || (size > sizeof(WORD) && limit <= 0xffff) || (copy_only && !fits))
        return FALSE;
    direct->draw.index_size = size;
    if (size == sizeof(WORD) && fits && (copy_only || is_dynamic(buffer)
            || !(shadow = prepare_shadow(device, buffer, TRUE)) || !xddm_shadow_settled(shadow, FALSE)))
    {
        direct->draw.indices = (const WORD *)(data + start);
        xddm_scan_indices(direct->draw.indices, size, count, low, high);
        return *high <= limit;
    }
    if (!shadow && !(shadow = prepare_shadow(device, buffer, TRUE)))
        return FALSE;
    direct->draw.index_buffer = shadow->storage->id;
    direct->draw.start = start / size;
    xddm_shadow_scan(shadow, data, size, direct->draw.start, count, low, high);
    add_direct_range(direct, buffer, start, end);
    return *high <= limit;
}

static BOOL prepare_direct_vertices(struct wined3d_device_xddm *device, const struct wined3d_state *state,
        const struct wined3d_stream_info *stream_info, const struct wined3d_direct_draw_parameters *parameters,
        BOOL indexed, BOOL can_instance, DWORD low, DWORD high, struct xddm_direct_draw *direct)
{
    const struct xddm_vertex_layout *layout = &direct->layout;
    const D3DCAPS9 *caps = &device->kernel->info.caps;
    const unsigned int level = adapter_xddm(device->n.d.adapter)->level;
    const BOOL offsets = level < 8 || (level >= 9 && (caps->DevCaps2 & D3DDEVCAPS2_STREAMOFFSET));
    const DWORD instances = max(parameters->instance_count, 1);
    const INT64 base = indexed ? parameters->base_vertex_idx : (INT64)parameters->start_idx;
    const struct wined3d_stream_info_element *element;
    const struct wined3d_stream_state *stream;
    DWORD extents[XDDM_SOURCES] = {0}, used = 0, divided = 0, size = 0;
    unsigned int map, i;
    struct wined3d_buffer_xddm *buffer;
    struct xddm_source *source;
    struct xddm_shadow *shadow;
    INT64 skipped = -1, first;
    UINT64 start, end;

    for (i = 0; i < layout->count; ++i)
    {
        element = &stream_info->elements[layout->inputs[i]];
        if (layout->elements[i].Stream >= (level < 8 ? 1 : min(caps->MaxStreams, XDDM_SOURCES)))
            return FALSE;
        size += layout->sizes[i];
        used |= 1u << layout->elements[i].Stream;
        if (element->instanced)
            divided |= 1u << layout->elements[i].Stream;
        extents[layout->elements[i].Stream] = max(extents[layout->elements[i].Stream],
                (DWORD)layout->elements[i].Offset + layout->sizes[i]);
    }
    if ((divided || instances > 1) && (!can_instance || !indexed || parameters->start_instance || !(used & ~divided & 1)))
        return FALSE;
    if (base + low < 0 || (level < 8 && (high >= device->stream.vertex_limit || state->streams[0].stride != size)))
        return FALSE;

    for (map = used; map;)
    {
        i = wined3d_bit_scan(&map);
        stream = &state->streams[i];
        buffer = buffer_xddm(stream->buffer);
        source = &direct->sources[i];
        if (!stream->stride || stream->stride % sizeof(DWORD) || (level >= 8 && stream->stride > caps->MaxStreamStride)
                || stream->offset % sizeof(DWORD))
            return FALSE;
        first = divided & (1u << i) ? 0 : base + low;
        start = stream->offset + first * stream->stride;
        end = start + (UINT64)(divided & (1u << i) ? instances - 1 : high - low) * stream->stride + extents[i];
        if (!is_readable(buffer, end))
            return FALSE;
        source->stride = stream->stride;
        source->offset = stream->offset;
        if (!offsets)
        {
            source->offset = 0;
            if (divided & (1u << i) ? stream->offset : stream->offset % stream->stride
                    || (skipped >= 0 && skipped != stream->offset / stream->stride))
                return FALSE;
            if (!(divided & (1u << i)))
                skipped = stream->offset / stream->stride;
        }
        if (divided & (1u << i))
            source->divider = D3DSTREAMSOURCE_INSTANCEDATA | 1;
        else if (divided || instances > 1)
            source->divider = D3DSTREAMSOURCE_INDEXEDDATA | instances;
        if (!(shadow = prepare_shadow(device, buffer, FALSE)))
            return FALSE;
        source->buffer = shadow->storage->id;
        add_direct_range(direct, buffer, start, end);
        direct->draw.source_count = i + 1;
    }

    first = base + max(skipped, 0);
    if (!indexed)
        direct->draw.start = first;
    else if (level < 9 && first < 0)
        return FALSE;
    direct->draw.base_vertex = indexed ? first : 0;
    direct->draw.min_index = low;
    direct->draw.vertex_count = high - low + 1;
    return TRUE;
}

static BOOL load_direct_ranges(struct wined3d_device_xddm *device, const struct xddm_direct_draw *direct)
{
    const struct xddm_direct_range *range;
    struct xddm_shadow *shadow;
    BOOL settled;
    unsigned int i;

    for (i = 0; i < direct->range_count; ++i)
    {
        range = &direct->ranges[i];
        shadow = range->buffer->shadow;
        settled = xddm_shadow_settled(shadow, is_dynamic(range->buffer));
        if (!xddm_shadow_dirty(shadow, range->start, range->end))
            continue;
        if (xddm_shadow_replaces(shadow) && shadow->batch == device->batch)
            flush_stream(device);
        if (device->lost || !succeeded(device, xddm_shadow_load(shadow, range->buffer->b.resource.heap_memory,
                settled ? 0 : range->start, settled ? shadow->size : range->end)))
            return FALSE;
    }
    return TRUE;
}

static DWORD vertex_types(const struct wined3d_device_xddm *device)
{
    const D3DCAPS9 *caps = &device->kernel->info.caps;

    if (adapter_xddm(device->n.d.adapter)->level >= 9)
        return caps->DeclTypes;
    return caps->VertexProcessingCaps & D3DVTXPCAPS_NO_VSDT_UBYTE4 ? 0 : D3DDTCAPS_UBYTE4;
}

static BOOL finish_direct_draw(struct wined3d_device_xddm *device, struct xddm_shader *object,
        struct xddm_direct_draw *direct)
{
    if ((!direct->layout.handle && !prepare_declaration(device, object, &direct->layout, TRUE))
            || !load_direct_ranges(device, direct))
        return FALSE;
    direct->draw.format = direct->layout.handle;
    return TRUE;
}

static struct xddm_known_patch *find_patch(struct wined3d_device_xddm *device, DWORD handle)
{
    struct wine_rb_entry *entry = wine_rb_get(&device->patches, &handle);

    return entry ? WINE_RB_ENTRY_VALUE(entry, struct xddm_known_patch, entry) : NULL;
}

static BOOL prepare_patch(struct wined3d_device_xddm *device, const struct wined3d_state *state,
        const struct wined3d_stream_info *stream_info, const struct wined3d_patch *patch,
        const struct wined3d_shader *shader, BOOL point_size, struct xddm_direct_draw *direct)
{
    const unsigned int level = adapter_xddm(device->n.d.adapter)->level;
    struct xddm_shader *object = shader ? shader->backend_data : NULL;
    const struct xddm_known_patch *known = find_patch(device, patch->handle);
    struct wined3d_direct_draw_parameters parameters = {0};
    unsigned int first, count, i;
    BOOL usable;

    memset(direct, 0, sizeof(*direct));
    usable = xddm_vertex_layout_direct(&direct->layout, object ? object->program : NULL, stream_info,
            state->streams, vertex_types(device), point_size);
    if (!usable && known && !patch->has_info)
    {
        direct->layout = known->layout;
        usable = TRUE;
    }
    if (!usable || (!known && !patch->has_info) || (!direct->layout.handle && !object && level < 9))
        return FALSE;
    direct->draw.sources = direct->sources;
    if (patch->has_info)
    {
        if (!wined3d_patch_vertex_range(patch, &first, &count))
            return FALSE;
        for (i = 0; i < XDDM_SOURCES; ++i)
            direct->sources[i].divider = 1;
        parameters.start_idx = first;
        if (!prepare_direct_vertices(device, state, stream_info, &parameters, FALSE, FALSE, 0, count - 1, direct))
            return FALSE;
        direct->draw.start -= first;
    }
    return finish_direct_draw(device, object, direct);
}

static BOOL remember_patch(struct wined3d_device_xddm *device, DWORD handle, const struct xddm_vertex_layout *layout)
{
    struct xddm_known_patch *known = find_patch(device, handle);

    if (!known)
    {
        if (!(known = malloc(sizeof(*known))))
            return FALSE;
        known->handle = handle;
        wine_rb_put(&device->patches, &known->handle, &known->entry);
    }
    known->layout = *layout;
    if (layout->handle & 1)
        known->layout.handle = 0;
    return TRUE;
}

static void send_patch_command(struct wined3d_device_xddm *device, const struct wined3d_patch *patch,
        const struct xddm_direct_draw *direct)
{
    struct wined3d_patch shifted = *patch;
    struct xddm_patch command = {patch->type == WINED3D_PATCH_TRI, patch->handle};

    if (patch->has_segments)
        command.segments = shifted.segments;
    if (patch->has_info)
    {
        if (command.triangle)
            shifted.info.tri.start_vertex_offset += direct->draw.start;
        else
            shifted.info.rect.start_vertex_offset_width += direct->draw.start;
        command.info = (const DWORD *)&shifted.info;
        if (patch->handle && !remember_patch(device, patch->handle, &direct->layout))
            command.handle = 0;
    }
    xddm_stream_draw_patch(&device->stream, &command, &direct->draw);
}

static BOOL prepare_direct_draw(struct wined3d_device_xddm *device, const struct wined3d_state *state,
        const struct wined3d_stream_info *stream_info, const struct wined3d_direct_draw_parameters *parameters,
        BOOL indexed, const struct wined3d_shader *shader, BOOL point_size, struct xddm_direct_draw *direct)
{
    const unsigned int level = adapter_xddm(device->n.d.adapter)->level;
    const D3DCAPS9 *caps = &device->kernel->info.caps;
    struct xddm_shader *object = shader ? shader->backend_data : NULL;
    BOOL can_instance = level >= 9 && shader && shader->reg_maps.shader_version.major >= 3;
    const struct xddm_direct_range *range;
    DWORD low = 0, high, i;

    memset(direct, 0, sizeof(*direct));
    if (!xddm_vertex_layout_direct(&direct->layout, object ? object->program : NULL, stream_info,
            state->streams, vertex_types(device), point_size) || (!direct->layout.handle && !object && level < 9))
        return FALSE;
    direct->draw.primitive = (enum xddm_primitive)state->primitive_type;
    direct->draw.count = xddm_primitive_count(direct->draw.primitive, parameters->index_count);
    direct->draw.sources = direct->sources;
    if (!direct->draw.count || direct->draw.count > caps->MaxPrimitiveCount)
        return FALSE;
    high = xddm_primitive_vertices(direct->draw.primitive, direct->draw.count) - 1;
    for (i = 0; i < XDDM_SOURCES; ++i)
        direct->sources[i].divider = 1;
    if ((indexed && !prepare_direct_indices(device, state, parameters->start_idx, direct, &low, &high))
            || !prepare_direct_vertices(device, state, stream_info, parameters, indexed, can_instance, low, high, direct))
        return FALSE;
    for (i = 0; i < direct->range_count; ++i)
    {
        range = &direct->ranges[i];
        if (!xddm_shadow_worthwhile(range->buffer->shadow, is_dynamic(range->buffer), range->start, range->end,
                parameters->index_count))
            return FALSE;
    }
    return finish_direct_draw(device, object, direct);
}

static BOOL card_may_run(const struct wined3d_state *state, const struct xddm_shader *object)
{
    return object->code && !object->failed && !state->render_states[WINED3D_RS_SOFTWAREVERTEXPROCESSING];
}

static BOOL use_card_shader(struct wined3d_device_xddm *device, const struct wined3d_state *state,
        const struct wined3d_stream_info *stream_info, const struct wined3d_direct_draw_parameters *parameters,
        BOOL indexed, const struct wined3d_patch *patch, const struct wined3d_shader *shader, struct xddm_direct_draw *direct, BOOL *use_buffers)
{
    struct xddm_shader *object = shader->backend_data;
    BOOL declared = adapter_xddm(device->n.d.adapter)->level < 9;

    if (!card_may_run(state, object))
        return FALSE;
    if (patch)
        *use_buffers = prepare_patch(device, state, stream_info, patch, shader, FALSE, direct);
    else
        *use_buffers = prepare_direct_draw(device, state, stream_info, parameters, indexed, shader, FALSE, direct);
    if (device->lost || (patch && !*use_buffers) || (!*use_buffers && !xddm_vertex_layout_init(&direct->layout, object->program, stream_info,
            vertex_types(device))) || (!declared && !prepare_shader(device, object))
            || (!*use_buffers && !prepare_declaration(device, object, &direct->layout, FALSE)))
        return *use_buffers = FALSE;
    if (declared)
        object->info.handle = direct->layout.handle;
    return TRUE;
}

static BOOL draw(struct wined3d_device_xddm *device, struct wined3d_context *context,
        const struct wined3d_state *state, const struct wined3d_direct_draw_parameters *parameters, BOOL indexed,
        const struct wined3d_patch *patch)
{
    const struct wined3d_ffp_vs_constants *vs_constants;
    const struct wined3d_ffp_ps_constants *ps_constants;
    struct wined3d_device *d = &device->n.d;
    const D3DCAPS9 *caps = &device->kernel->info.caps;
    struct wined3d_rendertarget_view *colour = state->fb.render_targets[0], *depth = state->fb.depth_stencil;
    const unsigned int target_count = d->adapter->d3d_info.limits.max_rt_count;
    struct wined3d_shader_resource_view *view;
    const struct xddm_surface *colour_surface, *depth_surface = NULL;
    const struct wined3d_shader *vertex_shader = use_vs(state) ? state->shader[WINED3D_SHADER_TYPE_VERTEX] : NULL;
    const struct wined3d_shader *pixel_shader = use_ps(state) ? state->shader[WINED3D_SHADER_TYPE_PIXEL] : NULL;
    struct xddm_shader *vertex_object, *pixel_object;
    struct xddm_direct_draw direct;
    struct xddm_draw_state draw_state;
    BOOL use_buffers = FALSE;
    unsigned int stages, index_size = 0, i;
    DWORD samplers = 0;
    const BYTE *indices = NULL;
    HRESULT hr;

    memset(&draw_state, 0, sizeof(draw_state));
    vertex_object = vertex_shader ? vertex_shader->backend_data : NULL;
    pixel_object = pixel_shader ? pixel_shader->backend_data : NULL;
    if ((vertex_shader && !vertex_object) || (pixel_shader && !pixel_object))
    {
        WARN("Unsupported shader.\n");
        return FALSE;
    }
    if (!load_view(colour, context, TRUE)
            || (depth && !load_view(depth, context, wined3d_state_uses_depth_buffer(state))))
        return FALSE;
    for (i = 1; i < target_count; ++i)
    {
        if (!state->fb.render_targets[i])
            continue;
        if (!load_view(state->fb.render_targets[i], context, TRUE))
            return FALSE;
        view_texture(state->fb.render_targets[i])->draw = device->draw;
    }
    view_texture(colour)->draw = device->draw;
    if (depth)
        view_texture(depth)->draw = device->draw;

    if (pixel_object)
    {
        draw_state.pixel = &pixel_object->info;
        samplers = draw_state.pixel->samplers;
    }
    else
    {
        stages = min(caps->MaxTextureBlendStages, WINED3D_MAX_FFP_TEXTURES);
        for (i = 0; i < stages && state->texture_states[i][WINED3D_TSS_COLOR_OP] != WINED3D_TOP_DISABLE; ++i)
            samplers |= 1u << i;
    }
    for (i = 0; i < XDDM_STAGES; ++i)
    {
        if ((samplers & (1u << i)) && (view = state->shader_resource_view[WINED3D_SHADER_TYPE_PIXEL][i]) && !load_texture(device, context, view,
                state->render_states[WINED3D_RS_COLORKEYENABLE], &draw_state.textures[i]) && device->lost)
            return FALSE;
    }

    if (vertex_object && card_may_run(state, vertex_object) && !load_vertex_textures(device, context, state,
            vertex_object->info.samplers, draw_state.vertex_textures))
        return FALSE;

    context_update_stream_info(context, state);
    vs_constants = wined3d_buffer_load_sysmem(d->push_constants[WINED3D_PUSH_CONSTANTS_VS_FFP], context);
    ps_constants = wined3d_buffer_load_sysmem(d->push_constants[WINED3D_PUSH_CONSTANTS_PS_FFP], context);
    if (indexed)
    {
        if (!(indices = wined3d_buffer_load_sysmem(state->index_buffer, context)))
            return FALSE;
        indices += state->index_offset;
        index_size = state->index_format == WINED3DFMT_R16_UINT ? 2 : 4;
    }

    colour_surface = texture_surface(view_texture(colour), colour->sub_resource_idx);
    if (depth)
        depth_surface = texture_surface(view_texture(depth), depth->sub_resource_idx);
    if (!begin_3d(device, colour_surface, depth_surface)
            || (pixel_object && !prepare_shader(device, pixel_object)))
        return FALSE;

    if (vertex_object)
    {
        if (use_card_shader(device, state, &context->stream_info, parameters, indexed, patch,
                vertex_shader, &direct, &use_buffers))
        {
            draw_state.vertex = &vertex_object->info;
            draw_state.layout = &direct.layout;
        }
        else
        {
            draw_state.program = vertex_object->program;
            if (vertex_object->info.samplers && !device->lost)
                draw_state.vertex_samples = load_samples(device, context, state, vertex_object->info.samplers);
        }
        if (device->lost)
            return FALSE;
        draw_state.float_constants = load_constants(device, context, WINED3D_PUSH_CONSTANTS_VS_F);
        draw_state.integer_constants = load_constants(device, context, WINED3D_PUSH_CONSTANTS_VS_I);
        draw_state.boolean_constants = load_constants(device, context, WINED3D_PUSH_CONSTANTS_VS_B);
    }
    if (pixel_object)
    {
        draw_state.pixel_constants = load_constants(device, context, WINED3D_PUSH_CONSTANTS_PS_F);
        draw_state.pixel_integers = load_constants(device, context, WINED3D_PUSH_CONSTANTS_PS_I);
        draw_state.pixel_booleans = load_constants(device, context, WINED3D_PUSH_CONSTANTS_PS_B);
    }
    draw_state.state = state;
    draw_state.d3d_info = &d->adapter->d3d_info;
    draw_state.stream_info = &context->stream_info;
    draw_state.vs_constants = vs_constants;
    draw_state.ps_constants = ps_constants;
    draw_state.caps = caps;
    draw_state.level = adapter_xddm(d->adapter)->level;
    draw_state.legacy_lighting = !!(d->wined3d->flags & WINED3D_LEGACY_FFP_LIGHTING);
    draw_state.colour = colour_surface->id;
    draw_state.depth = depth_surface ? depth_surface->id : 0;
    for (i = 1; i < target_count; ++i)
    {
        if (state->fb.render_targets[i])
            draw_state.extra_targets[i - 1] = texture_surface(view_texture(state->fb.render_targets[i]),
                    state->fb.render_targets[i]->sub_resource_idx)->id;
    }
    draw_state.width = colour->width;
    draw_state.height = colour->height;
    xddm_state_apply(&draw_state, &device->stream);
    if (!vertex_object && draw_state.setup.hardware)
    {
        if (patch)
            use_buffers = prepare_patch(device, state, &context->stream_info, patch, NULL, draw_state.setup.point_size, &direct);
        else
            use_buffers = prepare_direct_draw(device, state, &context->stream_info, parameters, indexed, NULL,
                    draw_state.setup.point_size, &direct);
        if (device->lost)
            return FALSE;
    }
    if (use_buffers)
    {
        if (patch)
            send_patch_command(device, patch, &direct);
        else if (draw_state.level < 8)
            xddm_stream_draw_vertices(&device->stream, direct.ranges[0].buffer->shadow->storage, &direct.draw);
        else
            xddm_stream_draw_buffers(&device->stream, &direct.draw);
        for (i = 0; i < direct.range_count; ++i)
            direct.ranges[i].buffer->shadow->batch = device->batch;
    }
    if (!device->draw_vertices)
        device->draw_vertices = xddm_vertex_select();
    for (i = 0; !use_buffers && !patch && i < max(parameters->instance_count, 1) && !device->lost; ++i)
    {
        draw_state.setup.instance = parameters->start_instance + i;
        if (FAILED(hr = device->draw_vertices(&device->pipe, &draw_state.setup, &device->stream,
                (enum xddm_primitive)state->primitive_type, parameters->start_idx, parameters->index_count,
                indices, index_size, parameters->base_vertex_idx)))
            WARN("Failed to draw, hr %#lx.\n", hr);
    }

    for (i = 0; i < XDDM_STAGES; ++i)
    {
        if (draw_state.textures[i].id)
        {
            view = state->shader_resource_view[WINED3D_SHADER_TYPE_PIXEL][i];
            texture_xddm(texture_from_resource(view->resource))->storage->batch = device->batch;
        }
    }
    for (i = 0; i < XDDM_VERTEX_STAGES; ++i)
    {
        if (draw_state.vertex_textures[i].id)
        {
            view = state->shader_resource_view[WINED3D_SHADER_TYPE_VERTEX][i];
            texture_xddm(texture_from_resource(view->resource))->storage->batch = device->batch;
        }
    }
    written_view(device, colour);
    for (i = 1; i < target_count; ++i)
    {
        if (state->fb.render_targets[i])
            written_view(device, state->fb.render_targets[i]);
    }
    if (depth)
    {
        if (!state->depth_stencil_state || state->depth_stencil_state->writes_ds)
            written_view(device, depth);
        view_texture(depth)->storage->batch = device->batch;
    }
    return TRUE;
}

static void run_draw(struct wined3d_device *device, const struct wined3d_state *state,
        const struct wined3d_direct_draw_parameters *parameters, BOOL indexed, const struct wined3d_patch *patch)
{
    struct wined3d_device_xddm *device_x = device_xddm(device);
    struct wined3d_context *context;
    unsigned int attempt;
    BOOL done = FALSE;

    if (!state->fb.render_targets[0] || !state->vertex_declaration
            || !device->push_constants[WINED3D_PUSH_CONSTANTS_VS_FFP]
            || !device->push_constants[WINED3D_PUSH_CONSTANTS_PS_FFP])
    {
        WARN("Unsupported draw.\n");
        return;
    }
    if (!(context = context_acquire(device, NULL, 0)))
        return;
    for (attempt = 0; attempt < 2 && !done && recover(device_x); ++attempt)
    {
        ++device_x->draw;
        device_x->drawing = TRUE;
        done = draw(device_x, context, state, parameters, indexed, patch);
        device_x->drawing = FALSE;
        if (!device_x->lost)
            break;
    }
    context_release(context);
}

static void adapter_xddm_draw_primitive(struct wined3d_device *device, const struct wined3d_state *state,
        const struct wined3d_draw_parameters *parameters)
{
    if (parameters->indirect || !parameters->u.direct.index_count || (parameters->indexed && !state->index_buffer)
            || state->primitive_type < WINED3D_PT_POINTLIST || state->primitive_type > WINED3D_PT_TRIANGLEFAN)
    {
        WARN("Unsupported draw.\n");
        return;
    }
    run_draw(device, state, &parameters->u.direct, parameters->indexed, NULL);
}

static void adapter_xddm_draw_patch(struct wined3d_device *device, const struct wined3d_state *state,
        const struct wined3d_patch *patch)
{
    static const struct wined3d_direct_draw_parameters none;

    run_draw(device, state, &none, FALSE, patch);
}

static void adapter_xddm_delete_patch(struct wined3d_device *device, unsigned int handle)
{
    struct wined3d_device_xddm *device_x = device_xddm(device);
    struct xddm_known_patch *known = find_patch(device_x, handle);

    if (!known)
        return;
    xddm_stream_delete_patch(&device_x->stream, handle);
    wine_rb_remove(&device_x->patches, &known->entry);
    free(known);
}

static void adapter_xddm_flush_context(struct wined3d_context *context)
{
    flush_stream(device_xddm(context->device));
}

static DWORD pack_clear_colour(const struct wined3d_color *colour)
{
    const float values[4] = { colour->a, colour->r, colour->g, colour->b };
    DWORD result = 0;
    unsigned int i;

    for (i = 0; i < 4; ++i)
        result = (result << 8) | (DWORD)(min(max(values[i], 0.0f), 1.0f) * 255.0f + 0.5f);
    return result;
}

static BOOL clear_views(struct wined3d_device_xddm *device, struct wined3d_context *context,
        struct wined3d_rendertarget_view *target, struct wined3d_rendertarget_view *colour,
        struct wined3d_rendertarget_view *depth, const RECT *rects, unsigned int count, uint32_t flags,
        const struct wined3d_color *value, float depth_value, unsigned int stencil)
{
    const struct xddm_surface *colour_surface, *depth_surface = NULL;
    BOOL full, whole_depth;
    unsigned int i;

    full = count == 1 && !rects[0].left && !rects[0].top;
    if (!load_view(target, context, !colour || !full || rects[0].right < (LONG)target->width
            || rects[0].bottom < (LONG)target->height))
        return FALSE;
    view_texture(target)->draw = device->draw;
    if (depth)
    {
        whole_depth = full && rects[0].right >= (LONG)depth->width && rects[0].bottom >= (LONG)depth->height
                && (!depth->format->depth_size || (flags & WINED3DCLEAR_ZBUFFER))
                && (!depth->format->stencil_size || (flags & WINED3DCLEAR_STENCIL));
        if (!load_view(depth, context, !whole_depth))
            return FALSE;
        depth_surface = texture_surface(view_texture(depth), depth->sub_resource_idx);
    }
    colour_surface = texture_surface(view_texture(target), target->sub_resource_idx);
    if (!begin_3d(device, colour_surface, depth_surface))
        return FALSE;
    xddm_stream_targets(&device->stream, colour_surface->id, depth_surface ? depth_surface->id : 0);
    for (i = 1; i < device->n.d.adapter->d3d_info.limits.max_rt_count; ++i)
        xddm_stream_extra_target(&device->stream, i, 0);
    xddm_stream_clear(&device->stream, flags, pack_clear_colour(value), depth_value, stencil, rects, count);
    view_texture(target)->storage->batch = device->batch;
    if (colour)
        written_view(device, colour);
    if (depth)
        written_view(device, depth);
    return TRUE;
}

struct xddm_blitter
{
    struct wined3d_blitter b;
    struct wined3d_device_xddm *device;
};

static void xddm_blitter_destroy(struct wined3d_blitter *blitter, struct wined3d_context *context)
{
    struct wined3d_blitter *next = blitter->next;

    next->ops->blitter_destroy(next, context);
    free(blitter);
}

static void clear_target(struct wined3d_blitter *blitter, struct wined3d_device *device, unsigned int rt_count,
        const struct wined3d_fb_state *fb, unsigned int rect_count, const RECT *clear_rects, const RECT *draw_rect,
        uint32_t flags, const struct wined3d_color *colour, float depth, unsigned int stencil)
{
    struct wined3d_rendertarget_view *target, *depth_view, *colour_view = NULL;
    struct wined3d_device_xddm *device_x = device_xddm(device);
    RECT stack_rects[XDDM_CLEAR_RECTS], *rects = stack_rects, bounds;
    unsigned int count = 0, attempt, i;
    struct wined3d_context *context;
    BOOL done = FALSE;

    if (!(context = context_acquire(device, NULL, 0)))
        return;
    target = rt_count ? fb->render_targets[0] : NULL;
    if (!target)
        target = device->cs->state.fb.render_targets[0];
    if (flags & WINED3DCLEAR_TARGET)
        colour_view = rt_count ? fb->render_targets[0] : NULL;
    depth_view = flags & (WINED3DCLEAR_ZBUFFER | WINED3DCLEAR_STENCIL) ? fb->depth_stencil : NULL;
    if (!depth_view)
        flags &= ~(WINED3DCLEAR_ZBUFFER | WINED3DCLEAR_STENCIL);
    else if (!depth_view->format->stencil_size)
        flags &= ~WINED3DCLEAR_STENCIL;
    if (!colour_view)
        flags &= ~WINED3DCLEAR_TARGET;
    if (!colour_view && !depth_view)
        goto done;

    if (target && (!depth_view || (depth_view->width >= target->width && depth_view->height >= target->height)))
    {
        if (!rect_count)
        {
            rect_count = 1;
            clear_rects = draw_rect;
        }
        bounds = *draw_rect;
        bounds.left = max(bounds.left, 0);
        bounds.top = max(bounds.top, 0);
        bounds.right = min(bounds.right, (LONG)(colour_view ? target->width : depth_view->width));
        bounds.bottom = min(bounds.bottom, (LONG)(colour_view ? target->height : depth_view->height));
        if (rect_count > ARRAY_SIZE(stack_rects) && !(rects = malloc(rect_count * sizeof(*rects))))
            goto done;
        for (i = 0; i < rect_count; ++i)
        {
            rects[count].left = max(clear_rects[i].left, bounds.left);
            rects[count].top = max(clear_rects[i].top, bounds.top);
            rects[count].right = min(clear_rects[i].right, bounds.right);
            rects[count].bottom = min(clear_rects[i].bottom, bounds.bottom);
            if (rects[count].left < rects[count].right && rects[count].top < rects[count].bottom)
                ++count;
        }
        for (attempt = 0; attempt < 2 && count && !done && recover(device_x); ++attempt)
        {
            ++device_x->draw;
            device_x->drawing = TRUE;
            done = clear_views(device_x, context, target, colour_view, depth_view, rects, count, flags, colour,
                    depth, stencil);
            device_x->drawing = FALSE;
            if (!device_x->lost)
                break;
        }
        if (rects != stack_rects)
            free(rects);
        if (done || !count)
            goto done;
        clear_rects = rect_count == 1 && clear_rects == draw_rect ? NULL : clear_rects;
        rect_count = clear_rects ? rect_count : 0;
    }
    blitter->next->ops->blitter_clear(blitter->next, device, rt_count, fb, rect_count, clear_rects, draw_rect,
            flags, colour, depth, stencil);
done:
    context_release(context);
}

static void xddm_blitter_clear(struct wined3d_blitter *blitter, struct wined3d_device *device, unsigned int rt_count,
        const struct wined3d_fb_state *fb, unsigned int rect_count, const RECT *clear_rects, const RECT *draw_rect,
        uint32_t flags, const struct wined3d_color *colour, float depth, unsigned int stencil)
{
    struct wined3d_fb_state single = { 0 };
    unsigned int i;

    clear_target(blitter, device, min(rt_count, 1), fb, rect_count, clear_rects, draw_rect, flags, colour, depth, stencil);
    for (i = 1; i < rt_count && (flags & WINED3DCLEAR_TARGET); ++i)
    {
        if (!(single.render_targets[0] = fb->render_targets[i]))
            continue;
        clear_target(blitter, device, 1, &single, rect_count, clear_rects, draw_rect, WINED3DCLEAR_TARGET, colour,
                depth, stencil);
    }
}

static BOOL stretch_supported(const struct xddm_info *info, LONG dst_size, LONG src_size, DWORD stretch, DWORD shrink)
{
    if (dst_size == src_size)
        return TRUE;
    return (info->caps1 & DDCAPS_BLTSTRETCH) && (info->fx_caps & (dst_size > src_size ? stretch : shrink));
}

static BOOL copy_supported(const struct xddm_info *info, const RECT *dst, const RECT *src)
{
    return stretch_supported(info, dst->right - dst->left, src->right - src->left,
            DDFXCAPS_BLTSTRETCHX, DDFXCAPS_BLTSHRINKX) && stretch_supported(info, dst->bottom - dst->top,
            src->bottom - src->top, DDFXCAPS_BLTSTRETCHY, DDFXCAPS_BLTSHRINKY);
}

static BOOL resolve_supported(const struct wined3d_resource *src, const RECT *dst_rect, const RECT *src_rect)
{
    return !src->multisample_type || (dst_rect->right - dst_rect->left == src_rect->right - src_rect->left
            && dst_rect->bottom - dst_rect->top == src_rect->bottom - src_rect->top);
}

static BOOL blit_textures(struct wined3d_device_xddm *device, enum wined3d_blit_op op, struct wined3d_context *context,
        struct wined3d_texture *src_texture, unsigned int src_idx, const RECT *src_rect,
        struct wined3d_texture *dst_texture, unsigned int dst_idx, const RECT *dst_rect,
        const struct wined3d_color_key *colour_key)
{
    struct wined3d_texture_xddm *src = texture_xddm(src_texture), *dst = texture_xddm(dst_texture);
    const struct xddm_info *info = &device->kernel->info;
    DWORD location = dst_texture->resource.draw_binding;
    DWORD key = 0;

    if (op != WINED3D_BLIT_OP_RAW_BLIT && op != WINED3D_BLIT_OP_COLOR_BLIT && op != WINED3D_BLIT_OP_COLOR_BLIT_CKEY)
        return FALSE;
    if (!(src_texture->resource.access & dst_texture->resource.access & WINED3D_RESOURCE_ACCESS_GPU)
            || src_texture->resource.format != dst_texture->resource.format
            || src_texture->resource.draw_binding == WINED3D_LOCATION_DRAWABLE || location == WINED3D_LOCATION_DRAWABLE
            || src_texture->resource.type == WINED3D_RTYPE_TEXTURE_3D
            || dst_texture->resource.type == WINED3D_RTYPE_TEXTURE_3D
            || (src_texture == dst_texture && src_idx == dst_idx)
            || !resolve_supported(&src_texture->resource, dst_rect, src_rect)
            || (dst_texture->resource.multisample_type
            && (dst_texture->resource.multisample_type != src_texture->resource.multisample_type
            || dst_texture->resource.multisample_quality != src_texture->resource.multisample_quality))
            || !(info->caps1 & DDCAPS_BLT) || !copy_supported(info, dst_rect, src_rect))
        return FALSE;
    if (op == WINED3D_BLIT_OP_COLOR_BLIT_CKEY)
    {
        key = colour_key->color_space_low_value;
        if (key != colour_key->color_space_high_value || !(info->caps1 & DDCAPS_COLORKEY)
                || !(info->colour_key_caps & DDCKEYCAPS_SRCBLT))
            return FALSE;
    }
    if (!wined3d_texture_load_location(src_texture, src_idx, context, src_texture->resource.draw_binding))
        return FALSE;
    src->draw = device->draw;
    if (op != WINED3D_BLIT_OP_COLOR_BLIT_CKEY
            && wined3d_texture_is_full_rect(dst_texture, dst_idx % dst_texture->level_count, dst_rect))
    {
        if (!wined3d_texture_prepare_location(dst_texture, dst_idx, context, location))
            return FALSE;
    }
    else if (!wined3d_texture_load_location(dst_texture, dst_idx, context, location))
    {
        return FALSE;
    }
    finish_storage(device, src->storage);
    finish_storage(device, dst->storage);
    return succeeded(device, xddm_resource_copy(dst->storage->resource, dst->base + dst_idx, dst_rect,
            src->storage->resource, src->base + src_idx, src_rect, op == WINED3D_BLIT_OP_COLOR_BLIT_CKEY ? &key : NULL));
}

static DWORD xddm_blitter_blit(struct wined3d_blitter *blitter, enum wined3d_blit_op op,
        struct wined3d_context *context, struct wined3d_texture *src_texture, unsigned int src_sub_resource_idx,
        DWORD src_location, const RECT *src_rect, struct wined3d_texture *dst_texture,
        unsigned int dst_sub_resource_idx, DWORD dst_location, const RECT *dst_rect,
        const struct wined3d_color_key *colour_key, enum wined3d_texture_filter_type filter,
        const struct wined3d_format *resolve_format)
{
    struct wined3d_device_xddm *device = CONTAINING_RECORD(blitter, struct xddm_blitter, b)->device;
    unsigned int attempt;
    BOOL done = FALSE;

    for (attempt = 0; attempt < 2 && !done && recover(device); ++attempt)
    {
        ++device->draw;
        device->drawing = TRUE;
        done = blit_textures(device, op, context, src_texture, src_sub_resource_idx, src_rect,
                dst_texture, dst_sub_resource_idx, dst_rect, colour_key);
        device->drawing = FALSE;
        if (!device->lost)
            break;
    }
    if (done)
        return dst_texture->resource.draw_binding;
    return blitter->next->ops->blitter_blit(blitter->next, op, context, src_texture, src_sub_resource_idx,
            src_location, src_rect, dst_texture, dst_sub_resource_idx, dst_location, dst_rect, colour_key, filter,
            resolve_format);
}

static const struct wined3d_blitter_ops xddm_blitter_ops =
{
    xddm_blitter_destroy,
    xddm_blitter_clear,
    xddm_blitter_blit,
};

static HRESULT adapter_xddm_init_3d(struct wined3d_device *device)
{
    struct xddm_blitter *blitter;
    HRESULT hr;

    if (!(blitter = calloc(1, sizeof(*blitter))))
        return E_OUTOFMEMORY;
    if (FAILED(hr = no3d_ops->adapter_init_3d(device)))
    {
        free(blitter);
        return hr;
    }
    blitter->b.ops = &xddm_blitter_ops;
    blitter->b.next = device->blitter;
    blitter->device = device_xddm(device);
    device->blitter = &blitter->b;
    return WINED3D_OK;
}

static void adapter_xddm_uninit_3d(struct wined3d_device *device)
{
    flush_stream(device_xddm(device));
    release_everything(device_xddm(device));
    no3d_ops->adapter_uninit_3d(device);
}

static HRESULT adapter_xddm_create_device(struct wined3d *wined3d, const struct wined3d_adapter *adapter,
        enum wined3d_device_type device_type, HWND focus_window, unsigned int flags, BYTE surface_alignment,
        const enum wined3d_feature_level *levels, unsigned int level_count,
        struct wined3d_device_parent *device_parent, struct wined3d_device **device)
{
    static const BOOL supported_extensions[] = { TRUE };
    struct wined3d_device_xddm *device_x;
    HRESULT hr;

    if (!(device_x = calloc(1, sizeof(*device_x))))
        return E_OUTOFMEMORY;
    list_init(&device_x->textures);
    list_init(&device_x->buffers);
    list_init(&device_x->shaders[XDDM_PIXEL_SHADER]);
    list_init(&device_x->shaders[XDDM_VERTEX_SHADER]);
    list_init(&device_x->declarations);
    list_init(&device_x->queries);
    wine_rb_init(&device_x->patches, compare_patches);
    device_x->kernel = adapter_xddm(adapter)->kernel;
    device_x->mode = device_x->kernel->mode;
    if (FAILED(hr = wined3d_device_init(&device_x->n.d, wined3d, adapter->ordinal, device_type, focus_window,
            flags, surface_alignment, levels, level_count, supported_extensions, device_parent)))
    {
        free(device_x);
        return hr;
    }
    *device = &device_x->n.d;
    return WINED3D_OK;
}

static void adapter_xddm_destroy_device(struct wined3d_device *device)
{
    struct wined3d_device_xddm *device_x = device_xddm(device);

    release_everything(device_x);
    wined3d_device_cleanup(device);
    xddm_vertex_pipe_cleanup(&device_x->pipe);
    free(device_x->vertices);
    free(device_x);
}

static BOOL prepare_primary(struct wined3d_device_xddm *device)
{
    const struct xddm_info *info = &device->kernel->info;
    struct xddm_resource_desc desc;

    if (device->primary)
        return TRUE;
    memset(&desc, 0, sizeof(desc));
    desc.caps = DDSCAPS_PRIMARYSURFACE;
    desc.width = info->width;
    desc.height = info->height;
    desc.depth = desc.levels = desc.layers = desc.buffers = 1;
    if (!(desc.format = xddm_device_format(device->kernel, info->display_format))
            || FAILED(create_storage(device, &desc, &device->primary)))
        return FALSE;
    device->primary->refcount = 1;
    return TRUE;
}

static BOOL present_to_window(struct wined3d_device_xddm *device, struct wined3d_swapchain *swapchain,
        const RECT *src_rects, const RECT *dst_rects, unsigned int rect_count, unsigned int swap_interval)
{
    struct wined3d_texture_xddm *back = texture_xddm(swapchain->back_buffers[0]);
    const struct xddm_info *info = &device->kernel->info;
    const struct wined3d_format *format;
    unsigned int size, i, j;
    RGNDATA *data = NULL;
    RECT clip, src, dst;
    POINT origin = { 0 };
    BOOL result = FALSE;
    HRGN region;

    if (!(info->caps1 & DDCAPS_BLT) || !prepare_primary(device))
        return FALSE;
    format = back->t.resource.format;
    if (d3d_format(format->id) != info->display_format
            && !(d3d_format(format->id) == D3DFMT_A8R8G8B8 && info->display_format == D3DFMT_X8R8G8B8)
            && !(d3d_format(format->id) == D3DFMT_A1R5G5B5 && info->display_format == D3DFMT_X1R5G5B5))
        return FALSE;
    for (i = 0; i < rect_count; ++i)
    {
        if (!copy_supported(info, &dst_rects[i], &src_rects[i])
                || !resolve_supported(&back->t.resource, &dst_rects[i], &src_rects[i]))
            return FALSE;
    }

    region = CreateRectRgn(0, 0, 0, 0);
    if (region && GetRandomRgn(swapchain->dc, region, SYSRGN) == 1 && (size = GetRegionData(region, 0, NULL))
            && (data = malloc(size)) && GetRegionData(region, size, data)
            && ClientToScreen(swapchain->win_handle, &origin))
    {
        finish_storage(device, back->storage);
        if (swap_interval)
            xddm_device_wait_vertical_blank(device->kernel);
        result = TRUE;
        for (i = 0; i < rect_count && result; ++i)
        {
            for (j = 0; j < data->rdh.nCount && result; ++j)
            {
                clip = ((const RECT *)data->Buffer)[j];
                clip.left = max(clip.left, 0);
                clip.top = max(clip.top, 0);
                clip.right = min(clip.right, (LONG)info->width);
                clip.bottom = min(clip.bottom, (LONG)info->height);
                src = src_rects[i];
                dst.left = dst_rects[i].left + origin.x;
                dst.top = dst_rects[i].top + origin.y;
                dst.right = dst_rects[i].right + origin.x;
                dst.bottom = dst_rects[i].bottom + origin.y;
                if (clip.left < clip.right && clip.top < clip.bottom && wined3d_clip_blit(&clip, &dst, &src))
                    result = succeeded(device, xddm_resource_copy(device->primary->resource, 0, &dst,
                            back->storage->resource, back->base, &src, NULL));
            }
        }
    }
    free(data);
    if (region)
        DeleteObject(region);
    return result;
}

static BOOL present_in_chain(struct wined3d_device_xddm *device, struct wined3d_texture_xddm *front,
        struct wined3d_texture_xddm *back, const RECT *src_rects, const RECT *dst_rects, unsigned int rect_count,
        unsigned int swap_interval)
{
    struct xddm_resource *chain = front->storage->resource;
    unsigned int i;

    for (i = 0; i < rect_count; ++i)
    {
        if (!copy_supported(&device->kernel->info, &dst_rects[i], &src_rects[i]))
            return FALSE;
    }
    if (swap_interval)
        xddm_device_wait_vertical_blank(device->kernel);
    for (i = 0; i < rect_count; ++i)
    {
        if (!succeeded(device, xddm_resource_copy(chain, chain->shown, &dst_rects[i], chain, back->base,
                &src_rects[i], NULL)))
            return FALSE;
    }
    return TRUE;
}

static void rotate_buffers(struct wined3d_swapchain *swapchain, BOOL flipped)
{
    struct wined3d_texture_xddm *front = texture_xddm(swapchain->front_buffer), *buffer, *next;
    unsigned int count = swapchain->state.desc.backbuffer_count, base, i;
    struct xddm_storage *storage;

    buffer = texture_xddm(swapchain->back_buffers[0]);
    storage = buffer->storage;
    base = buffer->base;
    for (i = 1; i < count; ++i, buffer = next)
    {
        next = texture_xddm(swapchain->back_buffers[i]);
        buffer->storage = next->storage;
        buffer->base = next->base;
        wined3d_texture_invalidate_location(&buffer->t, 0, ~buffer->t.resource.draw_binding);
    }
    buffer->storage = storage;
    buffer->base = flipped ? front->base : base;
    if (flipped || count > 1)
        wined3d_texture_invalidate_location(&buffer->t, 0, ~buffer->t.resource.draw_binding);
    if (flipped)
        front->base = base;
}

static DWORD flip_flags(const struct xddm_info *info, unsigned int swap_interval)
{
    static const DWORD intervals[] = { 0, 0, DDFLIP_INTERVAL2, DDFLIP_INTERVAL3, DDFLIP_INTERVAL4 };

    if (!swap_interval)
        return info->caps2 & DDCAPS2_FLIPNOVSYNC ? DDFLIP_NOVSYNC : 0;
    return info->caps2 & DDCAPS2_FLIPINTERVAL ? intervals[min(swap_interval, 4)] : 0;
}

static BOOL present(struct wined3d_device_xddm *device, struct wined3d_context *context,
        struct wined3d_swapchain *swapchain, const RECT *src_rects, const RECT *dst_rects, unsigned int rect_count,
        const RECT *scroll_rect, const POINT *scroll_offset, unsigned int swap_interval)
{
    const struct wined3d_swapchain_desc *desc = &swapchain->state.desc;
    struct wined3d_texture_xddm *front = texture_xddm(swapchain->front_buffer);
    struct wined3d_texture_xddm *back = texture_xddm(swapchain->back_buffers[0]);
    BOOL keep = desc->swap_effect == WINED3D_SWAP_EFFECT_COPY || desc->swap_effect == WINED3D_SWAP_EFFECT_FLIP_SEQUENTIAL;
    BOOL flipped = FALSE, result;
    unsigned int i;

    for (i = 0; i < desc->backbuffer_count; ++i)
    {
        if (!wined3d_texture_load_location(swapchain->back_buffers[i], 0, context,
                swapchain->back_buffers[i]->resource.draw_binding))
            return FALSE;
    }
    flush_stream(device);
    if (device->lost)
        return FALSE;

    if (scroll_rect || swapchain->composition)
        result = FALSE;
    else if (!front->storage || front->storage != back->storage)
        result = present_to_window(device, swapchain, src_rects, dst_rects, rect_count, swap_interval);
    else if (!keep && rect_count == 1 && wined3d_texture_is_full_rect(&back->t, 0, &src_rects[0])
            && wined3d_texture_is_full_rect(&back->t, 0, &dst_rects[0]))
        result = flipped = succeeded(device, xddm_resource_flip(front->storage->resource, back->base,
                flip_flags(&device->kernel->info, swap_interval)));
    else
        result = present_in_chain(device, front, back, src_rects, dst_rects, rect_count, swap_interval);
    if (!result)
    {
        if (device->lost)
            return FALSE;
        xddm_device_show_desktop(device->kernel);
        wined3d_swapchain_present_gdi(swapchain, context, src_rects, dst_rects, rect_count, scroll_rect, scroll_offset);
    }
    if (!keep)
        rotate_buffers(swapchain, flipped);
    return TRUE;
}

static void swapchain_xddm_present(struct wined3d_swapchain *swapchain, const RECT *src_rects, const RECT *dst_rects,
        unsigned int rect_count, const RECT *scroll_rect, const POINT *scroll_offset, unsigned int swap_interval,
        uint32_t flags)
{
    struct wined3d_device_xddm *device = device_xddm(swapchain->device);
    struct wined3d_context *context;
    unsigned int attempt;

    if (!(context = context_acquire(swapchain->device, NULL, 0)))
        return;
    for (attempt = 0; attempt < 2 && recover(device); ++attempt)
    {
        if (present(device, context, swapchain, src_rects, dst_rects, rect_count, scroll_rect, scroll_offset,
                swap_interval) || !device->lost)
            break;
    }
    wined3d_texture_validate_location(swapchain->front_buffer, 0, WINED3D_LOCATION_DRAWABLE);
    wined3d_texture_invalidate_location(swapchain->front_buffer, 0, ~WINED3D_LOCATION_DRAWABLE);
    context_release(context);
}

static void swapchain_xddm_frontbuffer_updated(struct wined3d_swapchain *swapchain)
{
    struct wined3d_context *context;

    if (!(context = context_acquire(swapchain->device, NULL, 0)))
        return;
    wined3d_texture_load_location(swapchain->front_buffer, 0, context, WINED3D_LOCATION_DRAWABLE);
    context_release(context);
    SetRectEmpty(&swapchain->front_buffer_update);
}

static void swapchain_xddm_show_desktop(struct wined3d_swapchain *swapchain)
{
    xddm_device_show_desktop(device_xddm(swapchain->device)->kernel);
}

static const struct wined3d_swapchain_ops swapchain_xddm_ops =
{
    swapchain_xddm_present,
    swapchain_xddm_frontbuffer_updated,
    swapchain_xddm_show_desktop,
};

static HRESULT adapter_xddm_create_swapchain(struct wined3d_device *device, const struct wined3d_swapchain_desc *desc,
        struct wined3d_swapchain_state_parent *state_parent, void *parent, const struct wined3d_parent_ops *parent_ops,
        struct wined3d_swapchain **swapchain)
{
    struct wined3d_swapchain *object;
    HRESULT hr;

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;
    if (FAILED(hr = wined3d_swapchain_xddm_init(object, device, desc, state_parent, parent, parent_ops,
            &swapchain_xddm_ops)))
    {
        free(object);
        return hr;
    }
    *swapchain = object;
    return WINED3D_OK;
}

static void adapter_xddm_destroy(struct wined3d_adapter *adapter)
{
    struct xddm_device *kernel = adapter_xddm(adapter)->kernel;

    wined3d_adapter_cleanup(adapter);
    xddm_device_decref(kernel);
    free(adapter_xddm(adapter));
}

static void init_patches(struct wined3d_adapter_xddm *adapter)
{
    const DWORD caps = adapter->level >= 8 ? adapter->kernel->info.caps.DevCaps : 0;

    adapter->a.d3d_info.patches = !!(caps & (D3DDEVCAPS_RTPATCHES | D3DDEVCAPS_NPATCHES));
    if (caps & D3DDEVCAPS_RTPATCHES)
    {
        adapter->ops.adapter_draw_patch = adapter_xddm_draw_patch;
        adapter->ops.adapter_delete_patch = adapter_xddm_delete_patch;
    }
}

static void init_d3d_info(struct wined3d_adapter_xddm *adapter, unsigned int wined3d_creation_flags)
{
    const D3DCAPS9 *caps = &adapter->kernel->info.caps;
    struct wined3d_d3d_info *d3d_info = &adapter->a.d3d_info;
    static const unsigned int constant_counts[] = { 8, 32, XDDM_PIXEL_CONSTANTS };

    d3d_info->wined3d_creation_flags = wined3d_creation_flags;
    d3d_info->raw_states = 1;
    d3d_info->unconditional_npot = !(caps->TextureCaps & D3DPTEXTURECAPS_POW2);
    d3d_info->limits.max_rt_count = adapter->level >= 9 ? min(max(caps->NumSimultaneousRTs, 1), XDDM_TARGETS) : 1;
    d3d_info->limits.max_clip_distances = XDDM_CLIP_PLANES;
    d3d_info->limits.active_light_count = WINED3D_MAX_ACTIVE_LIGHTS;
    d3d_info->limits.ffp_vertex_blend_matrices = MAX_VERTEX_BLENDS;
    d3d_info->limits.texture_size = max(caps->MaxTextureWidth, caps->MaxTextureHeight);
    d3d_info->limits.pointsize_max = adapter->level >= 8 ? max(caps->MaxPointSize, 1.0f) : 1.0f;
    d3d_info->limits.vs_version = 3;
    d3d_info->limits.vs_uniform_count = WINED3D_MAX_VS_CONSTS_F;
    d3d_info->limits.varying_count = 4 * MAX_REG_INPUT;
    d3d_info->limits.ps_version = d3d_info->limits.ps_uniform_count = d3d_info->limits.ps_1x_minor_version = 0;
    if (adapter->level >= 8 && D3DSHADER_VERSION_MAJOR(caps->PixelShaderVersion))
    {
        d3d_info->limits.ps_version = adapter->level >= 9 ? min(D3DSHADER_VERSION_MAJOR(caps->PixelShaderVersion), 3) : 1;
        d3d_info->limits.ps_1x_minor_version = D3DSHADER_VERSION_MAJOR(caps->PixelShaderVersion) > 1 ? 4
                : max(D3DSHADER_VERSION_MINOR(caps->PixelShaderVersion), 1);
        d3d_info->limits.ps_uniform_count = constant_counts[d3d_info->limits.ps_version - 1];
    }
    d3d_info->ffp_fragment_caps.max_blend_stages = min(caps->MaxTextureBlendStages, WINED3D_MAX_FFP_TEXTURES);
    d3d_info->ffp_fragment_caps.max_textures = min(caps->MaxSimultaneousTextures, WINED3D_MAX_FFP_TEXTURES);
    d3d_info->multisample_draw_location = WINED3D_LOCATION_TEXTURE_RGB;
    d3d_info->feature_level = WINED3D_FEATURE_LEVEL_9_3;
    init_patches(adapter);
}

static BOOL init_driver_info(struct wined3d_adapter_xddm *adapter)
{
    struct wined3d_gpu_description description = { HW_VENDOR_SOFTWARE, CARD_WINE, "", DRIVER_WINE, 4 };
    const struct wined3d_gpu_description *known;
    unsigned int vendor, device, index = 0;
    DWORD total = 0, available, nonlocal = 0;
    DISPLAY_DEVICEW display;
    char name[128];

    strcpy(name, "XDDM display driver");
    display.cb = sizeof(display);
    while (EnumDisplayDevicesW(NULL, index++, &display, 0))
    {
        if (!(display.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE))
            continue;
        if (display.DeviceString[0])
            WideCharToMultiByte(CP_ACP, 0, display.DeviceString, -1, name, sizeof(name), NULL, NULL);
        name[sizeof(name) - 1] = 0;
        if (swscanf(display.DeviceID, L"PCI\\VEN_%4x&DEV_%4x", &vendor, &device) == 2)
        {
            description.vendor = vendor;
            description.device = device;
            if ((known = wined3d_get_gpu_description(vendor, device)))
                description.driver = known->driver;
        }
        break;
    }
    description.description = name;
    xddm_device_memory(adapter->kernel, DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM, &total, &available);
    if (adapter->kernel->info.nonlocal)
        xddm_device_memory(adapter->kernel, DDSCAPS_VIDEOMEMORY | DDSCAPS_NONLOCALVIDMEM, &nonlocal, &available);
    return wined3d_driver_info_init(&adapter->a.driver_info, &description, WINED3D_FEATURE_LEVEL_7,
            (UINT64)total + nonlocal, 0);
}

struct wined3d_adapter *wined3d_adapter_xddm_create(unsigned int ordinal, unsigned int wined3d_creation_flags)
{
    struct wined3d_adapter_xddm *adapter;
    HDC dc;

    if (!(adapter = calloc(1, sizeof(*adapter))))
        return NULL;
    if ((dc = GetDC(NULL)))
    {
        adapter->kernel = xddm_device_create(dc);
        ReleaseDC(NULL, dc);
    }
    if (!adapter->kernel)
    {
        free(adapter);
        return NULL;
    }

    no3d_ops = wined3d_adapter_no3d_get_ops();
    adapter->ops = *no3d_ops;
    adapter->ops.adapter_destroy = adapter_xddm_destroy;
    adapter->ops.adapter_create_device = adapter_xddm_create_device;
    adapter->ops.adapter_destroy_device = adapter_xddm_destroy_device;
    adapter->ops.adapter_get_wined3d_caps = adapter_xddm_get_wined3d_caps;
    adapter->ops.adapter_check_format = adapter_xddm_check_format;
    adapter->ops.adapter_init_3d = adapter_xddm_init_3d;
    adapter->ops.adapter_uninit_3d = adapter_xddm_uninit_3d;
    adapter->ops.adapter_create_swapchain = adapter_xddm_create_swapchain;
    adapter->ops.adapter_create_buffer = adapter_xddm_create_buffer;
    adapter->ops.adapter_destroy_buffer = adapter_xddm_destroy_buffer;
    adapter->ops.adapter_create_texture = adapter_xddm_create_texture;
    adapter->ops.adapter_destroy_texture = adapter_xddm_destroy_texture;
    adapter->ops.adapter_create_sampler = adapter_xddm_create_sampler;
    adapter->ops.adapter_destroy_sampler = adapter_xddm_destroy_sampler;
    adapter->ops.adapter_generate_mipmap = adapter_xddm_generate_mipmap;
    adapter->ops.adapter_create_query = adapter_xddm_create_query;
    adapter->ops.adapter_destroy_query = adapter_xddm_destroy_query;
    adapter->ops.adapter_flush_context = adapter_xddm_flush_context;
    adapter->ops.adapter_draw_primitive = adapter_xddm_draw_primitive;
    adapter->level = min(adapter->kernel->info.level, XDDM_CONTEXT_LEVEL);

    if (!adapter->kernel->info.usable || !wined3d_adapter_init(&adapter->a, ordinal, NULL, &adapter->ops))
    {
        xddm_device_decref(adapter->kernel);
        free(adapter);
        return NULL;
    }
    if (!adapter->a.output_count || !wined3d_adapter_xddm_init_format_info(&adapter->a, describe_format)
            || !init_driver_info(adapter))
    {
        adapter_xddm_destroy(&adapter->a);
        return NULL;
    }
    wined3d_adapter_no3d_init_pipeline(&adapter->a);
    init_shader_ops(adapter);
    init_d3d_info(adapter, wined3d_creation_flags);
    return &adapter->a;
}

struct xddm_device *__cdecl wined3d_xddm_device_acquire(struct wined3d_device *device)
{
    if (device->adapter->adapter_ops->adapter_draw_primitive != adapter_xddm_draw_primitive)
        return NULL;
    xddm_device_incref(device_xddm(device)->kernel);
    return device_xddm(device)->kernel;
}

void __cdecl wined3d_xddm_device_release(struct xddm_device *kernel)
{
    xddm_device_decref(kernel);
}

HANDLE __cdecl wined3d_xddm_device_object(const struct xddm_device *kernel)
{
    return kernel->object;
}

BOOL __cdecl wined3d_xddm_device_refresh(struct xddm_device *kernel, DWORD *mode)
{
    BOOL result;

    wined3d_mutex_lock();
    result = SUCCEEDED(xddm_device_restore(kernel, NULL));
    *mode = kernel->mode;
    wined3d_mutex_unlock();
    return result;
}

void __cdecl wined3d_xddm_device_show_desktop(struct xddm_device *kernel)
{
    xddm_device_show_desktop(kernel);
}

HRESULT __cdecl wined3d_xddm_chain_create(struct wined3d_device *device, const DDPIXELFORMAT *format, DWORD caps,
        DWORD width, DWORD height, unsigned int count, struct xddm_storage **chain)
{
    struct wined3d_device_xddm *device_x = device_xddm(device);
    struct xddm_resource_desc desc;
    struct xddm_format entry;
    HRESULT hr;

    memset(&entry, 0, sizeof(entry));
    entry.format = xddm_format_from_pixel_format(format);
    entry.pixel_format = *format;
    memset(&desc, 0, sizeof(desc));
    desc.caps = caps & ~(DDSCAPS_FRONTBUFFER | DDSCAPS_BACKBUFFER | DDSCAPS_FLIP | DDSCAPS_COMPLEX);
    desc.width = width;
    desc.height = height;
    desc.depth = desc.levels = desc.layers = 1;
    desc.buffers = count;
    desc.format = &entry;

    wined3d_mutex_lock();
    if (caps & DDSCAPS_PRIMARYSURFACE)
        release_primary(device_x);
    if (SUCCEEDED(hr = make_storage(device_x, &desc, chain)))
    {
        (*chain)->refcount = 1;
        (*chain)->shared = TRUE;
    }
    wined3d_mutex_unlock();
    return hr;
}

void __cdecl wined3d_xddm_chain_incref(struct xddm_storage *chain)
{
    wined3d_mutex_lock();
    ++chain->refcount;
    wined3d_mutex_unlock();
}

void __cdecl wined3d_xddm_chain_decref(struct xddm_storage *chain)
{
    wined3d_mutex_lock();
    release_storage(chain->device, chain);
    wined3d_mutex_unlock();
}

HRESULT __cdecl wined3d_xddm_chain_restore(struct xddm_storage *chain)
{
    HRESULT hr;

    wined3d_mutex_lock();
    finish_storage(chain->device, chain);
    chain->has_colour_key = FALSE;
    hr = xddm_resource_restore(chain->resource);
    wined3d_mutex_unlock();
    return hr;
}

HANDLE __cdecl wined3d_xddm_chain_surface(const struct xddm_storage *chain, unsigned int index, LONG *pitch)
{
    *pitch = chain->resource->surfaces[index].pitch;
    return chain->resource->surfaces[index].handle;
}

HRESULT __cdecl wined3d_xddm_chain_flip(struct xddm_storage *chain, unsigned int index, DWORD flags)
{
    HRESULT hr;

    wined3d_mutex_lock();
    finish_storage(chain->device, chain);
    hr = xddm_resource_flip(chain->resource, index, flags);
    wined3d_mutex_unlock();
    return hr;
}

void __cdecl wined3d_xddm_texture_sync(struct wined3d_texture *texture, BOOL write)
{
    struct wined3d_device_xddm *device = device_xddm(texture->resource.device);
    struct xddm_storage *storage = texture_xddm(texture)->storage;
    DWORD location = texture->resource.draw_binding;

    if (!storage || !storage->shared)
        return;
    wined3d_mutex_lock();
    finish_storage(device, storage);
    if (!wined3d_texture_load_location(texture, 0, &device->n.context_no3d, location))
        WARN("Failed to update surface %p.\n", texture);
    if (write)
        wined3d_texture_invalidate_location(texture, 0, ~location);
    wined3d_mutex_unlock();
}

void __cdecl wined3d_xddm_texture_attach(struct wined3d_texture *texture, struct xddm_storage *chain,
        unsigned int index)
{
    DWORD location = texture->resource.draw_binding;

    assert(index < chain->resource->count);
    wined3d_mutex_lock();
    wined3d_xddm_texture_sync(texture, FALSE);
    drop_storage(texture_xddm(texture));
    set_storage(texture_xddm(texture), chain, index);
    wined3d_texture_validate_location(texture, 0, location);
    wined3d_texture_invalidate_location(texture, 0, ~location);
    wined3d_mutex_unlock();
}
