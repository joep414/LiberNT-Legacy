/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A processor that wakes up gets its PAT and MTRRs back in the documented order
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hal.h>
#include <hostrt.h>
#define MODEL_ALLOW_OTHER_MSRS
#include "x86_memory_type_model.h"

#undef _disable
#undef _enable

static BOOLEAN HalpSleepPat, HalpSleepSysenter, HalpSleepMtrr, HalpSleepFixedMtrrs;
static ULONG HalpSleepVariableMtrrs;

static VOID HalpSleepAdjustTsc(VOID) { }
VOID NTAPI HalpRestoreLocalInterrupts(ULONG Processor, ULONG Priority) { (void)Processor; (void)Priority; }

#include "memory_types.h"

#define SAVED_PAT 0x0007010600070106ULL
#define RESET_PAT 0x0007040600070406ULL

static VOID Resume(PCSTR Name, ULONG64 WakePat, ULONG64 WakeBase, ULONG ExpectedWrites)
{
    static HALP_SLEEP_PROCESSOR Save;

    RtlZeroMemory(&Save, sizeof(Save));
    ModelReset(0x502, 0xC00);
    ModelInterrupts = FALSE;
    ModelPat = WakePat;
    ModelVariable[0] = WakeBase;
    ModelVariable[1] = WakeBase ? 0xFFF800800ULL : 0;
    Save.Pat = SAVED_PAT;
    Save.MtrrDefType = 0xC00;
    Save.MtrrVariable[0] = 0xE0000001ULL;
    Save.MtrrVariable[1] = 0xFFF800800ULL;
    HalpSleepRestoreProcessor(0, &Save);
    ModelInterrupts = TRUE;
    ModelCheckRestored();
    HOST_CHECK_MSG(ModelPat == SAVED_PAT, "%s: PAT %#llx", Name, (unsigned long long)ModelPat);
    HOST_CHECK_MSG(ModelVariable[0] == 0xE0000001ULL && ModelVariable[1] == 0xFFF800800ULL, "%s: MTRR not restored", Name);
    HOST_CHECK_MSG(ModelDefType == 0xC00, "%s: default type %#llx", Name, (unsigned long long)ModelDefType);
    HOST_CHECK_MSG(ModelTypeWrites == ExpectedWrites, "%s: %u memory type writes, expected %u", Name, ModelTypeWrites, ExpectedWrites);
}

int main(void)
{
    HalpSleepPat = HalpSleepMtrr = TRUE;
    HalpSleepVariableMtrrs = 2;
    Resume("only the PAT was reset", RESET_PAT, 0xE0000001ULL, 1);
    Resume("only the MTRRs were reset", SAVED_PAT, 0, 6);
    Resume("both were reset", RESET_PAT, 0, 7);
    Resume("nothing was reset", SAVED_PAT, 0xE0000001ULL, 0);
    return HOST_CHECK_DONE();
}
