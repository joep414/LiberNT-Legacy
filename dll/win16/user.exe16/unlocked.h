/*
 * PROJECT:     LiberNT 16-bit support
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Leaves the Win16 lock around window calls that can wait for another thread
 * COPYRIGHT:   Copyright 2026 The LiberNT Project
 */

#pragma once

#include "win16lock.h"

#undef SendMessageA
#define SendMessageA(...) UNLOCKED( (SendMessageA)( __VA_ARGS__ ))
#undef SendMessageW
#define SendMessageW(...) UNLOCKED( (SendMessageW)( __VA_ARGS__ ))
#undef SendDlgItemMessageA
#define SendDlgItemMessageA(...) UNLOCKED( (SendDlgItemMessageA)( __VA_ARGS__ ))
#undef SendDlgItemMessageW
#define SendDlgItemMessageW(...) UNLOCKED( (SendDlgItemMessageW)( __VA_ARGS__ ))
#undef GetMessageA
#define GetMessageA(...) UNLOCKED( (GetMessageA)( __VA_ARGS__ ))
#undef GetMessageW
#define GetMessageW(...) UNLOCKED( (GetMessageW)( __VA_ARGS__ ))
#undef PeekMessageA
#define PeekMessageA(...) UNLOCKED( (PeekMessageA)( __VA_ARGS__ ))
#undef PeekMessageW
#define PeekMessageW(...) UNLOCKED( (PeekMessageW)( __VA_ARGS__ ))
#undef DispatchMessageA
#define DispatchMessageA(...) UNLOCKED( (DispatchMessageA)( __VA_ARGS__ ))
#undef DispatchMessageW
#define DispatchMessageW(...) UNLOCKED( (DispatchMessageW)( __VA_ARGS__ ))
#undef CallWindowProcA
#define CallWindowProcA(...) UNLOCKED( (CallWindowProcA)( __VA_ARGS__ ))
#undef CallWindowProcW
#define CallWindowProcW(...) UNLOCKED( (CallWindowProcW)( __VA_ARGS__ ))
#undef DefWindowProcA
#define DefWindowProcA(...) UNLOCKED( (DefWindowProcA)( __VA_ARGS__ ))
#undef DefWindowProcW
#define DefWindowProcW(...) UNLOCKED( (DefWindowProcW)( __VA_ARGS__ ))
#undef DefDlgProcA
#define DefDlgProcA(...) UNLOCKED( (DefDlgProcA)( __VA_ARGS__ ))
#undef DefFrameProcA
#define DefFrameProcA(...) UNLOCKED( (DefFrameProcA)( __VA_ARGS__ ))
#undef DefFrameProcW
#define DefFrameProcW(...) UNLOCKED( (DefFrameProcW)( __VA_ARGS__ ))
#undef DefMDIChildProcA
#define DefMDIChildProcA(...) UNLOCKED( (DefMDIChildProcA)( __VA_ARGS__ ))
#undef DefMDIChildProcW
#define DefMDIChildProcW(...) UNLOCKED( (DefMDIChildProcW)( __VA_ARGS__ ))
#undef MessageBoxA
#define MessageBoxA(...) UNLOCKED( (MessageBoxA)( __VA_ARGS__ ))
#undef MessageBoxIndirectA
#define MessageBoxIndirectA(...) UNLOCKED( (MessageBoxIndirectA)( __VA_ARGS__ ))
#undef TrackPopupMenu
#define TrackPopupMenu(...) UNLOCKED( (TrackPopupMenu)( __VA_ARGS__ ))
#undef DestroyWindow
#define DestroyWindow(...) UNLOCKED( (DestroyWindow)( __VA_ARGS__ ))
#undef SetWindowPos
#define SetWindowPos(...) UNLOCKED( (SetWindowPos)( __VA_ARGS__ ))
#undef ShowWindow
#define ShowWindow(...) UNLOCKED( (ShowWindow)( __VA_ARGS__ ))
#undef MoveWindow
#define MoveWindow(...) UNLOCKED( (MoveWindow)( __VA_ARGS__ ))
#undef RedrawWindow
#define RedrawWindow(...) UNLOCKED( (RedrawWindow)( __VA_ARGS__ ))
#undef SetFocus
#define SetFocus(...) UNLOCKED( (SetFocus)( __VA_ARGS__ ))
#undef SetActiveWindow
#define SetActiveWindow(...) UNLOCKED( (SetActiveWindow)( __VA_ARGS__ ))
#undef SetForegroundWindow
#define SetForegroundWindow(...) UNLOCKED( (SetForegroundWindow)( __VA_ARGS__ ))
#undef BringWindowToTop
#define BringWindowToTop(...) UNLOCKED( (BringWindowToTop)( __VA_ARGS__ ))
#undef EndDeferWindowPos
#define EndDeferWindowPos(...) UNLOCKED( (EndDeferWindowPos)( __VA_ARGS__ ))
#undef EnableWindow
#define EnableWindow(...) UNLOCKED( (EnableWindow)( __VA_ARGS__ ))
#undef SetParent
#define SetParent(...) UNLOCKED( (SetParent)( __VA_ARGS__ ))
#undef SetMenu
#define SetMenu(...) UNLOCKED( (SetMenu)( __VA_ARGS__ ))
#undef DrawMenuBar
#define DrawMenuBar(...) UNLOCKED( (DrawMenuBar)( __VA_ARGS__ ))
#undef CloseWindow
#define CloseWindow(...) UNLOCKED( (CloseWindow)( __VA_ARGS__ ))
#undef OpenIcon
#define OpenIcon(...) UNLOCKED( (OpenIcon)( __VA_ARGS__ ))
#undef ScrollWindowEx
#define ScrollWindowEx(...) UNLOCKED( (ScrollWindowEx)( __VA_ARGS__ ))
#undef SetScrollInfo
#define SetScrollInfo(...) UNLOCKED( (SetScrollInfo)( __VA_ARGS__ ))
#undef SetScrollPos
#define SetScrollPos(...) UNLOCKED( (SetScrollPos)( __VA_ARGS__ ))
#undef SetScrollRange
#define SetScrollRange(...) UNLOCKED( (SetScrollRange)( __VA_ARGS__ ))
#undef ShowScrollBar
#define ShowScrollBar(...) UNLOCKED( (ShowScrollBar)( __VA_ARGS__ ))
#undef ShowOwnedPopups
#define ShowOwnedPopups(...) UNLOCKED( (ShowOwnedPopups)( __VA_ARGS__ ))
#undef ArrangeIconicWindows
#define ArrangeIconicWindows(...) UNLOCKED( (ArrangeIconicWindows)( __VA_ARGS__ ))
#undef IsDialogMessageA
#define IsDialogMessageA(...) UNLOCKED( (IsDialogMessageA)( __VA_ARGS__ ))
#undef EndDialog
#define EndDialog(...) UNLOCKED( (EndDialog)( __VA_ARGS__ ))
#undef CascadeWindows
#define CascadeWindows(...) UNLOCKED( (CascadeWindows)( __VA_ARGS__ ))
#undef TileWindows
#define TileWindows(...) UNLOCKED( (TileWindows)( __VA_ARGS__ ))
#undef BeginPaint
#define BeginPaint(...) UNLOCKED( (BeginPaint)( __VA_ARGS__ ))
#undef DragDetect
#define DragDetect(...) UNLOCKED( (DragDetect)( __VA_ARGS__ ))
#undef WinHelpA
#define WinHelpA(...) UNLOCKED( (WinHelpA)( __VA_ARGS__ ))
#undef ExitWindowsEx
#define ExitWindowsEx(...) UNLOCKED( (ExitWindowsEx)( __VA_ARGS__ ))
#undef SetWindowPlacement
#define SetWindowPlacement(...) UNLOCKED( (SetWindowPlacement)( __VA_ARGS__ ))
#undef SetSysColors
#define SetSysColors(...) UNLOCKED( (SetSysColors)( __VA_ARGS__ ))
#undef SystemParametersInfoA
#define SystemParametersInfoA(...) UNLOCKED( (SystemParametersInfoA)( __VA_ARGS__ ))
#undef SetDlgItemInt
#define SetDlgItemInt(...) UNLOCKED( (SetDlgItemInt)( __VA_ARGS__ ))
#undef GetDlgItemInt
#define GetDlgItemInt(...) UNLOCKED( (GetDlgItemInt)( __VA_ARGS__ ))
#undef CheckRadioButton
#define CheckRadioButton(...) UNLOCKED( (CheckRadioButton)( __VA_ARGS__ ))
#undef DlgDirSelectExA
#define DlgDirSelectExA(...) UNLOCKED( (DlgDirSelectExA)( __VA_ARGS__ ))
#undef DlgDirSelectComboBoxExA
#define DlgDirSelectComboBoxExA(...) UNLOCKED( (DlgDirSelectComboBoxExA)( __VA_ARGS__ ))
#undef TranslateAcceleratorW
#define TranslateAcceleratorW(...) UNLOCKED( (TranslateAcceleratorW)( __VA_ARGS__ ))
#undef TranslateMDISysAccel
#define TranslateMDISysAccel(...) UNLOCKED( (TranslateMDISysAccel)( __VA_ARGS__ ))
#undef MsgWaitForMultipleObjectsEx
#define MsgWaitForMultipleObjectsEx(...) UNLOCKED( (MsgWaitForMultipleObjectsEx)( __VA_ARGS__ ))
#undef SetCapture
#define SetCapture(...) UNLOCKED( (SetCapture)( __VA_ARGS__ ))
#undef ReleaseCapture
#define ReleaseCapture(...) UNLOCKED( (ReleaseCapture)( __VA_ARGS__ ))
#undef FlashWindow
#define FlashWindow(...) UNLOCKED( (FlashWindow)( __VA_ARGS__ ))
#undef HiliteMenuItem
#define HiliteMenuItem(...) UNLOCKED( (HiliteMenuItem)( __VA_ARGS__ ))
#undef CreateWindowExA
#define CreateWindowExA(...) UNLOCKED( (CreateWindowExA)( __VA_ARGS__ ))
#undef SetWindowLongA
#define SetWindowLongA(...) UNLOCKED( (SetWindowLongA)( __VA_ARGS__ ))
#undef SetWindowRgn
#define SetWindowRgn(...) UNLOCKED( (SetWindowRgn)( __VA_ARGS__ ))
#undef ScrollWindow
#define ScrollWindow(...) UNLOCKED( (ScrollWindow)( __VA_ARGS__ ))
#undef CallNextHookEx
#define CallNextHookEx(...) UNLOCKED( (CallNextHookEx)( __VA_ARGS__ ))
#undef ChangeDisplaySettingsA
#define ChangeDisplaySettingsA(...) UNLOCKED( (ChangeDisplaySettingsA)( __VA_ARGS__ ))
#undef SetClipboardViewer
#define SetClipboardViewer(...) UNLOCKED( (SetClipboardViewer)( __VA_ARGS__ ))
#undef ChangeClipboardChain
#define ChangeClipboardChain(...) UNLOCKED( (ChangeClipboardChain)( __VA_ARGS__ ))
#undef CloseClipboard
#define CloseClipboard(...) UNLOCKED( (CloseClipboard)( __VA_ARGS__ ))
#undef EmptyClipboard
#define EmptyClipboard(...) UNLOCKED( (EmptyClipboard)( __VA_ARGS__ ))
#undef GetClipboardData
#define GetClipboardData(...) UNLOCKED( (GetClipboardData)( __VA_ARGS__ ))
