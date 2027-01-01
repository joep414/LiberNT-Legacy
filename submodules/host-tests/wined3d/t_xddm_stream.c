/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Commands wined3d sends to the Direct3D of an XDDM display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/wined3d/xddm_stream.c"
#include <hostcheck.h>

#define FVF (D3DFVF_XYZRHW | D3DFVF_DIFFUSE)
#define STRIDE 20

static BYTE Commands[4096], Vertices[STRIDE * 100], Sent[65536], SentVertices[65536];
static DWORD cjSent, cjVertices, cSubmits, cBusy, dwBusyOffset;
static struct xddm_batch Last;
static HRESULT hrNext = DD_OK;
static struct xddm_stream Stream;

static HRESULT Submit(void *pOwner, const struct xddm_batch *pBatch, DWORD *pdwError)
{
    HOST_CHECK(pOwner == &Stream && pBatch->commands == Commands);
    cSubmits++;
    if (cBusy)
    {
        cBusy--;
        *pdwError = dwBusyOffset;
        return DDERR_WASSTILLDRAWING;
    }
    Last = *pBatch;
    memcpy(Sent, pBatch->commands + pBatch->command_offset, pBatch->command_size);
    cjSent = pBatch->command_size;
    cjVertices = pBatch->vertex_count * pBatch->stride;
    HOST_CHECK(!pBatch->vertices != !pBatch->buffer);
    if (pBatch->vertices)
        memcpy(SentVertices, pBatch->vertices, cjVertices);
    return hrNext;
}

static void Reset(void)
{
    memset(&Stream, 0xcc, sizeof(Stream));
    xddm_stream_init(&Stream, Commands, sizeof(Commands), Vertices, sizeof(Vertices), Submit, &Stream);
    cjSent = cjVertices = cSubmits = cBusy = 0;
    hrNext = DD_OK;
}

static const D3DHAL_DP2COMMAND *Token(DWORD dwOffset) { return (const D3DHAL_DP2COMMAND *)(Sent + dwOffset); }

static void TestStates(void)
{
    const D3DHAL_DP2RENDERSTATE *pState = (const void *)(Sent + 4);
    const D3DHAL_DP2TEXTURESTAGESTATE *pStage;

    Reset();
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && !cSubmits);
    xddm_stream_render_state(&Stream, D3DRS_ZENABLE, 0);
    xddm_stream_render_state(&Stream, D3DRS_ZENABLE, 0);
    xddm_stream_render_state(&Stream, D3DRS_CULLMODE, 2);
    xddm_stream_stage_state(&Stream, 1, D3DTSS_COLOROP, 4);
    xddm_stream_stage_state(&Stream, 1, D3DTSS_COLOROP, 4);
    xddm_stream_render_state(&Stream, D3DRS_ZENABLE, 1);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cSubmits == 1);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_RENDERSTATE && Token(0)->wStateCount == 2);
    HOST_CHECK(pState[0].RenderState == D3DRS_ZENABLE && pState[0].dwState == 0);
    HOST_CHECK(pState[1].RenderState == D3DRS_CULLMODE && pState[1].dwState == 2);
    HOST_CHECK(Token(20)->bCommand == D3DDP2OP_TEXTURESTAGESTATE && Token(20)->wStateCount == 1);
    pStage = (const void *)(Sent + 24);
    HOST_CHECK(pStage->wStage == 1 && pStage->TSState == D3DTSS_COLOROP && pStage->dwValue == 4);
    HOST_CHECK(Token(32)->bCommand == D3DDP2OP_RENDERSTATE && Token(32)->wStateCount == 1 && cjSent == 44);

    xddm_stream_render_state(&Stream, D3DRS_ZENABLE, 1);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cSubmits == 1);
    xddm_stream_forget_stage_state(&Stream, 1, D3DTSS_COLOROP);
    xddm_stream_stage_state(&Stream, 1, D3DTSS_COLOROP, 4);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cSubmits == 2 && cjSent == 12);
    xddm_stream_forget(&Stream);
    xddm_stream_render_state(&Stream, D3DRS_ZENABLE, 1);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cSubmits == 3 && cjSent == 12);
}

static void TestDraws(void)
{
    static const WORD awList[] = {0, 1, 2, 2, 1, 3};
    BYTE *pb;

    Reset();
    pb = xddm_stream_begin(&Stream, FVF, STRIDE, 3, 0);
    HOST_CHECK(pb == Vertices);
    memset(pb, 1, 3 * STRIDE);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    pb = xddm_stream_begin(&Stream, FVF, STRIDE, 4, 6);
    HOST_CHECK(pb == Vertices + 3 * STRIDE);
    memset(pb, 2, 4 * STRIDE);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 2, awList);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 5, 0) != NULL);
    xddm_stream_draw(&Stream, XDDM_POINT_LIST, 5, NULL);
    HOST_CHECK(!cSubmits && xddm_stream_flush(&Stream) == DD_OK && cSubmits == 1);
    HOST_CHECK(Last.fvf == FVF && Last.stride == STRIDE && Last.vertex_count == 12 && SentVertices[3 * STRIDE] == 2);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_TRIANGLELIST && Token(0)->wPrimitiveCount == 1 && *(WORD *)(Sent + 4) == 0);
    HOST_CHECK(Token(6)->bCommand == D3DDP2OP_INDEXEDTRIANGLELIST2 && Token(6)->wPrimitiveCount == 2);
    HOST_CHECK(*(WORD *)(Sent + 10) == 3 && !memcmp(Sent + 12, awList, sizeof(awList)));
    HOST_CHECK(Token(24)->bCommand == D3DDP2OP_POINTS && Token(24)->wPrimitiveCount == 1);
    HOST_CHECK(*(WORD *)(Sent + 28) == 5 && *(WORD *)(Sent + 30) == 7 && cjSent == 32);

    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 3, 0) == Vertices);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_FAN, 1, NULL);
    HOST_CHECK(xddm_stream_begin(&Stream, D3DFVF_XYZRHW, 16, 3, 0) == Vertices && cSubmits == 2);
    xddm_stream_draw(&Stream, XDDM_LINE_STRIP, 2, NULL);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Last.fvf == D3DFVF_XYZRHW && Last.stride == 16);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_LINESTRIP && Token(0)->wPrimitiveCount == 2);

    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 101, 0) == NULL);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 1, 3000) == NULL);

    Reset();
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 90, 0) == Vertices);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 90, 0) == Vertices);
    HOST_CHECK(xddm_stream_begin(&Stream, D3DFVF_XYZRHW, 16, 3, 0) == Vertices);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Last.vertex_count == 3 && *(WORD *)(Sent + 4) == 0);

    Reset();
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 50, 0) == Vertices);
    xddm_stream_trim(&Stream, 40);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 5, 0) == Vertices + 10 * STRIDE);
}

static void TestTokens(void)
{
    static const struct { enum xddm_primitive Primitive; DWORD c, cVertices; BYTE bDirect, bIndexed; } aTest[] =
    {
        { XDDM_LINE_LIST, 2, 4, D3DDP2OP_LINELIST, D3DDP2OP_INDEXEDLINELIST2 },
        { XDDM_LINE_STRIP, 3, 4, D3DDP2OP_LINESTRIP, D3DDP2OP_INDEXEDLINESTRIP },
        { XDDM_TRIANGLE_LIST, 2, 6, D3DDP2OP_TRIANGLELIST, D3DDP2OP_INDEXEDTRIANGLELIST2 },
        { XDDM_TRIANGLE_STRIP, 2, 4, D3DDP2OP_TRIANGLESTRIP, D3DDP2OP_INDEXEDTRIANGLESTRIP },
        { XDDM_TRIANGLE_FAN, 4, 6, D3DDP2OP_TRIANGLEFAN, D3DDP2OP_INDEXEDTRIANGLEFAN },
    };
    static const WORD awIndex[6] = {5, 4, 3, 2, 1, 0};
    unsigned int i;

    for (i = 0; i < sizeof(aTest) / sizeof(aTest[0]); i++)
    {
        Reset();
        HOST_CHECK(xddm_primitive_vertices(aTest[i].Primitive, aTest[i].c) == aTest[i].cVertices);
        xddm_stream_begin(&Stream, FVF, STRIDE, 6, 0);
        xddm_stream_draw(&Stream, aTest[i].Primitive, aTest[i].c, NULL);
        xddm_stream_begin(&Stream, FVF, STRIDE, 6, aTest[i].cVertices);
        xddm_stream_draw(&Stream, aTest[i].Primitive, aTest[i].c, awIndex);
        HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK);
        HOST_CHECK_MSG(Token(0)->bCommand == aTest[i].bDirect && Token(0)->wPrimitiveCount == aTest[i].c, "%u", i);
        HOST_CHECK_MSG(Token(6)->bCommand == aTest[i].bIndexed && Token(6)->wPrimitiveCount == aTest[i].c, "%u", i);
        HOST_CHECK_MSG(*(WORD *)(Sent + 10) == 6 && !memcmp(Sent + 12, awIndex, aTest[i].cVertices * 2) &&
                       cjSent == 12 + aTest[i].cVertices * 2, "%u", i);
    }
}

static void TestStateDuringDraw(void)
{
    unsigned int i;

    Reset();
    for (i = 0; i < 1000; i++)
        xddm_stream_render_state(&Stream, D3DRS_TEXTUREFACTOR, i);
    HOST_CHECK(cSubmits == 1 && Stream.command_size <= sizeof(Commands));
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK);
    HOST_CHECK(((D3DHAL_DP2RENDERSTATE *)(Sent + cjSent - 8))->dwState == 999);

    Reset();
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 90, 0) == Vertices);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 30, NULL);
    xddm_stream_render_state(&Stream, D3DRS_TEXTUREFACTOR, 1);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 90, 0) == Vertices && cSubmits == 1 && cjSent == 18);
}

static void TestGeometryState(void)
{
    static const RECT Viewport = {10, 20, 110, 220};
    float Matrix[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, Material[17] = {0.5f}, Plane[4] = {1, 2, 3, 4};
    struct xddm_light Light = { .type = D3DLIGHT_SPOT, .diffuse = {1, 2, 3, 4}, .position = {5, 6, 7}, .direction = {0, 0, 1},
                                .range = 8, .falloff = 9, .attenuation = {10, 11, 12}, .theta = 13, .phi = 14 };
    const D3DLIGHT7 *pLight;
    DWORD i;

    Reset();
    for (i = 0; i < 2; i++)
    {
        xddm_stream_targets(&Stream, 7, 8);
        xddm_stream_viewport(&Stream, &Viewport);
        xddm_stream_depth_range(&Stream, 0.25f, 0.75f);
        xddm_stream_w_range(&Stream, 1.0f, 100.0f);
        xddm_stream_transform(&Stream, XDDM_TRANSFORM_WORLD, Matrix);
        xddm_stream_transform(&Stream, XDDM_TRANSFORM_TEXTURE + 1, Matrix);
        xddm_stream_material(&Stream, Material);
        xddm_stream_clip_plane(&Stream, 2, Plane);
    }
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_SETRENDERTARGET && *(DWORD *)(Sent + 4) == 7 && *(DWORD *)(Sent + 8) == 8);
    HOST_CHECK(Token(12)->bCommand == D3DDP2OP_VIEWPORTINFO && ((D3DHAL_DP2VIEWPORTINFO *)(Sent + 16))->dwX == 10 &&
               ((D3DHAL_DP2VIEWPORTINFO *)(Sent + 16))->dwHeight == 200);
    HOST_CHECK(Token(32)->bCommand == D3DDP2OP_ZRANGE && ((D3DHAL_DP2ZRANGE *)(Sent + 36))->dvMaxZ == 0.75f);
    HOST_CHECK(Token(44)->bCommand == D3DDP2OP_WINFO && ((D3DHAL_DP2WINFO *)(Sent + 48))->dwWFar == 100.0f);
    HOST_CHECK(Token(56)->bCommand == D3DDP2OP_SETTRANSFORM && *(DWORD *)(Sent + 60) == D3DTRANSFORMSTATE_WORLD_DX7);
    HOST_CHECK(Token(128)->bCommand == D3DDP2OP_SETTRANSFORM && *(DWORD *)(Sent + 132) == D3DTS_TEXTURE1);
    HOST_CHECK(Token(200)->bCommand == D3DDP2OP_SETMATERIAL && *(float *)(Sent + 204) == 0.5f);
    HOST_CHECK(Token(272)->bCommand == D3DDP2OP_SETCLIPPLANE && *(DWORD *)(Sent + 276) == 2 && *(float *)(Sent + 292) == 4);
    HOST_CHECK(cjSent == 296);

    xddm_stream_light(&Stream, 3, &Light);
    xddm_stream_light(&Stream, 3, &Light);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_CREATELIGHT && *(DWORD *)(Sent + 4) == 3);
    HOST_CHECK(Token(8)->bCommand == D3DDP2OP_SETLIGHT && *(DWORD *)(Sent + 12) == 3 && *(DWORD *)(Sent + 16) == D3DHAL_SETLIGHT_DATA);
    pLight = (const void *)(Sent + 20);
    HOST_CHECK(pLight->dltType == D3DLIGHT_SPOT && pLight->dcvDiffuse.a == 4 && pLight->dvPosition.z == 7 && pLight->dvRange == 8);
    HOST_CHECK(pLight->dvFalloff == 9 && pLight->dvAttenuation2 == 12 && pLight->dvTheta == 13 && pLight->dvPhi == 14);
    HOST_CHECK(Token(20 + sizeof(*pLight))->bCommand == D3DDP2OP_SETLIGHT &&
               *(DWORD *)(Sent + 28 + sizeof(*pLight)) == D3DHAL_SETLIGHT_ENABLE && cjSent == 32 + sizeof(*pLight));
    xddm_stream_light(&Stream, 3, NULL);
    xddm_stream_light(&Stream, 4, NULL);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 12 && *(DWORD *)(Sent + 8) == D3DHAL_SETLIGHT_DISABLE);
}

static void TestClear(void)
{
    RECT aRect[300];
    unsigned int i;

    for (i = 0; i < 300; i++)
        aRect[i] = (RECT){i, 0, i + 1, 10};
    Reset();
    xddm_stream_clear(&Stream, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0x11223344, 0.5f, 7, aRect, 2);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 4 + 16 + 2 * sizeof(RECT));
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_CLEAR && Token(0)->wStateCount == 2);
    HOST_CHECK(((D3DHAL_DP2CLEAR *)(Sent + 4))->dwFillColor == 0x11223344 && ((D3DHAL_DP2CLEAR *)(Sent + 4))->dvFillDepth == 0.5f);
    HOST_CHECK(((D3DHAL_DP2CLEAR *)(Sent + 4))->Rects[1].left == 1);
    xddm_stream_clear(&Stream, D3DCLEAR_TARGET, 0, 0, 0, aRect, 0);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cSubmits == 1);
    xddm_stream_clear(&Stream, D3DCLEAR_TARGET, 0, 0, 0, aRect, 300);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cSubmits > 2);
    HOST_CHECK(((RECT *)(Sent + cjSent))[-1].left == 299);
}

static void TestVertexStages(void)
{
    unsigned int i;

    Reset();
    for (i = 0; i < XDDM_VERTEX_STAGES; ++i)
        xddm_stream_stage_state(&Stream, XDDM_VERTEX_STAGE + i, 5, 40 + i);
    xddm_stream_stage_state(&Stream, XDDM_VERTEX_STAGE + 3, 5, 43);
    xddm_stream_stage_state(&Stream, XDDM_STAGES - 1, 5, 60);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Token(0)->bCommand == D3DDP2OP_TEXTURESTAGESTATE);
    HOST_CHECK(Token(0)->wStateCount == 5 && cjSent == 44);
    for (i = 0; i < 5; ++i)
    {
        const D3DHAL_DP2TEXTURESTAGESTATE *pStage = (const void *)(Sent + 4 + 8 * i);
        HOST_CHECK(pStage->wStage == (i < 4 ? 257 + i : 15) && pStage->TSState == 5 && pStage->dwValue == (i < 4 ? 40 + i : 60));
    }
}

static void TestFailures(void)
{
    Reset();
    xddm_stream_render_state(&Stream, D3DRS_ZENABLE, 1);
    xddm_stream_stage_state(&Stream, 0, D3DTSS_COLOROP, 1);
    cBusy = 2;
    dwBusyOffset = 12;
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cSubmits == 3);
    HOST_CHECK(Last.command_offset == 12 && cjSent == 12 && Token(0)->bCommand == D3DDP2OP_TEXTURESTAGESTATE);

    hrNext = DDERR_SURFACELOST;
    xddm_stream_render_state(&Stream, D3DRS_ZENABLE, 0);
    HOST_CHECK(xddm_stream_flush(&Stream) == DDERR_SURFACELOST && Stream.result == DDERR_SURFACELOST);
    HOST_CHECK(!Stream.command_size && !Stream.vertex_count);
    hrNext = DD_OK;
    xddm_stream_render_state(&Stream, D3DRS_ZENABLE, 0);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cSubmits == 5 && Stream.result == DDERR_SURFACELOST);

    Reset();
    xddm_stream_render_state(&Stream, D3DRS_ZENABLE, 1);
    cBusy = 1;
    dwBusyOffset = 500;
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Last.command_offset == 0);
}

static DWORD Dword(DWORD dwOffset) { return *(const DWORD *)(Sent + dwOffset); }

static void TestBuffers(void)
{
    static const WORD awList[] = {0, 1, 2, 2, 1, 3};
    WORD awIndices[16];

    Reset();
    xddm_stream_use_buffers(&Stream, awIndices, 16, 0x51);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 3, 0) == Vertices);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 4, 6) == Vertices + 3 * STRIDE);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 2, awList);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 4, 6) == Vertices + 7 * STRIDE);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 2, awList);
    HOST_CHECK(!cSubmits && xddm_stream_flush(&Stream) == DD_OK && Last.vertex_count == 11);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_SETVERTEXSHADER && Token(0)->wStateCount == 1 && Dword(4) == FVF);
    HOST_CHECK(Token(8)->bCommand == D3DDP2OP_SETSTREAMSOURCEUM && Dword(12) == 0 && Dword(16) == STRIDE);
    HOST_CHECK(Token(20)->bCommand == D3DDP2OP_DRAWPRIMITIVE && Token(20)->wPrimitiveCount == 1);
    HOST_CHECK(Dword(24) == D3DPT_TRIANGLELIST && Dword(28) == 0 && Dword(32) == 1);
    HOST_CHECK(Token(36)->bCommand == D3DDP2OP_SETINDICES && Dword(40) == 0x51 && Dword(44) == 2);
    HOST_CHECK(Token(48)->bCommand == D3DDP2OP_DRAWINDEXEDPRIMITIVE && Token(48)->wPrimitiveCount == 1);
    HOST_CHECK(Dword(52) == D3DPT_TRIANGLELIST && Dword(56) == 3 && Dword(60) == 0 && Dword(64) == 4 && Dword(68) == 0 && Dword(72) == 2);
    HOST_CHECK(Token(76)->bCommand == D3DDP2OP_DRAWINDEXEDPRIMITIVE && Dword(84) == 7 && Dword(96) == 6 && cjSent == 104);
    HOST_CHECK(!memcmp(awIndices, awList, sizeof(awList)) && !memcmp(awIndices + 6, awList, sizeof(awList)));

    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 5, 0) == Vertices);
    xddm_stream_draw(&Stream, XDDM_POINT_LIST, 5, NULL);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Token(0)->bCommand == D3DDP2OP_SETSTREAMSOURCEUM);
    HOST_CHECK(Token(12)->bCommand == D3DDP2OP_DRAWPRIMITIVE && Dword(16) == D3DPT_POINTLIST && Dword(24) == 5 && cjSent == 28);

    cSubmits = 0;
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 4, 12) != NULL);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 4, 17) == NULL);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_STRIP, 2, NULL);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 4, 6) != NULL && !cSubmits);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 2, awList);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 4, 12) == Vertices && cSubmits == 1);

    Reset();
    xddm_stream_use_buffers(&Stream, awIndices, 16, 0x51);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 3, 0) != NULL);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    HOST_CHECK(xddm_stream_begin(&Stream, D3DFVF_XYZRHW, 16, 3, 0) != NULL && cSubmits == 1);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Token(0)->bCommand == D3DDP2OP_SETVERTEXSHADER && Dword(4) == D3DFVF_XYZRHW);
}

static void TestWorldMatrices(void)
{
    static const float afMatrix[16] = {1, 2, 3};
    WORD awIndices[16];

    Reset();
    xddm_stream_use_buffers(&Stream, awIndices, 16, 0x51);
    xddm_stream_transform(&Stream, XDDM_TRANSFORM_VIEW, afMatrix);
    xddm_stream_transform(&Stream, XDDM_TRANSFORM_WORLD, afMatrix);
    xddm_stream_transform(&Stream, XDDM_TRANSFORM_WORLD + 3, afMatrix);
    xddm_stream_transform(&Stream, XDDM_TRANSFORM_TEXTURE, afMatrix);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 4 * 72);
    HOST_CHECK(Dword(4) == D3DTS_VIEW && Dword(76) == D3DTS_WORLDMATRIX(0) && Dword(148) == D3DTS_WORLDMATRIX(3));
    HOST_CHECK(Dword(220) == D3DTS_TEXTURE0 && !memcmp(Sent + 80, afMatrix, sizeof(afMatrix)));
}

static void TestBufferReserve(void)
{
    static const WORD awList[] = {0, 1, 2};
    WORD awIndices[16];
    DWORD cjFree;

    for (cjFree = 0; cjFree < 80; cjFree += 4)
    {
        Reset();
        xddm_stream_use_buffers(&Stream, awIndices, 16, 0x51);
        while (sizeof(Commands) - Stream.command_size > cjFree + 8)
        {
            Stream.open_token = 0;
            xddm_stream_render_state(&Stream, D3DRS_ZENABLE, Stream.command_size);
        }
        cSubmits = 0;
        HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 3, 3) != NULL);
        cSubmits = 0;
        xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, awList);
        HOST_CHECK_MSG(!cSubmits && Stream.vertex_count == 3, "%lu bytes left", (unsigned long)cjFree);
    }
}

static void TestPixelShader(void)
{
    static const DWORD adwCode[] = {0xffff0101, 0x0000ffff};
    static const float afConstants[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    float afChanged[8];

    Reset();
    HOST_CHECK(xddm_stream_create_shader(&Stream, XDDM_PIXEL_SHADER, 0x80000003, adwCode, sizeof(adwCode)) == DD_OK && cSubmits == 1);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_CREATEPIXELSHADER && Token(0)->wStateCount == 1 && Dword(4) == 0x80000003 && Dword(8) == 8);
    HOST_CHECK(!memcmp(Sent + 12, adwCode, sizeof(adwCode)) && cjSent == 20);
    xddm_stream_shader(&Stream, XDDM_PIXEL_SHADER, 0x80000003);
    xddm_stream_shader(&Stream, XDDM_PIXEL_SHADER, 0x80000003);
    xddm_stream_constants(&Stream, XDDM_PIXEL_FLOATS, 2, afConstants, 2);
    xddm_stream_constants(&Stream, XDDM_PIXEL_FLOATS, 2, afConstants, 2);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 52);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_SETPIXELSHADER && Dword(4) == 0x80000003);
    HOST_CHECK(Token(8)->bCommand == D3DDP2OP_SETPIXELSHADERCONST && Dword(12) == 2 && Dword(16) == 2 && !memcmp(Sent + 20, afConstants, 32));
    memcpy(afChanged, afConstants, sizeof(afChanged));
    afChanged[7] = 9;
    xddm_stream_constants(&Stream, XDDM_PIXEL_FLOATS, 2, afChanged, 2);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 28 && Dword(4) == 3 && Dword(8) == 1 && !memcmp(Sent + 12, afChanged + 4, 16));
    xddm_stream_delete_shader(&Stream, XDDM_PIXEL_SHADER, 0x80000003);
    xddm_stream_shader(&Stream, XDDM_PIXEL_SHADER, 0);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 16);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_SETPIXELSHADER && Dword(4) == 0 && Token(8)->bCommand == D3DDP2OP_DELETEPIXELSHADER && Dword(12) == 0x80000003);

    cSubmits = 0;
    xddm_stream_render_state(&Stream, D3DRS_ZENABLE, 1);
    HOST_CHECK(xddm_stream_create_shader(&Stream, XDDM_PIXEL_SHADER, 0x80000005, adwCode, sizeof(adwCode)) == DD_OK && cSubmits == 2 && cjSent == 20);
    hrNext = DDERR_UNSUPPORTED;
    HOST_CHECK(xddm_stream_create_shader(&Stream, XDDM_PIXEL_SHADER, 0x80000007, adwCode, sizeof(adwCode)) == DDERR_UNSUPPORTED);
    hrNext = DD_OK;
    xddm_stream_shader(&Stream, XDDM_PIXEL_SHADER, 0);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 8 && Token(0)->bCommand == D3DDP2OP_SETPIXELSHADER);
    HOST_CHECK(xddm_stream_create_shader(&Stream, XDDM_PIXEL_SHADER, 0x80000007, adwCode, sizeof(Commands)) == DDERR_OUTOFMEMORY);
    xddm_stream_constants(&Stream, XDDM_PIXEL_FLOATS, 2, afChanged, 2);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 44);
}

static void Start9(WORD *pwIndices)
{
    Reset();
    xddm_stream_use_buffers(&Stream, pwIndices, 16, 0x51);
    xddm_stream_use_declarations(&Stream);
}

static void TestDeclarations(void)
{
    static const D3DVERTEXELEMENT9 aElements[] =
    {
        { 0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0 },
        { 0, 12, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 0 },
    };
    static const DWORD adwCode[] = {0xfffe0300, 0x0000ffff};
    static const WORD awList[] = {0, 1, 2};
    WORD awIndices[16];

    Start9(awIndices);
    HOST_CHECK(xddm_stream_create_declaration(&Stream, 3, aElements, 2) == DD_OK && cSubmits == 1);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_CREATEVERTEXSHADERDECL && Token(0)->wStateCount == 1 && Dword(4) == 3 && Dword(8) == 2);
    HOST_CHECK(!memcmp(Sent + 12, aElements, sizeof(aElements)) && cjSent == 12 + sizeof(aElements));
    HOST_CHECK(xddm_stream_create_shader(&Stream, XDDM_VERTEX_SHADER, 5, adwCode, sizeof(adwCode)) == DD_OK && cSubmits == 2);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_CREATEVERTEXSHADERFUNC && Dword(4) == 5 && Dword(8) == 8 && !memcmp(Sent + 12, adwCode, 8) && cjSent == 20);

    HOST_CHECK(xddm_stream_shader(&Stream, XDDM_VERTEX_SHADER, 5) && !xddm_stream_shader(&Stream, XDDM_VERTEX_SHADER, 5));
    HOST_CHECK(xddm_stream_begin(&Stream, 3, 16, 3, 3) == Vertices);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, awList);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Last.fvf == 0 && Last.stride == 16);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_SETVERTEXSHADERFUNC && Dword(4) == 5);
    HOST_CHECK(Token(8)->bCommand == D3DDP2OP_SETVERTEXSHADERDECL && Dword(12) == 3);
    HOST_CHECK(Token(16)->bCommand == D3DDP2OP_SETSTREAMSOURCEUM && Token(28)->bCommand == D3DDP2OP_SETINDICES);

    HOST_CHECK(xddm_stream_shader(&Stream, XDDM_VERTEX_SHADER, 0));
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 3, 0) == Vertices);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Last.fvf == FVF);
    HOST_CHECK(Token(8)->bCommand == D3DDP2OP_SETVERTEXSHADERDECL && Dword(12) == FVF);

    HOST_CHECK(xddm_stream_begin(&Stream, 3, 16, 3, 0) == Vertices);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    xddm_stream_delete_declaration(&Stream, 3);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Dword(cjSent - 4) == 3);
    HOST_CHECK(Token(cjSent - 8)->bCommand == D3DDP2OP_DELETEVERTEXSHADERDECL);
    HOST_CHECK(xddm_stream_begin(&Stream, 3, 16, 3, 0) == Vertices);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Token(0)->bCommand == D3DDP2OP_SETVERTEXSHADERDECL);
    xddm_stream_shader(&Stream, XDDM_VERTEX_SHADER, 5);
    xddm_stream_delete_shader(&Stream, XDDM_VERTEX_SHADER, 5);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 24 && Token(8)->bCommand == D3DDP2OP_SETVERTEXSHADERFUNC && Dword(12) == 0);
    HOST_CHECK(Token(16)->bCommand == D3DDP2OP_DELETEVERTEXSHADERFUNC && Dword(20) == 5);
}

static void TestConstants(void)
{
    static const struct { enum xddm_constants Type; BYTE bCommand; DWORD cj; } aTest[] =
    {
        { XDDM_PIXEL_FLOATS, D3DDP2OP_SETPIXELSHADERCONST, 16 }, { XDDM_PIXEL_INTEGERS, D3DDP2OP_SETPIXELSHADERCONSTI, 16 },
        { XDDM_PIXEL_BOOLEANS, D3DDP2OP_SETPIXELSHADERCONSTB, 4 }, { XDDM_VERTEX_FLOATS, D3DDP2OP_SETVERTEXSHADERCONST, 16 },
        { XDDM_VERTEX_INTEGERS, D3DDP2OP_SETVERTEXSHADERCONSTI, 16 }, { XDDM_VERTEX_BOOLEANS, D3DDP2OP_SETVERTEXSHADERCONSTB, 4 },
    };
    static const DWORD adwValues[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    WORD awIndices[16];
    unsigned int i;

    Start9(awIndices);
    for (i = 0; i < sizeof(aTest) / sizeof(aTest[0]); i++)
    {
        xddm_stream_constants(&Stream, aTest[i].Type, 13, adwValues, 3);
        xddm_stream_constants(&Stream, aTest[i].Type, 13, adwValues, 3);
        HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 12 + 3 * aTest[i].cj);
        HOST_CHECK(Token(0)->bCommand == aTest[i].bCommand && Token(0)->wStateCount == 1 && Dword(4) == 13 && Dword(8) == 3);
        HOST_CHECK(!memcmp(Sent + 12, adwValues, 3 * aTest[i].cj));
        xddm_stream_forget_constant(&Stream, aTest[i].Type, 14);
        xddm_stream_constants(&Stream, aTest[i].Type, 13, adwValues, 3);
        HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 12 + aTest[i].cj && Dword(4) == 14 && Dword(8) == 1);
        HOST_CHECK(!memcmp(Sent + 12, (const BYTE *)adwValues + aTest[i].cj, aTest[i].cj));
    }
    xddm_stream_forget(&Stream);
    for (i = 0; i < sizeof(aTest) / sizeof(aTest[0]); i++)
        xddm_stream_constants(&Stream, aTest[i].Type, 13, adwValues, 3);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 6 * 12 + 4 * 48 + 2 * 12);
}

static void TestTargets(void)
{
    static const RECT Rect = {1, 2, 30, 40};
    WORD awIndices[16];

    Start9(awIndices);
    xddm_stream_targets(&Stream, 7, 9);
    xddm_stream_targets(&Stream, 7, 9);
    xddm_stream_extra_target(&Stream, 1, 11);
    xddm_stream_extra_target(&Stream, 1, 11);
    xddm_stream_viewport(&Stream, &Rect);
    xddm_stream_scissor(&Stream, &Rect);
    xddm_stream_scissor(&Stream, &Rect);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 12 + 8 + 12 + 20 + 20);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_SETRENDERTARGET2 && Dword(4) == 0 && Dword(8) == 7);
    HOST_CHECK(Token(12)->bCommand == D3DDP2OP_SETDEPTHSTENCIL && Dword(16) == 9);
    HOST_CHECK(Token(20)->bCommand == D3DDP2OP_SETRENDERTARGET2 && Dword(24) == 1 && Dword(28) == 11);
    HOST_CHECK(Token(52)->bCommand == D3DDP2OP_SETSCISSORRECT && !memcmp(Sent + 56, &Rect, sizeof(Rect)));
    xddm_stream_targets(&Stream, 7, 0);
    xddm_stream_scissor(&Stream, &Rect);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 8 && Dword(4) == 0);
    xddm_stream_targets(&Stream, 8, 0);
    xddm_stream_extra_target(&Stream, 1, 11);
    xddm_stream_scissor(&Stream, &Rect);
    xddm_stream_viewport(&Stream, &Rect);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 12 + 20 + 20 && Dword(8) == 8);
    xddm_stream_forget_targets(&Stream);
    xddm_stream_targets(&Stream, 8, 0);
    xddm_stream_extra_target(&Stream, 1, 0);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 12 + 8 + 12);
}

static void TestQueries(void)
{
    WORD awIndices[16];

    Start9(awIndices);
    xddm_stream_create_query(&Stream, 4, D3DQUERYTYPE_OCCLUSION);
    xddm_stream_issue_query(&Stream, 4, 2);
    xddm_stream_issue_query(&Stream, 4, 1);
    xddm_stream_delete_query(&Stream, 4);
    xddm_stream_generate_mipmaps(&Stream, 12, D3DTEXF_LINEAR);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 12 + 12 + 12 + 8 + 12);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_CREATEQUERY && Token(0)->wPrimitiveCount == 1 && Dword(4) == 4 && Dword(8) == D3DQUERYTYPE_OCCLUSION);
    HOST_CHECK(Token(12)->bCommand == D3DDP2OP_ISSUEQUERY && Token(12)->wPrimitiveCount == 1 && Dword(16) == 4 && Dword(20) == 2 && Dword(32) == 1);
    HOST_CHECK(Token(36)->bCommand == D3DDP2OP_DELETEQUERY && Dword(40) == 4);
    HOST_CHECK(Token(44)->bCommand == D3DDP2OP_GENERATEMIPSUBLEVELS && Dword(48) == 12 && Dword(52) == D3DTEXF_LINEAR);

    cSubmits = 0;
    HOST_CHECK(xddm_stream_poll(&Stream) == DD_OK && cSubmits == 1 && !cjSent && !cjVertices && !Last.command_offset);
    xddm_stream_render_state(&Stream, D3DRS_ZENABLE, 1);
    HOST_CHECK(xddm_stream_poll(&Stream) == DD_OK && cSubmits == 2 && Dword(4) == D3DRS_ZENABLE && Dword(8) == 1 && cjSent == 12);
    cBusy = 1;
    dwBusyOffset = 0;
    HOST_CHECK(xddm_stream_poll(&Stream) == DD_OK && cSubmits == 4 && !cjSent);
    hrNext = DDERR_SURFACELOST;
    HOST_CHECK(xddm_stream_poll(&Stream) == DDERR_SURFACELOST && Stream.result == DDERR_SURFACELOST);
}

static void TestDeclaredShader(void)
{
    static const DWORD adwDecl[] = {0x20000000, 0x40020000, 0xffffffff}, adwCode[] = {0xfffe0101, 0xffff};
    WORD awIndices[16];

    Reset();
    xddm_stream_use_buffers(&Stream, awIndices, 16, 9);
    HOST_CHECK(xddm_stream_create_declared_shader(&Stream, 3, adwDecl, sizeof(adwDecl), adwCode, sizeof(adwCode)) == DD_OK && cSubmits == 1);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_CREATEVERTEXSHADER && Token(0)->wStateCount == 1 && cjSent == 4 + 12 + 12 + 8);
    HOST_CHECK(Dword(4) == 3 && Dword(8) == sizeof(adwDecl) && Dword(12) == sizeof(adwCode));
    HOST_CHECK(!memcmp(Sent + 16, adwDecl, sizeof(adwDecl)) && !memcmp(Sent + 28, adwCode, sizeof(adwCode)));
    HOST_CHECK(xddm_stream_create_declared_shader(&Stream, 5, adwDecl, sizeof(adwDecl), adwCode, sizeof(Commands)) == DDERR_OUTOFMEMORY && cSubmits == 1);
    HOST_CHECK(xddm_stream_create_declared_shader(&Stream, 5, adwDecl, sizeof(adwDecl), adwCode, (DWORD)-(int)sizeof(adwDecl)) == DDERR_OUTOFMEMORY);

    HOST_CHECK(xddm_stream_shader(&Stream, XDDM_VERTEX_SHADER, 3) && !xddm_stream_shader(&Stream, XDDM_VERTEX_SHADER, 3));
    HOST_CHECK(xddm_stream_begin(&Stream, 3, STRIDE, 3, 0) == Vertices);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && !Last.fvf);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_SETVERTEXSHADER && Dword(4) == 3 && Token(8)->bCommand == D3DDP2OP_SETSTREAMSOURCEUM);
    HOST_CHECK(Token(20)->bCommand == D3DDP2OP_DRAWPRIMITIVE && cjSent == 36);

    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 3, 0) == Vertices);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    HOST_CHECK(xddm_stream_shader(&Stream, XDDM_VERTEX_SHADER, 3));
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Token(0)->bCommand == D3DDP2OP_SETVERTEXSHADER && Dword(4) == FVF);
    HOST_CHECK(cjSent == 44 && Token(36)->bCommand == D3DDP2OP_SETVERTEXSHADER && Dword(40) == 3);

    xddm_stream_delete_shader(&Stream, XDDM_VERTEX_SHADER, 3);
    HOST_CHECK(xddm_stream_shader(&Stream, XDDM_VERTEX_SHADER, 7));
    xddm_stream_delete_shader(&Stream, XDDM_VERTEX_SHADER, 5);
    HOST_CHECK(!xddm_stream_shader(&Stream, XDDM_VERTEX_SHADER, 7));
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 24 && Token(0)->bCommand == D3DDP2OP_DELETEVERTEXSHADER && Dword(4) == 3);
    HOST_CHECK(Token(16)->bCommand == D3DDP2OP_DELETEVERTEXSHADER && Dword(20) == 5);
    xddm_stream_delete_shader(&Stream, XDDM_VERTEX_SHADER, 7);
    HOST_CHECK(xddm_stream_shader(&Stream, XDDM_VERTEX_SHADER, 7));
}

static DWORD Expect(DWORD dwOffset, BYTE bToken, DWORD cValues, const DWORD *pdwValues)
{
    HOST_CHECK(Token(dwOffset)->bCommand == bToken && Token(dwOffset)->wStateCount == 1);
    HOST_CHECK(!memcmp(Sent + dwOffset + 4, pdwValues, cValues * sizeof(DWORD)));
    return dwOffset + 4 + cValues * sizeof(DWORD);
}
#define EXPECT(o, t, ...) (o = Expect(o, t, sizeof((DWORD[]){__VA_ARGS__}) / sizeof(DWORD), (DWORD[]){__VA_ARGS__}))

static void TestBufferDraws(void)
{
    struct xddm_source aSources[2] = {{0x61, 0, 32, 1}, {0x62, 0, 8, 1}};
    struct xddm_buffer_draw draw = {XDDM_TRIANGLE_LIST, D3DFVF_XYZ, 5, aSources, 1};
    WORD awIndices[16];
    DWORD o = 0;

    Reset();
    xddm_stream_use_buffers(&Stream, awIndices, 16, 0x51);
    draw.start = 7;
    xddm_stream_draw_buffers(&Stream, &draw);
    draw.source_count = 2;
    xddm_stream_draw_buffers(&Stream, &draw);
    aSources[1].stride = 12;
    xddm_stream_draw_buffers(&Stream, &draw);
    HOST_CHECK(!cSubmits && xddm_stream_flush(&Stream) == DD_OK && Last.vertex_count == 0);
    EXPECT(o, D3DDP2OP_SETVERTEXSHADER, D3DFVF_XYZ);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCE, 0, 0x61, 32);
    EXPECT(o, D3DDP2OP_DRAWPRIMITIVE, D3DPT_TRIANGLELIST, 7, 5);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCE, 1, 0x62, 8);
    EXPECT(o, D3DDP2OP_DRAWPRIMITIVE, D3DPT_TRIANGLELIST, 7, 5);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCE, 1, 0x62, 12);
    EXPECT(o, D3DDP2OP_DRAWPRIMITIVE, D3DPT_TRIANGLELIST, 7, 5);
    HOST_CHECK(o == cjSent);

    draw.index_buffer = 0x71;
    draw.index_size = 4;
    draw.base_vertex = 100;
    draw.min_index = 3;
    draw.vertex_count = 20;
    xddm_stream_draw_buffers(&Stream, &draw);
    xddm_stream_draw_buffers(&Stream, &draw);
    draw.index_size = 2;
    xddm_stream_draw_buffers(&Stream, &draw);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK);
    o = 0;
    EXPECT(o, D3DDP2OP_SETINDICES, 0x71, 4);
    EXPECT(o, D3DDP2OP_DRAWINDEXEDPRIMITIVE, D3DPT_TRIANGLELIST, 100, 3, 20, 7, 5);
    EXPECT(o, D3DDP2OP_DRAWINDEXEDPRIMITIVE, D3DPT_TRIANGLELIST, 100, 3, 20, 7, 5);
    EXPECT(o, D3DDP2OP_SETINDICES, 0x71, 2);
    EXPECT(o, D3DDP2OP_DRAWINDEXEDPRIMITIVE, D3DPT_TRIANGLELIST, 100, 3, 20, 7, 5);
    HOST_CHECK(o == cjSent);

    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 3, 3) == Vertices);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, (const WORD[]){0, 1, 2});
    xddm_stream_draw_buffers(&Stream, &draw);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 3, 0) == Vertices + 3 * STRIDE);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Last.vertex_count == 6 && Last.fvf == FVF);
    o = 0;
    EXPECT(o, D3DDP2OP_SETVERTEXSHADER, FVF);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCEUM, 0, STRIDE);
    EXPECT(o, D3DDP2OP_SETINDICES, 0x51, 2);
    EXPECT(o, D3DDP2OP_DRAWINDEXEDPRIMITIVE, D3DPT_TRIANGLELIST, 0, 0, 3, 0, 1);
    EXPECT(o, D3DDP2OP_SETVERTEXSHADER, D3DFVF_XYZ);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCE, 0, 0x61, 32);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCE, 1, 0x62, 12);
    EXPECT(o, D3DDP2OP_SETINDICES, 0x71, 2);
    EXPECT(o, D3DDP2OP_DRAWINDEXEDPRIMITIVE, D3DPT_TRIANGLELIST, 100, 3, 20, 7, 5);
    EXPECT(o, D3DDP2OP_SETVERTEXSHADER, FVF);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCEUM, 0, STRIDE);
    EXPECT(o, D3DDP2OP_DRAWPRIMITIVE, D3DPT_TRIANGLELIST, 3, 1);
    HOST_CHECK(o == cjSent);

    xddm_stream_draw_buffers(&Stream, &draw);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK);
    HOST_CHECK(!xddm_stream_release_buffer(&Stream, 0x99) && !Stream.command_size);
    HOST_CHECK(xddm_stream_release_buffer(&Stream, 0x62) && xddm_stream_release_buffer(&Stream, 0x71));
    HOST_CHECK(!xddm_stream_release_buffer(&Stream, 0x62) && !xddm_stream_release_buffer(&Stream, 0x71));
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK);
    o = 0;
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCE, 1, 0, 0);
    EXPECT(o, D3DDP2OP_SETINDICES, 0, 2);
    HOST_CHECK(o == cjSent);
    xddm_stream_forget(&Stream);
    HOST_CHECK(xddm_stream_release_buffer(&Stream, 0x61));
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cjSent == 16);

    xddm_stream_draw_buffers(&Stream, &draw);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 3, 0) == Vertices);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && xddm_stream_begin(&Stream, FVF, STRIDE, 3, 0) == Vertices);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    HOST_CHECK(xddm_stream_release_buffer(&Stream, 0x61));
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 3, 0) == Vertices + 3 * STRIDE);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK);
    o = 0;
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCEUM, 0, STRIDE);
    EXPECT(o, D3DDP2OP_DRAWPRIMITIVE, D3DPT_TRIANGLELIST, 0, 1);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCE, 0, 0, 0);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCEUM, 0, STRIDE);
    EXPECT(o, D3DDP2OP_DRAWPRIMITIVE, D3DPT_TRIANGLELIST, 3, 1);
    HOST_CHECK(o == cjSent);
}

static void TestCopiedIndices(void)
{
    static const WORD awList[] = {9, 8, 7, 7, 8, 6};
    const struct xddm_source source = {0x61, 0, 32, 1};
    struct xddm_buffer_draw draw = {XDDM_TRIANGLE_LIST, D3DFVF_XYZ, 2, &source, 1, awList};
    DWORD o = 0, cjFree;
    WORD awIndices[16];

    Reset();
    xddm_stream_use_buffers(&Stream, awIndices, 16, 0x51);
    draw.base_vertex = 4;
    draw.min_index = 6;
    draw.vertex_count = 4;
    xddm_stream_draw_buffers(&Stream, &draw);
    xddm_stream_draw_buffers(&Stream, &draw);
    HOST_CHECK(!cSubmits);
    xddm_stream_draw_buffers(&Stream, &draw);
    HOST_CHECK(cSubmits == 1);
    EXPECT(o, D3DDP2OP_SETVERTEXSHADER, D3DFVF_XYZ);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCE, 0, 0x61, 32);
    EXPECT(o, D3DDP2OP_SETINDICES, 0x51, 2);
    EXPECT(o, D3DDP2OP_DRAWINDEXEDPRIMITIVE, D3DPT_TRIANGLELIST, 4, 6, 4, 0, 2);
    EXPECT(o, D3DDP2OP_DRAWINDEXEDPRIMITIVE, D3DPT_TRIANGLELIST, 4, 6, 4, 6, 2);
    HOST_CHECK(o == cjSent && !memcmp(awIndices + 6, awList, sizeof(awList)));
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK);
    o = 0;
    EXPECT(o, D3DDP2OP_DRAWINDEXEDPRIMITIVE, D3DPT_TRIANGLELIST, 4, 6, 4, 0, 2);
    HOST_CHECK(o == cjSent && !memcmp(awIndices, awList, sizeof(awList)));

    for (cjFree = 0; cjFree < 100; cjFree += 4)
    {
        Reset();
        xddm_stream_use_buffers(&Stream, awIndices, 16, 0x51);
        while (sizeof(Commands) - Stream.command_size > cjFree + 8)
        {
            Stream.open_token = 0;
            xddm_stream_render_state(&Stream, D3DRS_ZENABLE, Stream.command_size);
        }
        cSubmits = 0;
        memset(awIndices, 0xff, sizeof(awIndices));
        Stream.index_count = 4;
        xddm_stream_draw_buffers(&Stream, &draw);
        o = *(DWORD *)(Commands + Stream.command_size - 8);
        HOST_CHECK(Stream.index_count == o + 6 && o == (cSubmits ? 0 : 4) && !memcmp(awIndices + o, awList, sizeof(awList)));
        HOST_CHECK(cSubmits <= 1 && (cSubmits || Stream.command_size > 4000));
    }
}

static void TestOffsetsAndInstances(void)
{
    struct xddm_source aSources[2] = {{0x61, 48, 32, D3DSTREAMSOURCE_INDEXEDDATA | 5}, {0x62, 0, 8, D3DSTREAMSOURCE_INSTANCEDATA | 1}};
    struct xddm_buffer_draw draw = {XDDM_TRIANGLE_LIST, 0x31, 2, aSources, 2, NULL, 0x71, 2};
    WORD awIndices[16];
    DWORD o = 0;

    Reset();
    Start9(awIndices);
    xddm_stream_draw_buffers(&Stream, &draw);
    xddm_stream_draw_buffers(&Stream, &draw);
    aSources[0].divider = D3DSTREAMSOURCE_INDEXEDDATA | 6;
    aSources[0].offset = 0;
    xddm_stream_draw_buffers(&Stream, &draw);
    draw.source_count = 1;
    aSources[0].divider = 1;
    xddm_stream_draw_buffers(&Stream, &draw);
    xddm_stream_draw_buffers(&Stream, &draw);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK);
    EXPECT(o, D3DDP2OP_SETVERTEXSHADERDECL, 0x31);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCE2, 0, 0x61, 48, 32);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCEFREQ, 0, D3DSTREAMSOURCE_INDEXEDDATA | 5);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCE, 1, 0x62, 8);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCEFREQ, 1, D3DSTREAMSOURCE_INSTANCEDATA | 1);
    EXPECT(o, D3DDP2OP_SETINDICES, 0x71, 2);
    EXPECT(o, D3DDP2OP_DRAWINDEXEDPRIMITIVE, D3DPT_TRIANGLELIST, 0, 0, 0, 0, 2);
    EXPECT(o, D3DDP2OP_DRAWINDEXEDPRIMITIVE, D3DPT_TRIANGLELIST, 0, 0, 0, 0, 2);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCE, 0, 0x61, 32);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCEFREQ, 0, D3DSTREAMSOURCE_INDEXEDDATA | 6);
    EXPECT(o, D3DDP2OP_DRAWINDEXEDPRIMITIVE, D3DPT_TRIANGLELIST, 0, 0, 0, 0, 2);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCEFREQ, 0, 1);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCEFREQ, 1, 1);
    EXPECT(o, D3DDP2OP_DRAWINDEXEDPRIMITIVE, D3DPT_TRIANGLELIST, 0, 0, 0, 0, 2);
    EXPECT(o, D3DDP2OP_DRAWINDEXEDPRIMITIVE, D3DPT_TRIANGLELIST, 0, 0, 0, 0, 2);
    HOST_CHECK(o == cjSent);

    aSources[0].divider = 3;
    xddm_stream_draw_buffers(&Stream, &draw);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK);
    xddm_stream_forget(&Stream);
    xddm_stream_draw_buffers(&Stream, &draw);
    aSources[0].buffer = 0x63;
    xddm_stream_draw_buffers(&Stream, &draw);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK);
    o = 0;
    EXPECT(o, D3DDP2OP_SETVERTEXSHADERDECL, 0x31);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCE, 0, 0x61, 32);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCEFREQ, 0, 3);
    EXPECT(o, D3DDP2OP_SETINDICES, 0x71, 2);
    EXPECT(o, D3DDP2OP_DRAWINDEXEDPRIMITIVE, D3DPT_TRIANGLELIST, 0, 0, 0, 0, 2);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCE, 0, 0x63, 32);
    EXPECT(o, D3DDP2OP_DRAWINDEXEDPRIMITIVE, D3DPT_TRIANGLELIST, 0, 0, 0, 0, 2);
    HOST_CHECK(o == cjSent);
    xddm_stream_forget(&Stream);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 3, 0) == Vertices);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 3, 0) == Vertices + 3 * STRIDE);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK);
    o = 0;
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCEFREQ, 0, 1);
    EXPECT(o, D3DDP2OP_SETVERTEXSHADERDECL, FVF);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCEUM, 0, STRIDE);
    EXPECT(o, D3DDP2OP_DRAWPRIMITIVE, D3DPT_TRIANGLELIST, 0, 1);
    EXPECT(o, D3DDP2OP_DRAWPRIMITIVE, D3DPT_TRIANGLELIST, 3, 1);
    HOST_CHECK(o == cjSent);
}

static void DrawVertices(const void *pBuffer, struct xddm_buffer_draw *pDraw, DWORD dwOffset, DWORD dwBase, DWORD cVertices)
{
    static struct xddm_source Source;

    Source.offset = dwOffset;
    Source.stride = STRIDE;
    pDraw->sources = &Source;
    pDraw->source_count = 1;
    if (pDraw->indices)
        pDraw->base_vertex = dwBase;
    else
        pDraw->start = dwBase;
    pDraw->vertex_count = cVertices;
    xddm_stream_draw_vertices(&Stream, pBuffer, pDraw);
}

static void TestVertexBuffers(void)
{
    static const WORD Indices[] = {4, 2, 3, 3, 2, 5};
    const struct xddm_buffer *pOne = (const void *)0x100, *pTwo = (const void *)0x200;
    struct xddm_buffer_draw Draw = {XDDM_TRIANGLE_LIST, FVF, 2};
    struct xddm_source Wide = {0};
    static WORD Many[6000];
    const WORD *pw = (const WORD *)(Sent + 4);
    unsigned int i;

    Reset();
    xddm_stream_render_state(&Stream, D3DRS_ZENABLE, 1);
    DrawVertices(pOne, &Draw, 40, 3, 6);
    Draw.indices = Indices;
    Draw.min_index = 2;
    DrawVertices(pOne, &Draw, 40, 7, 4);
    HOST_CHECK(!cSubmits);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && cSubmits == 1);
    HOST_CHECK(Last.buffer == pOne && !Last.vertices && Last.vertex_offset == 40 && Last.fvf == FVF && Last.stride == STRIDE);
    HOST_CHECK(Last.vertex_count == 13 && cjSent == 12 + 6 + 6 + 12);
    HOST_CHECK(Token(12)->bCommand == D3DDP2OP_TRIANGLELIST && Token(12)->wStateCount == 2 && *(WORD *)(Sent + 16) == 3);
    HOST_CHECK(Token(18)->bCommand == D3DDP2OP_INDEXEDTRIANGLELIST2 && Token(18)->wStateCount == 2);
    HOST_CHECK(*(WORD *)(Sent + 22) == 7 && !memcmp(Sent + 24, Indices, sizeof(Indices)));

    Draw.indices = NULL;
    Draw.min_index = 0;
    DrawVertices(pOne, &Draw, 40, 3, 6);
    DrawVertices(pOne, &Draw, 40, 0, 6);
    HOST_CHECK(cSubmits == 1);
    DrawVertices(pTwo, &Draw, 40, 0, 6);
    HOST_CHECK(cSubmits == 2 && Last.buffer == pOne && Last.vertex_count == 9);
    DrawVertices(pTwo, &Draw, 60, 0, 6);
    HOST_CHECK(cSubmits == 3 && Last.buffer == pTwo && Last.vertex_offset == 40 && Last.vertex_count == 6);
    Draw.format = D3DFVF_XYZ | D3DFVF_TEX1;
    DrawVertices(pTwo, &Draw, 60, 0, 6);
    HOST_CHECK(cSubmits == 4 && Last.fvf == FVF);
    HOST_CHECK(xddm_stream_begin(&Stream, Draw.format, STRIDE, 3, 0) == Vertices && cSubmits == 5 && Last.buffer == pTwo);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 1, NULL);
    HOST_CHECK(cSubmits == 5);
    DrawVertices(pTwo, &Draw, 0, 0, 6);
    HOST_CHECK(cSubmits == 6 && !Last.buffer && Last.vertices == Vertices && Last.vertex_count == 3 && !Last.vertex_offset);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Last.buffer == pTwo && Last.vertex_offset == 0);

    DrawVertices(pOne, &Draw, 40, 0x9000, 6);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Last.vertex_offset == 40 + 0x8000 * STRIDE);
    HOST_CHECK(*pw == 0x1000 && Last.vertex_count == 0x1006);
    DrawVertices(pOne, &Draw, 40, 0x7000, 0x9000);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Last.vertex_offset == 40 && *pw == 0x7000 && Last.vertex_count == 0x10000);
    DrawVertices(pOne, &Draw, 40, 0x7000, 0x9001);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Last.vertex_offset == 40 + 0x7000 * STRIDE);
    HOST_CHECK(*pw == 0 && Last.vertex_count == 0x9001);
    Draw.indices = Indices;
    Draw.min_index = 2;
    DrawVertices(pOne, &Draw, 0, 0x7000, 0x8fff);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Last.vertex_offset == 0x7000 * STRIDE && Last.vertex_count == 0x9001);

    for (i = 0; i < ARRAY_SIZE(Many); ++i)
        Many[i] = i;
    Draw.indices = Many;
    Draw.min_index = 0;
    Draw.count = 2000;
    cSubmits = 0;
    DrawVertices(pOne, &Draw, 0, 0, 6000);
    HOST_CHECK(cSubmits == 2);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_INDEXEDTRIANGLELIST2 && pw[1] % 3 == 0 && Last.vertex_count == 6000);
    i = pw[1] + 3 * Token(0)->wStateCount;
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && pw[1] == i && i + 3 * Token(0)->wStateCount == 6000);
    HOST_CHECK(Last.vertex_count == 6000 && Last.buffer == pOne);

    Draw.indices = NULL;
    Draw.count = 1;
    DrawVertices(pOne, &Draw, 0, 0, 3);
    Wide.stride = STRIDE + 4;
    Draw.sources = &Wide;
    cSubmits = 0;
    xddm_stream_draw_vertices(&Stream, pOne, &Draw);
    HOST_CHECK(cSubmits == 1 && Last.stride == STRIDE);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Last.stride == STRIDE + 4);
    Draw.indices = Many;

    Draw.primitive = XDDM_TRIANGLE_FAN;
    Draw.count = 3;
    DrawVertices(pOne, &Draw, 0, 0, 5);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Token(0)->bCommand == D3DDP2OP_INDEXEDTRIANGLEFAN && cjSent == 4 + 2 + 10);
}

static void TestPatches(void)
{
    struct xddm_source aSources[1] = {{0x61, 0, 32, 1}};
    struct xddm_buffer_draw draw = {0, D3DFVF_XYZ, 0, aSources, 1};
    const float Segments[4] = {1.0f, 2.0f, 4.0f, 8.0f};
    const DWORD adwInfo[7] = {1, 2, 4, 5, 6, D3DBASIS_BEZIER, D3DDEGREE_CUBIC};
    struct xddm_patch patch = {FALSE, 9, NULL, adwInfo};
    WORD awIndices[16];
    DWORD o = 0, i;

    Reset();
    xddm_stream_use_buffers(&Stream, awIndices, 16, 0x51);
    xddm_stream_draw_patch(&Stream, &patch, &draw);
    patch.segments = Segments;
    xddm_stream_draw_patch(&Stream, &patch, &draw);
    patch.info = NULL;
    aSources[0].buffer = 0x99;
    draw.source_count = 0;
    xddm_stream_draw_patch(&Stream, &patch, &draw);
    patch.segments = NULL;
    xddm_stream_draw_patch(&Stream, &patch, &draw);
    HOST_CHECK(!cSubmits && xddm_stream_flush(&Stream) == DD_OK);
    EXPECT(o, D3DDP2OP_SETVERTEXSHADER, D3DFVF_XYZ);
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCE, 0, 0x61, 32);
    EXPECT(o, D3DDP2OP_DRAWRECTPATCH, 9, RTPATCHFLAG_HASINFO, 1, 2, 4, 5, 6, D3DBASIS_BEZIER, D3DDEGREE_CUBIC);
    EXPECT(o, D3DDP2OP_DRAWRECTPATCH, 9, RTPATCHFLAG_HASSEGS | RTPATCHFLAG_HASINFO, 0x3f800000, 0x40000000, 0x40800000,
            0x41000000, 1, 2, 4, 5, 6, D3DBASIS_BEZIER, D3DDEGREE_CUBIC);
    EXPECT(o, D3DDP2OP_DRAWRECTPATCH, 9, RTPATCHFLAG_HASSEGS, 0x3f800000, 0x40000000, 0x40800000, 0x41000000);
    EXPECT(o, D3DDP2OP_DRAWRECTPATCH, 9, 0);
    HOST_CHECK(o == cjSent);

    patch.triangle = TRUE;
    patch.segments = Segments;
    patch.info = adwInfo;
    draw.source_count = 1;
    xddm_stream_draw_patch(&Stream, &patch, &draw);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK);
    o = 0;
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCE, 0, 0x99, 32);
    EXPECT(o, D3DDP2OP_DRAWTRIPATCH, 9, RTPATCHFLAG_HASSEGS | RTPATCHFLAG_HASINFO, 0x3f800000, 0x40000000, 0x40800000,
            1, 2, 4, 5);
    HOST_CHECK(o == cjSent);

    xddm_stream_delete_patch(&Stream, 9);
    xddm_stream_delete_patch(&Stream, 9);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK);
    HOST_CHECK(Token(0)->bCommand == D3DDP2OP_RENDERSTATE && Token(0)->wStateCount == 2 && cjSent == 20);
    for (i = 0; i < 2; ++i)
        HOST_CHECK(((const DWORD *)(Sent + 4))[2 * i] == D3DRS_DELETERTPATCH && ((const DWORD *)(Sent + 4))[2 * i + 1] == 9);

    cSubmits = 0;
    for (i = 0; i < 110; ++i)
        xddm_stream_draw_patch(&Stream, &patch, &draw);
    HOST_CHECK(cSubmits == 1 && cjSent <= sizeof(Commands) && xddm_stream_flush(&Stream) == DD_OK);

    xddm_stream_use_declarations(&Stream);
    xddm_stream_forget(&Stream);
    aSources[0].divider = D3DSTREAMSOURCE_INDEXEDDATA | 2;
    draw.primitive = XDDM_TRIANGLE_LIST;
    draw.count = 1;
    xddm_stream_draw_buffers(&Stream, &draw);
    xddm_stream_flush(&Stream);
    aSources[0].divider = 1;
    xddm_stream_draw_patch(&Stream, &patch, &draw);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK);
    o = 0;
    EXPECT(o, D3DDP2OP_SETSTREAMSOURCEFREQ, 0, 1);
    HOST_CHECK(Token(o)->bCommand == D3DDP2OP_DRAWTRIPATCH);
}

static void TestVertexLimit(void)
{
    const struct xddm_buffer *pOne = (const void *)0x100;
    struct xddm_buffer_draw Draw = {XDDM_TRIANGLE_LIST, FVF, 2};
    const WORD *pw = (const WORD *)(Sent + 4);

    Reset();
    xddm_stream_limit_vertices(&Stream, 80);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 81, 0) == NULL);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 48, 0) == Vertices);
    xddm_stream_draw(&Stream, XDDM_TRIANGLE_LIST, 16, NULL);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 32, 0) == Vertices + 48 * STRIDE && !cSubmits);
    xddm_stream_draw(&Stream, XDDM_LINE_LIST, 16, NULL);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 3, 0) == Vertices);
    HOST_CHECK(cSubmits == 1 && Last.vertex_count == 80);

    Reset();
    xddm_stream_limit_vertices(&Stream, 0);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 100, 0) == Vertices);
    Reset();
    xddm_stream_limit_vertices(&Stream, 0x20000);
    DrawVertices(pOne, &Draw, 0, 0x7000, 0x9001);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Last.vertex_offset == 0x7000 * STRIDE && Last.vertex_count == 0x9001);
    Reset();
    xddm_stream_limit_vertices(&Stream, 1);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 64, 0) == Vertices);
    HOST_CHECK(xddm_stream_begin(&Stream, FVF, STRIDE, 65, 0) == NULL);

    Reset();
    xddm_stream_limit_vertices(&Stream, 5000);
    DrawVertices(pOne, &Draw, 40, 3000, 2000);
    DrawVertices(pOne, &Draw, 40, 2100, 6);
    HOST_CHECK(!cSubmits);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Last.vertex_offset == 40 + 2048 * STRIDE && *pw == 952);
    HOST_CHECK(Last.vertex_count == 2952);
    DrawVertices(pOne, &Draw, 40, 4000, 3049);
    HOST_CHECK(xddm_stream_flush(&Stream) == DD_OK && Last.vertex_offset == 40 + 4000 * STRIDE && !*pw);
    HOST_CHECK(Last.vertex_count == 3049);
}

int main(void)
{
    TestVertexLimit();
    TestPatches();
    TestVertexBuffers();
    TestDeclaredShader();
    TestStates();
    TestDraws();
    TestTokens();
    TestStateDuringDraw();
    TestGeometryState();
    TestClear();
    TestFailures();
    TestVertexStages();
    TestBuffers();
    TestWorldMatrices();
    TestBufferReserve();
    TestPixelShader();
    TestDeclarations();
    TestConstants();
    TestTargets();
    TestQueries();
    TestBufferDraws();
    TestCopiedIndices();
    TestOffsetsAndInstances();
    return HOST_CHECK_DONE();
}
