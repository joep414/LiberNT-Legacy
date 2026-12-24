/*
 * FILE:            hal/halx86/generic/trap.S
 * COPYRIGHT:       See COPYING in the top level directory
 * PURPOSE:         System Traps, Entrypoints and Exitpoints
 * PROGRAMMER:      Timo Kreuzer (timo.kreuzer@reactos.org)
 * NOTE:            See asmmacro.S for the shared entry/exit code.
 */

/* INCLUDES ******************************************************************/

#include <asm.inc>

#include <ks386.inc>
#include <internal/i386/asmmacro.S>

.code

TRAP_ENTRY PicHalpApcInterrupt, KI_SOFTWARE_TRAP
TRAP_ENTRY PicHalpClockInterrupt, KI_PUSH_FAKE_ERROR_CODE
TRAP_ENTRY PicHalpProfileInterrupt, KI_PUSH_FAKE_ERROR_CODE

END
