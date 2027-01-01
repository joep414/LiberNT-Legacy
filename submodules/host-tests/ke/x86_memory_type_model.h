/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A processor that checks the documented order for changing the PAT and the MTRRs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once

#define MODEL_CR0 0x80050033ULL
#define MODEL_CR4 0x000006F8ULL
#define MODEL_CR3 0x00039000ULL
#define MODEL_MTRR_CAP 0xFE
#define MODEL_MTRR_BASE 0x200
#define MODEL_MTRR_DEF_TYPE 0x2FF
#define MODEL_PAT 0x277

static ULONG64 ModelCr0 = MODEL_CR0, ModelCr4 = MODEL_CR4;
static ULONG64 ModelMtrrCap, ModelDefType, ModelPat, ModelVariable[32];
static ULONG ModelTypeWrites, ModelBroadcasts;
static BOOLEAN ModelInterrupts = TRUE, ModelInBroadcast, ModelCacheClean, ModelTlbClean, ModelStale;

static VOID ModelReset(ULONG64 MtrrCap, ULONG64 DefType)
{
    ModelCr0 = MODEL_CR0;
    ModelCr4 = MODEL_CR4;
    ModelMtrrCap = MtrrCap;
    ModelDefType = DefType;
    ModelPat = 0x0007040600070406ULL;
    memset(ModelVariable, 0, sizeof(ModelVariable));
    ModelTypeWrites = ModelBroadcasts = 0;
    ModelInterrupts = TRUE;
    ModelInBroadcast = ModelCacheClean = ModelTlbClean = ModelStale = FALSE;
}

static VOID ModelCheckRestored(VOID)
{
    HOST_CHECK_MSG(ModelCr0 == MODEL_CR0, "CR0 left at %#llx", (unsigned long long)ModelCr0);
    HOST_CHECK_MSG(ModelCr4 == MODEL_CR4, "CR4 left at %#llx", (unsigned long long)ModelCr4);
    HOST_CHECK_MSG(ModelInterrupts, "interrupts left disabled");
    HOST_CHECK_MSG(!ModelStale, "the caches or the TLB may still hold the old memory type");
}

static VOID ModelTypeWrite(ULONG Register)
{
    HOST_CHECK_MSG(!ModelInterrupts, "wrmsr %#x with interrupts enabled", Register);
    HOST_CHECK_MSG((ModelCr0 & 0x60000000) == 0x40000000, "wrmsr %#x with CR0 %#llx", Register, (unsigned long long)ModelCr0);
    HOST_CHECK_MSG(!(ModelCr4 & 0x80), "wrmsr %#x with global pages on", Register);
    HOST_CHECK_MSG(ModelCacheClean && ModelTlbClean, "wrmsr %#x before the caches and the TLB were flushed", Register);
    ModelTypeWrites++;
    ModelStale = TRUE;
}

static VOID ModelFlushed(VOID)
{
    if (ModelCacheClean && ModelTlbClean)
        ModelStale = FALSE;
}

ULONG64 __readcr0(VOID) { return ModelCr0; }
ULONG64 __readcr3(VOID) { return MODEL_CR3; }
ULONG64 __readcr4(VOID) { return ModelCr4; }

VOID __writecr0(ULONG64 Value)
{
    HOST_CHECK_MSG(!((Value & 0x20000000) && !(Value & 0x40000000)), "CR0 %#llx is an invalid cache mode", (unsigned long long)Value);
    if (!(Value & 0x40000000))
        HOST_CHECK_MSG(!ModelStale, "caching enabled again before the flushes");
    ModelCr0 = Value;
}

VOID __writecr3(ULONG64 Value)
{
    HOST_CHECK(Value == MODEL_CR3);
    ModelTlbClean = !(ModelCr4 & 0x80);
    ModelFlushed();
}

VOID __writecr4(ULONG64 Value)
{
    ModelTlbClean = ((Value ^ ModelCr4) & 0x80) ? TRUE : ModelTlbClean;
    ModelCr4 = Value;
}

VOID __wbinvd(VOID)
{
    ModelCacheClean = (ModelCr0 & 0x40000000) != 0;
    ModelTlbClean = FALSE;
}

ULONG64 __readmsr(ULONG Register)
{
    if (Register == MODEL_PAT)
        return ModelPat;
    if (Register == MODEL_MTRR_CAP)
        return ModelMtrrCap;
    if (Register == MODEL_MTRR_DEF_TYPE)
        return ModelDefType;
    if (Register >= MODEL_MTRR_BASE && Register < MODEL_MTRR_BASE + 2 * (ModelMtrrCap & 0xFF))
        return ModelVariable[Register - MODEL_MTRR_BASE];
    HostFail("rdmsr %#x", Register);
    return 0;
}

VOID __writemsr(ULONG Register, ULONG64 Value)
{
#ifdef MODEL_ALLOW_OTHER_MSRS
    if (Register != MODEL_PAT && (Register & ~0xFFU) != MODEL_MTRR_BASE)
        return;
#endif
    ModelTypeWrite(Register);
    if (Register == MODEL_PAT)
        ModelPat = Value;
    else if (Register == MODEL_MTRR_DEF_TYPE)
        ModelDefType = Value;
    else if (Register >= MODEL_MTRR_BASE && Register < MODEL_MTRR_BASE + 2 * (ModelMtrrCap & 0xFF))
    {
        HOST_CHECK_MSG(!(ModelDefType & 0x800), "wrmsr %#x with the MTRRs enabled", Register);
        HOST_CHECK_MSG(!(Value >> 36), "wrmsr %#x sets reserved bits: %#llx", Register, (unsigned long long)Value);
        ModelVariable[Register - MODEL_MTRR_BASE] = Value;
    }
    else
        HostFail("wrmsr %#x", Register);
}
