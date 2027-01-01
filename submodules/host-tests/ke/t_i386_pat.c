/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The i386 kernel gives page attribute index 1 the write-combining type on every processor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#include <debug.h>
#include <hostrt.h>
#include "x86_memory_type_model.h"
#include "i386_memory_type_state.h"

static BOOLEAN ModelDisable(VOID) { BOOLEAN Old = ModelInterrupts; ModelInterrupts = FALSE; return Old; }
#define KeDisableInterrupts ModelDisable
#define KeRestoreInterrupts(Enable) ((void)(ModelInterrupts = (Enable)))

#include "i386_memory_type_change.h"

ULONG_PTR NTAPI KeIpiGenericCall(PKIPI_BROADCAST_WORKER Function, ULONG_PTR Argument)
{
    ULONG Processor;

    ModelBroadcasts++;
    for (Processor = 0; Processor < 2; Processor++)
    {
        ModelPat = 0x0007040600070406ULL;
        ModelCacheClean = ModelTlbClean = FALSE;
        Function(Argument);
        ModelCheckRestored();
        HOST_CHECK_MSG(ModelPat == 0x0007010600070106ULL, "processor %u: PAT %#llx", Processor, (unsigned long long)ModelPat);
    }
    return 0;
}

#include "i386_pat_code.h"

int main(void)
{
    ModelReset(0x508, 0xC00);
    KiInitializePAT();
    HOST_CHECK_MSG(ModelBroadcasts == 1, "%u broadcasts, expected 1", ModelBroadcasts);
    HOST_CHECK_MSG(ModelPat == 0x0007010600070106ULL, "PAT %#llx", (unsigned long long)ModelPat);
    HOST_CHECK(ModelDefType == 0xC00);
    return HOST_CHECK_DONE();
}
