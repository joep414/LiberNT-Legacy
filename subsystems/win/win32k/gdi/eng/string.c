#include <win32k.h>
#include "textobj.h"

#define NDEBUG
#include <debug.h>

static
PESTROBJ
EngpEstrobjFromStrObj(
    _In_ STROBJ *pstro)
{
    PESTROBJ pestro;

    ASSERT(pstro != NULL);
    pestro = CONTAINING_RECORD(pstro, ESTROBJ, StrObj);
    ASSERT(pestro->FontObj.pvProducer == pestro);
    ASSERT(pestro->bFinalized);
    ASSERT(pstro->pgp == pestro->pgp);
    return pestro;
}

BOOL
APIENTRY
STROBJ_bEnum(
    IN STROBJ *pstro,
    OUT ULONG *pc,
    OUT PGLYPHPOS *ppgpos)
{
    PESTROBJ pestro = EngpEstrobjFromStrObj(pstro);

    if (pestro->bEnumerated)
    {
        *pc = 0;
        *ppgpos = NULL;
        return FALSE;
    }

    pestro->bEnumerated = TRUE;
    *pc = pstro->cGlyphs;
    *ppgpos = pstro->pgp;
    return FALSE;
}

DWORD
APIENTRY
STROBJ_dwGetCodePage(
    IN STROBJ *pstro)
{
    return EngpEstrobjFromStrObj(pstro)->dwCodePage;
}

VOID
APIENTRY
STROBJ_vEnumStart(
    IN STROBJ *pstro)
{
    EngpEstrobjFromStrObj(pstro)->bEnumerated = FALSE;
}

BOOL
APIENTRY
STROBJ_bEnumPositionsOnly(
    IN STROBJ *StringObj,
    OUT ULONG *Count,
    OUT PGLYPHPOS *Pos)
{
    return STROBJ_bEnum(StringObj, Count, Pos);
}

BOOL
APIENTRY
STROBJ_bGetAdvanceWidths(
    IN STROBJ *StringObj,
    IN ULONG First,
    IN ULONG Count,
    OUT POINTQF *Widths)
{
    PESTROBJ pestro = EngpEstrobjFromStrObj(StringObj);
    ULONG i;

    if (Widths == NULL || First > StringObj->cGlyphs || Count > StringObj->cGlyphs - First)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    for (i = 0; i < Count; i++)
        Widths[i] = pestro->pgd[First + i].ptqD;

    return TRUE;
}

/*
 * @implemented
 */
FIX
APIENTRY
STROBJ_fxBreakExtra(
    IN STROBJ *StringObj)
{
    PESTROBJ pestro = EngpEstrobjFromStrObj(StringObj);
    if (StringObj->flAccel & SO_BREAK_EXTRA) return pestro->fxBreakExtra;
    return (FIX) 0;
}

/*
 * @implemented
 */
FIX
APIENTRY
STROBJ_fxCharacterExtra(
    IN STROBJ *StringObj)
{
    PESTROBJ pestro = EngpEstrobjFromStrObj(StringObj);
    if (StringObj->flAccel & SO_CHARACTER_EXTRA) return pestro->fxCharacterExtra;
    return (FIX)0;
}

/* EOF */
