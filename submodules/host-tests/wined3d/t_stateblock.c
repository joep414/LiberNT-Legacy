/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A back end that hands states to a driver receives every state the program sets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/wined3d/stateblock.c"
#include <hostcheck.h>

static unsigned int state_count, stage_count, argument_count;
static struct wined3d_extra_vs_args arguments;

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *file, const char *function, const int line, const char *format, ...) { return 0; }

void wined3d_device_context_emit_set_render_state(struct wined3d_device_context *context,
        enum wined3d_render_state state, unsigned int value)
{
    state_count++;
}

void wined3d_device_context_emit_set_texture_state(struct wined3d_device_context *context, unsigned int stage,
        enum wined3d_texture_stage_state state, unsigned int value)
{
    stage_count++;
}

void wined3d_device_context_emit_set_extra_vs_args(struct wined3d_device_context *context,
        const struct wined3d_extra_vs_args *args)
{
    argument_count++;
    arguments = *args;
}

void wined3d_device_context_push_constants(struct wined3d_device_context *context, enum wined3d_push_constants type,
        uint32_t update_mask, unsigned int start_offset, unsigned int size, const void *constants) { }
void CDECL wined3d_device_context_set_rasterizer_state(struct wined3d_device_context *context,
        struct wined3d_rasterizer_state *state) { }
HRESULT CDECL wined3d_rasterizer_state_create(struct wined3d_device *device,
        const struct wined3d_rasterizer_state_desc *desc, void *parent,
        const struct wined3d_parent_ops *parent_ops, struct wined3d_rasterizer_state **state) { return E_FAIL; }

struct wined3d_depth_stencil_state * CDECL wined3d_device_context_get_depth_stencil_state(
        const struct wined3d_device_context *context, unsigned int *stencil_ref) { return NULL; }
HRESULT CDECL wined3d_depth_stencil_state_create(struct wined3d_device *device,
        const struct wined3d_depth_stencil_state_desc *desc, void *parent,
        const struct wined3d_parent_ops *parent_ops, struct wined3d_depth_stencil_state **state) { return E_FAIL; }

void get_identity_matrix(struct wined3d_matrix *matrix)
{
    memset(matrix, 0, sizeof(*matrix));
    matrix->_11 = matrix->_22 = matrix->_33 = matrix->_44 = 1.0f;
}

static struct wined3d_adapter adapter;
static struct wined3d_device device;
static struct wined3d_cs cs;
static struct wined3d_state cs_state;
static struct wined3d_stateblock block;

static void reset(bool raw)
{
    memset(&device, 0, sizeof(device));
    memset(&cs_state, 0, sizeof(cs_state));
    memset(&block, 0, sizeof(block));
    memset(&adapter, 0, sizeof(adapter));
    adapter.d3d_info.raw_states = raw;
    device.adapter = &adapter;
    device.cs = &cs;
    cs.c.device = &device;
    cs.c.state = &cs_state;
    block.device = &device;
    block.type = WINED3D_SBT_PRIMARY;
    block.stateblock_state.light_state = &block.light_state;
    list_init(&block.changed.changed_lights);
    wine_rb_init(&block.light_state.lights_tree, lights_compare);
    wine_rb_init(&device.rasterizer_states, NULL);
    wine_rb_init(&device.depth_stencil_states, NULL);
    state_count = stage_count = argument_count = 0;
}

static void test_states(bool raw)
{
    reset(raw);
    wined3d_stateblock_set_render_state(&block, WINED3D_RS_WRAP3, 2);
    wined3d_stateblock_set_render_state(&block, WINED3D_RS_LASTPIXEL, 1);
    wined3d_stateblock_set_render_state(&block, WINED3D_RS_FOGCOLOR, 0x123456);
    wined3d_stateblock_set_render_state(&block, WINED3D_RS_DITHERENABLE, 1);
    wined3d_stateblock_set_texture_stage_state(&block, 1, WINED3D_TSS_BUMPENV_LSCALE, 77);
    wined3d_stateblock_set_texture_stage_state(&block, 1, WINED3D_TSS_CONSTANT, 78);
    wined3d_device_apply_stateblock(&device, &block);
    HOST_CHECK(cs_state.render_states[WINED3D_RS_DITHERENABLE] == 1);
    HOST_CHECK(cs_state.render_states[WINED3D_RS_WRAP3] == (raw ? 2 : 0));
    HOST_CHECK(cs_state.render_states[WINED3D_RS_LASTPIXEL] == (raw ? 1 : 0));
    HOST_CHECK(cs_state.render_states[WINED3D_RS_FOGCOLOR] == (raw ? 0x123456 : 0));
    HOST_CHECK(cs_state.texture_states[1][WINED3D_TSS_BUMPENV_LSCALE] == (raw ? 77 : 0));
    HOST_CHECK(cs_state.texture_states[1][WINED3D_TSS_CONSTANT] == (raw ? 78 : 0));
    HOST_CHECK_MSG(state_count == (raw ? 4 : 1), "%u\n", state_count);
    HOST_CHECK_MSG(stage_count == (raw ? 2 : 0), "%u\n", stage_count);
}

static void test_range(const char *what, float a, float b, float c, float d, float near_w, float far_w)
{
    struct wined3d_matrix matrix = {0};

    reset(true);
    wined3d_stateblock_set_render_state(&block, WINED3D_RS_ZENABLE, WINED3D_ZB_USEW);
    wined3d_device_apply_stateblock(&device, &block);
    argument_count = 0;
    matrix._11 = matrix._22 = 1.0f;
    matrix._33 = a;
    matrix._43 = b;
    matrix._34 = c;
    matrix._44 = d;
    wined3d_stateblock_set_transform(&block, WINED3D_TS_PROJECTION, &matrix);
    wined3d_device_apply_stateblock(&device, &block);
    HOST_CHECK_MSG(argument_count == 1, "%s: %u\n", what, argument_count);
    HOST_CHECK_MSG(fabsf(arguments.w_near - near_w) < 0.01f && fabsf(arguments.w_far - far_w) < 0.1f,
            "%s: %f %f\n", what, arguments.w_near, arguments.w_far);
}

static void check_mode(float mode, float segments)
{
    float sent;

    wined3d_stateblock_set_npatch_mode(&block, mode);
    memcpy(&sent, &block.stateblock_state.rs[WINED3D_RS_PATCHSEGMENTS], sizeof(sent));
    HOST_CHECK_MSG(block.stateblock_state.npatch_mode == mode && sent == segments, "%f: %f %f\n", mode,
            block.stateblock_state.npatch_mode, sent);
}

static void test_npatches(void)
{
    static const float one = 1.0f, four = 4.0f;

    reset(true);
    adapter.d3d_info.patches = 1;
    check_mode(4.0f, 4.0f);
    wined3d_device_apply_stateblock(&device, &block);
    HOST_CHECK(!memcmp(&cs_state.render_states[WINED3D_RS_PATCHSEGMENTS], &four, sizeof(four)));
    check_mode(1.5f, 1.5f);
    check_mode(0.0f, 1.0f);
    check_mode(0.5f, 1.0f);
    check_mode(3.0f, 3.0f);
    wined3d_stateblock_reset(&block);
    HOST_CHECK(block.stateblock_state.npatch_mode == 0.0f);
    HOST_CHECK(!memcmp(&block.stateblock_state.rs[WINED3D_RS_PATCHSEGMENTS], &one, sizeof(one)));

    reset(false);
    wined3d_stateblock_set_npatch_mode(&block, 4.0f);
    HOST_CHECK(block.stateblock_state.npatch_mode == 0.0f && !block.stateblock_state.rs[WINED3D_RS_PATCHSEGMENTS]);
}

int main(void)
{
    test_npatches();
    test_states(false);
    test_states(true);
    test_range("near 2, far 100", 100.0f / 98.0f, -200.0f / 98.0f, 1.0f, 0.0f, 2.0f, 100.0f);
    test_range("right handed", -100.0f / 98.0f, -200.0f / 98.0f, -1.0f, 0.0f, 2.0f, 100.0f);
    test_range("orthographic", 0.5f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f);
    test_range("infinite", 1.0f, -2.0f, 1.0f, 0.0f, 0.0f, 1.0f);
    test_range("empty", 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    return HOST_CHECK_DONE();
}
