/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D resources, draws, clears and presents run on an XDDM display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/wined3d/adapter_xddm.c"
#include <d3dhal.h>
#include <hostcheck.h>

#define SCREEN_WIDTH 64
#define SCREEN_HEIGHT 48

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *file, const char *function, const int line, const char *format, ...) { return 0; }

struct wined3d_settings wined3d_settings;

void wined3d_device_context_emit_draw_patch(struct wined3d_device_context *context, const struct wined3d_patch *patch) { }
void wined3d_device_context_emit_delete_patch(struct wined3d_device_context *context, unsigned int handle) { }

static struct
{
    unsigned int resources, creates, locks, fills, copies, flips, contexts, context_creates, submits, waits, gdi_presents;
    unsigned int draws, selects, clears, restores, resource_restores, desktop, exclusive_calls;
    unsigned int resource_limit;
    unsigned int lose_submit, lose_copy;
    unsigned int resources_at_restore;
    BOOL exclusive, restore_fails;
    struct xddm_resource_desc desc;
    RECT copy_src[8], copy_dst[8];
    const struct xddm_resource *copy_from, *copy_to;
    unsigned int copy_from_index, copy_to_index;
    DWORD copy_key, fill_value, colour_key;
    BOOL copy_keyed;
    DWORD target, depth, clear_flags, clear_colour;
    DWORD clear_targets[8], clear_depths[8], clear_flag_list[8], clear_extra;
    RECT clear_rect;
    unsigned int clear_rects;
    DWORD draw_texture;
    float draw_depth_clear;
    DWORD flip_flags;
    BOOL refuse_fill;
    unsigned int programs, shader_creates, shader_deletes, fail_shader;
    DWORD shader_handle, shader_code, shader_size, deleted_handle;
    BOOL shader_exists[8];
    struct xddm_draw_state draw;
    struct xddm_shader_info pixel, vertex;
    struct xddm_vertex_layout layout;
    unsigned int instances[8];
    unsigned int layout_kind, layout_count, vertex_creates, vertex_deletes, fail_vertex, declaration_creates, declaration_deletes;
    unsigned int fail_declaration;
    BOOL layout_fails, vertex_exists[8], declaration_exists[512], tokens_fail;
    DWORD declared_sizes[2], declared_tokens[3], declared_code[2];
    DWORD vertex_handle, vertex_size, vertex_code[3], declaration, declaration_count, deleted_declaration, extra[3];
    D3DVERTEXELEMENT9 element;
    DWORD query_types[8], issues[16];
    unsigned int issue_count, query_deletes;
    BOOL answers, fail_submit;
    DWORD answer, short_answer;
    BOOL hardware, direct;
    unsigned int refuse_elements, refusals;
    struct xddm_vertex_layout direct_layout;
    unsigned int buffers, buffer_creates, buffer_locks, buffer_draws;
    HRESULT fail_buffer;
    DWORD lock_flags, format, index_id, index_size, buffer_hints;
    struct xddm_source sources[XDDM_SOURCES];
    struct buffer_record
    {
        D3DHAL_DP2DRAWINDEXEDPRIMITIVE draw;
        struct xddm_source sources[2];
        DWORD format, index_id, index_size, vertex;
    } records[16];
    unsigned int patches, patch_deletes;
    BOOL patch_exists[16];
    struct
    {
        BOOL triangle;
        DWORD handle, flags, info[7], format, vertex, offset;
        float segments[4];
    } patch;
} Fake;

static struct driver_buffer
{
    struct xddm_buffer b;
    BOOL used, indices, locked;
    BYTE *data;
} DriverBuffers[8];
#define FIRST_BUFFER 200

static struct xddm_device Kernel;
static struct wined3d_state *State;
static int Mutex;

void WINAPI wined3d_mutex_lock(void) { Mutex++; }
void WINAPI wined3d_mutex_unlock(void) { HOST_CHECK(Mutex-- > 0); }
static struct wined3d_adapter_xddm Adapter;
static struct wined3d_device_xddm Device;
static struct wined3d Wined3d;
static struct wined3d_cs Cs;
static BYTE command_memory[XDDM_COMMAND_SIZE];
static WORD index_memory[0x10000];

static BOOL Ids[256];

struct fake_resource
{
    BYTE *memory[XDDM_MAX_SURFACES];
    struct xddm_resource r;
};

static struct fake_resource *fake_resource(struct xddm_resource *resource)
{
    return CONTAINING_RECORD(resource, struct fake_resource, r);
}

const struct xddm_format *xddm_device_format(const struct xddm_device *device, DWORD format)
{
    unsigned int i;

    for (i = 0; i < device->info.format_count; ++i)
    {
        if (device->info.formats[i].format == format)
            return &device->info.formats[i];
    }
    return NULL;
}

HRESULT xddm_resource_create(struct xddm_device *device, const struct xddm_resource_desc *desc,
        struct xddm_resource **out)
{
    unsigned int count = desc->levels * desc->layers * desc->buffers, i, level;
    DWORD next_id = 1;
    struct fake_resource *object;

    Fake.creates++;
    Fake.desc = *desc;
    if (Fake.resource_limit && Fake.resources >= Fake.resource_limit)
        return DDERR_OUTOFVIDEOMEMORY;
    object = calloc(1, sizeof(*object) + count * sizeof(object->r.surfaces[0]));
    object->r.device = device;
    object->r.desc = *desc;
    object->r.format = *desc->format;
    object->r.count = count;
    for (i = 0; i < count; ++i)
    {
        level = i % desc->levels;
        while (Ids[next_id])
            ++next_id;
        Ids[next_id] = TRUE;
        object->r.surfaces[i].id = next_id;
        object->r.surfaces[i].width = max(desc->width >> level, 1);
        object->r.surfaces[i].height = max(desc->height >> level, 1);
        object->r.surfaces[i].depth = max(desc->depth >> level, 1);
        object->r.surfaces[i].pitch = 1024;
        object->r.surfaces[i].slice_pitch = 1024 * object->r.surfaces[i].height;
        object->memory[i] = calloc(object->r.surfaces[i].depth, object->r.surfaces[i].slice_pitch);
    }
    Fake.resources++;
    *out = &object->r;
    return DD_OK;
}

void xddm_resource_destroy(struct xddm_resource *resource)
{
    unsigned int i;

    for (i = 0; i < resource->count; ++i)
    {
        Ids[resource->surfaces[i].id] = FALSE;
        free(fake_resource(resource)->memory[i]);
    }
    free(fake_resource(resource));
    Fake.resources--;
}

HRESULT xddm_resource_lock(struct xddm_resource *resource, unsigned int index, const RECT *rect, DWORD flags,
        struct xddm_mapping *mapping)
{
    HOST_CHECK(index < resource->count && !resource->surfaces[index].locked && !resource->desc.samples);
    resource->surfaces[index].locked = TRUE;
    Fake.locks++;
    mapping->data = fake_resource(resource)->memory[index];
    mapping->pitch = resource->surfaces[index].pitch;
    mapping->slice_pitch = resource->surfaces[index].slice_pitch;
    return DD_OK;
}

HRESULT xddm_resource_unlock(struct xddm_resource *resource, unsigned int index)
{
    HOST_CHECK(resource->surfaces[index].locked);
    resource->surfaces[index].locked = FALSE;
    return DD_OK;
}

HRESULT xddm_resource_colour_key(struct xddm_resource *resource, const DWORD *colour_key)
{
    Fake.colour_key = *colour_key;
    return DD_OK;
}

HRESULT xddm_resource_fill(struct xddm_resource *resource, unsigned int index, const RECT *rect, DWORD value)
{
    unsigned int bytes = resource->format.format == D3DFMT_A8R8G8B8 ? 4 : 2, y;
    LONG x;

    if (Fake.refuse_fill)
        return DDERR_UNSUPPORTED;
    Fake.fills++;
    Fake.fill_value = value;
    for (y = rect->top; y < rect->bottom; ++y)
    {
        for (x = rect->left; x < rect->right; ++x)
            memcpy(fake_resource(resource)->memory[index] + y * 1024 + x * bytes, &value, bytes);
    }
    return DD_OK;
}

HRESULT xddm_resource_copy(struct xddm_resource *dst, unsigned int dst_index, const RECT *dst_rect,
        struct xddm_resource *src, unsigned int src_index, const RECT *src_rect, const DWORD *colour_key)
{
    LONG y;

    HOST_CHECK(dst_index < dst->count && src_index < src->count);
    if (Fake.lose_copy)
    {
        Fake.lose_copy--;
        return DDERR_SURFACELOST;
    }
    Fake.copy_src[Fake.copies % 8] = *src_rect;
    Fake.copy_dst[Fake.copies % 8] = *dst_rect;
    Fake.copies++;
    Fake.copy_from = src;
    Fake.copy_to = dst;
    Fake.copy_from_index = src_index;
    Fake.copy_to_index = dst_index;
    if ((Fake.copy_keyed = !!colour_key))
        Fake.copy_key = *colour_key;
    if (dst->desc.samples || src->desc.samples)
    {
        for (y = src_rect->top; y < src_rect->bottom; ++y)
            memcpy(fake_resource(dst)->memory[dst_index] + (y - src_rect->top + dst_rect->top) * 1024 + dst_rect->left * 2,
                    fake_resource(src)->memory[src_index] + y * 1024 + src_rect->left * 2,
                    (src_rect->right - src_rect->left) * 2);
    }
    return DD_OK;
}

HRESULT xddm_resource_flip(struct xddm_resource *resource, unsigned int target, DWORD flags)
{
    HOST_CHECK(target < resource->count);
    Fake.flips++;
    Fake.flip_flags = flags;
    resource->shown = target;
    return DD_OK;
}

void xddm_device_show_desktop(struct xddm_device *device)
{
    Fake.desktop++;
}

HRESULT xddm_device_set_exclusive(struct xddm_device *device, BOOL exclusive)
{
    HOST_CHECK(exclusive != Fake.exclusive);
    Fake.exclusive = exclusive;
    Fake.exclusive_calls++;
    return DD_OK;
}

HRESULT xddm_device_wait_vertical_blank(struct xddm_device *device)
{
    Fake.waits++;
    return DD_OK;
}

void xddm_device_incref(struct xddm_device *device)
{
    device->refcount++;
}

void xddm_device_decref(struct xddm_device *device)
{
    device->refcount--;
}

DWORD xddm_format_from_pixel_format(const DDPIXELFORMAT *format)
{
    return format->dwFlags & DDPF_ZBUFFER ? D3DFMT_D16 : D3DFMT_R5G6B5;
}

HRESULT xddm_resource_restore(struct xddm_resource *resource)
{
    Fake.resource_restores++;
    resource->shown = 0;
    return DD_OK;
}

HRESULT xddm_device_restore(struct xddm_device *device, BOOL *new_mode)
{
    Fake.restores++;
    Fake.resources_at_restore = Fake.resources + Fake.contexts;
    return Fake.restore_fails ? DDERR_WRONGMODE : DD_OK;
}

static struct driver_buffer *driver_buffer(DWORD id)
{
    HOST_CHECK(id >= FIRST_BUFFER && id < FIRST_BUFFER + ARRAY_SIZE(DriverBuffers) && DriverBuffers[(id - FIRST_BUFFER) % 8].used);
    return &DriverBuffers[(id - FIRST_BUFFER) % 8];
}

HRESULT xddm_buffer_create(struct xddm_device *device, BOOL indices, DWORD hints, DWORD size, struct xddm_buffer **buffer)
{
    unsigned int i = 0;

    HOST_CHECK(device == &Kernel && size);
    *buffer = NULL;
    Fake.buffer_creates++;
    Fake.buffer_hints = hints;
    if (Fake.fail_buffer)
        return Fake.fail_buffer;
    while (DriverBuffers[i].used)
        ++i;
    memset(&DriverBuffers[i], 0, sizeof(DriverBuffers[i]));
    DriverBuffers[i].used = TRUE;
    DriverBuffers[i].indices = indices;
    DriverBuffers[i].data = malloc(size);
    memset(DriverBuffers[i].data, 0xdd, size);
    DriverBuffers[i].b.id = FIRST_BUFFER + i;
    DriverBuffers[i].b.size = size;
    Fake.buffers++;
    *buffer = &DriverBuffers[i].b;
    return DD_OK;
}

void xddm_buffer_destroy(struct xddm_buffer *buffer)
{
    struct driver_buffer *object = driver_buffer(buffer->id);
    unsigned int i;

    HOST_CHECK(!object->locked && Fake.index_id != buffer->id);
    for (i = 0; i < XDDM_SOURCES; ++i)
        HOST_CHECK(Fake.sources[i].buffer != buffer->id);
    free(object->data);
    object->used = FALSE;
    Fake.buffers--;
}

HRESULT xddm_buffer_lock(struct xddm_buffer *buffer, DWORD flags, void **memory)
{
    struct driver_buffer *object = driver_buffer(buffer->id);

    HOST_CHECK(!object->locked);
    if (Fake.fail_buffer)
        return Fake.fail_buffer;
    object->locked = TRUE;
    Fake.buffer_locks++;
    Fake.lock_flags = flags;
    if (flags & DDLOCK_DISCARDCONTENTS)
        memset(object->data, 0xdd, buffer->size);
    *memory = object->data;
    return DD_OK;
}

void xddm_buffer_unlock(struct xddm_buffer *buffer)
{
    HOST_CHECK(driver_buffer(buffer->id)->locked);
    driver_buffer(buffer->id)->locked = FALSE;
}

static void record_draw(const D3DHAL_DP2DRAWINDEXEDPRIMITIVE *draw, BOOL indexed)
{
    struct buffer_record *record = &Fake.records[Fake.buffer_draws++ % ARRAY_SIZE(Fake.records)];
    const struct xddm_source *source = &Fake.sources[0];
    const void *indices;
    DWORD index = draw->StartIndex, offset;

    record->draw = *draw;
    memcpy(record->sources, Fake.sources, sizeof(record->sources));
    record->format = Fake.format;
    if (indexed)
    {
        record->index_id = Fake.index_id;
        record->index_size = Fake.index_size;
        if (Fake.index_id == 77)
            indices = index_memory;
        else
            indices = driver_buffer(Fake.index_id)->data;
        HOST_CHECK(Fake.index_id == 77 || driver_buffer(Fake.index_id)->indices);
        index = Fake.index_size == 2 ? ((const WORD *)indices)[index] : ((const DWORD *)indices)[index];
        HOST_CHECK(index >= draw->MinIndex && index < draw->MinIndex + draw->NumVertices);
        index += draw->BaseVertexIndex;
    }
    offset = source->offset + index * source->stride;
    HOST_CHECK(offset + 4 <= driver_buffer(source->buffer)->b.size && !driver_buffer(source->buffer)->indices);
    memcpy(&record->vertex, driver_buffer(source->buffer)->data + offset, 4);
}

HRESULT xddm_context_create(struct xddm_device *device, DWORD version, const struct xddm_surface *colour,
        const struct xddm_surface *depth, DWORD command_capacity, DWORD index_capacity, struct xddm_context **out)
{
    struct xddm_context *context = calloc(1, sizeof(*context));

    HOST_CHECK(version == (Adapter.level < 8 ? 3 : Adapter.level < 9 ? 4 : 5) && colour);
    HOST_CHECK(!index_capacity == (Adapter.level < 8));
    if (index_capacity)
    {
        HOST_CHECK(index_capacity <= ARRAY_SIZE(index_memory));
        context->indices = index_memory;
        context->index_capacity = index_capacity;
        context->index_id = 77;
    }
    context->commands = command_memory;
    context->command_capacity = command_capacity;
    Fake.contexts++;
    Fake.context_creates++;
    *out = context;
    return DD_OK;
}

void xddm_context_destroy(struct xddm_context *context)
{
    Fake.contexts--;
    memset(Fake.sources, 0, sizeof(Fake.sources));
    Fake.index_id = 0;
    memset(Fake.shader_exists, 0, sizeof(Fake.shader_exists));
    memset(Fake.vertex_exists, 0, sizeof(Fake.vertex_exists));
    memset(Fake.patch_exists, 0, sizeof(Fake.patch_exists));
    memset(Fake.query_types, 0, sizeof(Fake.query_types));
    memset(Fake.declaration_exists, 0, sizeof(Fake.declaration_exists));
    free(context);
}

HRESULT xddm_context_submit(void *context, const struct xddm_batch *batch, DWORD *error_offset)
{
    const BYTE *p = batch->commands + batch->command_offset, *end = p + batch->command_size;

    Fake.submits++;
    if (Fake.lose_submit)
    {
        Fake.lose_submit--;
        return DDERR_SURFACELOST;
    }
    while (p < end)
    {
        const D3DHAL_DP2COMMAND *command = (const D3DHAL_DP2COMMAND *)p;

        p += sizeof(*command);
        switch (command->bCommand)
        {
            case D3DDP2OP_SETRENDERTARGET:
                Fake.target = ((const DWORD *)p)[0];
                Fake.depth = ((const DWORD *)p)[1];
                p += 8;
                break;
            case D3DDP2OP_CLEAR:
                Fake.clear_targets[Fake.clears % 8] = Fake.target;
                Fake.clear_depths[Fake.clears % 8] = Fake.depth;
                Fake.clear_flag_list[Fake.clears % 8] = *(const DWORD *)p;
                Fake.clear_extra |= Fake.extra[0] | Fake.extra[1] | Fake.extra[2];
                Fake.clears++;
                Fake.clear_flags = ((const DWORD *)p)[0];
                Fake.clear_colour = ((const DWORD *)p)[1];
                Fake.clear_rects = command->wStateCount;
                memcpy(&Fake.clear_rect, p + 16, sizeof(RECT));
                p += 16 + command->wStateCount * sizeof(RECT);
                break;
            case D3DDP2OP_TEXTURESTAGESTATE:
                p += 8 * command->wStateCount;
                Fake.draw_texture = ((const DWORD *)p)[-1];
                break;
            case D3DDP2OP_RENDERSTATE:
                if (((const DWORD *)p)[0] == D3DRS_DELETERTPATCH)
                {
                    HOST_CHECK(command->wStateCount == 1 && Fake.patch_exists[((const DWORD *)p)[1] % 16]);
                    Fake.patch_exists[((const DWORD *)p)[1] % 16] = FALSE;
                    Fake.patch_deletes++;
                }
                p += 8 * command->wStateCount;
                break;
            case D3DDP2OP_DRAWRECTPATCH:
            case D3DDP2OP_DRAWTRIPATCH:
                HOST_CHECK(Adapter.level >= 8 && command->wStateCount == 1);
                Fake.patches++;
                memset(&Fake.patch, 0, sizeof(Fake.patch));
                Fake.patch.triangle = command->bCommand == D3DDP2OP_DRAWTRIPATCH;
                Fake.patch.format = Fake.format;
                Fake.patch.offset = Fake.sources[0].offset;
                Fake.patch.handle = ((const DWORD *)p)[0];
                Fake.patch.flags = ((const DWORD *)p)[1];
                HOST_CHECK(Fake.patch.handle < 16);
                p += 8;
                if (Fake.patch.flags & RTPATCHFLAG_HASSEGS)
                {
                    memcpy(Fake.patch.segments, p, Fake.patch.triangle ? 12 : 16);
                    p += Fake.patch.triangle ? 12 : 16;
                }
                if (Fake.patch.flags & RTPATCHFLAG_HASINFO)
                {
                    const struct driver_buffer *vertices = driver_buffer(Fake.sources[0].buffer);
                    DWORD first;

                    memcpy(Fake.patch.info, p, Fake.patch.triangle ? 16 : 28);
                    p += Fake.patch.triangle ? 16 : 28;
                    first = Fake.patch.info[0] + (Fake.patch.triangle ? 0 : Fake.patch.info[1] * Fake.patch.info[4]);
                    first = Fake.sources[0].offset + first * Fake.sources[0].stride;
                    HOST_CHECK(first + 4 <= vertices->b.size && Fake.sources[0].divider <= 1);
                    memcpy(&Fake.patch.vertex, vertices->data + first, 4);
                    if (Fake.patch.handle)
                        Fake.patch_exists[Fake.patch.handle % 16] = TRUE;
                }
                else
                {
                    HOST_CHECK(Fake.patch.handle && Fake.patch_exists[Fake.patch.handle % 16]);
                }
                break;
            case D3DDP2OP_CREATEQUERY:
                HOST_CHECK(((const DWORD *)p)[0] && ((const DWORD *)p)[0] < 8 && !Fake.query_types[((const DWORD *)p)[0] % 8]);
                Fake.query_types[((const DWORD *)p)[0] % 8] = ((const DWORD *)p)[1];
                p += 8;
                break;
            case D3DDP2OP_DELETEQUERY:
                HOST_CHECK(Fake.query_types[*(const DWORD *)p % 8]);
                Fake.query_types[*(const DWORD *)p % 8] = 0;
                Fake.query_deletes++;
                p += 4;
                break;
            case D3DDP2OP_ISSUEQUERY:
                HOST_CHECK(Fake.query_types[((const DWORD *)p)[0] % 8]);
                Fake.issues[Fake.issue_count++ % 16] = ((const DWORD *)p)[0] << 8 | ((const DWORD *)p)[1];
                p += 8;
                break;
            case D3DDP2OP_SETRENDERTARGET2:
                HOST_CHECK(Adapter.level >= 9 && ((const DWORD *)p)[0] < XDDM_TARGETS);
                if (((const DWORD *)p)[0])
                    Fake.extra[(((const DWORD *)p)[0] - 1) % 3] = ((const DWORD *)p)[1];
                else
                    Fake.target = ((const DWORD *)p)[1];
                p += 8;
                break;
            case D3DDP2OP_SETDEPTHSTENCIL:
                HOST_CHECK(Adapter.level >= 9);
                Fake.depth = *(const DWORD *)p;
                p += 4;
                break;
            case D3DDP2OP_CREATEVERTEXSHADERFUNC:
                if (Fake.fail_vertex)
                    return E_FAIL;
                Fake.vertex_creates++;
                Fake.vertex_handle = ((const DWORD *)p)[0];
                Fake.vertex_size = ((const DWORD *)p)[1];
                memcpy(Fake.vertex_code, p + 8, sizeof(Fake.vertex_code));
                HOST_CHECK(Fake.vertex_handle < 8 && !Fake.vertex_exists[Fake.vertex_handle % 8]);
                Fake.vertex_exists[Fake.vertex_handle % 8] = TRUE;
                p += 8 + Fake.vertex_size;
                break;
            case D3DDP2OP_SETVERTEXSHADERFUNC:
                HOST_CHECK(!*(const DWORD *)p || Fake.vertex_exists[*(const DWORD *)p % 8]);
                p += 4;
                break;
            case D3DDP2OP_DELETEVERTEXSHADERFUNC:
                Fake.vertex_deletes++;
                HOST_CHECK(Fake.vertex_exists[*(const DWORD *)p % 8]);
                Fake.vertex_exists[*(const DWORD *)p % 8] = FALSE;
                p += 4;
                break;
            case D3DDP2OP_CREATEVERTEXSHADERDECL:
                if (Fake.fail_declaration)
                    return E_FAIL;
                if (Fake.refuse_elements && ((const DWORD *)p)[1] > 1
                        && ((const D3DVERTEXELEMENT9 *)(p + 8))[1].Type == Fake.refuse_elements)
                {
                    Fake.refusals++;
                    return E_FAIL;
                }
                Fake.declaration_creates++;
                Fake.declaration = ((const DWORD *)p)[0];
                Fake.declaration_count = ((const DWORD *)p)[1];
                memcpy(&Fake.element, p + 8, sizeof(Fake.element));
                HOST_CHECK((Fake.declaration & 1) && Fake.declaration < 512 && !Fake.declaration_exists[Fake.declaration % 512]);
                Fake.declaration_exists[Fake.declaration % 512] = TRUE;
                p += 8 + Fake.declaration_count * sizeof(D3DVERTEXELEMENT9);
                break;
            case D3DDP2OP_CREATEVERTEXSHADER:
                HOST_CHECK(Adapter.level == 8);
                if (Fake.refuse_elements && ((const DWORD *)p)[3 + 0] == 0x20000000
                        && ((const DWORD *)p)[4] >> 16 == Fake.refuse_elements)
                {
                    Fake.refusals++;
                    return E_FAIL;
                }
                if (Fake.fail_vertex)
                    return E_FAIL;
                Fake.declaration_creates++;
                Fake.declaration = ((const DWORD *)p)[0];
                memcpy(Fake.declared_sizes, p + 4, sizeof(Fake.declared_sizes));
                HOST_CHECK(Fake.declared_sizes[0] == sizeof(Fake.declared_tokens));
                HOST_CHECK(Fake.declared_sizes[1] == sizeof(Fake.declared_code));
                memcpy(Fake.declared_tokens, p + 12, sizeof(Fake.declared_tokens));
                memcpy(Fake.declared_code, p + 24, sizeof(Fake.declared_code));
                HOST_CHECK((Fake.declaration & 1) && Fake.declaration < 512 && !Fake.declaration_exists[Fake.declaration % 512]);
                Fake.declaration_exists[Fake.declaration % 512] = TRUE;
                p += 12 + sizeof(Fake.declared_tokens) + sizeof(Fake.declared_code);
                break;
            case D3DDP2OP_SETSTREAMSOURCE:
                HOST_CHECK(((const DWORD *)p)[0] < XDDM_SOURCES);
                Fake.sources[((const DWORD *)p)[0]].buffer = ((const DWORD *)p)[1];
                Fake.sources[((const DWORD *)p)[0]].offset = 0;
                Fake.sources[((const DWORD *)p)[0]].stride = ((const DWORD *)p)[2];
                p += 12;
                break;
            case D3DDP2OP_SETSTREAMSOURCE2:
                HOST_CHECK(Adapter.level >= 9 && ((const DWORD *)p)[0] < XDDM_SOURCES);
                HOST_CHECK(Kernel.info.caps.DevCaps2 & D3DDEVCAPS2_STREAMOFFSET);
                memcpy(&Fake.sources[((const DWORD *)p)[0]], p + 4, 12);
                p += 16;
                break;
            case D3DDP2OP_SETSTREAMSOURCEFREQ:
                HOST_CHECK(Adapter.level >= 9 && ((const DWORD *)p)[0] < XDDM_SOURCES);
                Fake.sources[((const DWORD *)p)[0]].divider = ((const DWORD *)p)[1];
                p += 8;
                break;
            case D3DDP2OP_SETINDICES:
                Fake.index_id = ((const DWORD *)p)[0];
                Fake.index_size = ((const DWORD *)p)[1];
                p += 8;
                break;
            case D3DDP2OP_DRAWPRIMITIVE:
            {
                D3DHAL_DP2DRAWINDEXEDPRIMITIVE plain = {0};

                plain.primType = ((const D3DHAL_DP2DRAWPRIMITIVE *)p)->primType;
                plain.StartIndex = ((const D3DHAL_DP2DRAWPRIMITIVE *)p)->VStart;
                plain.PrimitiveCount = ((const D3DHAL_DP2DRAWPRIMITIVE *)p)->PrimitiveCount;
                record_draw(&plain, FALSE);
                p += sizeof(D3DHAL_DP2DRAWPRIMITIVE);
                break;
            }
            case D3DDP2OP_TRIANGLELIST:
            case D3DDP2OP_LINELIST:
            case D3DDP2OP_INDEXEDTRIANGLELIST2:
            {
                struct buffer_record *record = &Fake.records[Fake.buffer_draws++ % ARRAY_SIZE(Fake.records)];
                BOOL indexed = command->bCommand == D3DDP2OP_INDEXEDTRIANGLELIST2;
                DWORD first = *(const WORD *)p + (indexed ? ((const WORD *)p)[1] : 0);

                HOST_CHECK(Adapter.level == 7 && batch->buffer && !batch->vertices && first < batch->vertex_count);
                HOST_CHECK(batch->vertex_offset + batch->vertex_count * batch->stride <= batch->buffer->size);
                memset(record, 0, sizeof(*record));
                record->format = batch->fvf;
                record->draw.PrimitiveCount = command->wStateCount;
                memcpy(&record->vertex, driver_buffer(batch->buffer->id)->data + batch->vertex_offset + first * batch->stride, 4);
                p += 2 + (indexed ? 6 * command->wStateCount : 0);
                break;
            }
            case D3DDP2OP_DRAWINDEXEDPRIMITIVE:
                record_draw((const D3DHAL_DP2DRAWINDEXEDPRIMITIVE *)p, TRUE);
                p += sizeof(D3DHAL_DP2DRAWINDEXEDPRIMITIVE);
                break;
            case D3DDP2OP_SETVERTEXSHADERDECL:
                HOST_CHECK(Adapter.level >= 9);
                HOST_CHECK(!(*(const DWORD *)p & 1) || Fake.declaration_exists[*(const DWORD *)p % 512]);
                Fake.format = *(const DWORD *)p;
                p += 4;
                break;
            case D3DDP2OP_SETVERTEXSHADER:
                Fake.format = *(const DWORD *)p;
                HOST_CHECK(Adapter.level == 8);
                HOST_CHECK(!(*(const DWORD *)p & 1) || Fake.declaration_exists[*(const DWORD *)p % 512]);
                p += 4;
                break;
            case D3DDP2OP_DELETEVERTEXSHADER:
                HOST_CHECK(Adapter.level == 8);
            case D3DDP2OP_DELETEVERTEXSHADERDECL:
                Fake.declaration_deletes++;
                Fake.deleted_declaration = *(const DWORD *)p;
                HOST_CHECK(Fake.declaration_exists[Fake.deleted_declaration % 512]);
                Fake.declaration_exists[Fake.deleted_declaration % 512] = FALSE;
                p += 4;
                break;
            case D3DDP2OP_CREATEPIXELSHADER:
                if (Fake.fail_shader)
                    return E_FAIL;
                Fake.shader_creates++;
                Fake.shader_handle = ((const DWORD *)p)[0];
                Fake.shader_size = ((const DWORD *)p)[1];
                Fake.shader_code = ((const DWORD *)p)[2];
                HOST_CHECK(Fake.shader_handle < 8 && !Fake.shader_exists[Fake.shader_handle]);
                Fake.shader_exists[Fake.shader_handle % 8] = TRUE;
                p += 8 + Fake.shader_size;
                break;
            case D3DDP2OP_SETPIXELSHADER:
                HOST_CHECK(!*(const DWORD *)p || Fake.shader_exists[*(const DWORD *)p % 8]);
                p += 4;
                break;
            case D3DDP2OP_DELETEPIXELSHADER:
                Fake.shader_deletes++;
                Fake.deleted_handle = *(const DWORD *)p;
                HOST_CHECK(Fake.shader_exists[Fake.deleted_handle % 8]);
                Fake.shader_exists[Fake.deleted_handle % 8] = FALSE;
                p += 4;
                break;
            default:
                HOST_CHECK_MSG(FALSE, "command %u\n", command->bCommand);
                return E_FAIL;
        }
    }
    if (Fake.fail_submit)
        return E_FAIL;
    if (Fake.answers)
    {
        const struct xddm_context *object = context;
        unsigned int i;

        for (i = 1; i < 8; ++i)
        {
            if (Fake.query_types[i])
                object->response(object->response_owner, i, &Fake.answer, sizeof(Fake.answer) - Fake.short_answer);
        }
        object->response(object->response_owner, 99, &Fake.answer, sizeof(Fake.answer));
    }
    return DD_OK;
}

void xddm_state_apply(struct xddm_draw_state *draw, struct xddm_stream *stream)
{
    Fake.draw = *draw;
    if (draw->pixel)
    {
        Fake.pixel = *draw->pixel;
        xddm_stream_shader(stream, XDDM_PIXEL_SHADER, draw->pixel->handle);
    }
    HOST_CHECK(!draw->vertex == !draw->layout && !(draw->vertex && draw->program));
    if (draw->vertex)
    {
        Fake.vertex = *draw->vertex;
        Fake.layout = *draw->layout;
        HOST_CHECK(Fake.layout.handle < 512 && Fake.declaration_exists[Fake.layout.handle % 512]);
        HOST_CHECK(draw->level >= 9 || draw->vertex->handle == draw->layout->handle);
        xddm_stream_shader(stream, XDDM_VERTEX_SHADER, draw->vertex->handle);
    }
    draw->setup.instance = draw->instance;
    draw->setup.hardware = Fake.hardware || draw->layout;
    draw->setup.point_size = Fake.hardware && draw->level >= 8;
    xddm_stream_targets(stream, draw->colour, draw->depth);
    if (draw->level >= 9)
    {
        xddm_stream_extra_target(stream, 1, draw->extra_targets[0]);
        xddm_stream_extra_target(stream, 2, draw->extra_targets[1]);
    }
    xddm_stream_stage_state(stream, 0, 0, draw->textures[0].id);
}

struct xddm_program *xddm_program_create(const struct wined3d_shader_frontend *frontend, const DWORD *code, size_t size)
{
    HOST_CHECK(frontend == &sm1_shader_frontend && size == 8);
    if (code[1] == 0xbad)
        return NULL;
    Fake.programs++;
    return malloc(1);
}

size_t xddm_program_code(const struct xddm_program *program, const DWORD *code, size_t size, BOOL declare, DWORD *out)
{
    HOST_CHECK(program && size == 8 && !declare == (Adapter.level < 9));
    if (!declare)
    {
        if (out)
        {
            out[0] = code[0];
            out[1] = 0xbc1;
        }
        return size;
    }
    if (out)
    {
        out[0] = code[0];
        out[1] = 0xdc1;
        out[2] = code[1];
    }
    return size + 4;
}

BOOL xddm_vertex_layout_init(struct xddm_vertex_layout *layout, const struct xddm_program *program,
        const struct wined3d_stream_info *stream_info, DWORD type_caps)
{
    HOST_CHECK(program && stream_info == &Device.n.context_no3d.stream_info);
    if (Adapter.level >= 9)
        HOST_CHECK(type_caps == Kernel.info.caps.DeclTypes);
    else
        HOST_CHECK(type_caps == (Kernel.info.caps.VertexProcessingCaps & D3DVTXPCAPS_NO_VSDT_UBYTE4 ? 0 : D3DDTCAPS_UBYTE4));
    memset(layout, 0, sizeof(*layout));
    layout->count = 2 - Fake.layout_count;
    layout->stride = 20;
    layout->elements[1].Offset = Fake.layout_kind;
    layout->sizes[0] = 5 + (Fake.layout_kind & 1);
    return !Fake.layout_fails;
}

BOOL xddm_vertex_layout_direct(struct xddm_vertex_layout *layout, const struct xddm_program *program,
        const struct wined3d_stream_info *stream_info, const struct wined3d_stream_state *streams, DWORD type_caps,
        BOOL point_size)
{
    HOST_CHECK(stream_info == &Device.n.context_no3d.stream_info && streams == State->streams);
    if (Adapter.level >= 9)
        HOST_CHECK(type_caps == Kernel.info.caps.DeclTypes);
    else
        HOST_CHECK(type_caps == (Kernel.info.caps.VertexProcessingCaps & D3DVTXPCAPS_NO_VSDT_UBYTE4 ? 0 : D3DDTCAPS_UBYTE4));
    HOST_CHECK(point_size == (!program && Adapter.level >= 8));
    *layout = Fake.direct_layout;
    return Fake.direct;
}

unsigned int xddm_vertex_layout_tokens(const struct xddm_vertex_layout *layout, DWORD *tokens, unsigned int capacity)
{
    HOST_CHECK(capacity >= XDDM_LAYOUT_TOKENS);
    tokens[0] = 0x20000000;
    tokens[1] = layout->elements[1].Offset | layout->elements[1].Type << 16;
    tokens[2] = 0xffffffff;
    return Fake.tokens_fail ? 0 : 3;
}

void xddm_program_destroy(struct xddm_program *program)
{
    if (program)
        Fake.programs--;
    free(program);
}

const struct wined3d_shader_frontend sm1_shader_frontend;

static void none_precompile(void *priv, struct wined3d_shader *shader) { }
static void none_destroy(struct wined3d_shader *shader) { }
static void none_caps(const struct wined3d_adapter *adapter, struct shader_caps *caps) { memset(caps, 0, sizeof(*caps)); }

const struct wined3d_shader_backend_ops none_shader_backend =
{
    .shader_precompile = none_precompile,
    .shader_destroy = none_destroy,
    .shader_get_caps = none_caps,
};

static HRESULT draw_vertices(struct xddm_vertex_pipe *pipe, const struct xddm_vertex_setup *setup,
        struct xddm_stream *stream, enum xddm_primitive primitive, unsigned int start, unsigned int count,
        const void *indices, unsigned int index_size, int base_vertex)
{
    Fake.instances[Fake.draws % ARRAY_SIZE(Fake.instances)] = setup->instance;
    Fake.draws++;
    return DD_OK;
}

HRESULT xddm_vertex_draw(struct xddm_vertex_pipe *pipe, const struct xddm_vertex_setup *setup,
        struct xddm_stream *stream, enum xddm_primitive primitive, unsigned int start, unsigned int count,
        const void *indices, unsigned int index_size, int base_vertex)
{
    HOST_CHECK(!"the chosen version draws");
    return draw_vertices(pipe, setup, stream, primitive, start, count, indices, index_size, base_vertex);
}

xddm_vertex_draw_func xddm_vertex_select(void)
{
    Fake.selects++;
    return draw_vertices;
}

void context_update_stream_info(struct wined3d_context *context, const struct wined3d_state *state)
{
}

static const struct wined3d_format *format_of(enum wined3d_format_id id);

HRESULT wined3d_buffer_xddm_init(struct wined3d_buffer *buffer, struct wined3d_device *device,
        const struct wined3d_buffer_desc *desc, const struct wined3d_sub_resource_data *data,
        void *parent, const struct wined3d_parent_ops *parent_ops)
{
    HRESULT hr;

    if (!desc->byte_width)
        return E_INVALIDARG;
    if (FAILED(hr = resource_init(&buffer->resource, device, WINED3D_RTYPE_BUFFER, format_of(WINED3DFMT_R8_UNORM),
            WINED3D_MULTISAMPLE_NONE, 0, desc->usage, desc->bind_flags, desc->access, desc->byte_width, 1, 1,
            desc->byte_width, parent, parent_ops, NULL)))
        return hr;
    if (!wined3d_resource_prepare_sysmem(&buffer->resource))
        return E_OUTOFMEMORY;
    if (data)
        memcpy(buffer->resource.heap_memory, data->data, desc->byte_width);
    return WINED3D_OK;
}

void wined3d_buffer_cleanup(struct wined3d_buffer *buffer)
{
    resource_cleanup(&buffer->resource);
}

void *wined3d_buffer_load_sysmem(struct wined3d_buffer *buffer, struct wined3d_context *context)
{
    return buffer;
}

void wined3d_cs_destroy_object(struct wined3d_cs *cs, void (*callback)(void *object), void *object)
{
    callback(object);
}

void wined3d_cs_init_object(struct wined3d_cs *cs, void (*callback)(void *object), void *object)
{
    callback(object);
}

void wined3d_swapchain_present_gdi(struct wined3d_swapchain *swapchain, struct wined3d_context *context,
        const RECT *src_rects, const RECT *dst_rects, unsigned int rect_count,
        const RECT *scroll_rect, const POINT *scroll_offset)
{
    Fake.gdi_presents++;
}

void context_resource_released(const struct wined3d_device *device, struct wined3d_resource *resource)
{
}

static struct wined3d_context *acquire(struct wined3d_device *device, struct wined3d_texture *texture, unsigned int idx)
{
    return &Device.n.context_no3d;
}

static void release(struct wined3d_context *context)
{
}

static struct
{
    unsigned int clears, blits, rects;
    uint32_t flags;
} Cpu;

static void cpu_clear(struct wined3d_blitter *blitter, struct wined3d_device *device, unsigned int rt_count,
        const struct wined3d_fb_state *fb, unsigned int rect_count, const RECT *clear_rects, const RECT *draw_rect,
        uint32_t flags, const struct wined3d_color *colour, float depth, unsigned int stencil)
{
    Cpu.clears++;
    Cpu.rects = rect_count;
    Cpu.flags = flags;
}

static DWORD cpu_blit(struct wined3d_blitter *blitter, enum wined3d_blit_op op, struct wined3d_context *context,
        struct wined3d_texture *src_texture, unsigned int src_idx, DWORD src_location, const RECT *src_rect,
        struct wined3d_texture *dst_texture, unsigned int dst_idx, DWORD dst_location, const RECT *dst_rect,
        const struct wined3d_color_key *colour_key, enum wined3d_texture_filter_type filter,
        const struct wined3d_format *resolve_format)
{
    Cpu.blits++;
    return dst_location;
}

static const struct wined3d_blitter_ops cpu_ops = { NULL, cpu_clear, cpu_blit };
static struct wined3d_blitter CpuBlitter = { &cpu_ops, NULL };
static struct xddm_blitter Blitter;

static HRESULT CDECL sub_resource_created(struct wined3d_device_parent *parent, enum wined3d_resource_type type,
        struct wined3d_texture *texture, unsigned int idx, void **out, const struct wined3d_parent_ops **ops)
{
    *out = NULL;
    *ops = &wined3d_null_parent_ops;
    return WINED3D_OK;
}

static void CDECL parent_destroyed(void *parent)
{
}

static const struct wined3d_device_parent_ops parent_ops = { .texture_sub_resource_created = sub_resource_created };
static struct wined3d_device_parent Parent = { &parent_ops };
const struct wined3d_parent_ops wined3d_null_parent_ops = { parent_destroyed };

ULONG CDECL wined3d_device_incref(struct wined3d_device *device)
{
    return 1;
}

ULONG CDECL wined3d_device_decref(struct wined3d_device *device)
{
    return 1;
}

void device_resource_add(struct wined3d_device *device, struct wined3d_resource *resource)
{
    list_add_head(&device->resources, &resource->resource_list_entry);
}

void device_resource_released(struct wined3d_device *device, struct wined3d_resource *resource)
{
    list_remove(&resource->resource_list_entry);
}

static UINT CardMemory = UINT_MAX;

UINT CDECL wined3d_device_get_available_texture_mem(const struct wined3d_device *device)
{
    return CardMemory == UINT_MAX ? UINT_MAX : CardMemory - device->adapter->vram_bytes_used;
}

UINT64 adapter_adjust_memory(struct wined3d_adapter *adapter, INT64 amount)
{
    return adapter->vram_bytes_used += amount;
}

static RECT Region[2];
static unsigned int RegionCount;
static POINT Origin;

HRGN WINAPI CreateRectRgn(INT left, INT top, INT right, INT bottom)
{
    return (HRGN)1;
}

INT WINAPI GetRandomRgn(HDC dc, HRGN region, INT code)
{
    HOST_CHECK(code == SYSRGN);
    return 1;
}

DWORD WINAPI GetRegionData(HRGN region, DWORD size, RGNDATA *data)
{
    if (data)
    {
        data->rdh.nCount = RegionCount;
        memcpy(data->Buffer, Region, RegionCount * sizeof(RECT));
    }
    return sizeof(RGNDATAHEADER) + RegionCount * sizeof(RECT);
}

BOOL WINAPI ClientToScreen(HWND window, POINT *point)
{
    point->x += Origin.x;
    point->y += Origin.y;
    return TRUE;
}

BOOL WINAPI DeleteObject(HGDIOBJ object)
{
    return TRUE;
}

BOOL WINAPI SetRect(RECT *rect, INT left, INT top, INT right, INT bottom)
{
    rect->left = left;
    rect->top = top;
    rect->right = right;
    rect->bottom = bottom;
    return TRUE;
}

BOOL WINAPI IntersectRect(RECT *out, const RECT *a, const RECT *b)
{
    out->left = max(a->left, b->left);
    out->top = max(a->top, b->top);
    out->right = min(a->right, b->right);
    out->bottom = min(a->bottom, b->bottom);
    return out->left < out->right && out->top < out->bottom;
}

BOOL WINAPI IsRectEmpty(const RECT *rect)
{
    return rect->left >= rect->right || rect->top >= rect->bottom;
}

static struct xddm_format Formats[] =
{
    { D3DFMT_R5G6B5, D3DFORMAT_OP_TEXTURE | D3DFORMAT_OP_OFFSCREEN_RENDERTARGET | D3DFORMAT_OP_CUBETEXTURE },
    { D3DFMT_A8R8G8B8, D3DFORMAT_OP_TEXTURE | D3DFORMAT_OP_SAME_FORMAT_UP_TO_ALPHA_RENDERTARGET | D3DFORMAT_OP_NOFILTER
            | D3DFORMAT_OP_SRGBREAD | D3DFORMAT_OP_SRGBWRITE },
    { D3DFMT_X8R8G8B8, D3DFORMAT_OP_SAME_FORMAT_RENDERTARGET | D3DFORMAT_OP_NOALPHABLEND },
    { D3DFMT_A4R4G4B4, D3DFORMAT_OP_TEXTURE | D3DFORMAT_OP_VOLUMETEXTURE },
    { D3DFMT_DXT1, D3DFORMAT_OP_TEXTURE },
    { D3DFMT_D16, D3DFORMAT_OP_ZSTENCIL },
    { D3DFMT_D24S8, D3DFORMAT_OP_ZSTENCIL | D3DFORMAT_OP_ZSTENCIL_WITH_ARBITRARY_COLOR_DEPTH },
    { D3DFMT_R32F, D3DFORMAT_OP_TEXTURE | D3DFORMAT_OP_CUBETEXTURE | D3DFORMAT_OP_VERTEXTEXTURE },
};

static void setup(unsigned int level)
{
    HOST_CHECK(Fake.resources == 0 && Fake.contexts == 0);
    memset(&Fake, 0, sizeof(Fake));
    memset(&Cpu, 0, sizeof(Cpu));
    free(Adapter.a.formats);
    free(Device.vertices);
    memset(&Kernel, 0, sizeof(Kernel));
    memset(&Adapter, 0, sizeof(Adapter));
    memset(&Device, 0, sizeof(Device));
    memset(&Cs, 0, sizeof(Cs));

    Kernel.info.level = level;
    Kernel.info.usable = TRUE;
    Kernel.info.width = SCREEN_WIDTH;
    Kernel.info.height = SCREEN_HEIGHT;
    Kernel.info.display_format = D3DFMT_R5G6B5;
    Kernel.info.formats = Formats;
    Kernel.info.format_count = ARRAY_SIZE(Formats);
    Kernel.info.caps1 = DDCAPS_BLT | DDCAPS_COLORKEY;
    Kernel.info.colour_key_caps = DDCKEYCAPS_SRCBLT;
    Kernel.info.caps.MaxTextureWidth = 1024;
    Kernel.info.caps.MaxTextureHeight = 512;
    Kernel.info.caps.MaxTextureBlendStages = 2;
    Kernel.info.caps.MaxSimultaneousTextures = 2;
    Kernel.info.caps.MaxVolumeExtent = 64;

    Adapter.kernel = &Kernel;
    Adapter.level = level;
    HOST_CHECK(wined3d_adapter_xddm_init_format_info(&Adapter.a, describe_format));
    init_d3d_info(&Adapter, 0);
    init_shader_ops(&Adapter);
    Adapter.ops.adapter_acquire_context = acquire;
    Adapter.ops.adapter_release_context = release;
    Adapter.ops.adapter_draw_primitive = adapter_xddm_draw_primitive;
    Adapter.a.adapter_ops = &Adapter.ops;

    list_init(&Device.textures);
    list_init(&Device.buffers);
    list_init(&Device.shaders[XDDM_PIXEL_SHADER]);
    list_init(&Device.shaders[XDDM_VERTEX_SHADER]);
    list_init(&Device.declarations);
    list_init(&Device.queries);
    wine_rb_init(&Device.patches, compare_patches);
    list_init(&Device.n.d.resources);
    Device.kernel = &Kernel;
    Device.n.d.adapter = &Adapter.a;
    Device.n.d.wined3d = &Wined3d;
    Device.n.d.cs = &Cs;
    Device.n.d.device_parent = &Parent;
    Device.n.d.surface_alignment = 4;
    Device.n.d.d3d_initialized = TRUE;
    Device.n.d.push_constants[WINED3D_PUSH_CONSTANTS_VS_FFP] = (void *)1;
    Device.n.d.push_constants[WINED3D_PUSH_CONSTANTS_PS_FFP] = (void *)1;
    Device.n.context_no3d.device = &Device.n.d;
    Device.n.context_no3d.d3d_info = &Adapter.a.d3d_info;
    Cs.c.device = &Device.n.d;
    Blitter.b.ops = &xddm_blitter_ops;
    Blitter.b.next = &CpuBlitter;
    Blitter.device = &Device;
    Device.n.d.blitter = &Blitter.b;
}

static unsigned int Accounting = WINED3DUSAGE_VIDMEM_ACCOUNTING;
static unsigned int Depth = 1, Layers = 1, Quality;
static enum wined3d_multisample_type Samples;

static HRESULT create(enum wined3d_format_id format, unsigned int bind, unsigned int usage, unsigned int width,
        unsigned int height, unsigned int levels, struct wined3d_texture **texture)
{
    struct wined3d_resource_desc desc;

    memset(&desc, 0, sizeof(desc));
    desc.resource_type = Depth > 1 ? WINED3D_RTYPE_TEXTURE_3D : WINED3D_RTYPE_TEXTURE_2D;
    desc.multisample_type = Samples;
    desc.multisample_quality = Quality;
    desc.format = format;
    desc.usage = usage | Accounting;
    desc.bind_flags = bind;
    desc.access = WINED3D_RESOURCE_ACCESS_GPU | (usage & WINED3DUSAGE_MANAGED
            ? WINED3D_RESOURCE_ACCESS_CPU | WINED3D_RESOURCE_ACCESS_MAP_R | WINED3D_RESOURCE_ACCESS_MAP_W : 0);
    desc.width = width;
    desc.height = height;
    desc.depth = Depth;
    *texture = NULL;
    return adapter_xddm_create_texture(&Device.n.d, &desc, Layers, levels, 0, &Parent, &wined3d_null_parent_ops, texture);
}

static struct wined3d_texture *make(enum wined3d_format_id format, unsigned int bind, unsigned int usage,
        unsigned int width, unsigned int height, unsigned int levels)
{
    struct wined3d_texture *texture;

    HOST_CHECK(create(format, bind, usage, width, height, levels, &texture) == WINED3D_OK);
    if (!texture)
        exit(1);
    return texture;
}

static void finish(void)
{
    struct wined3d_resource *resource, *next;

    LIST_FOR_EACH_ENTRY_SAFE(resource, next, &Device.n.d.resources, struct wined3d_resource, resource_list_entry)
        adapter_xddm_destroy_texture(texture_from_resource(resource));
    release_everything(&Device);
    HOST_CHECK(Fake.resources == 0);
    HOST_CHECK(Fake.contexts == 0 && !Mutex);
    HOST_CHECK(!Fake.exclusive);
    HOST_CHECK(list_empty(&Device.textures));
}

static struct wined3d_context *context(void)
{
    return &Device.n.context_no3d;
}

static BYTE *memory(struct wined3d_texture *texture, unsigned int idx)
{
    struct wined3d_texture_xddm *t = texture_xddm(texture);

    return fake_resource(t->storage->resource)->memory[t->base + idx];
}

static DWORD surface_id(struct wined3d_texture *texture)
{
    return texture_surface(texture_xddm(texture), 0)->id;
}

static struct wined3d_rendertarget_view view_of(struct wined3d_texture *texture)
{
    struct wined3d_rendertarget_view view;

    memset(&view, 0, sizeof(view));
    view.resource = &texture->resource;
    view.format = texture->resource.format;
    view.width = texture->resource.width;
    view.height = texture->resource.height;
    view.layer_count = 1;
    return view;
}

static const struct wined3d_format *format_of(enum wined3d_format_id id)
{
    return wined3d_get_format(&Adapter.a, id, 0);
}

static void test_formats(void)
{
    const struct wined3d_format *r5, *x8, *a8, *d16, *d24, *a4;

    setup(7);
    r5 = format_of(WINED3DFMT_B5G6R5_UNORM);
    x8 = format_of(WINED3DFMT_B8G8R8X8_UNORM);
    a8 = format_of(WINED3DFMT_B8G8R8A8_UNORM);
    a4 = format_of(WINED3DFMT_B4G4R4A4_UNORM);
    d16 = format_of(WINED3DFMT_D16_UNORM);
    d24 = format_of(WINED3DFMT_D24_UNORM_S8_UINT);

    HOST_CHECK(r5->caps[WINED3D_GL_RES_TYPE_TEX_2D] & WINED3D_FORMAT_CAP_TEXTURE);
    HOST_CHECK(r5->caps[WINED3D_GL_RES_TYPE_TEX_2D] & WINED3D_FORMAT_CAP_FILTERING);
    HOST_CHECK(r5->caps[WINED3D_GL_RES_TYPE_TEX_2D] & WINED3D_FORMAT_CAP_POSTPIXELSHADER_BLENDING);
    HOST_CHECK(r5->caps[WINED3D_GL_RES_TYPE_TEX_CUBE] & WINED3D_FORMAT_CAP_TEXTURE);
    HOST_CHECK(!(a8->caps[WINED3D_GL_RES_TYPE_TEX_2D] & WINED3D_FORMAT_CAP_FILTERING));
    HOST_CHECK(a8->caps[WINED3D_GL_RES_TYPE_BUFFER] & WINED3D_FORMAT_CAP_VERTEX_ATTRIBUTE);
    HOST_CHECK(!(x8->caps[WINED3D_GL_RES_TYPE_TEX_2D] & WINED3D_FORMAT_CAP_TEXTURE));
    HOST_CHECK(x8->caps[WINED3D_GL_RES_TYPE_RB] & WINED3D_FORMAT_CAP_RENDERTARGET);
    HOST_CHECK(!(x8->caps[WINED3D_GL_RES_TYPE_RB] & WINED3D_FORMAT_CAP_POSTPIXELSHADER_BLENDING));
    HOST_CHECK(d16->caps[WINED3D_GL_RES_TYPE_TEX_2D] & WINED3D_FORMAT_CAP_DEPTH_STENCIL);
    HOST_CHECK(!(d16->caps[WINED3D_GL_RES_TYPE_TEX_2D] & WINED3D_FORMAT_CAP_TEXTURE));
    HOST_CHECK(!a4->caps[WINED3D_GL_RES_TYPE_TEX_3D]);
    HOST_CHECK(!format_of(WINED3DFMT_DXT3)->caps[WINED3D_GL_RES_TYPE_TEX_2D]);

    HOST_CHECK(adapter_xddm_check_format(&Adapter.a, x8, r5, NULL));
    HOST_CHECK(adapter_xddm_check_format(&Adapter.a, x8, a8, NULL));
    HOST_CHECK(!adapter_xddm_check_format(&Adapter.a, r5, a8, NULL));
    HOST_CHECK(adapter_xddm_check_format(&Adapter.a, x8, x8, NULL));
    HOST_CHECK(!adapter_xddm_check_format(&Adapter.a, r5, x8, NULL));
    HOST_CHECK(!adapter_xddm_check_format(&Adapter.a, r5, a4, NULL));
    HOST_CHECK(adapter_xddm_check_format(&Adapter.a, r5, r5, d16));
    HOST_CHECK(!adapter_xddm_check_format(&Adapter.a, x8, x8, d16));
    HOST_CHECK(adapter_xddm_check_format(&Adapter.a, r5, r5, d24));
    HOST_CHECK(!adapter_xddm_check_format(&Adapter.a, r5, r5, a4));
    finish();

    setup(8);
    HOST_CHECK(format_of(WINED3DFMT_B4G4R4A4_UNORM)->caps[WINED3D_GL_RES_TYPE_TEX_3D] & WINED3D_FORMAT_CAP_TEXTURE);
    a8 = format_of(WINED3DFMT_B8G8R8A8_UNORM);
    HOST_CHECK(!(a8->caps[WINED3D_GL_RES_TYPE_TEX_2D] & (WINED3D_FORMAT_CAP_SRGB_READ | WINED3D_FORMAT_CAP_SRGB_WRITE)));
    finish();

    setup(9);
    r5 = format_of(WINED3DFMT_B5G6R5_UNORM);
    a8 = format_of(WINED3DFMT_B8G8R8A8_UNORM);
    HOST_CHECK(a8->caps[WINED3D_GL_RES_TYPE_TEX_2D] & WINED3D_FORMAT_CAP_SRGB_READ);
    HOST_CHECK(a8->caps[WINED3D_GL_RES_TYPE_TEX_2D] & WINED3D_FORMAT_CAP_SRGB_WRITE);
    HOST_CHECK(!(a8->caps[WINED3D_GL_RES_TYPE_TEX_2D] & WINED3D_FORMAT_CAP_VTF));
    HOST_CHECK(!(r5->caps[WINED3D_GL_RES_TYPE_TEX_2D] & (WINED3D_FORMAT_CAP_SRGB_READ | WINED3D_FORMAT_CAP_SRGB_WRITE)));
    HOST_CHECK(r5->caps[WINED3D_GL_RES_TYPE_TEX_2D] & WINED3D_FORMAT_CAP_GEN_MIPMAP);
    HOST_CHECK(r5->caps[WINED3D_GL_RES_TYPE_TEX_CUBE] & WINED3D_FORMAT_CAP_GEN_MIPMAP);
    HOST_CHECK(!(format_of(WINED3DFMT_DXT1)->caps[WINED3D_GL_RES_TYPE_TEX_2D] & WINED3D_FORMAT_CAP_GEN_MIPMAP));
    HOST_CHECK(!(format_of(WINED3DFMT_D16_UNORM)->caps[WINED3D_GL_RES_TYPE_TEX_2D] & WINED3D_FORMAT_CAP_GEN_MIPMAP));
    finish();
}

static void test_caps(void)
{
    struct wined3d_caps caps;

    setup(7);
    Kernel.info.caps.TextureCaps = D3DPTEXTURECAPS_POW2 | D3DPTEXTURECAPS_VOLUMEMAP;
    Kernel.info.caps.RasterCaps = D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_SCISSORTEST;
    Kernel.info.caps.DevCaps = D3DDEVCAPS_TEXTURENONLOCALVIDMEM;
    Kernel.info.caps.PixelShaderVersion = D3DPS_VERSION(1, 1);
    init_d3d_info(&Adapter, 0);
    HOST_CHECK(!Adapter.a.d3d_info.unconditional_npot);
    memset(&caps, 0, sizeof(caps));
    caps.DevCaps = WINED3DDEVCAPS_HWTRANSFORMANDLIGHT | WINED3DDEVCAPS_PUREDEVICE | WINED3DDEVCAPS_HWRASTERIZATION;
    adapter_xddm_get_wined3d_caps(&Adapter.a, &caps);
    HOST_CHECK(caps.DevCaps == (WINED3DDEVCAPS_HWRASTERIZATION | D3DDEVCAPS_TEXTURENONLOCALVIDMEM));
    HOST_CHECK(caps.TextureCaps == D3DPTEXTURECAPS_POW2);
    HOST_CHECK(caps.RasterCaps == (D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_FOGVERTEX));
    HOST_CHECK(caps.MaxTextureWidth == 1024 && caps.MaxTextureHeight == 512);
    HOST_CHECK(caps.MaxVolumeExtent == 0 && !(caps.PixelShaderVersion & 0xffff));
    HOST_CHECK(caps.MaxActiveLights == 8 && caps.MaxUserClipPlanes == 6);

    Kernel.info.caps.DevCaps = D3DDEVCAPS_HWTRANSFORMANDLIGHT;
    adapter_xddm_get_wined3d_caps(&Adapter.a, &caps);
    HOST_CHECK(caps.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT);
    Kernel.info.caps.PrimitiveMiscCaps = 0xffffffff;
    adapter_xddm_get_wined3d_caps(&Adapter.a, &caps);
    HOST_CHECK(caps.PrimitiveMiscCaps == (D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW
            | D3DPMISCCAPS_CULLCCW | D3DPMISCCAPS_CLIPTLVERTS));
    finish();

    setup(8);
    Kernel.info.caps.PrimitiveMiscCaps = 0xffffffff;
    adapter_xddm_get_wined3d_caps(&Adapter.a, &caps);
    HOST_CHECK(caps.PrimitiveMiscCaps == (D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW
            | D3DPMISCCAPS_CULLCCW | D3DPMISCCAPS_CLIPTLVERTS | D3DPMISCCAPS_COLORWRITEENABLE | D3DPMISCCAPS_TSSARGTEMP
            | D3DPMISCCAPS_BLENDOP));
    HOST_CHECK(caps.NumSimultaneousRTs == 1 && (caps.Caps2 & WINED3DCAPS2_CANGENMIPMAP));
    finish();
}

static void test_level9_caps(void)
{
    const struct wined3d_d3d_limits *limits = &Adapter.a.d3d_info.limits;
    struct shader_caps shader;
    D3DCAPS9 *driver;
    struct wined3d_caps caps;

    setup(9);
    driver = &Kernel.info.caps;
    driver->PrimitiveMiscCaps = 0xffffffff;
    driver->RasterCaps = D3DPRASTERCAPS_SCISSORTEST | D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS | D3DPRASTERCAPS_DEPTHBIAS
            | D3DPRASTERCAPS_MULTISAMPLE_TOGGLE;
    driver->StencilCaps = D3DSTENCILCAPS_KEEP | D3DSTENCILCAPS_TWOSIDED;
    driver->NumSimultaneousRTs = 8;
    driver->PixelShaderVersion = D3DPS_VERSION(3, 0);
    driver->VertexShaderVersion = D3DVS_VERSION(3, 0);
    driver->MaxVertexShaderConst = 300;
    driver->PS20Caps.Caps = 0x15;
    driver->PS20Caps.DynamicFlowControlDepth = 24;
    driver->PS20Caps.NumTemps = 31;
    driver->PS20Caps.StaticFlowControlDepth = 4;
    driver->PS20Caps.NumInstructionSlots = 500;
    driver->MaxPShaderInstructionsExecuted = 1000;
    driver->MaxPixelShader30InstructionSlots = 4000;
    driver->VS20Caps.Caps = 1;
    driver->VS20Caps.DynamicFlowControlDepth = 23;
    driver->VS20Caps.NumTemps = 30;
    driver->VS20Caps.StaticFlowControlDepth = 3;
    driver->MaxVShaderInstructionsExecuted = 2000;
    driver->MaxVertexShader30InstructionSlots = 3000;
    init_d3d_info(&Adapter, 0);
    HOST_CHECK(limits->max_rt_count == 4 && limits->ps_version == 3 && limits->ps_uniform_count == 224);
    HOST_CHECK(limits->ps_1x_minor_version == 4);
    Adapter.shader_ops.shader_get_caps(&Adapter.a, &shader);
    HOST_CHECK(shader.vs_version == 3 && shader.ps_version == 3);
    HOST_CHECK(shader.vs_uniform_count == 256 && shader.ps_uniform_count == 224);
    memset(&caps, 0, sizeof(caps));
    caps.VertexTextureFilterCaps = 1;
    adapter_xddm_get_wined3d_caps(&Adapter.a, &caps);
    HOST_CHECK(caps.PixelShaderVersion == D3DPS_VERSION(3, 0) && caps.NumSimultaneousRTs == 4);
    HOST_CHECK(caps.StencilCaps == (D3DSTENCILCAPS_KEEP | D3DSTENCILCAPS_TWOSIDED));
    HOST_CHECK(caps.RasterCaps == (D3DPRASTERCAPS_SCISSORTEST | D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS
            | D3DPRASTERCAPS_DEPTHBIAS | D3DPRASTERCAPS_FOGVERTEX));
    HOST_CHECK(caps.PrimitiveMiscCaps == (D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW
            | D3DPMISCCAPS_CULLCCW | D3DPMISCCAPS_CLIPTLVERTS | D3DPMISCCAPS_COLORWRITEENABLE | D3DPMISCCAPS_TSSARGTEMP
            | D3DPMISCCAPS_BLENDOP | D3DPMISCCAPS_INDEPENDENTWRITEMASKS | D3DPMISCCAPS_PERSTAGECONSTANT
            | D3DPMISCCAPS_FOGANDSPECULARALPHA | D3DPMISCCAPS_SEPARATEALPHABLEND | D3DPMISCCAPS_MRTINDEPENDENTBITDEPTHS
            | D3DPMISCCAPS_MRTPOSTPIXELSHADERBLENDING | D3DPMISCCAPS_FOGVERTEXCLAMPED));
    HOST_CHECK(caps.PS20Caps.caps == 0x15 && caps.PS20Caps.dynamic_flow_control_depth == 24);
    HOST_CHECK(caps.PS20Caps.temp_count == 31 && caps.PS20Caps.static_flow_control_depth == 4);
    HOST_CHECK(caps.PS20Caps.instruction_slot_count == 500 && caps.MaxPShaderInstructionsExecuted == 1000);
    HOST_CHECK(caps.MaxPixelShader30InstructionSlots == 4000);
    HOST_CHECK(caps.VS20Caps.caps == 1 && caps.VS20Caps.dynamic_flow_control_depth == 23);
    HOST_CHECK(caps.VS20Caps.temp_count == 30 && caps.VS20Caps.static_flow_control_depth == 3);
    HOST_CHECK(caps.MaxVShaderInstructionsExecuted == 2000 && caps.MaxVertexShader30InstructionSlots == 3000);
    HOST_CHECK(!caps.VertexTextureFilterCaps && caps.DeclTypes == 0x33f);

    driver->PixelShaderVersion = D3DPS_VERSION(2, 0);
    driver->VertexShaderVersion = D3DVS_VERSION(1, 1);
    driver->NumSimultaneousRTs = 0;
    driver->MaxVertexShaderConst = 96;
    init_d3d_info(&Adapter, 0);
    HOST_CHECK(limits->max_rt_count == 1 && limits->ps_version == 2 && limits->ps_uniform_count == 32);
    Adapter.shader_ops.shader_get_caps(&Adapter.a, &shader);
    HOST_CHECK(shader.vs_version == 1 && shader.vs_uniform_count == 96);
    memset(&caps, 0, sizeof(caps));
    adapter_xddm_get_wined3d_caps(&Adapter.a, &caps);
    HOST_CHECK(caps.PixelShaderVersion == D3DPS_VERSION(2, 0) && caps.NumSimultaneousRTs == 1);
    HOST_CHECK(caps.PS20Caps.temp_count == 31 && !caps.MaxPixelShader30InstructionSlots);
    HOST_CHECK(!caps.VS20Caps.temp_count && !caps.MaxVertexShader30InstructionSlots);

    driver->PixelShaderVersion = D3DPS_VERSION(1, 3);
    init_d3d_info(&Adapter, 0);
    HOST_CHECK(limits->ps_version == 1 && limits->ps_1x_minor_version == 3 && limits->ps_uniform_count == 8);
    finish();
}

static void test_sizes(void)
{
    const unsigned int sample = WINED3D_BIND_SHADER_RESOURCE;
    struct wined3d_texture *texture;

    setup(7);
    HOST_CHECK(create(WINED3DFMT_B5G6R5_UNORM, sample, 0, 100, 60, 1, &texture) == WINED3D_OK);
    Kernel.info.caps.TextureCaps = D3DPTEXTURECAPS_POW2;
    HOST_CHECK(create(WINED3DFMT_B5G6R5_UNORM, sample, 0, 100, 64, 1, &texture) == WINED3DERR_INVALIDCALL);
    HOST_CHECK(create(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 100, 60, 1, &texture) == WINED3D_OK);
    Kernel.info.caps.TextureCaps |= D3DPTEXTURECAPS_NONPOW2CONDITIONAL;
    HOST_CHECK(create(WINED3DFMT_B5G6R5_UNORM, sample, 0, 100, 64, 1, &texture) == WINED3D_OK);
    HOST_CHECK(create(WINED3DFMT_B5G6R5_UNORM, sample, 0, 100, 64, 2, &texture) == WINED3DERR_INVALIDCALL);
    Kernel.info.caps.TextureCaps = D3DPTEXTURECAPS_SQUAREONLY;
    HOST_CHECK(create(WINED3DFMT_B5G6R5_UNORM, sample, 0, 64, 32, 1, &texture) == WINED3DERR_INVALIDCALL);
    HOST_CHECK(create(WINED3DFMT_B5G6R5_UNORM, sample, 0, 64, 64, 1, &texture) == WINED3D_OK);
    Kernel.info.caps.TextureCaps = 0;
    Kernel.info.caps.MaxTextureAspectRatio = 8;
    HOST_CHECK(create(WINED3DFMT_B5G6R5_UNORM, sample, 0, 256, 32, 1, &texture) == WINED3D_OK);
    HOST_CHECK(create(WINED3DFMT_B5G6R5_UNORM, sample, 0, 256, 16, 1, &texture) == WINED3DERR_INVALIDCALL);
    HOST_CHECK(create(WINED3DFMT_B5G6R5_UNORM, sample, 0, 256, 1024, 1, &texture) == WINED3DERR_INVALIDCALL);
    HOST_CHECK(create(WINED3DFMT_P8_UINT, WINED3D_BIND_RENDER_TARGET, 0, 640, 480, 1, &texture) == WINED3DERR_INVALIDCALL);
    Accounting = 0;
    HOST_CHECK(create(WINED3DFMT_P8_UINT, 0, 0, 640, 480, 1, &texture) == WINED3D_OK);
    Accounting = WINED3DUSAGE_VIDMEM_ACCOUNTING;
    finish();
}

static struct wined3d_draw_parameters Parameters;
static enum wined3d_primitive_type Primitive = WINED3D_PT_TRIANGLELIST;

static void draw_once(struct wined3d_rendertarget_view *colour, struct wined3d_rendertarget_view *depth,
        struct wined3d_shader_resource_view *texture);
static DWORD blit(enum wined3d_blit_op op, struct wined3d_texture *src, const RECT *src_rect,
        struct wined3d_texture *dst, const RECT *dst_rect, const struct wined3d_color_key *key);

static void test_volume(void)
{
    struct wined3d_texture *texture;
    struct wined3d_shader_resource_view texture_view;
    struct wined3d_rendertarget_view view;
    struct wined3d_bo_address data;
    unsigned int row_pitch, slice_pitch;

    setup(8);
    Kernel.info.caps.TextureCaps = D3DPTEXTURECAPS_VOLUMEMAP | D3DPTEXTURECAPS_VOLUMEMAP_POW2;
    HOST_CHECK(format_of(WINED3DFMT_B4G4R4A4_UNORM)->caps[WINED3D_GL_RES_TYPE_TEX_3D] & WINED3D_FORMAT_CAP_TEXTURE);
    HOST_CHECK(!(format_of(WINED3DFMT_B5G6R5_UNORM)->caps[WINED3D_GL_RES_TYPE_TEX_3D] & WINED3D_FORMAT_CAP_TEXTURE));
    view = view_of(make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1));
    Depth = 6;
    HOST_CHECK(create(WINED3DFMT_B4G4R4A4_UNORM, WINED3D_BIND_SHADER_RESOURCE, 0, 16, 16, 1, &texture) == WINED3DERR_INVALIDCALL);
    Depth = 128;
    HOST_CHECK(create(WINED3DFMT_B4G4R4A4_UNORM, WINED3D_BIND_SHADER_RESOURCE, 0, 16, 16, 1, &texture) == WINED3DERR_INVALIDCALL);
    Depth = 4;
    HOST_CHECK(create(WINED3DFMT_B4G4R4A4_UNORM, WINED3D_BIND_SHADER_RESOURCE, 0, 24, 16, 1, &texture) == WINED3DERR_INVALIDCALL);
    texture = make(WINED3DFMT_B4G4R4A4_UNORM, WINED3D_BIND_SHADER_RESOURCE, WINED3DUSAGE_MANAGED, 16, 8, 3);
    Depth = 1;
    wined3d_texture_load_location(texture, 0, context(), WINED3D_LOCATION_SYSMEM);
    wined3d_texture_get_bo_address(texture, 0, &data, WINED3D_LOCATION_SYSMEM);
    wined3d_texture_get_pitch(texture, 0, &row_pitch, &slice_pitch);
    data.addr[3 * slice_pitch + 7 * row_pitch + 31] = 0x5a;
    wined3d_texture_validate_location(texture, 0, WINED3D_LOCATION_SYSMEM);
    wined3d_texture_invalidate_location(texture, 0, ~WINED3D_LOCATION_SYSMEM);
    memset(&texture_view, 0, sizeof(texture_view));
    texture_view.resource = &texture->resource;
    draw_once(&view, NULL, &texture_view);
    HOST_CHECK(Fake.draws == 1 && Fake.draw.textures[0].components == 3 && Fake.draw.textures[0].mipmapped);
    HOST_CHECK(Fake.desc.caps2 == DDSCAPS2_VOLUME && Fake.desc.depth == 4 && Fake.desc.levels == 3);
    HOST_CHECK(memory(texture, 0)[3 * 1024 * 8 + 7 * 1024 + 31] == 0x5a);
    finish();
}

static void test_multisample(void)
{
    const RECT whole = { 0, 0, 16, 16 }, half = { 0, 0, 8, 8 };
    struct wined3d_texture *target, *depth, *plain, *odd;
    struct wined3d_rendertarget_view view, depth_view;
    struct wined3d_bo_address data;
    unsigned int resources;

    Formats[0].blt_samples = Formats[5].blt_samples = 0xb;
    Formats[0].flip_samples = 0x80;
    setup(7);
    HOST_CHECK(!format_of(WINED3DFMT_B5G6R5_UNORM)->multisample_types);
    finish();
    setup(8);
    HOST_CHECK(format_of(WINED3DFMT_B5G6R5_UNORM)->multisample_types == 0xa);
    Samples = WINED3D_MULTISAMPLE_NON_MASKABLE;
    Quality = 1;
    make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 16, 16, 1);
    HOST_CHECK(Fake.desc.samples == 4);
    Quality = 0;
    Samples = WINED3D_MULTISAMPLE_2_SAMPLES;
    odd = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 16, 16, 1);
    HOST_CHECK(Fake.desc.samples == 2);
    Samples = WINED3D_MULTISAMPLE_4_SAMPLES;
    target = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 16, 16, 1);
    depth = make(WINED3DFMT_D16_UNORM, WINED3D_BIND_DEPTH_STENCIL, 0, 16, 16, 1);
    Samples = WINED3D_MULTISAMPLE_NONE;
    plain = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 16, 16, 1);
    view = view_of(target);
    depth_view = view_of(depth);
    Fake.refuse_fill = TRUE;
    draw_once(&view, &depth_view, NULL);
    HOST_CHECK(Fake.draws == 1 && !Fake.locks && !Fake.fills);
    Fake.refuse_fill = FALSE;

    memset(memory(target, 0) + 5 * 1024, 0x77, 32);
    HOST_CHECK(blit(WINED3D_BLIT_OP_COLOR_BLIT, target, &whole, plain, &whole, NULL) == WINED3D_LOCATION_TEXTURE_RGB);
    HOST_CHECK(Fake.copies == 1 && memory(plain, 0)[5 * 1024 + 31] == 0x77);
    HOST_CHECK(blit(WINED3D_BLIT_OP_COLOR_BLIT, plain, &whole, target, &whole, NULL) == WINED3D_LOCATION_SYSMEM);
    HOST_CHECK(blit(WINED3D_BLIT_OP_COLOR_BLIT, odd, &whole, target, &whole, NULL) == WINED3D_LOCATION_SYSMEM);
    Kernel.info.caps1 |= DDCAPS_BLTSTRETCH;
    Kernel.info.fx_caps = DDFXCAPS_BLTSHRINKX | DDFXCAPS_BLTSHRINKY;
    HOST_CHECK(blit(WINED3D_BLIT_OP_COLOR_BLIT, target, &whole, plain, &half, NULL) == WINED3D_LOCATION_SYSMEM);
    HOST_CHECK(Fake.copies == 1);

    target->sub_resources[0].locations = WINED3D_LOCATION_TEXTURE_RGB;
    resources = Fake.resources;
    HOST_CHECK(wined3d_texture_load_location(target, 0, context(), WINED3D_LOCATION_SYSMEM));
    wined3d_texture_get_bo_address(target, 0, &data, WINED3D_LOCATION_SYSMEM);
    HOST_CHECK(data.addr[5 * 32 + 31] == 0x77 && Fake.resources == resources && Fake.copies == 2 && Fake.locks == 1);
    HOST_CHECK(!Fake.desc.samples && Fake.desc.width == 16 && !(Fake.desc.caps & ~(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE)));

    data.addr[0] = 0x12;
    target->sub_resources[0].locations = WINED3D_LOCATION_SYSMEM;
    HOST_CHECK(wined3d_texture_load_location(target, 0, context(), WINED3D_LOCATION_TEXTURE_RGB));
    HOST_CHECK(memory(target, 0)[0] == 0x12 && Fake.resources == resources && Fake.copies == 3);
    target->sub_resources[0].locations = WINED3D_LOCATION_TEXTURE_RGB;
    Fake.resource_limit = resources;
    HOST_CHECK(!wined3d_texture_load_location(target, 0, context(), WINED3D_LOCATION_SYSMEM) && !Device.lost);
    Fake.resource_limit = 0;
    Formats[0].blt_samples = Formats[5].blt_samples = Formats[0].flip_samples = 0;
    finish();
}

static void test_transfer(void)
{
    static const struct { enum wined3d_format_id format; unsigned int row, rows; } cases[] =
    {
        { WINED3DFMT_B5G6R5_UNORM, 32, 16 },
        { WINED3DFMT_B8G8R8A8_UNORM, 64, 16 },
        { WINED3DFMT_DXT1, 32, 4 },
    };
    struct wined3d_bo_address data;
    struct wined3d_texture *texture;
    unsigned int i, y, row, slice;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        setup(7);
        texture = make(cases[i].format, WINED3D_BIND_SHADER_RESOURCE, WINED3DUSAGE_MANAGED, 16, 16, 2);
        HOST_CHECK(Fake.resources == 0);
        HOST_CHECK(wined3d_texture_load_location(texture, 0, context(), WINED3D_LOCATION_SYSMEM));
        wined3d_texture_get_pitch(texture, 0, &row, &slice);
        wined3d_texture_get_bo_address(texture, 0, &data, WINED3D_LOCATION_SYSMEM);
        for (y = 0; y < cases[i].rows; ++y)
            memset(data.addr + y * row, 0x10 + y, cases[i].row);
        wined3d_texture_validate_location(texture, 0, WINED3D_LOCATION_SYSMEM);
        wined3d_texture_invalidate_location(texture, 0, ~WINED3D_LOCATION_SYSMEM);

        HOST_CHECK(wined3d_texture_load_location(texture, 0, context(), WINED3D_LOCATION_TEXTURE_RGB));
        HOST_CHECK(Fake.resources == 1 && Fake.desc.levels == 2 && Fake.desc.width == 16);
        HOST_CHECK(Fake.desc.caps == DDSCAPS_TEXTURE);
        for (y = 0; y < cases[i].rows; ++y)
        {
            HOST_CHECK(memory(texture, 0)[y * 1024] == 0x10 + y);
            HOST_CHECK(memory(texture, 0)[y * 1024 + cases[i].row - 1] == 0x10 + y);
            HOST_CHECK(memory(texture, 0)[y * 1024 + cases[i].row] == 0);
        }

        memset(memory(texture, 0), 0x77, 4);
        wined3d_texture_invalidate_location(texture, 0, WINED3D_LOCATION_SYSMEM);
        HOST_CHECK(wined3d_texture_load_location(texture, 0, context(), WINED3D_LOCATION_SYSMEM));
        wined3d_texture_get_bo_address(texture, 0, &data, WINED3D_LOCATION_SYSMEM);
        HOST_CHECK(data.addr[0] == 0x77 && data.addr[row] == 0x11);
        finish();
    }
}

static void test_cleared(void)
{
    struct wined3d_texture *texture;

    setup(7);
    texture = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 16, 16, 1);
    texture->sub_resources[0].clear_value.colour.r = 1.0f;
    texture->sub_resources[0].clear_value.colour.b = 1.0f;
    HOST_CHECK(texture->sub_resources[0].locations == WINED3D_LOCATION_CLEARED);
    HOST_CHECK(wined3d_texture_load_location(texture, 0, context(), WINED3D_LOCATION_TEXTURE_RGB));
    HOST_CHECK(Fake.fills == 1 && Fake.locks == 0 && Fake.fill_value == 0xf81f);

    texture = make(WINED3DFMT_D24_UNORM_S8_UINT, WINED3D_BIND_DEPTH_STENCIL, 0, 16, 16, 1);
    HOST_CHECK(Fake.desc.caps == DDSCAPS_ZBUFFER);
    texture->sub_resources[0].clear_value.depth = 1.0f;
    texture->sub_resources[0].clear_value.stencil = 0x12;
    HOST_CHECK(wined3d_texture_load_location(texture, 0, context(), WINED3D_LOCATION_TEXTURE_RGB));
    HOST_CHECK_MSG(Fake.fills == 2 && Fake.fill_value == 0xffffff12, "%#x\n", (unsigned)Fake.fill_value);
    finish();
}

static void test_eviction(void)
{
    struct wined3d_texture *a, *b, *c, *target;

    setup(7);
    Fake.resource_limit = 3;
    target = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 16, 16, 1);
    a = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_SHADER_RESOURCE, WINED3DUSAGE_MANAGED, 16, 16, 1);
    b = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_SHADER_RESOURCE, WINED3DUSAGE_MANAGED, 16, 16, 1);
    c = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_SHADER_RESOURCE, WINED3DUSAGE_MANAGED, 16, 16, 1);
    HOST_CHECK(wined3d_texture_load_location(a, 0, context(), WINED3D_LOCATION_TEXTURE_RGB));
    HOST_CHECK(wined3d_texture_load_location(b, 0, context(), WINED3D_LOCATION_TEXTURE_RGB));
    memset(memory(a, 0), 0x5a, 2);
    wined3d_texture_invalidate_location(a, 0, ~WINED3D_LOCATION_TEXTURE_RGB);
    HOST_CHECK(wined3d_texture_load_location(c, 0, context(), WINED3D_LOCATION_TEXTURE_RGB));
    HOST_CHECK(!texture_xddm(a)->storage && texture_xddm(b)->storage && texture_xddm(target)->storage);
    HOST_CHECK(wined3d_texture_load_location(a, 0, context(), WINED3D_LOCATION_TEXTURE_RGB));
    HOST_CHECK(memory(a, 0)[0] == 0x5a);
    HOST_CHECK(!texture_xddm(b)->storage);

    Device.drawing = TRUE;
    Device.draw = 9;
    texture_xddm(a)->draw = texture_xddm(c)->draw = 9;
    HOST_CHECK(!wined3d_texture_load_location(b, 0, context(), WINED3D_LOCATION_TEXTURE_RGB));
    HOST_CHECK(texture_xddm(a)->storage && texture_xddm(c)->storage);
    Device.drawing = FALSE;
    Fake.resource_limit = 1;
    HOST_CHECK(create(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 16, 16, 1, &b) == WINED3DERR_OUTOFVIDEOMEMORY);
    HOST_CHECK(!b);
    finish();
}

static enum wined3d_texture_op Second = WINED3D_TOP_DISABLE;
static unsigned int Instances, FirstInstance;
static struct wined3d_rendertarget_view *Extra[2];

static struct wined3d_vertex_declaration Declaration;

static void draw_once(struct wined3d_rendertarget_view *colour, struct wined3d_rendertarget_view *depth,
        struct wined3d_shader_resource_view *texture)
{
    struct wined3d_draw_parameters parameters;

    if (!State)
        State = calloc(1, sizeof(*State));
    parameters = Parameters;
    if (!parameters.u.direct.index_count)
        parameters.u.direct.index_count = 3;
    parameters.u.direct.instance_count = Instances;
    parameters.u.direct.start_instance = FirstInstance;
    State->primitive_type = Primitive;
    if (!State->vertex_declaration)
        State->vertex_declaration = &Declaration;
    State->fb.render_targets[0] = colour;
    State->fb.render_targets[1] = Extra[0];
    State->fb.render_targets[2] = Extra[1];
    State->fb.depth_stencil = depth;
    State->shader_resource_view[WINED3D_SHADER_TYPE_PIXEL][0] = texture;
    State->texture_states[0][WINED3D_TSS_COLOR_OP] = WINED3D_TOP_MODULATE;
    State->texture_states[1][WINED3D_TSS_COLOR_OP] = Second;
    adapter_xddm_draw_primitive(&Device.n.d, State, &parameters);
}

static void test_draw(void)
{
    struct wined3d_texture *target, *depth, *texture;
    struct wined3d_rendertarget_view colour_view, depth_view;
    struct wined3d_shader_resource_view texture_view;
    struct wined3d_bo_address data;
    unsigned int locks;
    DWORD old;

    setup(7);
    target = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1);
    depth = make(WINED3DFMT_D16_UNORM, WINED3D_BIND_DEPTH_STENCIL, 0, 64, 48, 1);
    texture = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_SHADER_RESOURCE, WINED3DUSAGE_MANAGED, 16, 16, 1);
    colour_view = view_of(target);
    depth_view = view_of(depth);
    memset(&texture_view, 0, sizeof(texture_view));
    texture_view.resource = &texture->resource;

    draw_once(&colour_view, &depth_view, &texture_view);
    HOST_CHECK(Fake.draws == 1 && Fake.submits == 0 && Fake.context_creates == 1);
    HOST_CHECK(target->sub_resources[0].locations == WINED3D_LOCATION_TEXTURE_RGB);
    HOST_CHECK(depth->sub_resources[0].locations == WINED3D_LOCATION_TEXTURE_RGB);

    memset(memory(target, 0), 0x33, 2);
    HOST_CHECK(wined3d_texture_load_location(target, 0, context(), WINED3D_LOCATION_SYSMEM));
    HOST_CHECK(Fake.submits == 1);
    HOST_CHECK(Fake.target == surface_id(target) && Fake.depth == surface_id(depth));
    HOST_CHECK(Fake.draw_texture == surface_id(texture));
    wined3d_texture_get_bo_address(target, 0, &data, WINED3D_LOCATION_SYSMEM);
    HOST_CHECK(data.addr[0] == 0x33);

    draw_once(&colour_view, &depth_view, &texture_view);
    HOST_CHECK(target->sub_resources[0].locations == WINED3D_LOCATION_TEXTURE_RGB);
    wined3d_texture_load_location(texture, 0, context(), WINED3D_LOCATION_SYSMEM);
    wined3d_texture_validate_location(texture, 0, WINED3D_LOCATION_SYSMEM);
    wined3d_texture_invalidate_location(texture, 0, ~WINED3D_LOCATION_SYSMEM);
    locks = Fake.locks;
    old = Fake.submits;
    draw_once(&colour_view, NULL, &texture_view);
    HOST_CHECK(Fake.locks == locks + 1);
    HOST_CHECK(Fake.submits == old);

    adapter_xddm_flush_context(context());
    HOST_CHECK(Fake.target == surface_id(target) && Fake.depth == 0);
    old = surface_id(texture);
    drop_storage(texture_xddm(texture));
    discard_gpu_contents(texture);
    Fake.draw_texture = Fake.target = 0;
    draw_once(&colour_view, NULL, &texture_view);
    adapter_xddm_flush_context(context());
    HOST_CHECK(surface_id(texture) == old && Fake.draw_texture == old);
    HOST_CHECK(Fake.target == surface_id(target));
    finish();
}

static void clear(struct wined3d_rendertarget_view *colour, struct wined3d_rendertarget_view *depth,
        const RECT *rects, unsigned int count, uint32_t flags);

static void test_targets(void)
{
    struct wined3d_texture *targets[3], *depth;
    struct wined3d_rendertarget_view views[3], depth_view;
    const RECT rect = { 0, 0, 8, 8 };
    unsigned int i;

    setup(9);
    Kernel.info.caps.NumSimultaneousRTs = 3;
    init_d3d_info(&Adapter, 0);
    depth = make(WINED3DFMT_D16_UNORM, WINED3D_BIND_DEPTH_STENCIL, 0, 64, 48, 1);
    depth_view = view_of(depth);
    for (i = 0; i < 3; ++i)
    {
        targets[i] = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1);
        views[i] = view_of(targets[i]);
    }
    Extra[1] = &views[2];
    draw_once(&views[0], &depth_view, NULL);
    HOST_CHECK(Fake.draws == 1 && !Fake.draw.extra_targets[0]);
    HOST_CHECK(Fake.draw.extra_targets[1] == surface_id(targets[2]));
    Extra[0] = &views[1];
    draw_once(&views[0], &depth_view, NULL);
    HOST_CHECK(Fake.draw.extra_targets[0] == surface_id(targets[1]));
    for (i = 0; i < 3; ++i)
    {
        HOST_CHECK(targets[i]->sub_resources[0].locations == WINED3D_LOCATION_TEXTURE_RGB);
        HOST_CHECK(texture_xddm(targets[i])->storage->batch == Device.batch);
        HOST_CHECK(texture_xddm(targets[i])->draw == Device.draw);
    }

    clear(&views[0], &depth_view, &rect, 1, WINED3DCLEAR_TARGET | WINED3DCLEAR_ZBUFFER);
    HOST_CHECK(Fake.clears == 3 && !Fake.clear_extra && !Cpu.clears);
    for (i = 0; i < 3; ++i)
    {
        HOST_CHECK(Fake.clear_targets[i] == surface_id(targets[i]));
        HOST_CHECK(Fake.clear_depths[i] == (i ? 0 : surface_id(depth)));
        HOST_CHECK(Fake.clear_flag_list[i] == (i ? D3DCLEAR_TARGET : D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER));
    }
    clear(&views[0], &depth_view, NULL, 0, WINED3DCLEAR_ZBUFFER);
    HOST_CHECK(Fake.clears == 4 && Fake.clear_flags == D3DCLEAR_ZBUFFER);

    Kernel.info.caps.NumSimultaneousRTs = 2;
    init_d3d_info(&Adapter, 0);
    draw_once(&views[0], &depth_view, NULL);
    HOST_CHECK(Fake.draw.extra_targets[0] && !Fake.draw.extra_targets[1]);
    Extra[0] = Extra[1] = NULL;
    finish();
}

static void generate(struct wined3d_texture *texture, unsigned int level, unsigned int levels)
{
    struct wined3d_shader_resource_view view;

    memset(&view, 0, sizeof(view));
    view.resource = &texture->resource;
    view.format = texture->resource.format;
    view.desc.u.texture.level_idx = level;
    view.desc.u.texture.level_count = levels;
    view.desc.u.texture.layer_count = texture->layer_count;
    adapter_xddm_generate_mipmap(context(), &view);
}

static BYTE *plain(struct wined3d_texture *texture, unsigned int idx)
{
    struct wined3d_bo_address data;

    HOST_CHECK(wined3d_texture_load_location(texture, idx, context(), WINED3D_LOCATION_SYSMEM));
    wined3d_texture_get_bo_address(texture, idx, &data, WINED3D_LOCATION_SYSMEM);
    return data.addr;
}

static void test_mipmaps(void)
{
    struct wined3d_shader_resource_view texture_view;
    struct wined3d_rendertarget_view view;
    struct wined3d_texture *texture, *blocks;
    unsigned int i;

    setup(7);
    texture = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_SHADER_RESOURCE | WINED3D_BIND_RENDER_TARGET, 0, 8, 4, 4);
    view = view_of(texture);
    draw_once(&view, NULL, NULL);
    for (i = 0; i < 4; ++i)
        ((WORD *)(memory(texture, 0) + i * 1024))[7] = ((WORD *)(memory(texture, 0) + i * 1024))[6] = 0xffff;
    generate(texture, 0, 4);
    HOST_CHECK(((WORD *)plain(texture, 1))[3] == 0xffff && !((WORD *)plain(texture, 1))[2]);
    HOST_CHECK(((WORD *)plain(texture, 2))[1] == ((16 << 11) | (32 << 5) | 16) && !((WORD *)plain(texture, 2))[0]);
    HOST_CHECK(((WORD *)plain(texture, 3))[0] == ((8 << 11) | (16 << 5) | 8));
    HOST_CHECK(texture->sub_resources[0].locations & WINED3D_LOCATION_TEXTURE_RGB);
    HOST_CHECK(texture->sub_resources[1].locations == WINED3D_LOCATION_SYSMEM);
    view = view_of(make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1));
    memset(&texture_view, 0, sizeof(texture_view));
    texture_view.resource = &texture->resource;
    draw_once(&view, NULL, &texture_view);
    HOST_CHECK(((WORD *)memory(texture, 3))[0] == ((8 << 11) | (16 << 5) | 8));

    ((WORD *)plain(texture, 1))[2] = 0xffff;
    wined3d_texture_invalidate_location(texture, 1, ~WINED3D_LOCATION_SYSMEM);
    generate(texture, 1, 2);
    HOST_CHECK(((WORD *)plain(texture, 2))[1] == ((23 << 11) | (47 << 5) | 23));
    HOST_CHECK(((WORD *)plain(texture, 3))[0] == ((8 << 11) | (16 << 5) | 8));

    Layers = 6;
    texture = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_SHADER_RESOURCE, WINED3DUSAGE_MANAGED
            | WINED3DUSAGE_LEGACY_CUBEMAP, 4, 4, 2);
    Layers = 1;
    for (i = 0; i < 6; ++i)
    {
        memset(plain(texture, 2 * i), 0x11 * i, 32);
        wined3d_texture_validate_location(texture, 2 * i, WINED3D_LOCATION_SYSMEM);
        wined3d_texture_invalidate_location(texture, 2 * i, ~WINED3D_LOCATION_SYSMEM);
    }
    generate(texture, 0, 2);
    for (i = 0; i < 6; ++i)
        HOST_CHECK(((WORD *)plain(texture, 2 * i + 1))[3] == 0x1111 * i);
    blocks = make(WINED3DFMT_DXT1, WINED3D_BIND_SHADER_RESOURCE, WINED3DUSAGE_MANAGED, 8, 8, 2);
    i = blocks->sub_resources[1].locations;
    generate(blocks, 0, 2);
    HOST_CHECK(blocks->sub_resources[1].locations == i);
    finish();
}

static DWORD occlusion_id(struct wined3d_query *query)
{
    return query_xddm(query)->id;
}

static struct wined3d_query *make_query(enum wined3d_query_type type)
{
    struct wined3d_query *query = NULL;

    HOST_CHECK(adapter_xddm_create_query(&Device.n.d, type, &Parent, &wined3d_null_parent_ops, &query) == WINED3D_OK);
    if (!query)
        exit(1);
    return query;
}

static void issue(struct wined3d_query *query, uint32_t flags)
{
    query->state = flags & WINED3DISSUE_END ? QUERY_SIGNALLED : QUERY_BUILDING;
    query->query_ops->query_issue(query, flags);
}

static HRESULT result_of(struct wined3d_query *query, uint32_t flags, DWORD *value)
{
    *value = 0xcccccccc;
    return wined3d_query_get_data(query, value, sizeof(*value), flags);
}

static void test_queries(void)
{
    static DWORD types[] = { D3DQUERYTYPE_EVENT, D3DQUERYTYPE_OCCLUSION };
    struct wined3d_query *event, *occlusion, *other;
    struct wined3d_rendertarget_view view;
    unsigned int submits;
    DWORD value;

    setup(8);
    Kernel.info.queries = types;
    Kernel.info.query_count = 2;
    HOST_CHECK(adapter_xddm_create_query(&Device.n.d, WINED3D_QUERY_TYPE_EVENT, &Parent, &wined3d_null_parent_ops,
            &other) == WINED3DERR_NOTAVAILABLE);
    finish();

    setup(9);
    Kernel.info.queries = types;
    Kernel.info.query_count = 1;
    HOST_CHECK(adapter_xddm_create_query(&Device.n.d, WINED3D_QUERY_TYPE_OCCLUSION, &Parent, &wined3d_null_parent_ops,
            &other) == WINED3DERR_NOTAVAILABLE);
    Kernel.info.query_count = 2;
    HOST_CHECK(adapter_xddm_create_query(&Device.n.d, WINED3D_QUERY_TYPE_TIMESTAMP, &Parent, &wined3d_null_parent_ops,
            &other) == WINED3DERR_NOTAVAILABLE);
    event = make_query(WINED3D_QUERY_TYPE_EVENT);
    occlusion = make_query(WINED3D_QUERY_TYPE_OCCLUSION);
    HOST_CHECK(wined3d_query_get_data_size(event) == sizeof(BOOL));
    HOST_CHECK(wined3d_query_get_data_size(occlusion) == sizeof(UINT64));
    issue(event, WINED3DISSUE_END);
    HOST_CHECK(result_of(event, 0, &value) == S_OK && value == TRUE);

    issue(occlusion, WINED3DISSUE_BEGIN);
    HOST_CHECK(!Fake.contexts);
    view = view_of(make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1));
    draw_once(&view, NULL, NULL);
    adapter_xddm_flush_context(context());
    HOST_CHECK(Fake.issue_count == 1);
    Fake.submits = 0;
    issue(occlusion, WINED3DISSUE_END);
    HOST_CHECK(result_of(occlusion, 0, &value) == S_FALSE && !Fake.submits);
    HOST_CHECK(result_of(occlusion, WINED3DGETDATA_FLUSH, &value) == S_FALSE && Fake.submits == 1);
    HOST_CHECK(Fake.issue_count == 2 && Fake.issues[0] >> 8 == Fake.issues[1] >> 8);
    HOST_CHECK((Fake.issues[0] & 0xff) == 2 && (Fake.issues[1] & 0xff) == 1);
    HOST_CHECK(Fake.query_types[Fake.issues[0] >> 8] == D3DQUERYTYPE_OCCLUSION);
    HOST_CHECK(result_of(occlusion, 0, &value) == S_FALSE && Fake.submits == 2);
    Fake.answers = TRUE;
    Fake.answer = 1234;
    Fake.short_answer = 1;
    HOST_CHECK(result_of(occlusion, 0, &value) == S_FALSE);
    Fake.short_answer = 0;
    Fake.submits = 2;
    HOST_CHECK(result_of(occlusion, 0, &value) == S_OK && value == 1234 && Fake.submits == 3);
    Fake.answer = 5;
    HOST_CHECK(result_of(occlusion, 0, &value) == S_OK && value == 1234 && Fake.submits == 3);
    xddm_stream_poll(&Device.stream);
    HOST_CHECK(result_of(occlusion, 0, &value) == S_OK && value == 1234 && Fake.submits == 4);

    issue(event, WINED3DISSUE_END);
    Fake.answer = FALSE;
    HOST_CHECK(result_of(event, WINED3DGETDATA_FLUSH, &value) == S_FALSE);
    Fake.answer = TRUE;
    HOST_CHECK(result_of(event, 0, &value) == S_OK && value == TRUE);
    HOST_CHECK(Fake.query_types[Fake.issues[2] >> 8] == D3DQUERYTYPE_EVENT && (Fake.issues[2] & 0xff) == 1);
    HOST_CHECK(Fake.issue_count == 3 && Fake.issues[2] >> 8 != Fake.issues[0] >> 8);

    submits = Fake.submits;
    issue(occlusion, WINED3DISSUE_BEGIN);
    issue(occlusion, WINED3DISSUE_END);
    HOST_CHECK(!Fake.query_deletes);
    Fake.answers = FALSE;
    result_of(occlusion, WINED3DGETDATA_FLUSH, &value);
    issue(occlusion, WINED3DISSUE_BEGIN);
    issue(occlusion, WINED3DISSUE_END);
    adapter_xddm_flush_context(context());
    HOST_CHECK(Fake.query_deletes == 1 && Fake.issue_count == 7 && Fake.submits == submits + 2);
    Fake.answers = TRUE;
    Fake.answer = 77;
    HOST_CHECK(result_of(occlusion, 0, &value) == S_OK && value == 77);
    issue(event, WINED3DISSUE_END);
    issue(event, WINED3DISSUE_END);
    adapter_xddm_flush_context(context());
    HOST_CHECK(Fake.query_deletes == 2 && result_of(event, 0, &value) == S_OK);
    issue(occlusion, WINED3DISSUE_END);
    HOST_CHECK(result_of(occlusion, 0, &value) == S_OK && Fake.issue_count == 9);

    Fake.answers = FALSE;
    issue(event, WINED3DISSUE_END);
    issue(occlusion, WINED3DISSUE_BEGIN);
    Fake.lose_submit = 1;
    HOST_CHECK(result_of(event, WINED3DGETDATA_FLUSH, &value) == S_OK && value == TRUE && Device.lost);
    draw_once(&view, NULL, NULL);
    issue(occlusion, WINED3DISSUE_END);
    adapter_xddm_flush_context(context());
    HOST_CHECK(Fake.context_creates == 2 && Fake.query_types[occlusion_id(occlusion)] == D3DQUERYTYPE_OCCLUSION);
    release_everything(&Device);
    HOST_CHECK(result_of(occlusion, 0, &value) == S_OK);

    Fake.answers = TRUE;
    Fake.answer = 9;
    draw_once(&view, NULL, NULL);
    submits = Fake.query_deletes;
    issue(occlusion, WINED3DISSUE_BEGIN);
    issue(occlusion, WINED3DISSUE_BEGIN);
    issue(occlusion, WINED3DISSUE_END);
    HOST_CHECK(result_of(occlusion, WINED3DGETDATA_FLUSH, &value) == S_OK && value == 9);
    HOST_CHECK(Fake.query_deletes == submits + 1);
    Fake.answers = FALSE;
    issue(occlusion, WINED3DISSUE_BEGIN);
    Fake.lose_submit = 1;
    adapter_xddm_flush_context(context());
    issue(occlusion, WINED3DISSUE_END);
    HOST_CHECK(Device.lost && result_of(occlusion, 0, &value) == S_OK && value == 0);

    draw_once(&view, NULL, NULL);
    issue(event, WINED3DISSUE_END);
    adapter_xddm_flush_context(context());
    Fake.fail_submit = TRUE;
    HOST_CHECK(result_of(event, 0, &value) == S_OK);
    Fake.fail_submit = FALSE;
    other = make_query(WINED3D_QUERY_TYPE_EVENT);
    issue(other, WINED3DISSUE_END);
    adapter_xddm_flush_context(context());
    submits = Fake.query_deletes;
    adapter_xddm_destroy_query(other);
    adapter_xddm_destroy_query(occlusion);
    adapter_xddm_flush_context(context());
    HOST_CHECK(Fake.query_deletes == submits + 1);
    adapter_xddm_destroy_query(event);
    HOST_CHECK(list_empty(&Device.queries));
    finish();
}

static void test_instances(void)
{
    struct wined3d_rendertarget_view view;

    setup(9);
    view = view_of(make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1));
    Instances = 3;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == 3 && !Fake.instances[0] && Fake.instances[1] == 1 && Fake.instances[2] == 2);
    Instances = 1;
    draw_once(&view, NULL, NULL);
    Instances = 0;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == 5 && !Fake.instances[3] && !Fake.instances[4]);
    FirstInstance = 4;
    draw_once(&view, NULL, NULL);
    FirstInstance = 0;
    HOST_CHECK(Fake.draws == 6 && Fake.instances[5] == 4);
    HOST_CHECK(Fake.selects == 1);
    finish();
}

static void test_context_level(void)
{
    struct wined3d_rendertarget_view view;
    unsigned int level;

    for (level = 7; level <= 9; ++level)
    {
        setup(level);
        view = view_of(make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1));
        draw_once(&view, NULL, NULL);
        HOST_CHECK(Fake.context_creates == 1);
        HOST_CHECK(Device.stream.indices == (level < 8 ? NULL : index_memory));
        HOST_CHECK(Device.stream.index_buffer == (level < 8 ? 0 : 77));
        HOST_CHECK(Device.stream.declarations == (level >= 9));
        finish();
    }
}

static uint32_t ShaderConstants[8];

static struct wined3d_shader make_shader(enum wined3d_shader_type type, unsigned int major, unsigned int minor,
        const DWORD *code)
{
    struct wined3d_shader shader;

    memset(&shader, 0, sizeof(shader));
    shader.frontend = &sm1_shader_frontend;
    shader.function = code;
    shader.functionLength = 8;
    shader.device = &Device.n.d;
    shader.reg_maps.shader_version.type = type;
    shader.reg_maps.shader_version.major = major;
    shader.reg_maps.shader_version.minor = minor;
    shader.reg_maps.constf = ShaderConstants;
    return shader;
}

static void compile(struct wined3d_shader *shader)
{
    list_init(&shader->constantsF);
    Adapter.shader_ops.shader_precompile(NULL, shader);
}

static void destroy(struct wined3d_shader *shader)
{
    Adapter.shader_ops.shader_destroy(shader);
    HOST_CHECK(!shader->backend_data);
}

static void test_vertex_shader(void)
{
    static const DWORD good[] = {0xfffe0101, 0xffff}, bad[] = {0xfffe0101, 0xbad};
    static struct wined3d_vertex_declaration declaration;
    struct wined3d_shader shader, broken;
    struct wined3d_rendertarget_view view;
    struct wined3d_vec4 floats[WINED3D_MAX_VS_CONSTS_F];
    struct wined3d_ivec4 integers[WINED3D_MAX_CONSTS_I];
    BOOL booleans[WINED3D_MAX_CONSTS_B];
    unsigned int i;

    setup(7);
    view = view_of(make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1));
    shader = make_shader(WINED3D_SHADER_TYPE_VERTEX, 1, 1, good);
    broken = make_shader(WINED3D_SHADER_TYPE_VERTEX, 1, 1, bad);
    compile(&shader);
    compile(&broken);
    HOST_CHECK(Fake.programs == 1);

    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == 1 && !Fake.draw.program);
    State->shader[WINED3D_SHADER_TYPE_VERTEX] = &shader;
    State->vertex_declaration = &declaration;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == 2 && Fake.draw.program && !Fake.shader_creates);
    for (i = 0; i < WINED3D_MAX_VS_CONSTS_F; ++i)
        HOST_CHECK(!Fake.draw.float_constants[i].x && !Fake.draw.float_constants[i].w);
    HOST_CHECK(!Fake.draw.integer_constants[WINED3D_MAX_CONSTS_I - 1].w);
    HOST_CHECK(!Fake.draw.boolean_constants[WINED3D_MAX_CONSTS_B - 1]);

    Device.n.d.push_constants[WINED3D_PUSH_CONSTANTS_VS_F] = (void *)floats;
    Device.n.d.push_constants[WINED3D_PUSH_CONSTANTS_VS_I] = (void *)integers;
    Device.n.d.push_constants[WINED3D_PUSH_CONSTANTS_VS_B] = (void *)booleans;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draw.float_constants == floats && Fake.draw.integer_constants == integers);
    HOST_CHECK(Fake.draw.boolean_constants == booleans);

    declaration.position_transformed = TRUE;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == 4 && !Fake.draw.program);
    declaration.position_transformed = FALSE;

    State->shader[WINED3D_SHADER_TYPE_VERTEX] = &broken;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == 4);
    State->shader[WINED3D_SHADER_TYPE_VERTEX] = NULL;
    State->vertex_declaration = NULL;
    destroy(&shader);
    destroy(&broken);
    HOST_CHECK(!Fake.programs);
    finish();
}

static void test_card_vertex_shader(void)
{
    static const DWORD code[] = {0xfffe0200, 0xffff};
    static struct wined3d_vertex_declaration declaration;
    struct wined3d_shader_lconst constant;
    struct wined3d_shader shader, second;
    struct wined3d_rendertarget_view view;
    struct wined3d_vec4 floats[WINED3D_MAX_VS_CONSTS_F];
    unsigned int i, deletes;
    DWORD handle, first;

    setup(9);
    Kernel.info.caps.VertexShaderVersion = D3DVS_VERSION(2, 0);
    Kernel.info.caps.MaxVertexShaderConst = 200;
    Kernel.info.caps.DeclTypes = 0x123;
    view = view_of(make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1));
    ShaderConstants[0] = 5;
    ShaderConstants[6] = 0x80;
    shader = make_shader(WINED3D_SHADER_TYPE_VERTEX, 2, 0, code);
    shader.reg_maps.integer_constants = 3;
    shader.reg_maps.boolean_constants = 6;
    shader.reg_maps.local_int_consts = 1;
    shader.reg_maps.local_bool_consts = 2;
    list_init(&shader.constantsF);
    constant.idx = 7;
    list_add_tail(&shader.constantsF, &constant.entry);
    Adapter.shader_ops.shader_precompile(NULL, &shader);
    State->shader[WINED3D_SHADER_TYPE_VERTEX] = &shader;
    State->vertex_declaration = &declaration;
    Device.n.d.push_constants[WINED3D_PUSH_CONSTANTS_VS_F] = (void *)floats;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == 1 && Fake.vertex_creates == 1 && Fake.draw.vertex && !Fake.draw.program);
    HOST_CHECK(Fake.vertex.handle == Fake.vertex_handle && (Fake.vertex.handle & 1));
    HOST_CHECK(Fake.vertex_size == 12 && Fake.vertex_code[0] == code[0] && Fake.vertex_code[1] == 0xdc1);
    HOST_CHECK(Fake.vertex_code[2] == 0xffff);
    HOST_CHECK(Fake.vertex.used[0] == 5 && Fake.vertex.used[6] == 0x80 && Fake.vertex.defined[0] == 0x80);
    HOST_CHECK(Fake.vertex.integers == 3 && Fake.vertex.booleans == 6);
    HOST_CHECK(Fake.vertex.defined_integers == 1 && Fake.vertex.defined_booleans == 2);
    HOST_CHECK(Fake.vertex.constant_count == 200 && Fake.draw.float_constants == floats);
    HOST_CHECK(Fake.draw.integer_constants && Fake.draw.boolean_constants);
    HOST_CHECK(Fake.declaration_creates == 1 && Fake.declaration_count == 2 && !Fake.element.Offset);
    HOST_CHECK(Fake.layout.handle == Fake.declaration && Fake.layout.sizes[0] == 5 && Fake.layout.stride == 20);

    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == 2 && Fake.vertex_creates == 1 && Fake.declaration_creates == 1);
    handle = Fake.declaration;
    Fake.layout_kind = 1;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.declaration_creates == 2 && Fake.layout.handle != handle && Fake.layout.sizes[0] == 6);
    Fake.layout_kind = 0;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.declaration_creates == 2 && Fake.layout.handle == handle && Fake.layout.sizes[0] == 5);

    Fake.layout_count = 1;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.declaration_creates == 3 && Fake.declaration_count == 1);
    Fake.layout_count = 0;

    for (i = 3; i < XDDM_DECLARATIONS; ++i)
    {
        Fake.layout_kind = i;
        draw_once(&view, NULL, NULL);
    }
    HOST_CHECK(Fake.declaration_creates == XDDM_DECLARATIONS && !Fake.declaration_deletes);
    Fake.layout_kind = 0;
    draw_once(&view, NULL, NULL);
    first = handle;
    Fake.layout_kind = i;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.declaration_creates == XDDM_DECLARATIONS + 1 && Fake.declaration_deletes == 1);
    HOST_CHECK(Fake.deleted_declaration != first && Fake.declaration == Fake.deleted_declaration);
    Fake.layout_kind = 0;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.declaration_creates == XDDM_DECLARATIONS + 1 && Fake.layout.handle == first);

    handle = Fake.vertex.handle;
    second = make_shader(WINED3D_SHADER_TYPE_VERTEX, 2, 0, code);
    second.reg_maps.usesrelconstF = 1;
    compile(&second);
    State->shader[WINED3D_SHADER_TYPE_VERTEX] = &second;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.vertex_creates == 2 && Fake.vertex.handle != handle && Fake.vertex.used[0] == 0xffffffff);
    HOST_CHECK(Fake.vertex.used[5] == 0xffffffff && Fake.vertex.used[6] == 0xff && !Fake.vertex.used[7]);
    adapter_xddm_flush_context(context());
    destroy(&second);
    adapter_xddm_flush_context(context());
    HOST_CHECK(Fake.vertex_deletes == 1);
    State->shader[WINED3D_SHADER_TYPE_VERTEX] = &shader;

    i = Fake.draws;
    Fake.layout_fails = TRUE;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == i + 1 && !Fake.draw.vertex && Fake.draw.program && Fake.draw.float_constants == floats);
    Fake.layout_fails = FALSE;
    State->render_states[WINED3D_RS_SOFTWAREVERTEXPROCESSING] = TRUE;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == i + 2 && !Fake.draw.vertex && Fake.draw.program);
    State->render_states[WINED3D_RS_SOFTWAREVERTEXPROCESSING] = FALSE;

    Fake.lose_submit = 1;
    xddm_stream_render_state(&Device.stream, D3DRS_ZENABLE, TRUE);
    adapter_xddm_flush_context(context());
    HOST_CHECK(Device.lost);
    deletes = Fake.declaration_deletes;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == i + 3 && Fake.draw.vertex && Fake.vertex_creates == 3 && Fake.context_creates == 2);
    HOST_CHECK(Fake.declaration_creates == XDDM_DECLARATIONS + 2 && Fake.declaration_deletes == deletes);
    release_everything(&Device);
    HOST_CHECK(list_empty(&Device.declarations));

    draw_once(&view, NULL, NULL);
    destroy(&shader);
    list_init(&shader.constantsF);
    Adapter.shader_ops.shader_precompile(NULL, &shader);
    i = Fake.draws;
    Fake.lose_submit = 1;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == i + 1 && Fake.draw.vertex);
    release_everything(&Device);
    Fake.vertex_creates = 3;
    i -= 2;

    Fake.fail_vertex = 1;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == i + 4 && !Fake.draw.vertex && Fake.draw.program);
    Fake.fail_vertex = 0;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == i + 5 && !Fake.draw.vertex && Fake.vertex_creates == 3);
    destroy(&shader);
    list_init(&shader.constantsF);
    Adapter.shader_ops.shader_precompile(NULL, &shader);
    Fake.fail_declaration = 1;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == i + 6 && !Fake.draw.vertex && Fake.draw.program && list_empty(&Device.declarations));
    Fake.fail_declaration = 0;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == i + 7 && !Fake.draw.vertex);
    destroy(&shader);
    State->shader[WINED3D_SHADER_TYPE_VERTEX] = NULL;
    State->vertex_declaration = NULL;
    ShaderConstants[0] = ShaderConstants[6] = 0;
    HOST_CHECK(!Fake.programs && list_empty(&Device.shaders[XDDM_VERTEX_SHADER]));
    finish();
}

static void test_declared_vertex_shader(void)
{
    static const DWORD code[] = {0xfffe0101, 0xffff};
    static struct wined3d_vertex_declaration declaration;
    struct wined3d_shader shader, second;
    struct wined3d_rendertarget_view view;
    unsigned int i, creates, deletes;
    DWORD handle, other;

    setup(8);
    Kernel.info.caps.VertexShaderVersion = D3DVS_VERSION(1, 1);
    Kernel.info.caps.MaxVertexShaderConst = 96;
    view = view_of(make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1));
    ShaderConstants[0] = 5;
    shader = make_shader(WINED3D_SHADER_TYPE_VERTEX, 1, 1, code);
    second = make_shader(WINED3D_SHADER_TYPE_VERTEX, 1, 1, code);
    compile(&shader);
    compile(&second);
    State->shader[WINED3D_SHADER_TYPE_VERTEX] = &shader;
    State->vertex_declaration = &declaration;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == 1 && Fake.draw.vertex && !Fake.draw.program && Fake.declaration_creates == 1);
    HOST_CHECK(Fake.declared_tokens[0] == 0x20000000 && Fake.declared_tokens[2] == 0xffffffff);
    HOST_CHECK(Fake.declared_code[0] == code[0] && Fake.declared_code[1] == 0xbc1);
    HOST_CHECK(Fake.layout.handle == Fake.declaration && Fake.vertex.handle == Fake.declaration);
    HOST_CHECK(Fake.vertex.constant_count == 96 && Fake.vertex.used[0] == 5);
    handle = Fake.declaration;

    Kernel.info.caps.VertexProcessingCaps = D3DVTXPCAPS_NO_VSDT_UBYTE4;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.declaration_creates == 1 && Fake.vertex.handle == handle);
    Fake.layout_kind = 1;
    draw_once(&view, NULL, NULL);
    other = Fake.vertex.handle;
    HOST_CHECK(Fake.declaration_creates == 2 && other != handle && Fake.declared_tokens[1] == 1);
    Fake.layout_kind = 0;
    State->shader[WINED3D_SHADER_TYPE_VERTEX] = &second;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.declaration_creates == 3 && Fake.vertex.handle != handle && Fake.vertex.handle != other);
    State->shader[WINED3D_SHADER_TYPE_VERTEX] = &shader;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.declaration_creates == 3 && Fake.vertex.handle == handle);

    destroy(&shader);
    adapter_xddm_flush_context(context());
    HOST_CHECK(Fake.declaration_deletes == 2 && !Fake.declaration_exists[handle] && !Fake.declaration_exists[other]);
    State->shader[WINED3D_SHADER_TYPE_VERTEX] = &second;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.declaration_creates == 3 && Fake.declaration_exists[Fake.vertex.handle % 512]);

    for (i = 1; i < XDDM_DECLARATIONS; ++i)
    {
        Fake.layout_kind = i;
        draw_once(&view, NULL, NULL);
    }
    HOST_CHECK(Fake.declaration_creates == XDDM_DECLARATIONS + 2 && Fake.declaration_deletes == 2);
    Fake.layout_kind = 0;
    draw_once(&view, NULL, NULL);
    handle = Fake.vertex.handle;
    Fake.layout_kind = XDDM_DECLARATIONS;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.declaration_creates == XDDM_DECLARATIONS + 3 && Fake.declaration_deletes == 3);
    HOST_CHECK(Fake.deleted_declaration != handle);

    i = Fake.draws;
    creates = Fake.declaration_creates;
    deletes = Fake.declaration_deletes;
    Fake.layout_kind = XDDM_DECLARATIONS + 1;
    Fake.tokens_fail = TRUE;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == i + 1 && !Fake.draw.vertex && Fake.draw.program);
    HOST_CHECK(Fake.declaration_creates == creates && Fake.declaration_deletes == deletes);
    Fake.tokens_fail = FALSE;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == i + 2 && Fake.draw.vertex);

    creates = Fake.declaration_creates;
    deletes = Fake.declaration_deletes;
    Fake.lose_submit = 1;
    xddm_stream_render_state(&Device.stream, D3DRS_ZENABLE, TRUE);
    adapter_xddm_flush_context(context());
    HOST_CHECK(Device.lost);
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == i + 3 && Fake.draw.vertex && Fake.declaration_creates == creates + 1);
    HOST_CHECK(Fake.declaration_deletes == deletes);
    release_everything(&Device);
    HOST_CHECK(list_empty(&Device.declarations));

    draw_once(&view, NULL, NULL);
    Fake.layout_kind = 0;
    creates = Fake.declaration_creates;
    Fake.lose_submit = 1;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == i + 5 && Fake.draw.vertex && Fake.declaration_creates == creates + 1);
    release_everything(&Device);
    creates = Fake.declaration_creates - 1;
    i += 2;

    Fake.fail_vertex = 1;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == i + 4 && !Fake.draw.vertex && Fake.draw.program && list_empty(&Device.declarations));
    Fake.fail_vertex = 0;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == i + 5 && !Fake.draw.vertex && Fake.declaration_creates == creates + 1);
    destroy(&second);
    State->shader[WINED3D_SHADER_TYPE_VERTEX] = NULL;
    State->vertex_declaration = NULL;
    ShaderConstants[0] = 0;
    HOST_CHECK(!Fake.programs && list_empty(&Device.shaders[XDDM_VERTEX_SHADER]));
    finish();
}

static void test_card_vertex_limits(void)
{
    static const DWORD code[] = {0xfffe0200, 0xffff};
    static struct wined3d_vertex_declaration declaration;
    static const struct
    {
        unsigned int level;
        DWORD version;
        unsigned int major, sampler, constant;
        BOOL card;
    }
    tests[] =
    {
        { 9, D3DVS_VERSION(3, 0), 3, 0, 95, TRUE },
        { 9, D3DVS_VERSION(3, 0), 1, 0, 0, TRUE },
        { 9, D3DVS_VERSION(3, 0), 3, 0, 96, FALSE },
        { 9, D3DVS_VERSION(3, 0), 3, 1, 0, FALSE },
        { 9, D3DVS_VERSION(1, 1), 2, 0, 0, FALSE },
        { 9, 0, 1, 0, 0, FALSE },
        { 8, D3DVS_VERSION(1, 1), 1, 0, 95, TRUE },
        { 8, D3DVS_VERSION(3, 0), 3, 1, 0, FALSE },
        { 8, D3DVS_VERSION(1, 1), 1, 0, 96, FALSE },
        { 8, 0, 1, 0, 0, FALSE },
        { 7, D3DVS_VERSION(1, 1), 1, 0, 0, FALSE },
    };
    struct wined3d_rendertarget_view view;
    struct wined3d_shader shader;
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(tests); ++i)
    {
        setup(tests[i].level);
        Kernel.info.caps.VertexShaderVersion = tests[i].version;
        Kernel.info.caps.MaxVertexShaderConst = 96;
        Kernel.info.caps.VertexTextureFilterCaps = tests[i].level < 9 ? D3DPTFILTERCAPS_MINFPOINT : 0;
        view = view_of(make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1));
        ShaderConstants[tests[i].constant / 32] |= 1u << (tests[i].constant % 32);
        shader = make_shader(WINED3D_SHADER_TYPE_VERTEX, tests[i].major, 0, code);
        shader.reg_maps.resource_info[tests[i].level < 9 ? 0 : 17].type = tests[i].sampler ? WINED3D_SHADER_RESOURCE_TEXTURE_2D : 0;
        compile(&shader);
        State->shader[WINED3D_SHADER_TYPE_VERTEX] = &shader;
        State->vertex_declaration = &declaration;
        draw_once(&view, NULL, NULL);
        HOST_CHECK_MSG(Fake.draws == 1 && !!Fake.draw.vertex == tests[i].card, "%u", i);
        destroy(&shader);
        State->shader[WINED3D_SHADER_TYPE_VERTEX] = NULL;
        State->vertex_declaration = NULL;
        memset(ShaderConstants, 0, sizeof(ShaderConstants));
        finish();
    }
}

static void test_vertex_texture_caps(void)
{
    static const struct
    {
        unsigned int level;
        DWORD version, filters, expected;
        BOOL card;
    }
    tests[] =
    {
        { 9, D3DVS_VERSION(3, 0), 0x07070700, 0x03030300, TRUE },
        { 9, D3DVS_VERSION(3, 0), 0, 0, TRUE },
        { 9, D3DVS_VERSION(2, 0), 0x01000100, 0x03030300, FALSE },
        { 8, D3DVS_VERSION(3, 0), 0x01000100, 0x03030300, FALSE },
        { 7, 0, 0, 0x03030300, FALSE },
    };
    const struct wined3d_format *format;
    struct wined3d_caps caps;
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(tests); ++i)
    {
        setup(tests[i].level);
        Kernel.info.caps.VertexShaderVersion = tests[i].version;
        Kernel.info.caps.VertexTextureFilterCaps = tests[i].filters;
        memset(&caps, 0, sizeof(caps));
        adapter_xddm_get_wined3d_caps(&Adapter.a, &caps);
        HOST_CHECK_MSG(caps.VertexTextureFilterCaps == tests[i].expected, "%u: %#x", i, caps.VertexTextureFilterCaps);
        free(Adapter.a.formats);
        HOST_CHECK(wined3d_adapter_xddm_init_format_info(&Adapter.a, describe_format));
        format = format_of(WINED3DFMT_R32_FLOAT);
        HOST_CHECK(!!(format->caps[WINED3D_GL_RES_TYPE_TEX_2D] & WINED3D_FORMAT_CAP_VTF) == tests[i].card);
        HOST_CHECK(!!(format->caps[WINED3D_GL_RES_TYPE_TEX_CUBE] & WINED3D_FORMAT_CAP_VTF) == tests[i].card);
        HOST_CHECK(!(format->caps[WINED3D_GL_RES_TYPE_TEX_3D] & WINED3D_FORMAT_CAP_VTF));
        HOST_CHECK(!(format_of(WINED3DFMT_B5G6R5_UNORM)->caps[WINED3D_GL_RES_TYPE_TEX_2D] & WINED3D_FORMAT_CAP_VTF));
        HOST_CHECK(format->attrs & WINED3D_FORMAT_ATTR_SOFTWARE_VTF);
        HOST_CHECK(format_of(WINED3DFMT_R32G32B32A32_FLOAT)->attrs & WINED3D_FORMAT_ATTR_SOFTWARE_VTF);
        HOST_CHECK(format_of(WINED3DFMT_DXT3)->attrs & WINED3D_FORMAT_ATTR_SOFTWARE_VTF);
        HOST_CHECK(!(format_of(WINED3DFMT_D16_UNORM)->attrs & WINED3D_FORMAT_ATTR_SOFTWARE_VTF));
        finish();
    }
}

static struct wined3d_texture *make_cpu_texture(enum wined3d_format_id format, unsigned int width,
        unsigned int height, unsigned int levels, unsigned int faces)
{
    struct wined3d_resource_desc desc;
    struct wined3d_texture *texture = NULL;

    memset(&desc, 0, sizeof(desc));
    desc.resource_type = WINED3D_RTYPE_TEXTURE_2D;
    desc.format = format;
    desc.usage = WINED3DUSAGE_SCRATCH | (faces > 1 ? WINED3DUSAGE_LEGACY_CUBEMAP : 0);
    desc.bind_flags = WINED3D_BIND_SHADER_RESOURCE;
    desc.access = WINED3D_RESOURCE_ACCESS_CPU | WINED3D_RESOURCE_ACCESS_MAP_R | WINED3D_RESOURCE_ACCESS_MAP_W;
    desc.width = width;
    desc.height = height;
    desc.depth = 1;
    HOST_CHECK(adapter_xddm_create_texture(&Device.n.d, &desc, faces, levels, 0, &Parent, &wined3d_null_parent_ops,
            &texture) == WINED3D_OK);
    if (!texture)
        exit(1);
    return texture;
}

static void test_scratch_sizes(void)
{
    setup(7);
    Kernel.info.caps.TextureCaps = D3DPTEXTURECAPS_POW2 | D3DPTEXTURECAPS_SQUAREONLY;
    Kernel.info.caps.MaxTextureAspectRatio = 1;
    init_d3d_info(&Adapter, 0);
    HOST_CHECK(make_cpu_texture(WINED3DFMT_B8G8R8A8_UNORM, 100, 60, 1, 1)->resource.width == 100);
    HOST_CHECK(make_cpu_texture(WINED3DFMT_B8G8R8A8_UNORM, 2048, 1024, 1, 1)->resource.width == 2048);
    finish();
}

static void test_vertex_textures(void)
{
    static const DWORD code[] = {0xfffe0300, 0xffff};
    static struct wined3d_vertex_declaration declaration;
    struct wined3d_shader_resource_view views[4];
    const struct xddm_sample_texture *samples;
    struct wined3d_texture *card, *scratch, *cube, *palette;
    struct wined3d_rendertarget_view view;
    struct wined3d_sampler sampler;
    struct wined3d_bo_address data;
    struct wined3d_shader shader;
    unsigned int i, row_pitch, slice_pitch;

    setup(9);
    Kernel.info.caps.VertexShaderVersion = D3DVS_VERSION(3, 0);
    Kernel.info.caps.MaxVertexShaderConst = 256;
    Kernel.info.caps.VertexTextureFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MAGFPOINT;
    view = view_of(make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1));
    card = make(WINED3DFMT_R32_FLOAT, WINED3D_BIND_SHADER_RESOURCE, WINED3DUSAGE_MANAGED, 16, 16, 2);
    wined3d_texture_load_location(card, 1, context(), WINED3D_LOCATION_SYSMEM);
    wined3d_texture_get_bo_address(card, 1, &data, WINED3D_LOCATION_SYSMEM);
    *(float *)data.addr = 7.5f;
    wined3d_texture_invalidate_location(card, 1, ~WINED3D_LOCATION_SYSMEM);
    card->lod = 1;
    scratch = make_cpu_texture(WINED3DFMT_DXT3, 8, 8, 4, 1);
    cube = make_cpu_texture(WINED3DFMT_B8G8R8A8_UNORM, 8, 8, 2, 6);
    palette = make_cpu_texture(WINED3DFMT_P8_UINT, 8, 8, 1, 1);
    memset(views, 0, sizeof(views));
    memset(&sampler, 0, sizeof(sampler));
    sampler.desc.min_filter = WINED3D_TEXF_LINEAR;
    views[0].resource = &card->resource;
    views[1].resource = &scratch->resource;
    views[2].resource = &cube->resource;
    views[3].resource = &palette->resource;

    shader = make_shader(WINED3D_SHADER_TYPE_VERTEX, 3, 0, code);
    shader.reg_maps.resource_info[0].type = WINED3D_SHADER_RESOURCE_TEXTURE_2D;
    shader.reg_maps.resource_info[2].type = WINED3D_SHADER_RESOURCE_TEXTURE_CUBE;
    compile(&shader);
    State->shader[WINED3D_SHADER_TYPE_VERTEX] = &shader;
    State->vertex_declaration = &declaration;
    State->shader_resource_view[WINED3D_SHADER_TYPE_VERTEX][0] = &views[0];
    State->shader_resource_view[WINED3D_SHADER_TYPE_VERTEX][1] = &views[0];
    State->shader_resource_view[WINED3D_SHADER_TYPE_VERTEX][2] = &views[1];
    for (i = 0; i < 4; ++i)
        State->sampler[WINED3D_SHADER_TYPE_VERTEX][i] = &sampler;

    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == 1 && Fake.draw.vertex && !Fake.draw.program && !Fake.draw.vertex_samples);
    HOST_CHECK(Fake.draw.vertex && Fake.draw.vertex->samplers == 5);
    HOST_CHECK(Fake.draw.vertex_textures[0].id == surface_id(card) && Fake.draw.vertex_textures[0].mipmapped);
    HOST_CHECK(Fake.draw.vertex_textures[0].lod == 1 && !Fake.draw.vertex_textures[1].id && !Fake.draw.vertex_textures[2].id);
    HOST_CHECK(texture_xddm(card)->storage && texture_xddm(card)->storage->batch == Device.batch);
    HOST_CHECK(texture_xddm(card)->storage && *(float *)memory(card, 1) == 7.5f);

    State->shader_resource_view[WINED3D_SHADER_TYPE_VERTEX][0] = NULL;
    State->shader_resource_view[WINED3D_SHADER_TYPE_VERTEX][2] = &views[0];
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == 2 && !Fake.draw.vertex_textures[0].id && Fake.draw.vertex_textures[2].id == surface_id(card));
    State->shader_resource_view[WINED3D_SHADER_TYPE_VERTEX][0] = &views[0];

    wined3d_texture_get_bo_address(card, 1, &data, WINED3D_LOCATION_SYSMEM);
    *(float *)data.addr = 0.0f;
    wined3d_texture_invalidate_location(card, 1, WINED3D_LOCATION_SYSMEM);
    State->render_states[WINED3D_RS_SOFTWAREVERTEXPROCESSING] = TRUE;
    State->shader_resource_view[WINED3D_SHADER_TYPE_VERTEX][1] = &views[1];
    State->shader_resource_view[WINED3D_SHADER_TYPE_VERTEX][2] = &views[2];
    draw_once(&view, NULL, NULL);
    samples = Fake.draw.vertex_samples;
    HOST_CHECK(Fake.draws == 3 && Fake.draw.program && samples && !Fake.draw.vertex_textures[0].id);
    if (samples)
    {
        HOST_CHECK(samples[0].format == card->resource.format && samples[0].level_count == 2 && samples[0].face_count == 1);
        HOST_CHECK(samples[0].levels[0][1].width == 8 && *(const float *)samples[0].levels[0][1].data == 7.5f);
        HOST_CHECK(samples[0].desc.min_filter == WINED3D_TEXF_LINEAR && samples[0].desc.mip_base_level == 1);
        HOST_CHECK(!samples[1].format && !samples[3].format);
        HOST_CHECK(samples[2].format == cube->resource.format && samples[2].face_count == 6 && samples[2].level_count == 2);
        wined3d_texture_get_bo_address(cube, 11, &data, WINED3D_LOCATION_SYSMEM);
        wined3d_texture_get_pitch(cube, 1, &row_pitch, &slice_pitch);
        HOST_CHECK(samples[2].levels[0][1].width == 4 && samples[2].levels[1][0].width == 8);
        HOST_CHECK(samples[2].levels[5][1].data == data.addr && samples[2].levels[5][1].width == 4);
        HOST_CHECK(samples[2].levels[5][1].row_pitch == row_pitch && samples[2].levels[5][1].height == 4);
    }
    destroy(&shader);

    Kernel.info.caps.VertexTextureFilterCaps = 0;
    State->render_states[WINED3D_RS_SOFTWAREVERTEXPROCESSING] = FALSE;
    shader.reg_maps.resource_info[1].type = shader.reg_maps.resource_info[3].type = WINED3D_SHADER_RESOURCE_TEXTURE_2D;
    State->shader_resource_view[WINED3D_SHADER_TYPE_VERTEX][3] = &views[3];
    sampler.desc.mip_base_level = 3;
    compile(&shader);
    draw_once(&view, NULL, NULL);
    samples = Fake.draw.vertex_samples;
    HOST_CHECK(Fake.draws == 4 && Fake.draw.program && !Fake.draw.vertex && samples);
    if (samples)
    {
        HOST_CHECK(samples[1].format == scratch->resource.format && samples[1].level_count == 4);
        HOST_CHECK(samples[0].desc.mip_base_level == 3 && !samples[3].format);
    }
    State->shader_resource_view[WINED3D_SHADER_TYPE_VERTEX][0] = NULL;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draw.vertex_samples && !Fake.draw.vertex_samples[0].format);

    for (i = 0; i < XDDM_VERTEX_STAGES; ++i)
        Device.stream.stage_state_known[XDDM_VERTEX_STAGE + i][0] = 0xff;
    adapter_xddm_destroy_texture(card);
    for (i = 0; i < XDDM_VERTEX_STAGES; ++i)
        HOST_CHECK(Device.stream.stage_state_known[XDDM_VERTEX_STAGE + i][0] == 0xfe);
    destroy(&shader);
    memset(State->shader_resource_view, 0, sizeof(State->shader_resource_view));
    memset(State->sampler, 0, sizeof(State->sampler));
    State->shader[WINED3D_SHADER_TYPE_VERTEX] = NULL;
    State->vertex_declaration = NULL;
    finish();
}

static void test_pixel_shader_3(void)
{
    static const DWORD code[] = {0xffff0300, 0xffff};
    static struct wined3d_shader_signature_element inputs[] =
    {
        { .semantic_name = "COLOR", .semantic_idx = 4 },
        { .semantic_name = "TEXCOORD", .semantic_idx = 2 },
        { .semantic_name = "TEXCOORD", .semantic_idx = 7 },
        { .semantic_name = "TEXCOORD", .semantic_idx = 9 },
    };
    struct wined3d_ivec4 integers[WINED3D_MAX_CONSTS_I];
    BOOL booleans[WINED3D_MAX_CONSTS_B];
    struct wined3d_rendertarget_view view;
    struct wined3d_shader shader;

    setup(9);
    Kernel.info.caps.PixelShaderVersion = D3DPS_VERSION(3, 0);
    init_d3d_info(&Adapter, 0);
    view = view_of(make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1));
    ShaderConstants[6] = 0x80000000;
    shader = make_shader(WINED3D_SHADER_TYPE_PIXEL, 3, 0, code);
    shader.input_signature.elements = inputs;
    shader.input_signature.element_count = ARRAY_SIZE(inputs);
    shader.reg_maps.integer_constants = 0x8001;
    shader.reg_maps.boolean_constants = 2;
    shader.reg_maps.local_int_consts = 1;
    shader.reg_maps.local_bool_consts = 4;
    compile(&shader);
    State->shader[WINED3D_SHADER_TYPE_PIXEL] = &shader;
    Device.n.d.push_constants[WINED3D_PUSH_CONSTANTS_PS_I] = (void *)integers;
    Device.n.d.push_constants[WINED3D_PUSH_CONSTANTS_PS_B] = (void *)booleans;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == 1 && Fake.shader_creates == 1 && Fake.pixel.constant_count == 224);
    HOST_CHECK(Fake.pixel.coordinates == 0x84 && Fake.pixel.used[6] == 0x80000000 && !Fake.pixel.projects);
    HOST_CHECK(Fake.pixel.integers == 0x8001 && Fake.pixel.booleans == 2);
    HOST_CHECK(Fake.pixel.defined_integers == 1 && Fake.pixel.defined_booleans == 4);
    HOST_CHECK(Fake.draw.pixel_integers == integers && Fake.draw.pixel_booleans == booleans);
    State->shader[WINED3D_SHADER_TYPE_PIXEL] = NULL;
    ShaderConstants[6] = 0;
    destroy(&shader);
    finish();
}

static void test_pixel_shader(void)
{
    static const DWORD code[] = {0xffff0101, 0xffff}, code_14[] = {0xffff0104, 0xffff};
    struct wined3d_shader_lconst constants[3][2];
    struct wined3d_shader shaders[3], other;
    struct wined3d_rendertarget_view view;
    struct wined3d_shader_resource_view texture_view;
    struct wined3d_texture *texture, *unused;
    struct wined3d_vec4 floats[WINED3D_MAX_PS_CONSTS_F];
    unsigned int i;

    setup(8);
    Kernel.info.caps.PixelShaderVersion = D3DPS_VERSION(1, 4);
    init_d3d_info(&Adapter, 0);
    view = view_of(make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1));
    texture = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_SHADER_RESOURCE, WINED3DUSAGE_MANAGED, 16, 16, 1);
    unused = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_SHADER_RESOURCE, WINED3DUSAGE_MANAGED, 16, 16, 1);
    memset(&texture_view, 0, sizeof(texture_view));
    texture_view.resource = &texture->resource;
    ShaderConstants[0] = 0x5;
    for (i = 0; i < 3; ++i)
    {
        shaders[i] = make_shader(WINED3D_SHADER_TYPE_PIXEL, 1, i ? 4 : 1, i ? code_14 : code);
        shaders[i].reg_maps.resource_info[5].type = WINED3D_SHADER_RESOURCE_TEXTURE_2D;
        shaders[i].reg_maps.texcoord = 0x21;
        list_init(&shaders[i].constantsF);
        constants[i][0].idx = 2;
        constants[i][1].idx = 33;
        list_add_tail(&shaders[i].constantsF, &constants[i][0].entry);
        list_add_tail(&shaders[i].constantsF, &constants[i][1].entry);
        Adapter.shader_ops.shader_precompile(NULL, &shaders[i]);
    }
    HOST_CHECK(!Fake.programs);

    State->shader[WINED3D_SHADER_TYPE_PIXEL] = &shaders[0];
    State->shader_resource_view[WINED3D_SHADER_TYPE_PIXEL][5] = &texture_view;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == 1 && Fake.shader_creates == 1 && Fake.shader_size == 8 && Fake.shader_code == code[0]);
    HOST_CHECK(Fake.draw.pixel && Fake.pixel.handle == Fake.shader_handle && (Fake.pixel.handle & 1));
    HOST_CHECK(Fake.pixel.samplers == 0x20 && Fake.pixel.coordinates == 0x21 && Fake.pixel.projects);
    HOST_CHECK(Fake.pixel.used[0] == 5 && Fake.pixel.defined[0] == 4 && !Fake.pixel.defined[1]);
    HOST_CHECK(Fake.pixel.constant_count == 8);
    HOST_CHECK(Fake.draw.textures[5].id == surface_id(texture) && !Fake.draw.textures[0].id);
    HOST_CHECK(texture_xddm(texture)->storage->batch == Device.batch);
    HOST_CHECK(!Fake.draw.pixel_constants[WINED3D_MAX_PS_CONSTS_F - 1].w && !Fake.draw.pixel_constants[0].x);
    Device.n.d.push_constants[WINED3D_PUSH_CONSTANTS_PS_F] = (void *)floats;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == 2 && Fake.shader_creates == 1 && Fake.draw.pixel_constants == floats);

    State->shader[WINED3D_SHADER_TYPE_PIXEL] = &shaders[1];
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == 3 && Fake.shader_creates == 2 && !Fake.pixel.projects);
    adapter_xddm_flush_context(context());

    i = Fake.shader_handle;
    destroy(&shaders[1]);
    adapter_xddm_flush_context(context());
    HOST_CHECK(Fake.shader_deletes == 1 && Fake.deleted_handle == i);
    State->shader[WINED3D_SHADER_TYPE_PIXEL] = &shaders[2];
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.shader_creates == 3 && Fake.shader_handle != i);
    other = make_shader(WINED3D_SHADER_TYPE_PIXEL, 1, 4, code_14);
    compile(&other);
    State->shader[WINED3D_SHADER_TYPE_PIXEL] = &other;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.shader_creates == 4 && Fake.shader_handle == i);

    Fake.lose_submit = 1;
    adapter_xddm_flush_context(context());
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.context_creates == 2 && Fake.shader_creates == 5 && Fake.draws == 6);

    State->shader[WINED3D_SHADER_TYPE_PIXEL] = &shaders[0];
    Fake.lose_submit = 1;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.context_creates == 3 && Fake.shader_creates == 6 && Fake.draws == 7);

    destroy(&other);
    compile(&other);
    State->shader[WINED3D_SHADER_TYPE_PIXEL] = &other;
    adapter_xddm_flush_context(context());
    Fake.lose_submit = 1;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.context_creates == 4 && Fake.shader_creates == 7 && Fake.draws == 8);

    State->shader[WINED3D_SHADER_TYPE_PIXEL] = &shaders[2];
    Fake.fail_shader = 1;
    draw_once(&view, NULL, NULL);
    Fake.fail_shader = 0;
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.draws == 8 && Fake.shader_creates == 7);

    State->shader[WINED3D_SHADER_TYPE_PIXEL] = NULL;
    State->shader_resource_view[WINED3D_SHADER_TYPE_PIXEL][5] = NULL;
    destroy(&shaders[2]);
    adapter_xddm_flush_context(context());
    HOST_CHECK(Fake.shader_deletes == 1);
    release_everything(&Device);
    destroy(&shaders[0]);
    destroy(&other);
    HOST_CHECK(list_empty(&Device.shaders[XDDM_PIXEL_SHADER]));
    HOST_CHECK(!texture_xddm(unused)->storage || texture_xddm(unused)->draw == 0);
    ShaderConstants[0] = 0;
    finish();
}

static void test_shader_limits(void)
{
    const struct wined3d_d3d_limits *limits = &Adapter.a.d3d_info.limits;
    struct shader_caps shader;
    struct wined3d_caps caps;

    setup(7);
    HOST_CHECK(limits->vs_version == 3 && limits->vs_uniform_count == WINED3D_MAX_VS_CONSTS_F);
    HOST_CHECK(!limits->ps_version && limits->varying_count);
    HOST_CHECK(Adapter.a.d3d_info.feature_level >= WINED3D_FEATURE_LEVEL_9_3);
    HOST_CHECK(limits->pointsize_max == 1.0f);
    Kernel.info.caps.PixelShaderVersion = D3DPS_VERSION(1, 1);
    init_d3d_info(&Adapter, 0);
    HOST_CHECK(!limits->ps_version);
    Kernel.info.caps.VertexShaderVersion = D3DVS_VERSION(1, 1);
    Adapter.shader_ops.shader_get_caps(&Adapter.a, &shader);
    HOST_CHECK(!shader.vs_version && !shader.ps_version);

    setup(8);
    HOST_CHECK(!limits->ps_version && !limits->ps_1x_minor_version);
    Kernel.info.caps.MaxPointSize = 64.0f;
    Kernel.info.caps.PixelShaderVersion = D3DPS_VERSION(1, 1);
    Kernel.info.caps.PixelShader1xMaxValue = 1.0f;
    Kernel.info.caps.VertexShaderVersion = D3DVS_VERSION(1, 1);
    Kernel.info.caps.MaxVertexShaderConst = 96;
    init_d3d_info(&Adapter, 0);
    HOST_CHECK(limits->ps_version == 1 && limits->ps_1x_minor_version == 1 && limits->ps_uniform_count == 8);
    HOST_CHECK(limits->pointsize_max == 64.0f);
    Adapter.shader_ops.shader_get_caps(&Adapter.a, &shader);
    HOST_CHECK(shader.vs_version == 1 && shader.ps_version == 1 && shader.vs_uniform_count == 96);
    HOST_CHECK(shader.ps_1x_max_value == 1.0f && shader.ps_uniform_count == 8);
    memset(&caps, 0, sizeof(caps));
    adapter_xddm_get_wined3d_caps(&Adapter.a, &caps);
    HOST_CHECK(caps.PixelShaderVersion == D3DPS_VERSION(1, 1));

    Kernel.info.caps.PixelShaderVersion = D3DPS_VERSION(2, 0);
    Kernel.info.caps.VertexShaderVersion = D3DVS_VERSION(2, 0);
    Kernel.info.caps.MaxVertexShaderConst = 256;
    init_d3d_info(&Adapter, 0);
    HOST_CHECK(limits->ps_version == 1 && limits->ps_1x_minor_version == 4);
    adapter_xddm_get_wined3d_caps(&Adapter.a, &caps);
    HOST_CHECK(caps.PixelShaderVersion == D3DPS_VERSION(1, 4));
    finish();
}

static void test_draw_eviction(void)
{
    struct wined3d_texture *target, *textures[3];
    struct wined3d_rendertarget_view colour_view;
    struct wined3d_shader_resource_view views[3];
    unsigned int i;

    setup(7);
    target = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1);
    colour_view = view_of(target);
    memset(views, 0, sizeof(views));
    for (i = 0; i < 3; ++i)
    {
        textures[i] = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_SHADER_RESOURCE, WINED3DUSAGE_MANAGED, 16, 16, 1);
        views[i].resource = &textures[i]->resource;
    }
    Fake.resource_limit = 3;
    draw_once(&colour_view, NULL, &views[0]);
    draw_once(&colour_view, NULL, &views[1]);
    draw_once(&colour_view, NULL, &views[0]);
    draw_once(&colour_view, NULL, &views[2]);
    HOST_CHECK(texture_xddm(textures[0])->storage && !texture_xddm(textures[1])->storage);

    Fake.resource_limit = 2;
    drop_storage(texture_xddm(textures[0]));
    discard_gpu_contents(textures[0]);
    draw_once(&colour_view, NULL, &views[2]);
    State->shader_resource_view[WINED3D_SHADER_TYPE_PIXEL][1] = &views[1];
    Second = WINED3D_TOP_MODULATE;
    draw_once(&colour_view, NULL, &views[2]);
    Second = WINED3D_TOP_DISABLE;
    State->shader_resource_view[WINED3D_SHADER_TYPE_PIXEL][1] = NULL;
    HOST_CHECK(Fake.draws == 6);
    HOST_CHECK(texture_xddm(textures[2])->storage && !texture_xddm(textures[1])->storage);
    finish();
}

static void test_upload_part(void)
{
    const struct wined3d_box box = { 0, 0, 8, 4, 0, 1 };
    struct wined3d_const_bo_address source;
    struct wined3d_texture *texture;
    BYTE blocks[16];

    setup(7);
    memset(blocks, 0x66, sizeof(blocks));
    source.buffer_object = NULL;
    source.addr = blocks;
    texture = make(WINED3DFMT_DXT1, WINED3D_BIND_SHADER_RESOURCE, 0, 16, 16, 1);
    texture_xddm_upload_data(context(), &source, texture->resource.format, &box, 16, 16, texture, 0,
            WINED3D_LOCATION_TEXTURE_RGB, 4, 8, 0);
    HOST_CHECK(memory(texture, 0)[2 * 1024 + 8] == 0x66 && memory(texture, 0)[2 * 1024 + 23] == 0x66);
    HOST_CHECK(memory(texture, 0)[2 * 1024 + 7] == 0 && memory(texture, 0)[2 * 1024 + 24] == 0);
    HOST_CHECK(memory(texture, 0)[1024 + 8] == 0 && memory(texture, 0)[3 * 1024 + 8] == 0);
    finish();
}

static void test_lost(void)
{
    struct wined3d_texture *target, *texture;
    struct wined3d_rendertarget_view colour_view;
    struct wined3d_shader_resource_view texture_view;
    struct wined3d_bo_address data;

    setup(7);
    target = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1);
    texture = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_SHADER_RESOURCE, WINED3DUSAGE_MANAGED, 16, 16, 1);
    colour_view = view_of(target);
    memset(&texture_view, 0, sizeof(texture_view));
    texture_view.resource = &texture->resource;
    wined3d_texture_load_location(texture, 0, context(), WINED3D_LOCATION_SYSMEM);
    wined3d_texture_get_bo_address(texture, 0, &data, WINED3D_LOCATION_SYSMEM);
    data.addr[0] = 0x44;
    wined3d_texture_validate_location(texture, 0, WINED3D_LOCATION_SYSMEM);
    wined3d_texture_invalidate_location(texture, 0, ~WINED3D_LOCATION_SYSMEM);

    draw_once(&colour_view, NULL, &texture_view);
    Fake.lose_submit = 1;
    adapter_xddm_flush_context(context());
    HOST_CHECK(Device.lost);
    Fake.restore_fails = TRUE;
    draw_once(&colour_view, NULL, &texture_view);
    HOST_CHECK(Device.lost && Fake.draws == 1 && Fake.resources_at_restore == 0);
    HOST_CHECK(target->sub_resources[0].locations == WINED3D_LOCATION_DISCARDED);
    HOST_CHECK(texture->sub_resources[0].locations == WINED3D_LOCATION_SYSMEM);
    Fake.restore_fails = FALSE;
    draw_once(&colour_view, NULL, &texture_view);
    HOST_CHECK(!Device.lost && Fake.draws == 2 && Fake.context_creates == 2);
    HOST_CHECK(memory(texture, 0)[0] == 0x44);
    finish();
}

static void clear(struct wined3d_rendertarget_view *colour, struct wined3d_rendertarget_view *depth,
        const RECT *rects, unsigned int count, uint32_t flags)
{
    const struct wined3d_color value = { 1.0f, 0.5f, 0.0f, 1.0f };
    const RECT whole = { 0, 0, 64, 48 };
    struct wined3d_fb_state fb;

    memset(&fb, 0, sizeof(fb));
    fb.render_targets[0] = colour;
    fb.render_targets[1] = Extra[0];
    fb.render_targets[2] = Extra[1];
    fb.depth_stencil = depth;
    xddm_blitter_clear(&Blitter.b, &Device.n.d, colour ? Adapter.a.d3d_info.limits.max_rt_count : 0, &fb, count, rects, &whole, flags, &value, 1.0f, 0);
    adapter_xddm_flush_context(context());
}

static void test_clear(void)
{
    const RECT rects[] = { { -4, 0, 10, 10 }, { 60, 40, 100, 100 }, { 70, 0, 80, 10 } };
    struct wined3d_texture *target, *depth, *narrow;
    struct wined3d_rendertarget_view colour_view, depth_view, narrow_view;

    setup(7);
    target = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1);
    depth = make(WINED3DFMT_D16_UNORM, WINED3D_BIND_DEPTH_STENCIL, 0, 64, 48, 1);
    narrow = make(WINED3DFMT_D16_UNORM, WINED3D_BIND_DEPTH_STENCIL, 0, 32, 48, 1);
    colour_view = view_of(target);
    depth_view = view_of(depth);
    narrow_view = view_of(narrow);

    clear(&colour_view, &depth_view, NULL, 0, WINED3DCLEAR_TARGET | WINED3DCLEAR_ZBUFFER | WINED3DCLEAR_STENCIL);
    HOST_CHECK(Fake.clears == 1 && Fake.clear_flags == (D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER) && Fake.fills == 0);
    HOST_CHECK(Fake.clear_colour == 0xffff8000 && Fake.clear_rects == 1);
    HOST_CHECK(Fake.clear_rect.right == 64 && Fake.clear_rect.bottom == 48);
    HOST_CHECK(target->sub_resources[0].locations == WINED3D_LOCATION_TEXTURE_RGB);

    clear(&colour_view, NULL, rects, 3, WINED3DCLEAR_TARGET);
    HOST_CHECK(Fake.clears == 2 && Fake.clear_rects == 2 && Fake.clear_rect.left == 0 && Fake.clear_rect.right == 10);

    Cs.state.fb.render_targets[0] = &colour_view;
    clear(NULL, &depth_view, NULL, 0, WINED3DCLEAR_ZBUFFER);
    HOST_CHECK(Fake.clears == 3 && Fake.clear_flags == D3DCLEAR_ZBUFFER && Cpu.clears == 0);
    clear(NULL, &narrow_view, NULL, 0, WINED3DCLEAR_ZBUFFER);
    HOST_CHECK(Fake.clears == 3 && Cpu.clears == 1 && Cpu.flags == WINED3DCLEAR_ZBUFFER);
    Cs.state.fb.render_targets[0] = NULL;
    clear(NULL, &depth_view, NULL, 0, WINED3DCLEAR_ZBUFFER);
    HOST_CHECK(Fake.clears == 3 && Cpu.clears == 2);
    Cs.state.fb.render_targets[0] = &colour_view;
    clear(NULL, NULL, NULL, 0, WINED3DCLEAR_ZBUFFER | WINED3DCLEAR_SYNCHRONOUS);
    HOST_CHECK(Fake.clears == 3 && Cpu.clears == 2);
    Cs.state.fb.render_targets[0] = NULL;
    finish();
}

static DWORD blit(enum wined3d_blit_op op, struct wined3d_texture *src, const RECT *src_rect,
        struct wined3d_texture *dst, const RECT *dst_rect, const struct wined3d_color_key *key)
{
    return xddm_blitter_blit(&Blitter.b, op, context(), src, 0, WINED3D_LOCATION_TEXTURE_RGB, src_rect, dst, 0,
            WINED3D_LOCATION_SYSMEM, dst_rect, key, WINED3D_TEXF_POINT, NULL);
}

static void test_blit(void)
{
    const RECT whole = { 0, 0, 16, 16 }, half = { 0, 0, 8, 8 };
    struct wined3d_color_key key = { 5, 5 };
    struct wined3d_texture *a, *b, *other;

    setup(7);
    a = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 16, 16, 1);
    b = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 16, 16, 1);
    other = make(WINED3DFMT_B8G8R8A8_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 16, 16, 1);

    HOST_CHECK(blit(WINED3D_BLIT_OP_COLOR_BLIT, a, &whole, b, &whole, NULL) == WINED3D_LOCATION_TEXTURE_RGB);
    HOST_CHECK(Fake.copies == 1 && Fake.fills == 1 && !Fake.copy_keyed);
    HOST_CHECK(blit(WINED3D_BLIT_OP_COLOR_BLIT_CKEY, a, &half, b, &half, &key) == WINED3D_LOCATION_TEXTURE_RGB);
    HOST_CHECK(Fake.copies == 2 && Fake.fills == 2 && Fake.copy_keyed && Fake.copy_key == 5);
    key.color_space_high_value = 6;
    HOST_CHECK(blit(WINED3D_BLIT_OP_COLOR_BLIT_CKEY, a, &half, b, &half, &key) == WINED3D_LOCATION_SYSMEM);
    HOST_CHECK(blit(WINED3D_BLIT_OP_COLOR_BLIT, a, &whole, other, &whole, NULL) == WINED3D_LOCATION_SYSMEM);
    HOST_CHECK(blit(WINED3D_BLIT_OP_COLOR_BLIT, a, &whole, b, &half, NULL) == WINED3D_LOCATION_SYSMEM);
    HOST_CHECK(Cpu.blits == 3 && Fake.copies == 2);
    Kernel.info.caps1 |= DDCAPS_BLTSTRETCH;
    Kernel.info.fx_caps = DDFXCAPS_BLTSHRINKX | DDFXCAPS_BLTSHRINKY;
    HOST_CHECK(blit(WINED3D_BLIT_OP_COLOR_BLIT, a, &whole, b, &half, NULL) == WINED3D_LOCATION_TEXTURE_RGB);
    HOST_CHECK(blit(WINED3D_BLIT_OP_COLOR_BLIT, a, &half, b, &whole, NULL) == WINED3D_LOCATION_SYSMEM);

    b->sub_resources[0].locations = WINED3D_LOCATION_TEXTURE_RGB;
    Fake.lose_copy = 1;
    HOST_CHECK(blit(WINED3D_BLIT_OP_COLOR_BLIT, a, &whole, b, &whole, NULL) == WINED3D_LOCATION_TEXTURE_RGB);
    HOST_CHECK(Fake.restores == 1 && !Device.lost);
    finish();
}

static struct wined3d_swapchain Swapchain;
static struct wined3d_texture *Buffers[3];

static void make_swapchain(BOOL windowed, unsigned int count, enum wined3d_swap_effect effect)
{
    unsigned int i;

    memset(&Swapchain, 0, sizeof(Swapchain));
    Swapchain.device = &Device.n.d;
    Swapchain.swapchain_ops = &swapchain_xddm_ops;
    Swapchain.dc = (HDC)1;
    Swapchain.state.desc.windowed = windowed;
    Swapchain.state.desc.backbuffer_count = count;
    Swapchain.state.desc.backbuffer_width = SCREEN_WIDTH;
    Swapchain.state.desc.backbuffer_height = SCREEN_HEIGHT;
    Swapchain.state.desc.backbuffer_format = WINED3DFMT_B5G6R5_UNORM;
    Swapchain.state.desc.swap_effect = effect;
    Swapchain.back_buffers = Buffers;
    Accounting = 0;
    Swapchain.front_buffer = make(WINED3DFMT_B5G6R5_UNORM, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 1);
    for (i = 0; i < count; ++i)
        Buffers[i] = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 1);
    Accounting = WINED3DUSAGE_VIDMEM_ACCOUNTING;
    Swapchain.front_buffer->swapchain = &Swapchain;
    wined3d_resource_update_draw_binding(&Swapchain.front_buffer->resource);
    for (i = 0; i < count; ++i)
    {
        Buffers[i]->swapchain = &Swapchain;
        wined3d_resource_update_draw_binding(&Buffers[i]->resource);
    }
}

static void present_rect(const RECT *src, const RECT *dst, unsigned int interval)
{
    swapchain_xddm_present(&Swapchain, src, dst, 1, NULL, NULL, interval, 0);
}

static void test_flip(void)
{
    const RECT whole = { 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT }, part = { 0, 0, 8, 8 };
    struct wined3d_rendertarget_view view;
    const struct xddm_resource *chain;
    BYTE *first, *second;

    setup(7);
    Kernel.info.caps2 = DDCAPS2_FLIPNOVSYNC;
    HOST_CHECK(prepare_primary(&Device) && Fake.resources == 1);
    make_swapchain(FALSE, 2, WINED3D_SWAP_EFFECT_DISCARD);
    HOST_CHECK(Buffers[0]->resource.draw_binding == WINED3D_LOCATION_TEXTURE_RGB);
    view = view_of(Buffers[0]);
    draw_once(&view, NULL, NULL);
    HOST_CHECK(Fake.resources == 1 && Fake.exclusive);
    HOST_CHECK(Fake.desc.buffers == 3 && Fake.desc.caps == (DDSCAPS_PRIMARYSURFACE | DDSCAPS_3DDEVICE));
    chain = texture_xddm(Buffers[0])->storage->resource;
    first = memory(Buffers[0], 0);
    second = memory(Buffers[1], 0);
    HOST_CHECK(wined3d_texture_load_location(Buffers[0], 0, context(), WINED3D_LOCATION_SYSMEM));
    HOST_CHECK(Buffers[0]->sub_resources[0].locations & WINED3D_LOCATION_SYSMEM);

    present_rect(&whole, &whole, 0);
    HOST_CHECK(Fake.flips == 1 && chain->shown == 1 && Fake.flip_flags == DDFLIP_NOVSYNC && Fake.gdi_presents == 0);
    HOST_CHECK(memory(Buffers[0], 0) == second && memory(Swapchain.front_buffer, 0) == first);
    HOST_CHECK(Buffers[0]->sub_resources[0].locations == WINED3D_LOCATION_TEXTURE_RGB);
    HOST_CHECK(Buffers[1]->sub_resources[0].locations == WINED3D_LOCATION_TEXTURE_RGB);
    HOST_CHECK(Swapchain.front_buffer->sub_resources[0].locations == WINED3D_LOCATION_DRAWABLE);
    present_rect(&whole, &whole, 1);
    HOST_CHECK(chain->shown == 2 && Fake.flip_flags == 0);
    present_rect(&whole, &whole, 1);
    HOST_CHECK(chain->shown == 0 && memory(Buffers[0], 0) == first);

    Swapchain.state.desc.swap_effect = WINED3D_SWAP_EFFECT_COPY;
    present_rect(&part, &part, 0);
    HOST_CHECK(Fake.flips == 3 && Fake.copies == 1 && Fake.copy_to == chain && Fake.copy_from == chain);
    HOST_CHECK(Fake.copy_to_index == 0 && Fake.copy_from_index == 1 && Fake.copy_dst[0].right == 8);
    HOST_CHECK(memory(Buffers[0], 0) == first && Fake.waits == 0);
    texture_xddm(Buffers[0])->storage->resource->shown = 2;
    present_rect(&part, &part, 0);
    HOST_CHECK(Fake.copy_to_index == 2);
    present_rect(&part, &whole, 0);
    HOST_CHECK(Fake.gdi_presents == 1 && Fake.desktop == 1);

    Swapchain.swapchain_ops->swapchain_show_desktop(&Swapchain);
    HOST_CHECK(Fake.desktop == 2);
    finish();

    setup(7);
    Kernel.info.width = 2 * SCREEN_WIDTH;
    make_swapchain(FALSE, 1, WINED3D_SWAP_EFFECT_DISCARD);
    view = view_of(Buffers[0]);
    draw_once(&view, NULL, NULL);
    HOST_CHECK(!Fake.exclusive && Fake.desc.buffers == 1 && Fake.desc.caps & DDSCAPS_3DDEVICE);
    finish();
}

static void test_window(void)
{
    const RECT whole = { 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT };
    struct wined3d_rendertarget_view view;
    BYTE *first;

    setup(7);
    make_swapchain(TRUE, 1, WINED3D_SWAP_EFFECT_DISCARD);
    view = view_of(Buffers[0]);
    draw_once(&view, NULL, NULL);
    first = memory(Buffers[0], 0);
    Origin.x = 10;
    Origin.y = 5;
    SetRect(&Region[0], 10, 5, 40, 20);
    SetRect(&Region[1], 10, 20, 200, 200);
    RegionCount = 2;
    present_rect(&whole, &whole, 1);
    HOST_CHECK(Fake.submits == 1 && Fake.flips == 0 && Fake.copies == 2 && Fake.gdi_presents == 0 && Fake.waits == 1);
    HOST_CHECK(Fake.copy_to->desc.caps == DDSCAPS_PRIMARYSURFACE);
    HOST_CHECK(Fake.copy_src[0].left == 0 && Fake.copy_src[0].top == 0 && Fake.copy_src[0].right == 30 && Fake.copy_src[0].bottom == 15);
    HOST_CHECK(Fake.copy_dst[0].left == 10 && Fake.copy_dst[0].top == 5 && Fake.copy_dst[0].right == 40 && Fake.copy_dst[0].bottom == 20);
    HOST_CHECK(Fake.copy_dst[1].right == SCREEN_WIDTH && Fake.copy_dst[1].bottom == SCREEN_HEIGHT);
    HOST_CHECK(Fake.copy_src[1].right == SCREEN_WIDTH - 10 && Fake.copy_src[1].top == 15);
    HOST_CHECK(memory(Buffers[0], 0) == first);
    HOST_CHECK(Buffers[0]->sub_resources[0].locations == WINED3D_LOCATION_TEXTURE_RGB);

    Fake.lose_copy = 1;
    present_rect(&whole, &whole, 0);
    HOST_CHECK(Fake.restores == 1 && Fake.copies == 4 && Fake.gdi_presents == 0);

    Kernel.info.display_format = D3DFMT_X8R8G8B8;
    present_rect(&whole, &whole, 0);
    HOST_CHECK(Fake.gdi_presents == 1);
    finish();

    setup(7);
    make_swapchain(TRUE, 2, WINED3D_SWAP_EFFECT_DISCARD);
    view = view_of(Buffers[0]);
    draw_once(&view, NULL, NULL);
    first = memory(Buffers[0], 0);
    present_rect(&whole, &whole, 0);
    HOST_CHECK(memory(Buffers[0], 0) != first && memory(Buffers[1], 0) == first);
    finish();
}

static void test_window_multisample(void)
{
    const RECT whole = { 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT }, half = { 0, 0, SCREEN_WIDTH / 2, SCREEN_HEIGHT / 2 };

    Formats[0].blt_samples = 0xa;
    setup(8);
    Kernel.info.caps1 |= DDCAPS_BLTSTRETCH;
    Kernel.info.fx_caps = DDFXCAPS_BLTSHRINKX | DDFXCAPS_BLTSHRINKY;
    Samples = WINED3D_MULTISAMPLE_4_SAMPLES;
    make_swapchain(FALSE, 1, WINED3D_SWAP_EFFECT_DISCARD);
    Swapchain.state.desc.multisample_type = Samples;
    Samples = WINED3D_MULTISAMPLE_NONE;
    Origin.x = Origin.y = 0;
    Region[0] = whole;
    RegionCount = 1;
    present_rect(&whole, &whole, 0);
    HOST_CHECK(Fake.copies == 1 && !Fake.flips && !Fake.gdi_presents && !Fake.locks);
    HOST_CHECK(Fake.copy_from->desc.samples == 4 && !Fake.copy_to->desc.samples);
    present_rect(&whole, &half, 0);
    HOST_CHECK(Fake.copies == 1 && Fake.gdi_presents == 1);
    Formats[0].blt_samples = 0;
    finish();
}

static void write_byte(struct wined3d_texture *texture, BYTE value)
{
    struct wined3d_bo_address data;

    HOST_CHECK(wined3d_texture_load_location(texture, 0, context(), WINED3D_LOCATION_SYSMEM));
    wined3d_texture_get_bo_address(texture, 0, &data, WINED3D_LOCATION_SYSMEM);
    data.addr[0] = value;
    wined3d_texture_invalidate_location(texture, 0, ~WINED3D_LOCATION_SYSMEM);
}

static void test_shared(void)
{
    const DWORD gpu = WINED3D_LOCATION_TEXTURE_RGB;
    static const DDPIXELFORMAT format = { sizeof(format), DDPF_RGB, 0, {16}, {0xf800}, {0x7e0}, {0x1f} };
    struct wined3d_texture *front, *back, *depth, *managed;
    struct wined3d_rendertarget_view view, depth_view;
    struct wined3d_shader_resource_view texture_view;
    struct xddm_storage *chain, *z, *plain;
    DDPIXELFORMAT depth_format = format;
    struct xddm_device *kernel;
    DWORD mode = 7, id;
    HANDLE handle;
    LONG pitch;

    setup(7);
    kernel = wined3d_xddm_device_acquire(&Device.n.d);
    HOST_CHECK(kernel == &Kernel && Kernel.refcount == 1);
    Kernel.object = (HANDLE)0x77;
    HOST_CHECK(wined3d_xddm_device_object(kernel) == Kernel.object);
    Kernel.mode = 3;
    HOST_CHECK(wined3d_xddm_device_refresh(kernel, &mode) && mode == 3 && Fake.restores == 1);
    Fake.restore_fails = TRUE;
    HOST_CHECK(!wined3d_xddm_device_refresh(kernel, &mode));
    Fake.restore_fails = FALSE;
    Device.mode = Kernel.mode;
    wined3d_xddm_device_show_desktop(kernel);
    HOST_CHECK(Fake.desktop == 1);
    wined3d_xddm_device_release(kernel);
    HOST_CHECK(Kernel.refcount == 0);
    Adapter.ops.adapter_draw_primitive = NULL;
    HOST_CHECK(!wined3d_xddm_device_acquire(&Device.n.d));
    Adapter.ops.adapter_draw_primitive = adapter_xddm_draw_primitive;

    HOST_CHECK(prepare_primary(&Device) && Fake.resources == 1);
    HOST_CHECK(wined3d_xddm_chain_create(&Device.n.d, &format, DDSCAPS_PRIMARYSURFACE | DDSCAPS_3DDEVICE | DDSCAPS_FRONTBUFFER
            | DDSCAPS_BACKBUFFER | DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_VIDEOMEMORY, SCREEN_WIDTH, SCREEN_HEIGHT, 2, &chain) == DD_OK);
    HOST_CHECK(Fake.resources == 1 && !Device.primary && Fake.desc.buffers == 2 && Fake.desc.levels == 1 && Fake.desc.layers == 1);
    HOST_CHECK(Fake.desc.caps == (DDSCAPS_PRIMARYSURFACE | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY));
    HOST_CHECK(chain->resource->format.format == D3DFMT_R5G6B5 && chain->resource->format.pixel_format.dwRBitMask == 0xf800);
    chain->resource->surfaces[1].handle = (HANDLE)0x123;
    handle = wined3d_xddm_chain_surface(chain, 1, &pitch);
    HOST_CHECK(handle == (HANDLE)0x123 && pitch == 1024);
    wined3d_xddm_chain_incref(chain);
    depth_format.dwFlags = DDPF_ZBUFFER;
    HOST_CHECK(wined3d_xddm_chain_create(&Device.n.d, &depth_format, DDSCAPS_ZBUFFER | DDSCAPS_LOCALVIDMEM, SCREEN_WIDTH, SCREEN_HEIGHT, 1, &z) == DD_OK);
    HOST_CHECK(Fake.desc.caps == (DDSCAPS_ZBUFFER | DDSCAPS_LOCALVIDMEM) && Fake.resources == 2);

    Accounting = 0;
    front = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 1);
    back = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 1);
    depth = make(WINED3DFMT_D16_UNORM, WINED3D_BIND_DEPTH_STENCIL, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 1);
    managed = make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_SHADER_RESOURCE, WINED3DUSAGE_MANAGED, 16, 16, 1);
    Accounting = WINED3DUSAGE_VIDMEM_ACCOUNTING;
    HOST_CHECK(Fake.resources == 2);
    wined3d_xddm_texture_attach(front, chain, 0);
    wined3d_xddm_texture_attach(back, chain, 1);
    wined3d_xddm_texture_attach(depth, z, 0);
    wined3d_xddm_chain_decref(z);
    HOST_CHECK(back->sub_resources[0].locations == gpu && Fake.fills == 0);
    HOST_CHECK(memory(back, 0) == fake_resource(chain->resource)->memory[1]);

    view = view_of(back);
    depth_view = view_of(depth);
    memset(&texture_view, 0, sizeof(texture_view));
    texture_view.resource = &managed->resource;
    draw_once(&view, &depth_view, &texture_view);
    HOST_CHECK(Fake.draws == 1 && Fake.submits == 0 && Fake.resources == 3);
    wined3d_xddm_texture_sync(front, FALSE);
    HOST_CHECK(Fake.submits == 1 && Fake.target == surface_id(back) && Fake.depth == surface_id(depth));
    wined3d_xddm_texture_sync(back, FALSE);
    HOST_CHECK(Fake.submits == 1);

    write_byte(back, 0x33);
    HOST_CHECK(memory(back, 0)[0] == 0);
    wined3d_xddm_texture_sync(back, FALSE);
    HOST_CHECK(memory(back, 0)[0] == 0x33 && (back->sub_resources[0].locations & gpu));
    write_byte(back, 0x34);
    wined3d_xddm_texture_sync(back, TRUE);
    HOST_CHECK(memory(back, 0)[0] == 0x34 && back->sub_resources[0].locations == gpu);
    back->resource.pin_sysmem = 1;
    write_byte(back, 0x36);
    wined3d_xddm_texture_sync(back, FALSE);
    HOST_CHECK(back->sub_resources[0].locations == (gpu | WINED3D_LOCATION_SYSMEM));
    wined3d_xddm_texture_sync(back, TRUE);
    HOST_CHECK(back->sub_resources[0].locations == gpu);
    back->resource.pin_sysmem = 0;
    write_byte(managed, 0x35);
    wined3d_xddm_texture_sync(managed, TRUE);
    HOST_CHECK(managed->sub_resources[0].locations == WINED3D_LOCATION_SYSMEM);

    draw_once(&view, NULL, NULL);
    HOST_CHECK(wined3d_xddm_chain_flip(chain, 1, DDFLIP_NOVSYNC) == DD_OK);
    HOST_CHECK(Fake.submits == 2 && Fake.flips == 1 && Fake.flip_flags == DDFLIP_NOVSYNC && chain->resource->shown == 1);

    write_byte(back, 0x35);
    id = surface_id(back);
    wined3d_xddm_texture_attach(back, chain, 0);
    wined3d_xddm_texture_attach(front, chain, 1);
    HOST_CHECK(memory(front, 0)[0] == 0x35 && surface_id(front) == id && back->sub_resources[0].locations == gpu);

    Kernel.mode++;
    draw_once(&view, NULL, &texture_view);
    HOST_CHECK(Fake.restores == 3 && Fake.draws == 3 && Device.mode == Kernel.mode && Fake.context_creates == 2);
    HOST_CHECK(texture_xddm(back)->storage == chain && back->sub_resources[0].locations == gpu);
    Fake.lose_submit = 1;
    adapter_xddm_flush_context(context());
    HOST_CHECK(Device.lost);
    chain->has_colour_key = TRUE;
    HOST_CHECK(wined3d_xddm_chain_restore(chain) == DD_OK && Fake.resource_restores == 1 && !chain->has_colour_key);
    draw_once(&view, NULL, NULL);
    HOST_CHECK(!Device.lost && Fake.draws == 4 && texture_xddm(front)->storage == chain && texture_xddm(depth)->storage == z);

    HOST_CHECK(wined3d_texture_load_location(managed, 0, context(), gpu) && Fake.resources == 3);
    Fake.resource_limit = 3;
    HOST_CHECK(wined3d_xddm_chain_create(&Device.n.d, &format, DDSCAPS_OFFSCREENPLAIN, 16, 16, 1, &plain) == DD_OK);
    HOST_CHECK(!texture_xddm(managed)->storage && Fake.resources == 3);
    HOST_CHECK(wined3d_xddm_chain_create(&Device.n.d, &format, DDSCAPS_OFFSCREENPLAIN, 16, 16, 1, &z) == DDERR_OUTOFVIDEOMEMORY && !z);
    Fake.resource_limit = 0;
    wined3d_xddm_texture_attach(managed, plain, 0);
    texture_view.resource = &managed->resource;
    draw_once(&view, NULL, &texture_view);
    adapter_xddm_flush_context(context());
    HOST_CHECK(Fake.draw_texture == 0);
    wined3d_xddm_chain_decref(plain);
    wined3d_xddm_chain_decref(chain);
    wined3d_xddm_chain_decref(chain);
    finish();
}

static struct wined3d_rendertarget_view DirectView;
static struct wined3d_buffer *Vertices, *Extras, *Indices;

#define STRIDE 16
#define VERTEX(i) (0x1000 + (i))

static struct wined3d_buffer *make_buffer(unsigned int size, unsigned int usage, unsigned int bind)
{
    struct wined3d_buffer_desc desc;
    struct wined3d_buffer *buffer = NULL;

    memset(&desc, 0, sizeof(desc));
    desc.byte_width = size;
    desc.usage = usage;
    desc.bind_flags = bind;
    HOST_CHECK(Adapter.a.adapter_ops == &Adapter.ops);
    HOST_CHECK(adapter_xddm_create_buffer(&Device.n.d, &desc, NULL, &Parent, &wined3d_null_parent_ops, &buffer) == WINED3D_OK);
    if (!buffer)
        exit(1);
    return buffer;
}

static struct wined3d_buffer *make_vertices(unsigned int count, unsigned int usage)
{
    struct wined3d_buffer *buffer = make_buffer(count * STRIDE, usage, WINED3D_BIND_VERTEX_BUFFER);
    unsigned int i;

    for (i = 0; i < count; ++i)
        ((DWORD *)buffer->resource.heap_memory)[i * STRIDE / 4] = VERTEX(i);
    return buffer;
}

static void set_vertex(unsigned int index, DWORD value, uint32_t flags)
{
    ((DWORD *)Vertices->resource.heap_memory)[index * STRIDE / 4] = value;
    wined3d_buffer_xddm_changed(Vertices, index * STRIDE, STRIDE, flags);
}

static void bind_stream(unsigned int index, struct wined3d_buffer *buffer, unsigned int offset, unsigned int stride)
{
    State->streams[index].buffer = buffer;
    State->streams[index].offset = offset;
    State->streams[index].stride = stride;
}

static void add_element(unsigned int input, unsigned int stream, unsigned int offset, unsigned int size)
{
    struct xddm_vertex_layout *layout = &Fake.direct_layout;

    layout->elements[layout->count].Stream = stream;
    layout->elements[layout->count].Offset = offset;
    layout->inputs[layout->count] = input;
    layout->sizes[layout->count++] = size;
    context()->stream_info.elements[input].stream_idx = stream;
}

static void setup_direct(unsigned int level, unsigned int vertices, unsigned int usage)
{
    setup(level);
    if (!State)
        State = calloc(1, sizeof(*State));
    memset(State->streams, 0, sizeof(State->streams));
    memset(&Parameters, 0, sizeof(Parameters));
    State->index_buffer = NULL;
    State->index_offset = 0;
    State->index_format = WINED3DFMT_R16_UINT;
    Extras = Indices = NULL;
    Kernel.info.caps.DevCaps = D3DDEVCAPS_HWTRANSFORMANDLIGHT;
    Kernel.info.caps.DevCaps2 = level >= 9 ? D3DDEVCAPS2_STREAMOFFSET : 0;
    Kernel.info.caps.MaxStreams = level < 8 ? 0 : 2;
    Kernel.info.caps.MaxStreamStride = level < 8 ? 0 : 255;
    Kernel.info.caps.MaxVertexIndex = 0xffff;
    Kernel.info.caps.MaxPrimitiveCount = 0xffff;
    DirectView = view_of(make(WINED3DFMT_B5G6R5_UNORM, WINED3D_BIND_RENDER_TARGET, 0, 64, 48, 1));
    Fake.hardware = Fake.direct = TRUE;
    Fake.direct_layout.handle = 0x42;
    add_element(0, 0, 0, 12);
    add_element(5, 0, 12, 4);
    Vertices = make_vertices(vertices, usage);
    bind_stream(0, Vertices, 0, STRIDE);
}

static void set_indices(unsigned int size, const DWORD *values, unsigned int count, unsigned int usage)
{
    unsigned int i;

    Indices = make_buffer(count * size, usage, WINED3D_BIND_INDEX_BUFFER);
    for (i = 0; i < count; ++i)
    {
        if (size == 2)
            ((WORD *)Indices->resource.heap_memory)[i] = values[i];
        else
            ((DWORD *)Indices->resource.heap_memory)[i] = values[i];
    }
    State->index_buffer = Indices;
    State->index_format = size == 2 ? WINED3DFMT_R16_UINT : WINED3DFMT_R32_UINT;
    Parameters.indexed = TRUE;
}

static void draw_direct(void)
{
    draw_once(&DirectView, NULL, NULL);
}

static const struct buffer_record *submit(unsigned int back)
{
    adapter_xddm_flush_context(context());
    HOST_CHECK(Fake.buffer_draws > back);
    return &Fake.records[(Fake.buffer_draws - 1 - back) % ARRAY_SIZE(Fake.records)];
}

static void finish_direct(void)
{
    adapter_xddm_destroy_buffer(Vertices);
    if (Extras)
        adapter_xddm_destroy_buffer(Extras);
    if (Indices)
        adapter_xddm_destroy_buffer(Indices);
    HOST_CHECK(!Fake.buffers);
    memset(State->streams, 0, sizeof(State->streams));
    memset(&Parameters, 0, sizeof(Parameters));
    State->index_buffer = NULL;
    Primitive = WINED3D_PT_TRIANGLELIST;
    finish();
}

static void refused(const char *what);
static void accepted(const char *what);

static void test_direct_static(void)
{
    const struct buffer_record *record;
    unsigned int level, submits;

    for (level = 8; level <= 9; ++level)
    {
        setup_direct(level, 12, 0);
        Parameters.u.direct.start_idx = 3;
        Parameters.u.direct.index_count = 7;
        draw_direct();
        HOST_CHECK(!Fake.draws && Fake.buffer_creates == 1 && Fake.buffer_locks == 1);
        record = submit(0);
        HOST_CHECK(Fake.buffer_draws == 1 && record->vertex == VERTEX(3) && record->format == 0x42);
        HOST_CHECK(record->draw.primType == D3DPT_TRIANGLELIST && record->draw.StartIndex == 3 && record->draw.PrimitiveCount == 2);
        HOST_CHECK(record->sources[0].stride == STRIDE && !record->sources[0].offset);

        Parameters.u.direct.start_idx = 9;
        Parameters.u.direct.index_count = 3;
        draw_direct();
        HOST_CHECK(submit(0)->vertex == VERTEX(9) && Fake.buffer_creates == 1 && Fake.buffer_locks == 1);

        draw_direct();
        set_vertex(9, 0x77, 0);
        draw_direct();
        record = submit(0);
        HOST_CHECK(record->vertex == 0x77 && submit(1)->vertex == VERTEX(9));
        HOST_CHECK(Fake.buffer_locks == 2 && !Fake.lock_flags && !Fake.draws);

        set_vertex(10, 0x79, 0);
        Extras = make_vertices(12, 0);
        bind_stream(0, Extras, 0, STRIDE);
        draw_direct();
        submits = Fake.submits;
        bind_stream(0, Vertices, 0, STRIDE);
        draw_direct();
        HOST_CHECK(Fake.submits == submits && submit(0)->vertex == 0x77 && Fake.buffer_locks == 4);

        draw_direct();
        set_vertex(2, 0x78, WINED3D_MAP_NOOVERWRITE);
        Parameters.u.direct.start_idx = 2;
        draw_direct();
        HOST_CHECK(submit(0)->vertex == 0x78 && Fake.buffer_locks == 5 && Fake.lock_flags == DDLOCK_NOOVERWRITE);
        finish_direct();
    }

    setup_direct(9, 12, 0);
    wined3d_buffer_xddm_changed(Vertices, 0, 0, 0);
    HOST_CHECK(!Fake.buffer_creates);
    finish_direct();
}

static void test_direct_level7(void)
{
    static const DWORD values[] = {5, 6, 7, 11, 12, 10};
    const struct buffer_record *record;
    struct wined3d_buffer *other;

    setup_direct(7, 12, 0);
    Parameters.u.direct.start_idx = 3;
    Parameters.u.direct.index_count = 6;
    draw_direct();
    HOST_CHECK(!Fake.draws && Fake.buffer_creates == 1 && Fake.buffer_locks == 1);
    record = submit(0);
    HOST_CHECK(record->vertex == VERTEX(3) && record->format == 0x42 && record->draw.PrimitiveCount == 2);
    draw_direct();
    set_vertex(3, 0x99, 0);
    draw_direct();
    HOST_CHECK(submit(0)->vertex == 0x99 && submit(1)->vertex == VERTEX(3) && Fake.buffer_locks == 2 && !Fake.draws);
    Parameters.u.direct.start_idx = 6;
    accepted("last vertices");
    Parameters.u.direct.start_idx = 7;
    refused("past the end");
    Parameters.u.direct.start_idx = 0;
    bind_stream(0, Vertices, 24, STRIDE);
    accepted("offset");
    bind_stream(0, Vertices, 0, STRIDE + 4);
    refused("gap between vertices");
    bind_stream(0, Vertices, 0, STRIDE);
    Fake.direct_layout.handle = 0;
    refused("no vertex format");
    Fake.direct_layout.handle = 0x42;
    Fake.direct_layout.sizes[1] = 0;
    bind_stream(0, Vertices, 12, STRIDE);
    refused("unused bytes");
    Fake.direct_layout.sizes[1] = 4;
    Fake.direct_layout.sizes[0] = 8;
    bind_stream(0, Vertices, 8, STRIDE - 4);
    accepted("smaller vertices");
    Fake.direct_layout.sizes[0] = 12;
    bind_stream(0, Vertices, 0, STRIDE);

    set_indices(2, values, ARRAY_SIZE(values), 0);
    Parameters.u.direct.index_count = 3;
    draw_direct();
    record = submit(0);
    HOST_CHECK(!record->draw.BaseVertexIndex && record->vertex == VERTEX(5) && Fake.buffers == 1);
    Parameters.u.direct.base_vertex_idx = 2;
    draw_direct();
    HOST_CHECK(submit(0)->vertex == VERTEX(7));
    Parameters.u.direct.base_vertex_idx = -1;
    refused("negative base");
    Parameters.u.direct.base_vertex_idx = 0;
    Parameters.u.direct.start_idx = 3;
    refused("vertex past the end");
    Parameters.u.direct.start_idx = 0;
    other = Indices;
    set_indices(4, values, ARRAY_SIZE(values), 0);
    refused("wide indices");
    adapter_xddm_destroy_buffer(other);
    finish_direct();

    setup_direct(7, 0x10002, 0);
    Parameters.u.direct.index_count = 0x10000;
    Primitive = WINED3D_PT_LINELIST;
    accepted("most vertices");
    Parameters.u.direct.index_count = 0x10002;
    refused("too many vertices");
    Primitive = WINED3D_PT_TRIANGLESTRIP;
    Parameters.u.direct.index_count = 0x10001;
    refused("one vertex too many");
    Primitive = WINED3D_PT_TRIANGLELIST;
    Indices = make_buffer(2 * XDDM_COMMAND_SIZE, 0, WINED3D_BIND_INDEX_BUFFER);
    State->index_buffer = Indices;
    State->index_format = WINED3DFMT_R16_UINT;
    Parameters.indexed = TRUE;
    Parameters.u.direct.index_count = 36000;
    draw_direct();
    HOST_CHECK(Fake.draws == 2 && Fake.buffer_draws == 2 && Fake.records[1].draw.PrimitiveCount < 12000);
    adapter_xddm_flush_context(context());
    HOST_CHECK(Fake.records[1].draw.PrimitiveCount + Fake.records[2].draw.PrimitiveCount == 12000);
    Primitive = WINED3D_PT_TRIANGLESTRIP;
    refused("long strip");
    finish_direct();

    setup_direct(7, 3000, 0);
    Kernel.info.max_vertex_count = 2048;
    Primitive = WINED3D_PT_LINELIST;
    Parameters.u.direct.index_count = 2048;
    accepted("as many vertices as the driver takes");
    HOST_CHECK(Device.stream.vertex_limit == 2048);
    Parameters.u.direct.index_count = 2050;
    refused("more vertices than the driver takes");
    finish_direct();

    setup_direct(7, 12, 0);
    draw_direct();
    adapter_xddm_destroy_buffer(Vertices);
    HOST_CHECK(Fake.buffer_draws == 1 && !Fake.buffers);
    Vertices = make_vertices(12, 0);
    finish_direct();
}

static void test_direct_indexed(void)
{
    static const DWORD values[] = {9, 9, 2, 5, 3, 4, 4, 7};
    const struct buffer_record *record;
    unsigned int level, i;

    for (level = 8; level <= 9; ++level)
    {
        setup_direct(level, 12, 0);
        set_indices(2, values, ARRAY_SIZE(values), 0);
        State->index_offset = 2;
        Parameters.u.direct.start_idx = 2;
        Parameters.u.direct.base_vertex_idx = 4;
        draw_direct();
        record = submit(0);
        HOST_CHECK(!Fake.draws && Fake.buffer_creates == 2 && Fake.buffer_locks == 2);
        HOST_CHECK(record->index_id != 77 && record->index_size == 2 && record->draw.StartIndex == 3);
        HOST_CHECK(record->draw.MinIndex == 3 && record->draw.NumVertices == 3 && record->draw.BaseVertexIndex == 4);
        HOST_CHECK(record->draw.PrimitiveCount == 1 && record->vertex == VERTEX(9));
        draw_direct();
        HOST_CHECK(submit(0)->vertex == VERTEX(9) && Fake.buffer_locks == 2);

        ((WORD *)Indices->resource.heap_memory)[3] = 1;
        wined3d_buffer_xddm_changed(Indices, 6, 2, 0);
        draw_direct();
        record = submit(0);
        HOST_CHECK(record->draw.MinIndex == 1 && record->draw.NumVertices == 4 && record->vertex == VERTEX(5));
        HOST_CHECK(Fake.buffer_locks == 3);
        finish_direct();
    }

    setup_direct(9, 12, 0);
    set_indices(2, values, ARRAY_SIZE(values), WINED3DUSAGE_DYNAMIC);
    Parameters.u.direct.start_idx = 3;
    draw_direct();
    record = submit(0);
    HOST_CHECK(!Fake.draws && Fake.buffer_creates == 1 && record->index_id == 77 && record->vertex == VERTEX(5));
    HOST_CHECK(record->draw.MinIndex == 3 && record->draw.NumVertices == 3 && !record->draw.StartIndex);
    finish_direct();

    setup_direct(9, 12, 0);
    set_indices(2, values, ARRAY_SIZE(values), WINED3DUSAGE_DYNAMIC);
    Kernel.info.caps.MaxVertexIndex = 8;
    draw_direct();
    HOST_CHECK(Fake.draws == 1);
    finish_direct();

    setup_direct(9, 12, 0);
    set_indices(2, values, ARRAY_SIZE(values), 0);
    draw_direct();
    for (i = 0; i < XDDM_REWRITES; ++i)
    {
        wined3d_buffer_xddm_changed(Indices, 0, 2, 0);
        draw_direct();
        HOST_CHECK((submit(0)->index_id == 77) == (i == XDDM_REWRITES - 1));
    }
    finish_direct();

    setup_direct(9, 12, 0);
    Indices = make_buffer(2 * (XDDM_INDEX_COUNT + 3), WINED3DUSAGE_DYNAMIC, WINED3D_BIND_INDEX_BUFFER);
    State->index_buffer = Indices;
    Parameters.indexed = TRUE;
    Parameters.u.direct.index_count = XDDM_INDEX_COUNT / 3 * 3;
    draw_direct();
    HOST_CHECK(submit(0)->index_id == 77);
    Parameters.u.direct.index_count += 3;
    draw_direct();
    HOST_CHECK(submit(0)->index_id != 77 && !Fake.draws);
    finish_direct();

    setup_direct(9, 12, 0);
    set_indices(4, values, ARRAY_SIZE(values), WINED3DUSAGE_DYNAMIC);
    draw_direct();
    HOST_CHECK(Fake.draws == 1 && !Fake.buffer_creates);
    Kernel.info.caps.MaxVertexIndex = 0xffffff;
    draw_direct();
    HOST_CHECK(Fake.draws == 2);
    Parameters.u.direct.start_idx = 3;
    draw_direct();
    draw_direct();
    draw_direct();
    draw_direct();
    draw_direct();
    record = submit(0);
    HOST_CHECK(record->index_id != 77 && record->index_size == 4 && record->vertex == VERTEX(5));
    finish_direct();

    setup_direct(9, 12, 0);
    set_indices(2, values, ARRAY_SIZE(values), 0);
    Parameters.u.direct.base_vertex_idx = -2;
    draw_direct();
    record = submit(0);
    HOST_CHECK(!Fake.draws && (int)record->draw.BaseVertexIndex == -2 && record->vertex == VERTEX(7));
    Parameters.u.direct.base_vertex_idx = -3;
    draw_direct();
    HOST_CHECK(Fake.draws == 1);
    finish_direct();

    setup_direct(8, 12, 0);
    set_indices(2, values, ARRAY_SIZE(values), 0);
    Parameters.u.direct.base_vertex_idx = -2;
    draw_direct();
    HOST_CHECK(Fake.draws == 1);
    finish_direct();
}

static void test_direct_offsets(void)
{
    static const DWORD values[] = {1, 2, 3};
    const struct buffer_record *record;

    setup_direct(9, 12, 0);
    bind_stream(0, Vertices, STRIDE * 2, STRIDE);
    draw_direct();
    record = submit(0);
    HOST_CHECK(!Fake.draws && record->sources[0].offset == STRIDE * 2 && !record->draw.StartIndex && record->vertex == VERTEX(2));
    Kernel.info.caps.DevCaps2 = 0;
    draw_direct();
    record = submit(0);
    HOST_CHECK(!Fake.draws && !record->sources[0].offset && record->draw.StartIndex == 2 && record->vertex == VERTEX(2));
    finish_direct();

    setup_direct(8, 12, 0);
    set_indices(2, values, ARRAY_SIZE(values), 0);
    bind_stream(0, Vertices, STRIDE * 2, STRIDE);
    draw_direct();
    record = submit(0);
    HOST_CHECK(!Fake.draws && record->draw.BaseVertexIndex == 2 && record->draw.MinIndex == 1 && record->vertex == VERTEX(3));
    Parameters.u.direct.base_vertex_idx = -1;
    draw_direct();
    HOST_CHECK(!Fake.draws && submit(0)->draw.BaseVertexIndex == 1);
    bind_stream(0, Vertices, STRIDE + 4, STRIDE);
    draw_direct();
    HOST_CHECK(Fake.draws == 1);

    Parameters.u.direct.base_vertex_idx = 0;
    Extras = make_vertices(12, 0);
    Fake.direct_layout.count = 1;
    add_element(5, 1, 0, 4);
    bind_stream(0, Vertices, STRIDE * 2, STRIDE);
    bind_stream(1, Extras, 16, 8);
    draw_direct();
    record = submit(0);
    HOST_CHECK(Fake.draws == 1 && record->sources[1].stride == 8 && record->draw.BaseVertexIndex == 2);
    HOST_CHECK(record->sources[1].buffer && record->sources[1].buffer != record->sources[0].buffer);
    bind_stream(1, Extras, 8, 8);
    draw_direct();
    HOST_CHECK(Fake.draws == 2);
    finish_direct();
}

static void refused(const char *what)
{
    unsigned int draws = Fake.draws, direct = Fake.buffer_draws;

    draw_direct();
    adapter_xddm_flush_context(context());
    HOST_CHECK_MSG(Fake.draws == draws + 1 && Fake.buffer_draws == direct, "%s\n", what);
}

static void accepted(const char *what)
{
    unsigned int draws = Fake.draws, direct = Fake.buffer_draws;

    draw_direct();
    adapter_xddm_flush_context(context());
    HOST_CHECK_MSG(Fake.draws == draws && Fake.buffer_draws == direct + 1, "%s\n", what);
}

static void test_direct_refused(void)
{
    static const DWORD values[] = {0, 1, 2, 3, 12};
    DWORD *caps = &Kernel.info.caps.MaxStreams;

    setup_direct(9, 12, 0);
    accepted("plain");
    Fake.hardware = FALSE;
    refused("software");
    Fake.hardware = TRUE;
    Fake.direct = FALSE;
    refused("layout");
    Fake.direct = TRUE;
    *caps = 0;
    refused("streams");
    *caps = 1;
    accepted("one stream");
    Kernel.info.caps.MaxStreamStride = STRIDE - 1;
    refused("stride limit");
    Kernel.info.caps.MaxStreamStride = STRIDE;
    accepted("largest stride");
    bind_stream(0, Vertices, 0, 0);
    refused("no stride");
    bind_stream(0, Vertices, 0, 14);
    refused("odd stride");
    bind_stream(0, Vertices, 2, STRIDE);
    refused("odd offset");
    bind_stream(0, Vertices, 0, STRIDE);
    Vertices->resource.map_count = 1;
    refused("mapped");
    Vertices->resource.map_count = 0;
    Parameters.u.direct.start_idx = 9;
    accepted("last vertices");
    Parameters.u.direct.start_idx = 10;
    refused("past the end");
    Parameters.u.direct.start_idx = 0xfffffff0;
    refused("far past the end");
    Parameters.u.direct.start_idx = 0;
    bind_stream(0, Vertices, 9 * STRIDE + 4, STRIDE);
    refused("element past the end");
    bind_stream(0, Vertices, 0, STRIDE);
    Parameters.u.direct.index_count = 12;
    Kernel.info.caps.MaxPrimitiveCount = 3;
    refused("primitives");
    Kernel.info.caps.MaxPrimitiveCount = 4;
    accepted("most primitives");
    Parameters.u.direct.index_count = 3;
    Parameters.u.direct.instance_count = 2;
    Instances = 2;
    draw_direct();
    HOST_CHECK(Fake.draws >= 2);
    Instances = 0;

    set_indices(2, values, ARRAY_SIZE(values), 0);
    accepted("indexed");
    Parameters.u.direct.start_idx = 2;
    refused("vertex past the end");
    Parameters.u.direct.start_idx = 3;
    refused("index past the end");
    Parameters.u.direct.start_idx = 0;
    State->index_offset = 1;
    refused("odd index offset");
    State->index_offset = 0;
    Indices->resource.map_count = 1;
    refused("mapped indices");
    Indices->resource.map_count = 0;
    Kernel.info.caps.MaxVertexIndex = 1;
    refused("index limit");
    Kernel.info.caps.MaxVertexIndex = 2;
    accepted("largest index");
    Primitive = WINED3D_PT_POINTLIST;
    refused("indexed points");
    Parameters.indexed = FALSE;
    accepted("points");
    Primitive = WINED3D_PT_TRIANGLESTRIP;
    Parameters.u.direct.index_count = 2;
    refused("nothing to draw");
    Parameters.u.direct.index_count = 3;
    Primitive = WINED3D_PT_TRIANGLELIST;
    Parameters.indexed = TRUE;
    State->index_buffer = Vertices;
    refused("vertices as indices");
    State->index_buffer = Indices;
    finish_direct();
}

static void test_direct_small(void)
{
    unsigned int i;

    setup_direct(9, 512, WINED3DUSAGE_DYNAMIC);
    draw_direct();
    HOST_CHECK(Fake.draws == 1 && !Fake.buffer_locks);
    Parameters.u.direct.index_count = 300;
    draw_direct();
    HOST_CHECK(Fake.draws == 1 && Fake.buffer_locks == 1 && submit(0)->vertex == VERTEX(0));
    Parameters.u.direct.index_count = 3;
    draw_direct();
    HOST_CHECK(Fake.draws == 1 && Fake.buffer_locks == 1);

    set_vertex(0, 0x55, 0);
    wined3d_buffer_xddm_changed(Vertices, 0, 0, WINED3D_MAP_DISCARD);
    draw_direct();
    HOST_CHECK(Fake.draws == 2 && Fake.buffer_locks == 1);
    Parameters.u.direct.index_count = 300;
    draw_direct();
    HOST_CHECK(submit(0)->vertex == 0x55 && submit(1)->vertex == VERTEX(0));
    HOST_CHECK(Fake.lock_flags == DDLOCK_DISCARDCONTENTS && Fake.buffer_locks == 2);
    Parameters.u.direct.start_idx = 300;
    Parameters.u.direct.index_count = 3;
    for (i = 0; i < 6; ++i)
        draw_direct();
    HOST_CHECK(Fake.draws < 8 && submit(0)->vertex == VERTEX(300) && Fake.lock_flags == DDLOCK_NOOVERWRITE);
    finish_direct();
}

static struct wined3d_shader card_shader(unsigned int major)
{
    static const DWORD code[] = {0xfffe0200, 0xffff};
    struct wined3d_shader shader = make_shader(WINED3D_SHADER_TYPE_VERTEX, major, 0, code);

    Kernel.info.caps.VertexShaderVersion = Adapter.level < 9 ? D3DVS_VERSION(1, 1) : D3DVS_VERSION(3, 0);
    Kernel.info.caps.MaxVertexShaderConst = 96;
    return shader;
}

static void use_shader(struct wined3d_shader *shader)
{
    static struct wined3d_vertex_declaration declaration;

    compile(shader);
    State->shader[WINED3D_SHADER_TYPE_VERTEX] = shader;
    State->vertex_declaration = &declaration;
    Fake.hardware = FALSE;
    Fake.direct_layout.handle = 0;
}

static void drop_shader(struct wined3d_shader *shader)
{
    destroy(shader);
    State->shader[WINED3D_SHADER_TYPE_VERTEX] = NULL;
    State->vertex_declaration = NULL;
}

static void test_direct_shaders(void)
{
    struct wined3d_shader shader;
    unsigned int level, creates;

    for (level = 8; level <= 9; ++level)
    {
        setup_direct(level, 12, 0);
        shader = card_shader(1);
        use_shader(&shader);
        draw_direct();
        HOST_CHECK(!Fake.draws && Fake.draw.vertex && Fake.declaration_creates == 1);
        HOST_CHECK((submit(0)->format & 1) && submit(0)->vertex == VERTEX(0));
        draw_direct();
        HOST_CHECK(Fake.declaration_creates == 1 && Fake.buffer_locks == 1 && !Fake.draws);

        State->render_states[WINED3D_RS_SOFTWAREVERTEXPROCESSING] = TRUE;
        draw_direct();
        HOST_CHECK(Fake.draws == 1 && !Fake.draw.vertex);
        State->render_states[WINED3D_RS_SOFTWAREVERTEXPROCESSING] = FALSE;

        Fake.direct_layout.elements[1].Type = 3;
        Vertices->resource.map_count = 1;
        creates = Fake.declaration_creates;
        draw_direct();
        HOST_CHECK(Fake.draws == 2 && Fake.draw.vertex && Fake.declaration_creates == creates + 1 && Fake.layout.stride == 20);
        Vertices->resource.map_count = 0;
        drop_shader(&shader);
        finish_direct();

        setup_direct(level, 12, 0);
        shader = card_shader(1);
        use_shader(&shader);
        Fake.refuse_elements = 3;
        Fake.direct_layout.elements[1].Type = 3;
        draw_direct();
        HOST_CHECK(Fake.draws == 1 && Fake.draw.vertex && Fake.layout.stride == 20 && Fake.refusals == 1);
        draw_direct();
        HOST_CHECK(Fake.draws == 2 && Fake.draw.vertex && Fake.refusals == 1);
        drop_shader(&shader);
        finish_direct();
    }
}

static void test_direct_declarations(void)
{
    setup_direct(9, 12, 0);
    Fake.direct_layout.handle = 0;
    draw_direct();
    HOST_CHECK(!Fake.draws && Fake.declaration_creates == 1 && (submit(0)->format & 1));
    draw_direct();
    HOST_CHECK(!Fake.draws && Fake.declaration_creates == 1);
    finish_direct();

    setup_direct(8, 12, 0);
    Fake.direct_layout.handle = 0;
    draw_direct();
    HOST_CHECK(Fake.draws == 1 && !Fake.declaration_creates && !Fake.buffer_locks);
    finish_direct();

    setup_direct(9, 12, 0);
    Fake.direct_layout.handle = 0;
    Fake.refuse_elements = 3;
    Fake.direct_layout.elements[1].Type = 3;
    draw_direct();
    draw_direct();
    HOST_CHECK(Fake.draws == 2 && Fake.refusals == 1 && !Fake.buffer_draws);
    finish_direct();
}

static void test_direct_instances(void)
{
    static const DWORD values[] = {1, 2, 3};
    const struct buffer_record *record;
    struct wined3d_shader shader;
    unsigned int major;

    for (major = 2; major <= 3; ++major)
    {
        setup_direct(9, 12, 0);
        shader = card_shader(major);
        use_shader(&shader);
        Extras = make_vertices(12, 0);
        Fake.direct_layout.count = 1;
        add_element(5, 1, 0, 4);
        bind_stream(1, Extras, 0, STRIDE);
        context()->stream_info.elements[5].instanced = true;
        context()->stream_info.elements[5].divisor = 1;
        set_indices(2, values, ARRAY_SIZE(values), 0);
        Instances = 12;
        draw_direct();
        if (major < 3)
        {
            HOST_CHECK(Fake.draws == 12 && !Fake.buffer_draws);
        }
        else
        {
            record = submit(0);
            HOST_CHECK(!Fake.draws && Fake.buffer_draws == 1);
            HOST_CHECK(record->sources[0].divider == (D3DSTREAMSOURCE_INDEXEDDATA | 12));
            HOST_CHECK(record->sources[1].divider == (D3DSTREAMSOURCE_INSTANCEDATA | 1));
            Kernel.info.caps.DevCaps2 = 0;
            bind_stream(0, Vertices, STRIDE * 2, STRIDE);
            draw_direct();
            record = submit(0);
            HOST_CHECK(!Fake.draws && record->draw.BaseVertexIndex == 2 && record->vertex == VERTEX(3));
            Instances = 2;
            bind_stream(1, Extras, STRIDE, STRIDE);
            draw_direct();
            HOST_CHECK(Fake.draws == 2);
            Fake.draws = 0;
            bind_stream(0, Vertices, 0, STRIDE);
            bind_stream(1, Extras, 0, STRIDE);
            Kernel.info.caps.DevCaps2 = D3DDEVCAPS2_STREAMOFFSET;
            Instances = 13;
            draw_direct();
            HOST_CHECK(Fake.draws == 13);
            Instances = 2;
            FirstInstance = 1;
            draw_direct();
            HOST_CHECK(Fake.draws == 15);
            FirstInstance = 0;
            Parameters.indexed = FALSE;
            draw_direct();
            HOST_CHECK(Fake.draws == 17);
            Parameters.indexed = TRUE;
            context()->stream_info.elements[0].instanced = true;
            draw_direct();
            HOST_CHECK(Fake.draws == 19);
            context()->stream_info.elements[0].instanced = false;
            context()->stream_info.elements[5].instanced = false;
            Instances = 1;
            draw_direct();
            record = submit(0);
            HOST_CHECK(Fake.draws == 19 && record->sources[0].divider == 1 && record->sources[1].divider == 1);
        }
        Instances = 0;
        memset(&context()->stream_info, 0, sizeof(context()->stream_info));
        drop_shader(&shader);
        finish_direct();
    }
}

static void test_direct_failures(void)
{
    struct wined3d_buffer_desc desc;
    struct wined3d_buffer *buffer;

    setup_direct(9, 12, 0);
    memset(&desc, 0, sizeof(desc));
    HOST_CHECK(adapter_xddm_create_buffer(&Device.n.d, &desc, NULL, &Parent, &wined3d_null_parent_ops, &buffer) == E_INVALIDARG);
    Fake.fail_buffer = DDERR_OUTOFMEMORY;
    draw_direct();
    draw_direct();
    HOST_CHECK(Fake.draws == 2 && Fake.buffer_creates == 1 && !Fake.buffers);
    Fake.fail_buffer = DD_OK;
    finish_direct();

    setup_direct(9, 12, 0);
    draw_direct();
    set_vertex(0, 0x66, 0);
    Fake.fail_buffer = E_FAIL;
    draw_direct();
    HOST_CHECK(Fake.draws == 1 && submit(0)->vertex == VERTEX(0));
    Fake.fail_buffer = DD_OK;
    draw_direct();
    HOST_CHECK(Fake.draws == 1 && submit(0)->vertex == 0x66);
    finish_direct();

    setup_direct(9, 12, 0);
    draw_direct();
    Fake.lose_submit = 1;
    adapter_xddm_flush_context(context());
    HOST_CHECK(Device.lost && Fake.buffers == 1);
    draw_direct();
    HOST_CHECK(!Fake.draws && Fake.buffers == 1 && Fake.buffer_creates == 2 && submit(0)->vertex == VERTEX(0));
    HOST_CHECK(!Fake.resources_at_restore);
    draw_direct();
    set_vertex(0, 0x67, 0);
    Fake.lose_submit = 1;
    draw_direct();
    HOST_CHECK(Fake.restores == 2 && Fake.buffer_creates == 3 && !Fake.draws && submit(0)->vertex == 0x67);
    draw_direct();
    release_everything(&Device);
    HOST_CHECK(!Fake.buffers);
    finish_direct();

    setup_direct(9, 12, 0);
    draw_direct();
    buffer = Vertices;
    Vertices = make_vertices(12, 0);
    bind_stream(0, Vertices, 0, STRIDE);
    draw_direct();
    HOST_CHECK(Fake.buffers == 2 && !Fake.buffer_draws);
    adapter_xddm_destroy_buffer(buffer);
    HOST_CHECK(Fake.buffers == 1 && Fake.buffer_draws == 2);
    finish_direct();
}

static void setup_patches(unsigned int level, unsigned int vertices, unsigned int usage)
{
    setup_direct(level, vertices, usage);
    Kernel.info.caps.DevCaps |= D3DDEVCAPS_RTPATCHES;
    init_d3d_info(&Adapter, 0);
    draw_direct();
    adapter_xddm_flush_context(context());
    Fake.draws = Fake.buffer_draws = 0;
}

static BOOL send_patch(enum wined3d_patch_type type, unsigned int handle, const float *segments, const void *info)
{
    unsigned int before = Fake.patches;
    struct wined3d_patch patch;

    wined3d_patch_init(&patch, type, handle, segments, info);
    adapter_xddm_draw_patch(&Device.n.d, State, &patch);
    adapter_xddm_flush_context(context());
    HOST_CHECK(!Fake.draws && !Fake.buffer_draws && Fake.patches <= before + 1);
    return Fake.patches != before;
}

static BOOL send_delete(unsigned int handle)
{
    unsigned int before = Fake.patch_deletes;

    adapter_xddm_delete_patch(&Device.n.d, handle);
    adapter_xddm_flush_context(context());
    return Fake.patch_deletes != before;
}

static void test_patches(void)
{
    static const float segments[] = {1.0f, 2.0f, 3.0f, 4.0f};
    struct wined3d_rect_patch_info rect = {1, 2, 3, 3, 5, WINED3D_BASIS_BEZIER, WINED3D_DEGREE_CUBIC};
    struct wined3d_tri_patch_info tri = {4, 10, WINED3D_BASIS_BEZIER, WINED3D_DEGREE_CUBIC};
    struct wined3d_shader shader;
    unsigned int level, creates;

    for (level = 8; level <= 9; ++level)
    {
        setup_patches(level, 24, 0);
        HOST_CHECK(send_patch(WINED3D_PATCH_RECT, 3, NULL, &rect) && Fake.patch.vertex == VERTEX(11));
        HOST_CHECK(Fake.patch.handle == 3 && Fake.patch.flags == RTPATCHFLAG_HASINFO && !Fake.patch.triangle);
        HOST_CHECK(!memcmp(Fake.patch.info, &rect, sizeof(rect)) && Fake.patch.format == 0x42);
        HOST_CHECK(send_patch(WINED3D_PATCH_RECT, 3, segments, NULL) && Fake.patch.flags == RTPATCHFLAG_HASSEGS);
        HOST_CHECK(!memcmp(Fake.patch.segments, segments, sizeof(segments)));

        Fake.direct = FALSE;
        Fake.direct_layout.handle = 0x52;
        bind_stream(0, NULL, 0, 0);
        HOST_CHECK(send_patch(WINED3D_PATCH_RECT, 3, NULL, NULL) && Fake.patch.format == 0x42 && !Fake.patch.flags);
        Fake.direct = TRUE;
        HOST_CHECK(send_patch(WINED3D_PATCH_RECT, 3, NULL, NULL) && Fake.patch.format == 0x52);
        bind_stream(0, Vertices, 0, STRIDE);

        HOST_CHECK(!send_patch(WINED3D_PATCH_RECT, 4, NULL, NULL) && !send_delete(4));
        HOST_CHECK(send_delete(3) && !send_delete(3) && !send_patch(WINED3D_PATCH_RECT, 3, NULL, NULL));

        set_vertex(4, 0x55, 0);
        HOST_CHECK(send_patch(WINED3D_PATCH_TRI, 5, segments, &tri) && Fake.patch.vertex == 0x55 && Fake.patch.triangle);
        HOST_CHECK(Fake.patch.flags == (RTPATCHFLAG_HASSEGS | RTPATCHFLAG_HASINFO) && !memcmp(Fake.patch.info, &tri, sizeof(tri)));
        HOST_CHECK(send_patch(WINED3D_PATCH_RECT, 5, NULL, &rect) && Fake.patch.vertex == VERTEX(11));
        HOST_CHECK(send_patch(WINED3D_PATCH_TRI, 0, NULL, &tri) && !Fake.patch.handle && !send_patch(WINED3D_PATCH_TRI, 0, NULL, NULL));

        tri.vertex_count = 20;
        HOST_CHECK(send_patch(WINED3D_PATCH_TRI, 6, NULL, &tri));
        tri.vertex_count = 21;
        HOST_CHECK(!send_patch(WINED3D_PATCH_TRI, 7, NULL, &tri) && !send_patch(WINED3D_PATCH_TRI, 7, NULL, NULL));
        tri.vertex_count = 10;

        Fake.hardware = FALSE;
        HOST_CHECK(!send_patch(WINED3D_PATCH_TRI, 5, NULL, &tri) && !send_patch(WINED3D_PATCH_TRI, 5, NULL, NULL));
        Fake.hardware = TRUE;

        Fake.lose_submit = 1;
        HOST_CHECK(!send_patch(WINED3D_PATCH_TRI, 5, NULL, &tri));
        HOST_CHECK(!send_patch(WINED3D_PATCH_TRI, 5, NULL, NULL) && !send_patch(WINED3D_PATCH_TRI, 6, NULL, NULL));
        HOST_CHECK(send_patch(WINED3D_PATCH_TRI, 5, NULL, &tri) && send_patch(WINED3D_PATCH_TRI, 5, NULL, NULL));

        shader = card_shader(1);
        use_shader(&shader);
        creates = Fake.declaration_creates;
        HOST_CHECK(send_patch(WINED3D_PATCH_TRI, 8, NULL, &tri) && (Fake.patch.format & 1) && Fake.draw.vertex);
        HOST_CHECK(send_patch(WINED3D_PATCH_TRI, 8, NULL, NULL) && Fake.declaration_creates == creates + 1);
        State->render_states[WINED3D_RS_SOFTWAREVERTEXPROCESSING] = TRUE;
        HOST_CHECK(!send_patch(WINED3D_PATCH_TRI, 8, NULL, &tri));
        State->render_states[WINED3D_RS_SOFTWAREVERTEXPROCESSING] = FALSE;
        Fake.direct = FALSE;
        creates = Fake.declaration_creates;
        HOST_CHECK(!send_patch(WINED3D_PATCH_TRI, 9, NULL, &tri) && Fake.declaration_creates == creates);
        Fake.direct = TRUE;
        HOST_CHECK(send_patch(WINED3D_PATCH_TRI, 8, NULL, NULL));
        Fake.direct = FALSE;
        HOST_CHECK(!send_patch(WINED3D_PATCH_TRI, 8, NULL, &tri));
        State->shader[WINED3D_SHADER_TYPE_VERTEX] = NULL;
        Fake.hardware = TRUE;
        HOST_CHECK(send_patch(WINED3D_PATCH_TRI, 8, NULL, NULL) == (level >= 9));
        Fake.hardware = FALSE;
        State->shader[WINED3D_SHADER_TYPE_VERTEX] = &shader;
        Fake.direct = TRUE;
        drop_shader(&shader);
        finish_direct();

        setup_patches(level, 28, WINED3DUSAGE_DYNAMIC | WINED3DUSAGE_RTPATCHES);
        for (creates = 0; creates < 8; ++creates)
        {
            set_vertex(4, 0x60 + creates, 0);
            HOST_CHECK(send_patch(WINED3D_PATCH_TRI, 5, NULL, &tri) && Fake.patch.vertex == 0x60 + creates);
        }
        HOST_CHECK(Fake.buffer_hints == DDSCAPS2_RTPATCHES);
        Kernel.info.caps.DevCaps2 = 0;
        bind_stream(0, Vertices, 2 * STRIDE, STRIDE);
        HOST_CHECK(send_patch(WINED3D_PATCH_TRI, 5, NULL, &tri) && Fake.patch.vertex == VERTEX(6) && !Fake.patch.offset);
        HOST_CHECK(send_patch(WINED3D_PATCH_RECT, 5, NULL, &rect) && Fake.patch.vertex == VERTEX(13));
        HOST_CHECK(Fake.patch.info[0] == 3 && Fake.patch.info[1] == 2);
        finish_direct();
    }

    setup_direct(7, 12, 0);
    Kernel.info.caps.DevCaps |= D3DDEVCAPS_RTPATCHES | D3DDEVCAPS_NPATCHES;
    init_d3d_info(&Adapter, 0);
    HOST_CHECK(!Adapter.ops.adapter_draw_patch && !Adapter.ops.adapter_delete_patch && !Adapter.a.d3d_info.patches);
    finish_direct();
    setup_patches(8, 12, WINED3DUSAGE_NPATCHES | WINED3DUSAGE_POINTS);
    HOST_CHECK(Fake.buffer_hints == (DDSCAPS2_NPATCHES | DDSCAPS2_POINTS));
    finish_direct();
    setup_direct(8, 12, 0);
    HOST_CHECK(!Adapter.ops.adapter_draw_patch && !Adapter.ops.adapter_delete_patch && !Adapter.a.d3d_info.patches);
    Kernel.info.caps.DevCaps |= D3DDEVCAPS_NPATCHES;
    init_d3d_info(&Adapter, 0);
    HOST_CHECK(!Adapter.ops.adapter_draw_patch && !Adapter.ops.adapter_delete_patch && Adapter.a.d3d_info.patches);
    Kernel.info.caps.DevCaps ^= D3DDEVCAPS_NPATCHES | D3DDEVCAPS_RTPATCHES;
    init_d3d_info(&Adapter, 0);
    HOST_CHECK(Adapter.ops.adapter_draw_patch && Adapter.ops.adapter_delete_patch && Adapter.a.d3d_info.patches);
    finish_direct();
}

static void test_patch_caps(void)
{
    const DWORD bits = D3DDEVCAPS_RTPATCHES | D3DDEVCAPS_QUINTICRTPATCHES | D3DDEVCAPS_RTPATCHHANDLEZERO | D3DDEVCAPS_NPATCHES;
    const DWORD bits2 = D3DDEVCAPS2_ADAPTIVETESSRTPATCH | D3DDEVCAPS2_ADAPTIVETESSNPATCH;
    struct wined3d_caps caps;
    unsigned int level;

    for (level = 7; level <= 9; ++level)
    {
        setup(level);
        Kernel.info.caps.DevCaps = bits;
        Kernel.info.caps.DevCaps2 = bits2 | D3DDEVCAPS2_DMAPNPATCH;
        Kernel.info.caps.MaxNpatchTessellationLevel = 7.0f;
        memset(&caps, 0, sizeof(caps));
        adapter_xddm_get_wined3d_caps(&Adapter.a, &caps);
        HOST_CHECK(caps.DevCaps == (level < 8 ? 0 : bits) && caps.DevCaps2 == (level < 9 ? 0 : bits2));
        HOST_CHECK(caps.MaxNpatchTessellationLevel == (level < 8 ? 0.0f : 7.0f));
        Kernel.info.caps.DevCaps = D3DDEVCAPS_RTPATCHES;
        adapter_xddm_get_wined3d_caps(&Adapter.a, &caps);
        HOST_CHECK(caps.MaxNpatchTessellationLevel == 0.0f);
        finish();
    }
}

static unsigned int Opens, ScreenDcs;

BOOL WINAPI IsProcessorFeaturePresent(DWORD Feature) { return FALSE; }
BOOL WINAPI IsWow64Process(HANDLE Process, PBOOL Wow64) { *Wow64 = TRUE; return TRUE; }
HDC WINAPI GetDC(HWND Window) { ScreenDcs++; return (HDC)0x40; }
int WINAPI ReleaseDC(HWND Window, HDC Dc) { HOST_CHECK(Dc == (HDC)0x40); ScreenDcs--; return 1; }
struct xddm_device *xddm_device_create(HDC Dc) { HOST_CHECK(Dc == (HDC)0x40); Opens++; return NULL; }

static void test_wow64(void)
{
    HOST_CHECK(!wined3d_adapter_xddm_create(0, 0));
    HOST_CHECK_MSG(Opens == 1, "a 32-bit process on a 64-bit system asks the display driver");
    HOST_CHECK(!ScreenDcs);
}

static void test_buffer_memory(void)
{
    const uint32_t access[] = { WINED3D_RESOURCE_ACCESS_GPU, WINED3D_RESOURCE_ACCESS_CPU };
    const unsigned int bind[] = { WINED3D_BIND_VERTEX_BUFFER, WINED3D_BIND_INDEX_BUFFER };
    const unsigned int usage[] = { 0, WINED3DUSAGE_DYNAMIC };
    struct wined3d_buffer *buffers[64];
    struct wined3d_buffer_desc desc;
    UINT64 used;
    unsigned int i;

    setup(7);
    used = Adapter.a.vram_bytes_used;
    CardMemory = used + 0x400000;
    memset(&desc, 0, sizeof(desc));
    desc.byte_width = 0x100000;
    for (i = 0; i < ARRAY_SIZE(buffers); ++i)
    {
        desc.usage = WINED3DUSAGE_VIDMEM_ACCOUNTING | usage[i & 1];
        desc.bind_flags = bind[(i >> 1) & 1];
        desc.access = access[(i >> 2) & 1] | WINED3D_RESOURCE_ACCESS_MAP_R | WINED3D_RESOURCE_ACCESS_MAP_W;
        buffers[i] = NULL;
        HOST_CHECK(adapter_xddm_create_buffer(&Device.n.d, &desc, NULL, &Parent, &wined3d_null_parent_ops, &buffers[i]) == WINED3D_OK);
        HOST_CHECK(Adapter.a.vram_bytes_used == used);
        if (buffers[i])
            HOST_CHECK((buffers[i]->resource.usage & WINED3DUSAGE_DYNAMIC) == usage[i & 1]);
    }
    for (i = 0; i < ARRAY_SIZE(buffers); ++i)
    {
        if (buffers[i])
            adapter_xddm_destroy_buffer(buffers[i]);
    }
    HOST_CHECK(Adapter.a.vram_bytes_used == used);
    HOST_CHECK(!Fake.buffer_creates);
    CardMemory = UINT_MAX;
    finish();
}

int main(void)
{
    test_wow64();
    test_patches();
    test_patch_caps();
    test_shared();
    test_formats();
    test_caps();
    test_level9_caps();
    test_sizes();
    test_transfer();
    test_volume();
    test_multisample();
    test_cleared();
    test_eviction();
    test_draw();
    test_context_level();
    test_targets();
    test_instances();
    test_mipmaps();
    test_queries();
    test_vertex_shader();
    test_card_vertex_shader();
    test_declared_vertex_shader();
    test_card_vertex_limits();
    test_vertex_texture_caps();
    test_vertex_textures();
    test_scratch_sizes();
    test_pixel_shader_3();
    test_pixel_shader();
    test_shader_limits();
    test_draw_eviction();
    test_upload_part();
    test_lost();
    test_clear();
    test_blit();
    test_flip();
    test_window();
    test_window_multisample();
    test_direct_static();
    test_direct_level7();
    test_direct_indexed();
    test_direct_offsets();
    test_direct_refused();
    test_direct_small();
    test_direct_shaders();
    test_direct_declarations();
    test_direct_instances();
    test_direct_failures();
    test_buffer_memory();
    return HOST_CHECK_DONE();
}
