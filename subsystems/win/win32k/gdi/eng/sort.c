/*
 * COPYRIGHT:         See COPYING in the top level directory
 * PROJECT:          ReactOS win32 subsystem
 * PURPOSE:
 * FILE:             win32ss/gdi/eng/sort.c
 * PROGRAMER:        ReactOS Team
 */

#include <win32k.h>

#define NDEBUG
#include <debug.h>

/*
 * @implemented
 */
void
APIENTRY
EngSort(IN OUT PBYTE Buf, IN ULONG ElemCount, IN ULONG ElemSize, IN SORTCOMP CompFunc)
{
    ASSERT(Buf != NULL || ElemCount == 0);
    ASSERT(CompFunc != NULL);
    qsort(Buf, ElemCount, ElemSize, CompFunc);
}

/* EOF */
