/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     wined3d checks curved surface patches and hands them to the back end
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/wined3d/patch.c"
#include <hostcheck.h>

static struct wined3d_adapter_ops Ops;
static struct wined3d_adapter Adapter = { .adapter_ops = &Ops };
static struct wined3d_device Device = { .adapter = &Adapter };
static struct wined3d_device_context Context = { .device = &Device };
static struct wined3d_patch Emitted;
static unsigned int Draws, Deletes, Deleted;

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }

void wined3d_device_context_emit_draw_patch(struct wined3d_device_context *context, const struct wined3d_patch *patch)
{
    HOST_CHECK(context == &Context);
    Emitted = *patch;
    ++Draws;
}

void wined3d_device_context_emit_delete_patch(struct wined3d_device_context *context, unsigned int handle)
{
    HOST_CHECK(context == &Context);
    Deleted = handle;
    ++Deletes;
}

static void draw_patch(struct wined3d_device *device, const struct wined3d_state *state, const struct wined3d_patch *patch) { }
static void delete_patch(struct wined3d_device *device, unsigned int handle) { }

static void TestRange(void)
{
    struct wined3d_rect_patch_info rect = { 2, 3, 4, 5, 10, WINED3D_BASIS_BEZIER, WINED3D_DEGREE_CUBIC };
    struct wined3d_tri_patch_info tri = { 7, 10, WINED3D_BASIS_BEZIER, WINED3D_DEGREE_CUBIC };
    struct wined3d_patch patch;
    unsigned int first, count;

    wined3d_patch_init(&patch, WINED3D_PATCH_RECT, 1, NULL, &rect);
    HOST_CHECK(wined3d_patch_vertex_range(&patch, &first, &count) && first == 32 && count == 44);
    wined3d_patch_init(&patch, WINED3D_PATCH_TRI, 1, NULL, &tri);
    HOST_CHECK(wined3d_patch_vertex_range(&patch, &first, &count) && first == 7 && count == 10);
    wined3d_patch_init(&patch, WINED3D_PATCH_TRI, 1, NULL, NULL);
    HOST_CHECK(wined3d_patch_vertex_range(&patch, &first, &count) && !first && !count);

    rect.width = 0;
    wined3d_patch_init(&patch, WINED3D_PATCH_RECT, 1, NULL, &rect);
    HOST_CHECK(!wined3d_patch_vertex_range(&patch, &first, &count));
    rect.width = 4;
    rect.height = 0;
    wined3d_patch_init(&patch, WINED3D_PATCH_RECT, 1, NULL, &rect);
    HOST_CHECK(!wined3d_patch_vertex_range(&patch, &first, &count));
    rect.stride = 0;
    wined3d_patch_init(&patch, WINED3D_PATCH_RECT, 1, NULL, &rect);
    HOST_CHECK(!wined3d_patch_vertex_range(&patch, &first, &count));
    rect.height = 1;
    rect.stride = 0x10000;
    rect.start_vertex_offset_height = 0x10000;
    wined3d_patch_init(&patch, WINED3D_PATCH_RECT, 1, NULL, &rect);
    HOST_CHECK(!wined3d_patch_vertex_range(&patch, &first, &count));
    rect.start_vertex_offset_height = 0;
    rect.height = 5;
    rect.stride = 0x40000000;
    wined3d_patch_init(&patch, WINED3D_PATCH_RECT, 1, NULL, &rect);
    HOST_CHECK(!wined3d_patch_vertex_range(&patch, &first, &count));
    rect.start_vertex_offset_height = rect.stride = 0xffffffff;
    rect.width = rect.height = 0xffffffff;
    wined3d_patch_init(&patch, WINED3D_PATCH_RECT, 1, NULL, &rect);
    HOST_CHECK(!wined3d_patch_vertex_range(&patch, &first, &count));
    tri.vertex_count = 0;
    wined3d_patch_init(&patch, WINED3D_PATCH_TRI, 1, NULL, &tri);
    HOST_CHECK(!wined3d_patch_vertex_range(&patch, &first, &count));
    tri.vertex_count = 0xfffffff8;
    wined3d_patch_init(&patch, WINED3D_PATCH_TRI, 1, NULL, &tri);
    HOST_CHECK(wined3d_patch_vertex_range(&patch, &first, &count) && count == 0xfffffff8);
    tri.vertex_count = 0xfffffff9;
    wined3d_patch_init(&patch, WINED3D_PATCH_TRI, 1, NULL, &tri);
    HOST_CHECK(!wined3d_patch_vertex_range(&patch, &first, &count));
}

static void TestDraw(void)
{
    static const float Segments[] = { 1.0f, 2.0f, 3.0f, 4.0f };
    struct wined3d_rect_patch_info rect = { 0, 0, 4, 4, 4, WINED3D_BASIS_BEZIER, WINED3D_DEGREE_CUBIC };
    struct wined3d_patch patch;

    wined3d_patch_init(&patch, WINED3D_PATCH_RECT, 0, Segments, &rect);
    HOST_CHECK(wined3d_device_context_draw_patch(&Context, &patch) == WINED3D_OK && !Draws);
    HOST_CHECK(wined3d_device_context_delete_patch(&Context, 5) == WINED3DERR_INVALIDCALL && !Deletes);

    Ops.adapter_draw_patch = draw_patch;
    Ops.adapter_delete_patch = delete_patch;
    HOST_CHECK(wined3d_device_context_draw_patch(&Context, &patch) == WINED3D_OK && Draws == 1);
    HOST_CHECK(!Emitted.handle && Emitted.has_segments && Emitted.has_info && Emitted.segments[3] == 4.0f);
    HOST_CHECK(!memcmp(&Emitted.info.rect, &rect, sizeof(rect)));

    wined3d_patch_init(&patch, WINED3D_PATCH_TRI, 6, Segments, NULL);
    HOST_CHECK(wined3d_device_context_draw_patch(&Context, &patch) == WINED3D_OK && Draws == 2);
    HOST_CHECK(Emitted.handle == 6 && Emitted.has_segments && !Emitted.has_info && Emitted.segments[2] == 3.0f);
    HOST_CHECK(Emitted.segments[3] == 0.0f && Emitted.type == WINED3D_PATCH_TRI);
    wined3d_patch_init(&patch, WINED3D_PATCH_TRI, 6, NULL, NULL);
    HOST_CHECK(wined3d_device_context_draw_patch(&Context, &patch) == WINED3D_OK && Draws == 3 && !Emitted.has_segments);

    wined3d_patch_init(&patch, WINED3D_PATCH_TRI, 0, Segments, NULL);
    HOST_CHECK(wined3d_device_context_draw_patch(&Context, &patch) == WINED3DERR_INVALIDCALL);
    rect.width = 0;
    wined3d_patch_init(&patch, WINED3D_PATCH_RECT, 6, Segments, &rect);
    HOST_CHECK(wined3d_device_context_draw_patch(&Context, &patch) == WINED3DERR_INVALIDCALL && Draws == 3);

    HOST_CHECK(wined3d_device_context_delete_patch(&Context, 5) == WINED3D_OK && Deletes == 1 && Deleted == 5);
    HOST_CHECK(wined3d_device_context_delete_patch(&Context, 0) == WINED3DERR_INVALIDCALL && Deletes == 1);
}

int main(void)
{
    TestRange();
    TestDraw();
    return HOST_CHECK_DONE();
}
