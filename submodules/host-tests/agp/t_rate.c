/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Both ends of an AGP port run at the best rate they share, with only the features both have
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "agp_machine.h"
#include "chipset.c"
#include "intel.c"
#include "via.c"
#include "sis.c"
#include "amd.c"
#include "generic3.c"
#include "config.c"
#include "rate.c"

#define RQ(n)   ((ULONG)(n) << 24)
#define SBA     0x200
#define ENABLE  0x100
#define FW      0x10
#define MODE3   0x8

typedef struct _RATE_CASE
{
    ULONG Target, Master, Flags;
    BOOLEAN Works;
    ULONG Command;
} RATE_CASE;

static const RATE_CASE Cases[] =
{
    { RQ(31) | SBA | 3, RQ(4) | 3, 0, TRUE, RQ(4) | ENABLE | 2 },
    { RQ(7) | SBA | 3, RQ(31) | SBA | FW | 7, 0, TRUE, RQ(7) | SBA | ENABLE | 2 },
    { RQ(31) | SBA | FW | 7, RQ(31) | SBA | FW | 7, 0, TRUE, RQ(31) | SBA | FW | ENABLE | 4 },
    { RQ(31) | SBA | FW | 7, RQ(31) | SBA | FW | 7, AGP_SET_RATE_DISABLE_SBA, TRUE, RQ(31) | FW | ENABLE | 4 },
    { RQ(31) | SBA | FW | 7, RQ(31) | SBA | FW | 7, AGP_SET_RATE_DISABLE_FW, TRUE, RQ(31) | SBA | ENABLE | 4 },
    { RQ(31) | SBA | FW | 7, RQ(31) | SBA | FW | 7, 1, TRUE, RQ(31) | SBA | FW | ENABLE | 1 },
    { RQ(31) | 3, RQ(31) | 1, 0, TRUE, RQ(31) | ENABLE | 1 },
    { RQ(31) | 1, RQ(31) | 2, 0, FALSE, 0 },
    { RQ(31) | 3, RQ(31) | 3, 4, FALSE, 0 },
    { RQ(31), RQ(31), 0, FALSE, 0 },
    { RQ(31) | SBA | MODE3 | 3, RQ(31) | SBA | MODE3 | 3, 0, TRUE, RQ(31) | SBA | ENABLE | 2 },
    { RQ(31) | SBA | MODE3 | 3, RQ(15) | SBA | MODE3 | 1, 0, TRUE, RQ(15) | SBA | ENABLE | 1 },
    { RQ(31) | SBA | MODE3 | 3, RQ(31) | SBA | MODE3 | 3, 4 | AGP_SET_RATE_DISABLE_SBA, TRUE, RQ(31) | SBA | ENABLE | 1 },
    { RQ(31) | SBA | MODE3 | 3 | 0x2000 | 0x0800, RQ(31) | SBA | MODE3 | 3 | 0x4000 | 0x0400, 8, TRUE, RQ(31) | SBA | ENABLE | 2 | 0x4000 | 0x0400 },
    { RQ(31) | SBA | MODE3 | 3, RQ(31) | SBA | 7, 0, FALSE, 0 },
};

int main(void)
{
    static AGP_DEVICE Device;
    ULONG i, Command;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        BOOLEAN Works = AgpSelectCommand(Cases[i].Target, Cases[i].Master, Cases[i].Flags, &Command);

        HOST_CHECK_MSG(Works == Cases[i].Works, "case %u", i);
        if (Works)
            HOST_CHECK_MSG(Command == Cases[i].Command, "case %u: %08x instead of %08x", i, Command, Cases[i].Command);
    }

    ResetMachine(&Device, 0x8086, 0x7190, 64 * 1024 * 1024);
    HOST_CHECK(AgpProgramRate(&Device, 0) == STATUS_SUCCESS);
    HOST_CHECK(Device.Command == (RQ(4) | ENABLE | 2));
    HOST_CHECK(*(PULONG)&TargetConfig[0xA8] == Device.Command && *(PULONG)&MasterConfig[0x4C] == Device.Command);
    HOST_CHECK(WriteCount == 2 && Writes[0].Offset == 0xA8 && Writes[0].Value == 0 && Writes[1].Value == Device.Command);

    RtlZeroMemory(&MasterConfig[0x44], 12);
    ((PPCI_COMMON_CONFIG)MasterConfig)->Status = 0;
    HOST_CHECK(AgpProgramRate(&Device, 0) == STATUS_NOT_SUPPORTED);
    BridgeConfig[0x19] = 0;
    HOST_CHECK(AgpProgramRate(&Device, 0) == STATUS_NOT_SUPPORTED);
    return HOST_CHECK_DONE();
}
