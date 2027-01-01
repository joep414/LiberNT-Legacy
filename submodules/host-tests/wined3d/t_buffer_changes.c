/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     wined3d reports every change of a buffer to the XDDM back end
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define wined3d_resource_prepare_sysmem prepare_sysmem
#include "dll/directx/wine/wined3d/buffer.c"
#include <hostcheck.h>

static struct { unsigned int count, offset, size; uint32_t flags; struct wined3d_buffer *buffer; } Change;
static BYTE Memory[256];

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }

void wined3d_buffer_xddm_changed(struct wined3d_buffer *buffer, unsigned int offset, unsigned int size, uint32_t flags)
{
    ++Change.count;
    Change.offset = offset;
    Change.size = size;
    Change.flags = flags;
    Change.buffer = buffer;
}

const struct wined3d_format *wined3d_get_format(const struct wined3d_adapter *adapter, enum wined3d_format_id format_id,
        unsigned int bind_flags)
{
    static const struct wined3d_format format;

    return &format;
}

BOOL prepare_sysmem(struct wined3d_resource *resource)
{
    resource->heap_memory = Memory;
    return TRUE;
}

HRESULT resource_init(struct wined3d_resource *resource, struct wined3d_device *device, enum wined3d_resource_type type,
        const struct wined3d_format *format, enum wined3d_multisample_type multisample_type, unsigned int multisample_quality,
        unsigned int usage, unsigned int bind_flags, unsigned int access, unsigned int width, unsigned int height, unsigned int depth,
        unsigned int size, void *parent, const struct wined3d_parent_ops *parent_ops, const struct wined3d_resource_ops *resource_ops)
{
    resource->device = device;
    resource->size = size;
    resource->usage = usage;
    resource->resource_ops = resource_ops;
    return S_OK;
}

static void copy_memory(struct wined3d_context *context, const struct wined3d_bo_address *dst, const struct wined3d_bo_address *src,
        unsigned int range_count, const struct wined3d_range *ranges, uint32_t map_flags)
{
    unsigned int i;

    for (i = 0; i < range_count; ++i)
        memcpy(dst->addr + ranges[i].offset, src->addr + ranges[i].offset, ranges[i].size);
}

static struct wined3d_context *acquire(struct wined3d_device *device, struct wined3d_texture *texture, unsigned int idx)
{
    static struct wined3d_context context;

    context.device = device;
    return &context;
}

static void release(struct wined3d_context *context) { }

static BOOL changed(unsigned int offset, unsigned int size, uint32_t flags)
{
    BOOL result = Change.count == 1 && Change.offset == offset && Change.size == size && Change.flags == flags;

    Change.count = 0;
    return result;
}

static void map(struct wined3d_buffer *buffer, unsigned int left, unsigned int right, uint32_t flags)
{
    struct wined3d_box box;
    void *data = NULL;

    wined3d_box_set(&box, left, 0, right, 1, 0, 1);
    HOST_CHECK(buffer_resource_sub_resource_map(&buffer->resource, 0, &data, &box, flags) == WINED3D_OK && data == Memory + left);
    HOST_CHECK(buffer->resource.map_count == 1 && buffer_resource_sub_resource_unmap(&buffer->resource, 0) == WINED3D_OK);
}

int main(void)
{
    static const struct wined3d_adapter_ops AdapterOps = {.adapter_copy_bo_address = copy_memory, .adapter_acquire_context = acquire,
            .adapter_release_context = release};
    static const BYTE Source[16] = {1, 2, 3, 4};
    static struct wined3d_adapter Adapter;
    static struct wined3d_device Device;
    static struct wined3d_cs Cs;
    static struct wined3d_context Context;
    const struct wined3d_sub_resource_data data = {Memory};
    struct wined3d_buffer_desc desc = {sizeof(Memory)};
    struct wined3d_bo_address source = {NULL, (BYTE *)Source};
    struct wined3d_buffer buffer = {0};

    Adapter.adapter_ops = &AdapterOps;
    Device.adapter = &Adapter;
    Device.cs = &Cs;
    Context.device = &Device;
    HOST_CHECK(wined3d_buffer_xddm_init(&buffer, &Device, &desc, NULL, NULL, NULL) == WINED3D_OK && !Change.count);
    map(&buffer, 16, 48, WINED3D_MAP_WRITE);
    HOST_CHECK(changed(16, 32, WINED3D_MAP_WRITE) && Change.buffer == &buffer);
    map(&buffer, 16, 48, WINED3D_MAP_WRITE | WINED3D_MAP_NOOVERWRITE);
    HOST_CHECK(changed(16, 32, WINED3D_MAP_WRITE | WINED3D_MAP_NOOVERWRITE));
    map(&buffer, 16, 48, WINED3D_MAP_WRITE | WINED3D_MAP_DISCARD);
    HOST_CHECK(changed(0, 0, WINED3D_MAP_WRITE | WINED3D_MAP_DISCARD));
    map(&buffer, 16, 48, WINED3D_MAP_READ);
    HOST_CHECK(!Change.count);
    wined3d_buffer_copy_bo_address(&buffer, &Context, 32, wined3d_const_bo_address(&source), sizeof(Source));
    HOST_CHECK(changed(32, sizeof(Source), WINED3D_MAP_WRITE) && !memcmp(Memory + 32, Source, sizeof(Source)));

    HOST_CHECK(wined3d_buffer_no3d_init(&buffer, &Device, &desc, &data, NULL, NULL) == WINED3D_OK);
    map(&buffer, 16, 48, WINED3D_MAP_WRITE);
    HOST_CHECK(!Change.count);
    return HOST_CHECK_DONE();
}
