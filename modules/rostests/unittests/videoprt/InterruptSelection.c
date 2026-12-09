/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     VideoPort connects an interrupt only when the miniport keeps one
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <intsel.h>

static
BOOLEAN
Select(
    _In_ BOOLEAN HasIsr,
    _In_ BOOLEAN PresentBefore,
    _In_ ULONG LevelBefore,
    _In_ ULONG VectorBefore,
    _In_ BOOLEAN PresentAfter,
    _In_ ULONG LevelAfter,
    _In_ ULONG VectorAfter)
{
    VP_INTERRUPT_REPORT Before = { PresentBefore, LevelBefore, VectorBefore };
    VP_INTERRUPT_REPORT After = { PresentAfter, LevelAfter, VectorAfter };

    return VpShouldConnectInterrupt(HasIsr, &Before, &After);
}

START_TEST(InterruptSelection)
{
    /* The miniport clears the interrupt the PnP manager assigned: it uses none */
    ok_int(Select(TRUE, TRUE, 16, 16, TRUE, 0, 0), FALSE);

    /* The miniport keeps the interrupt the PnP manager assigned */
    ok_int(Select(TRUE, TRUE, 16, 16, TRUE, 16, 16), TRUE);

    /* The miniport replaces the assigned interrupt with its own */
    ok_int(Select(TRUE, TRUE, 16, 16, TRUE, 11, 11), TRUE);

    /* An assigned interrupt whose level and vector are both zero stays connected */
    ok_int(Select(TRUE, TRUE, 0, 0, TRUE, 0, 0), TRUE);

    /* A legacy miniport reports an interrupt it found itself */
    ok_int(Select(TRUE, FALSE, 0, 0, FALSE, 9, 9), TRUE);

    /* A legacy miniport that is assigned an interrupt while it searches but reports none */
    ok_int(Select(TRUE, FALSE, 0, 0, TRUE, 0, 0), FALSE);

    /* Nothing assigned and nothing reported */
    ok_int(Select(TRUE, FALSE, 0, 0, FALSE, 0, 0), FALSE);

    /* A miniport without an interrupt routine never gets an interrupt connected */
    ok_int(Select(FALSE, TRUE, 16, 16, TRUE, 16, 16), FALSE);
    ok_int(Select(FALSE, FALSE, 0, 0, FALSE, 9, 9), FALSE);
}
