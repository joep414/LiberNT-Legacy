/*
 * PROJECT:     LiberNT Win32k subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Screen images saved beneath CS_SAVEBITS windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>

typedef struct _SAVEBITS
{
   LIST_ENTRY Entry;
   PWND       pWnd;
   HBITMAP    hbm;
   RECTL      Rect;
   PREGION    ValidRgn;
   ULONG      PaletteTime;
} SAVEBITS, *PSAVEBITS;

static LIST_ENTRY g_SaveBits = { &g_SaveBits, &g_SaveBits };

static VOID
IntSaveBitsFree(PSAVEBITS Saved)
{
   ASSERT(UserIsEnteredExclusive());
   ASSERT(Saved->hbm != NULL);
   ASSERT(Saved->ValidRgn != NULL);

   RemoveEntryList(&Saved->Entry);
   GreSetObjectOwner(Saved->hbm, GDI_OBJ_HMGR_POWNED);
   GreDeleteObject(Saved->hbm);
   REGION_Delete(Saved->ValidRgn);
   ExFreePoolWithTag(Saved, USERTAG_SPB);
}

static PSAVEBITS
IntSaveBitsFind(PWND Window)
{
   PLIST_ENTRY Entry;
   PSAVEBITS Saved;

   ASSERT(UserIsEnteredExclusive());
   for (Entry = g_SaveBits.Flink; Entry != &g_SaveBits; Entry = Entry->Flink)
   {
      Saved = CONTAINING_RECORD(Entry, SAVEBITS, Entry);
      if (Saved->pWnd == Window)
         return Saved;
   }
   return NULL;
}

static BOOL
IntSaveBitsPaletteTime(PULONG Time)
{
   PPDEVOBJ ppdev = gpmdev ? gpmdev->ppdevGlobal : NULL;

   if (ppdev == NULL || ppdev->pSurface == NULL || ppdev->pSurface->ppal == NULL)
      return FALSE;
   *Time = ppdev->pSurface->ppal->ulTime;
   return TRUE;
}

static BOOL
IntSaveBitsIsBeneath(PWND Window, PWND Popup)
{
   PWND Root, Next;

   for (Root = Window; Root && Root->spwndParent != Popup->spwndParent; Root = Root->spwndParent);
   if (Root == NULL)
      return Window == Popup->spwndParent;
   for (Next = Popup->spwndNext; Next; Next = Next->spwndNext)
   {
      if (Next == Root)
         return TRUE;
   }
   return FALSE;
}

/* Returns FALSE when nothing of the image is left */
static BOOL
IntSaveBitsSpoil(PREGION ValidRgn, const RECTL *Rect, PREGION ClipRgn)
{
   PREGION SpoiledRgn;
   INT Type;

   if (RECTL_bIsEmptyRect(Rect))
      return TRUE;
   SpoiledRgn = IntSysCreateRectpRgnIndirect(Rect);
   if (SpoiledRgn == NULL)
      return FALSE;
   Type = ClipRgn ? IntGdiCombineRgn(SpoiledRgn, SpoiledRgn, ClipRgn, RGN_AND) : SIMPLEREGION;
   if (Type != ERROR)
      Type = IntGdiCombineRgn(ValidRgn, ValidRgn, SpoiledRgn, RGN_DIFF);
   REGION_Delete(SpoiledRgn);
   return Type != ERROR && Type != NULLREGION;
}

/* A DC of a window beneath draws only what the popup does not cover, so the image misses the rest */
static BOOL
IntSaveBitsSpoilByDC(PREGION ValidRgn, PDCE Dce, PWND Window)
{
   PREGION ClipRgn = NULL;
   const RECTL *Rect;
   BOOL Ret;

   if (!IntIsWindowVisible(Window))
      return TRUE;
   if ((Dce->DCXFlags & DCX_PARENTCLIP) && Window->spwndParent)
      Rect = &Window->spwndParent->rcClient;
   else
      Rect = (Dce->DCXFlags & DCX_WINDOW) ? &Window->rcWindow : &Window->rcClient;
   if ((Dce->DCXFlags & DCX_INTERSECTRGN) && Dce->hrgnClip != NULL)
      ClipRgn = REGION_LockRgnAnyOwner(Dce->hrgnClip);
   Ret = IntSaveBitsSpoil(ValidRgn, Rect, ClipRgn);
   if (ClipRgn)
      REGION_UnlockRgn(ClipRgn);
   return Ret;
}

static BOOL
IntSaveBitsSpoilByHeldDCs(PREGION ValidRgn, PWND Popup)
{
   PLIST_ENTRY Entry;
   PDCE Dce;
   PWND Window;

   for (Entry = LEDce.Flink; Entry != &LEDce; Entry = Entry->Flink)
   {
      Dce = CONTAINING_RECORD(Entry, DCE, List);
      if (!(Dce->DCXFlags & DCX_DCEBUSY) || (Dce->DCXFlags & (DCX_DCEEMPTY | DCX_INDESTROY)) ||
          Dce->hwndCurrent == NULL)
      {
         continue;
      }
      Window = ValidateHwndNoErr(Dce->hwndCurrent);
      if (Window == NULL)
         continue;
      if (Window == Popup || IntIsChildWindow(Popup, Window))
         return FALSE;
      if (IntSaveBitsIsBeneath(Window, Popup) && !IntSaveBitsSpoilByDC(ValidRgn, Dce, Window))
         return FALSE;
   }
   return TRUE;
}

/* The coordinates of the DC are screen coordinates */
static HDC
IntSaveBitsGetScreenDC(PREGION Rgn, HRGN *phRgn)
{
   PREGION ClipRgn;
   RECTL Bounds, ClipBox;
   HDC hdc;

   *phRgn = NtGdiCreateRectRgn(0, 0, 0, 0);
   ClipRgn = *phRgn ? REGION_LockRgn(*phRgn) : NULL;
   if (ClipRgn == NULL)
   {
      if (*phRgn)
         GreDeleteObject(*phRgn);
      *phRgn = NULL;
      return NULL;
   }
   IntGdiCombineRgn(ClipRgn, Rgn, NULL, RGN_COPY);
   REGION_UnlockRgn(ClipRgn);

   hdc = UserGetDCEx(NULL, *phRgn, DCX_WINDOW | DCX_CACHE | DCX_INTERSECTRGN | DCX_KEEPCLIPRGN);
   if (hdc)
   {
      REGION_GetRgnBox(Rgn, &Bounds);
      if (GdiGetClipBox(hdc, &ClipBox) != ERROR && RtlEqualMemory(&ClipBox, &Bounds, sizeof(Bounds)))
         return hdc;
      UserReleaseDC(NULL, hdc, FALSE);
   }
   GreDeleteObject(*phRgn);
   *phRgn = NULL;
   return NULL;
}

static VOID
IntSaveBitsReleaseScreenDC(HDC hdc, HRGN hRgn)
{
   UserReleaseDC(NULL, hdc, FALSE);
   GreDeleteObject(hRgn);
}

static BOOL
IntSaveBitsBlit(HDC hdcScreen, HBITMAP hbm, const RECTL *Rect, BOOL Restore)
{
   RECTL DisplayArea = *Rect;
   LONG cx = Rect->right - Rect->left, cy = Rect->bottom - Rect->top;
   HBITMAP hbmOld;
   HDC hdcMem;
   BOOL Ret = FALSE;

   hdcMem = NtGdiCreateCompatibleDC(hdcScreen);
   if (!hdcMem)
      return FALSE;
   hbmOld = (HBITMAP)NtGdiSelectBitmap(hdcMem, hbm);
   if (hbmOld)
   {
      GreLockDisplayArea(gpmdev, &DisplayArea);
      if (Restore)
         Ret = NtGdiBitBlt(hdcScreen, Rect->left, Rect->top, cx, cy, hdcMem, 0, 0, SRCCOPY, CLR_INVALID, 0);
      else
         Ret = NtGdiBitBlt(hdcMem, 0, 0, cx, cy, hdcScreen, Rect->left, Rect->top, SRCCOPY, CLR_INVALID, 0);
      GreUnlockDisplayArea(gpmdev, &DisplayArea);
      NtGdiSelectBitmap(hdcMem, hbmOld);
   }
   IntGdiDeleteDC(hdcMem, FALSE);
   return Ret;
}

/* Large images are only worth their memory when the display driver keeps them */
static BOOL
IntSaveBitsIsAffordable(HBITMAP hbm, const RECTL *Rect)
{
   ULONGLONG Area = (ULONGLONG)(Rect->right - Rect->left) * (Rect->bottom - Rect->top);
   SIZEL Screen = gpmdev->ppdevGlobal->pSurface->SurfObj.sizlBitmap;
   PSURFACE psurf;
   BOOL Driver;

   if (Area * 2 <= (ULONGLONG)Screen.cx * Screen.cy)
      return TRUE;
   psurf = SURFACE_ShareLockSurface(hbm);
   if (psurf == NULL)
      return FALSE;
   Driver = DEVBMP_bIsDriverBitmap(psurf);
   SURFACE_ShareUnlockSurface(psurf);
   return Driver;
}

/* Call it once the window is visible and clips the DCs beneath, before anything draws in the window */
VOID FASTCALL
IntSaveBitsOnShow(PWND Window)
{
   PSAVEBITS Saved;
   PREGION ValidRgn;
   HRGN hRgn;
   HDC hdc;

   ASSERT(UserIsEnteredExclusive());
   ASSERT(Window->style & WS_VISIBLE);

   Saved = IntSaveBitsFind(Window);
   if (Saved)
      IntSaveBitsFree(Saved);
   if (!(Window->pcls->style & CS_SAVEBITS) || (Window->style & WS_MINIMIZE) ||
       (Window->ExStyle & (WS_EX_LAYERED | WS_EX_TRANSPARENT)) ||
       IntCompositionIsEnabled() || !Window->spwndParent || !UserIsDesktopWindow(Window->spwndParent))
   {
      return;
   }

   ValidRgn = VIS_ComputeVisibleRegion(Window, FALSE, FALSE, TRUE);
   if (ValidRgn == NULL)
      return;
   Saved = NULL;
   if (REGION_Complexity(ValidRgn) != NULLREGION && IntSaveBitsSpoilByHeldDCs(ValidRgn, Window))
      Saved = ExAllocatePoolWithTag(PagedPool, sizeof(*Saved), USERTAG_SPB);
   if (Saved == NULL)
   {
      REGION_Delete(ValidRgn);
      return;
   }

   RtlZeroMemory(Saved, sizeof(*Saved));
   Saved->pWnd = Window;
   Saved->ValidRgn = ValidRgn;
   REGION_GetRgnBox(ValidRgn, &Saved->Rect);
   hdc = IntSaveBitsPaletteTime(&Saved->PaletteTime) ? IntSaveBitsGetScreenDC(ValidRgn, &hRgn) : NULL;
   if (hdc)
   {
      Saved->hbm = NtGdiCreateCompatibleBitmap(hdc, Saved->Rect.right - Saved->Rect.left,
                                               Saved->Rect.bottom - Saved->Rect.top);
      if (Saved->hbm &&
          (!IntSaveBitsIsAffordable(Saved->hbm, &Saved->Rect) ||
           !IntSaveBitsBlit(hdc, Saved->hbm, &Saved->Rect, FALSE) ||
           !GreSetObjectOwner(Saved->hbm, GDI_OBJ_HMGR_PUBLIC)))
      {
         GreDeleteObject(Saved->hbm);
         Saved->hbm = NULL;
      }
      IntSaveBitsReleaseScreenDC(hdc, hRgn);
   }
   if (Saved->hbm == NULL)
   {
      REGION_Delete(ValidRgn);
      ExFreePoolWithTag(Saved, USERTAG_SPB);
      return;
   }
   InsertHeadList(&g_SaveBits, &Saved->Entry);
}

/* Puts the image back where the hidden window uncovers the screen, and removes that part from the region, which is
   relative to the window */
VOID FASTCALL
IntSaveBitsOnHide(PWND Window, PREGION ExposedRgn)
{
   PSAVEBITS Saved = IntSaveBitsFind(Window);
   ULONG PaletteTime;
   HRGN hRgn;
   HDC hdc;

   ASSERT(!(Window->style & WS_VISIBLE));
   if (Saved == NULL)
      return;
   if (!IntCompositionIsEnabled() && IntSaveBitsPaletteTime(&PaletteTime) && PaletteTime == Saved->PaletteTime)
   {
      REGION_bOffsetRgn(ExposedRgn, Window->rcWindow.left, Window->rcWindow.top);
      if (IntGdiCombineRgn(Saved->ValidRgn, Saved->ValidRgn, ExposedRgn, RGN_AND) > NULLREGION)
      {
         hdc = IntSaveBitsGetScreenDC(Saved->ValidRgn, &hRgn);
         if (hdc)
         {
            if (IntSaveBitsBlit(hdc, Saved->hbm, &Saved->Rect, TRUE))
               IntGdiCombineRgn(ExposedRgn, ExposedRgn, Saved->ValidRgn, RGN_DIFF);
            IntSaveBitsReleaseScreenDC(hdc, hRgn);
         }
      }
      REGION_bOffsetRgn(ExposedRgn, -Window->rcWindow.left, -Window->rcWindow.top);
   }
   IntSaveBitsFree(Saved);
}

VOID FASTCALL
IntSaveBitsDiscard(PWND Window)
{
   PSAVEBITS Saved = IntSaveBitsFind(Window);

   if (Saved)
      IntSaveBitsFree(Saved);
   ASSERT(IntSaveBitsFind(Window) == NULL);
}

VOID FASTCALL
IntSaveBitsDiscardAll(VOID)
{
   ASSERT(UserIsEnteredExclusive());
   while (!IsListEmpty(&g_SaveBits))
      IntSaveBitsFree(CONTAINING_RECORD(g_SaveBits.Flink, SAVEBITS, Entry));
}

/* Call it before and after a visible window changes its place, its shape or its position in the Z-order */
VOID FASTCALL
IntSaveBitsOnWindowChange(PWND Window)
{
   PLIST_ENTRY Entry, Next;
   PSAVEBITS Saved;

   if (IsListEmpty(&g_SaveBits) || !IntIsWindowVisible(Window))
      return;
   ASSERT(UserIsEnteredExclusive());
   for (Entry = g_SaveBits.Flink; Entry != &g_SaveBits; Entry = Next)
   {
      Next = Entry->Flink;
      Saved = CONTAINING_RECORD(Entry, SAVEBITS, Entry);
      if (Saved->pWnd != Window && IntSaveBitsIsBeneath(Window, Saved->pWnd) &&
          !IntSaveBitsSpoil(Saved->ValidRgn, &Window->rcWindow, NULL))
      {
         IntSaveBitsFree(Saved);
      }
   }
}

VOID FASTCALL
IntSaveBitsOnGetDC(PDCE Dce, PWND Window)
{
   PLIST_ENTRY Entry, Next;
   PSAVEBITS Saved;

   ASSERT(Window != NULL);
   if (IsListEmpty(&g_SaveBits))
      return;
   ASSERT(UserIsEnteredExclusive());
   for (Entry = g_SaveBits.Flink; Entry != &g_SaveBits; Entry = Next)
   {
      Next = Entry->Flink;
      Saved = CONTAINING_RECORD(Entry, SAVEBITS, Entry);
      if (IntSaveBitsIsBeneath(Window, Saved->pWnd) && !IntSaveBitsSpoilByDC(Saved->ValidRgn, Dce, Window))
         IntSaveBitsFree(Saved);
   }
}
