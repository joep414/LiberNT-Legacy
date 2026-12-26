/*
 * PROJECT:     LiberNT New Device Wizard
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Manual driver selection page
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "newdev_private.h"

#include <commdlg.h>
#include <strsafe.h>

typedef struct _SELECTDRV
{
    PDEVINSTDATA DevInstData;
    HDEVINFO hClassInfo;
    GUID ClassGuid;
    HICON hIcon;
    SP_CLASSIMAGELIST_DATA ImageListData;
    RECT ModelRect;
    BOOL ShowCompatible;
    BOOL ListReady;
    WCHAR InfPath[MAX_PATH];
} SELECTDRV, *PSELECTDRV;

static const GUID NullGuid = { 0 };

VOID
ResetDriverSelection(
    IN PDEVINSTDATA DevInstData)
{
    if (!DevInstData->bDriverSelected)
        return;

    SetupDiDestroyDriverInfoList(DevInstData->hDevInfo, &DevInstData->devInfoData, SPDIT_COMPATDRIVER);
    DevInstData->bDriverSelected = FALSE;
}

static BOOL
BuildDeviceDriverList(
    IN PDEVINSTDATA DevInstData,
    IN LPCWSTR InfPath,
    IN DWORD DriverType)
{
    SP_DEVINSTALL_PARAMS_W Params;

    SetupDiDestroyDriverInfoList(DevInstData->hDevInfo, &DevInstData->devInfoData, SPDIT_COMPATDRIVER);
    DevInstData->bDriverSelected = TRUE;

    Params.cbSize = sizeof(Params);
    if (!SetupDiGetDeviceInstallParamsW(DevInstData->hDevInfo, &DevInstData->devInfoData, &Params))
        return FALSE;

    if (*InfPath)
        Params.Flags |= DI_ENUMSINGLEINF;
    else
        Params.Flags &= ~DI_ENUMSINGLEINF;
    Params.FlagsEx |= DI_FLAGSEX_ALLOWEXCLUDEDDRVS;
    StringCchCopyW(Params.DriverPath, _countof(Params.DriverPath), InfPath);

    return SetupDiSetDeviceInstallParamsW(DevInstData->hDevInfo, &DevInstData->devInfoData, &Params) &&
           SetupDiBuildDriverInfoList(DevInstData->hDevInfo, &DevInstData->devInfoData, DriverType);
}

static BOOL
BuildClassDriverList(
    IN PSELECTDRV Data)
{
    SP_DEVINSTALL_PARAMS_W Params;

    if (Data->hClassInfo != INVALID_HANDLE_VALUE)
        SetupDiDestroyDeviceInfoList(Data->hClassInfo);

    Data->hClassInfo = SetupDiCreateDeviceInfoList(IsEqualGUID(&Data->ClassGuid, &NullGuid) ? NULL : &Data->ClassGuid, NULL);
    if (Data->hClassInfo == INVALID_HANDLE_VALUE)
        return FALSE;

    if (*Data->InfPath)
    {
        Params.cbSize = sizeof(Params);
        if (!SetupDiGetDeviceInstallParamsW(Data->hClassInfo, NULL, &Params))
            return FALSE;
        Params.Flags |= DI_ENUMSINGLEINF;
        StringCchCopyW(Params.DriverPath, _countof(Params.DriverPath), Data->InfPath);
        if (!SetupDiSetDeviceInstallParamsW(Data->hClassInfo, NULL, &Params))
            return FALSE;
    }

    return SetupDiBuildDriverInfoList(Data->hClassInfo, NULL, SPDIT_CLASSDRIVER);
}

static BOOL
EnumListedDriver(
    IN PSELECTDRV Data,
    IN DWORD Index,
    OUT PSP_DRVINFO_DATA_W DriverInfo)
{
    DriverInfo->cbSize = sizeof(*DriverInfo);
    if (Data->ShowCompatible)
    {
        return SetupDiEnumDriverInfoW(Data->DevInstData->hDevInfo,
                                      &Data->DevInstData->devInfoData,
                                      SPDIT_COMPATDRIVER,
                                      Index,
                                      DriverInfo);
    }
    return Data->hClassInfo != INVALID_HANDLE_VALUE &&
           SetupDiEnumDriverInfoW(Data->hClassInfo, NULL, SPDIT_CLASSDRIVER, Index, DriverInfo);
}

static PSP_DRVINFO_DETAIL_DATA_W
GetDriverDetail(
    IN HDEVINFO hDevInfo,
    IN PSP_DEVINFO_DATA DevInfoData OPTIONAL,
    IN PSP_DRVINFO_DATA_W DriverInfo)
{
    PSP_DRVINFO_DETAIL_DATA_W Detail;
    DWORD Size = 0;

    SetupDiGetDriverInfoDetailW(hDevInfo, DevInfoData, DriverInfo, NULL, 0, &Size);
    Size = max(Size, sizeof(*Detail));
    Detail = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (!Detail)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    Detail->cbSize = sizeof(*Detail);
    if (!SetupDiGetDriverInfoDetailW(hDevInfo, DevInfoData, DriverInfo, Detail, Size, NULL))
    {
        DWORD Error = GetLastError();
        HeapFree(GetProcessHeap(), 0, Detail);
        SetLastError(Error);
        return NULL;
    }
    return Detail;
}

static VOID
InitDriverListColumn(
    IN HWND hList,
    IN UINT HeaderId)
{
    WCHAR Header[64];
    LVCOLUMNW Column = { 0 };

    LoadStringW(hDllInstance, HeaderId, Header, _countof(Header));
    Column.mask = LVCF_FMT | LVCF_TEXT;
    Column.fmt = LVCFMT_LEFT;
    Column.pszText = Header;
    ListView_InsertColumn(hList, 0, &Column);
    ListView_SetExtendedListViewStyle(hList, LVS_EX_FULLROWSELECT);
}

static VOID
LayoutDriverLists(
    IN HWND hwndDlg,
    IN PSELECTDRV Data)
{
    HWND hMfgList = GetDlgItem(hwndDlg, IDC_MFGLIST);
    HWND hModelList = GetDlgItem(hwndDlg, IDC_MODELLIST);
    RECT Rect = Data->ModelRect, MfgRect;

    if (Data->ShowCompatible)
    {
        GetWindowRect(hMfgList, &MfgRect);
        MapWindowPoints(NULL, hwndDlg, (LPPOINT)&MfgRect, 2);
        UnionRect(&Rect, &Rect, &MfgRect);
    }

    ShowWindow(hMfgList, Data->ShowCompatible ? SW_HIDE : SW_SHOW);
    MoveWindow(hModelList, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top, TRUE);

    GetClientRect(hMfgList, &Rect);
    ListView_SetColumnWidth(hMfgList, 0, Rect.right - GetSystemMetrics(SM_CXVSCROLL));
    GetClientRect(hModelList, &Rect);
    ListView_SetColumnWidth(hModelList, 0, Rect.right - GetSystemMetrics(SM_CXVSCROLL));
}

static VOID
FillModelList(
    IN HWND hwndDlg,
    IN PSELECTDRV Data)
{
    HWND hMfgList = GetDlgItem(hwndDlg, IDC_MFGLIST);
    HWND hModelList = GetDlgItem(hwndDlg, IDC_MODELLIST);
    WCHAR MfgName[LINE_LEN] = L"";
    WCHAR Text[LINE_LEN + 32];
    SP_DRVINFO_DATA_W DriverInfo;
    LVFINDINFOW FindInfo = { LVFI_STRING };
    LVITEMW Item = { 0 };
    INT Mfg;
    DWORD i;

    SendMessageW(hModelList, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(hModelList);

    Mfg = ListView_GetNextItem(hMfgList, -1, LVNI_SELECTED);
    if (Data->ShowCompatible || Mfg != -1)
    {
        if (!Data->ShowCompatible)
            ListView_GetItemText(hMfgList, Mfg, 0, MfgName, _countof(MfgName));

        Item.mask = LVIF_TEXT | LVIF_PARAM | LVIF_IMAGE;
        if (!SetupDiGetClassImageIndex(&Data->ImageListData, &Data->ClassGuid, &Item.iImage))
            Item.iImage = -1;
        Item.pszText = Text;
        FindInfo.psz = Text;

        for (i = 0; EnumListedDriver(Data, i, &DriverInfo); i++)
        {
            StringCchCopyW(Text, _countof(Text), DriverInfo.Description);
            if (Data->ShowCompatible)
            {
                if (DriverInfo.DriverVersion)
                {
                    StringCchPrintfW(Text, _countof(Text), L"%s [%u.%u.%u.%u]",
                                     DriverInfo.Description,
                                     (UINT)(DriverInfo.DriverVersion >> 48) & 0xffff,
                                     (UINT)(DriverInfo.DriverVersion >> 32) & 0xffff,
                                     (UINT)(DriverInfo.DriverVersion >> 16) & 0xffff,
                                     (UINT)DriverInfo.DriverVersion & 0xffff);
                }
            }
            else if (_wcsicmp(DriverInfo.MfgName, MfgName) != 0 ||
                     ListView_FindItem(hModelList, -1, &FindInfo) != -1)
            {
                continue;
            }

            Item.iItem = ListView_GetItemCount(hModelList);
            Item.lParam = i;
            ListView_InsertItem(hModelList, &Item);
        }
    }

    SendMessageW(hModelList, WM_SETREDRAW, TRUE, 0);
    ListView_SetItemState(hModelList, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
}

static VOID
FillManufacturerList(
    IN HWND hwndDlg,
    IN PSELECTDRV Data)
{
    HWND hMfgList = GetDlgItem(hwndDlg, IDC_MFGLIST);
    SP_DRVINFO_DATA_W DriverInfo;
    LVFINDINFOW FindInfo = { LVFI_STRING };
    LVITEMW Item = { 0 };
    DWORD i;

    SendMessageW(hMfgList, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(hMfgList);

    Item.mask = LVIF_TEXT;
    for (i = 0; !Data->ShowCompatible && EnumListedDriver(Data, i, &DriverInfo); i++)
    {
        FindInfo.psz = DriverInfo.MfgName;
        if (ListView_FindItem(hMfgList, -1, &FindInfo) != -1)
            continue;

        Item.iItem = ListView_GetItemCount(hMfgList);
        Item.pszText = DriverInfo.MfgName;
        ListView_InsertItem(hMfgList, &Item);
    }

    SendMessageW(hMfgList, WM_SETREDRAW, TRUE, 0);
    ListView_SetItemState(hMfgList, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
}

static VOID
UpdateDriverLists(
    IN HWND hwndDlg,
    IN PSELECTDRV Data,
    IN BOOL FindCompatible)
{
    HCURSOR hOldCursor = SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_WAIT));
    SP_DRVINFO_DATA_W DriverInfo;

    if (FindCompatible)
    {
        BuildDeviceDriverList(Data->DevInstData, Data->InfPath, SPDIT_COMPATDRIVER);
        Data->ShowCompatible = TRUE;
        Data->ShowCompatible = EnumListedDriver(Data, 0, &DriverInfo);
        EnableWindow(GetDlgItem(hwndDlg, IDC_SHOWCOMPAT), Data->ShowCompatible);
        CheckDlgButton(hwndDlg, IDC_SHOWCOMPAT, Data->ShowCompatible ? BST_CHECKED : BST_UNCHECKED);
        Data->ListReady = FALSE;
    }
    else
    {
        Data->ShowCompatible = IsDlgButtonChecked(hwndDlg, IDC_SHOWCOMPAT) == BST_CHECKED;
    }

    if (!Data->ShowCompatible && !Data->ListReady)
        Data->ListReady = BuildClassDriverList(Data);

    LayoutDriverLists(hwndDlg, Data);
    FillManufacturerList(hwndDlg, Data);
    FillModelList(hwndDlg, Data);

    SetCursor(hOldCursor);
}

static VOID
HaveDisk(
    IN HWND hwndDlg,
    IN PSELECTDRV Data)
{
    WCHAR Filter[128] = L"";
    WCHAR File[MAX_PATH] = L"";
    OPENFILENAMEW ofn = { sizeof(ofn) };
    INT Length;

    Length = LoadStringW(hDllInstance, IDS_INFFILTER, Filter, _countof(Filter) - 8);
    wcscpy(&Filter[Length + 1], L"*.inf");

    ofn.hwndOwner = GetParent(hwndDlg);
    ofn.lpstrFilter = Filter;
    ofn.lpstrFile = File;
    ofn.nMaxFile = _countof(File);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;

    if (GetOpenFileNameW(&ofn))
    {
        wcscpy(Data->InfPath, File);
        UpdateDriverLists(hwndDlg, Data, TRUE);
    }
}

static BOOL
FindDriverOnDevice(
    IN PDEVINSTDATA DevInstData,
    IN DWORD DriverType,
    IN PSP_DRVINFO_DATA_W Wanted,
    IN PSP_DRVINFO_DETAIL_DATA_W WantedDetail)
{
    SP_DRVINFO_DATA_W DriverInfo;
    PSP_DRVINFO_DETAIL_DATA_W Detail;
    BOOL Found = FALSE;
    DWORD i;

    if (!BuildDeviceDriverList(DevInstData, WantedDetail->InfFileName, DriverType))
        return FALSE;

    DriverInfo.cbSize = sizeof(DriverInfo);
    for (i = 0;
         !Found && SetupDiEnumDriverInfoW(DevInstData->hDevInfo, &DevInstData->devInfoData, DriverType, i, &DriverInfo);
         i++)
    {
        if (_wcsicmp(DriverInfo.Description, Wanted->Description) != 0 ||
            _wcsicmp(DriverInfo.MfgName, Wanted->MfgName) != 0 ||
            _wcsicmp(DriverInfo.ProviderName, Wanted->ProviderName) != 0)
        {
            continue;
        }

        if (DriverType == SPDIT_CLASSDRIVER)
        {
            Detail = GetDriverDetail(DevInstData->hDevInfo, &DevInstData->devInfoData, &DriverInfo);
            if (!Detail)
                continue;
            Found = _wcsicmp(Detail->SectionName, WantedDetail->SectionName) == 0 &&
                    _wcsicmp(Detail->HardwareID, WantedDetail->HardwareID) == 0;
            HeapFree(GetProcessHeap(), 0, Detail);
        }
        else
        {
            Found = TRUE;
        }
    }

    if (!Found)
    {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }

    DevInstData->drvInfoData = DriverInfo;
    return SetupDiSetSelectedDriverW(DevInstData->hDevInfo, &DevInstData->devInfoData, &DevInstData->drvInfoData);
}

static VOID
ShowSelectError(
    IN HWND hwndSheet,
    IN DWORD Error)
{
    WCHAR Title[128], Code[16];
    LPWSTR Message = NULL;

    GetWindowTextW(hwndSheet, Title, _countof(Title));
    StringCchPrintfW(Code, _countof(Code), L"0x%08lx", Error);
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                   NULL, Error, 0, (LPWSTR)&Message, 0, NULL);
    MessageBoxW(hwndSheet, Message ? Message : Code, Title, MB_OK | MB_ICONERROR);
    LocalFree(Message);
}

static BOOL
SelectListedDriver(
    IN HWND hwndDlg,
    IN PSELECTDRV Data)
{
    HWND hModelList = GetDlgItem(hwndDlg, IDC_MODELLIST);
    HWND hwndSheet = GetParent(hwndDlg);
    PDEVINSTDATA DevInstData = Data->DevInstData;
    PSP_DRVINFO_DETAIL_DATA_W Detail;
    SP_DRVINFO_DATA_W DriverInfo;
    WCHAR Title[128], Text[512];
    LVITEMW Item = { 0 };
    HCURSOR hOldCursor;
    BOOL Selected;

    Item.mask = LVIF_PARAM;
    Item.iItem = ListView_GetNextItem(hModelList, -1, LVNI_SELECTED);
    if (Item.iItem == -1 || !ListView_GetItem(hModelList, &Item) ||
        !EnumListedDriver(Data, (DWORD)Item.lParam, &DriverInfo))
    {
        return FALSE;
    }

    if (Data->ShowCompatible)
    {
        DevInstData->drvInfoData = DriverInfo;
        Selected = SetupDiSetSelectedDriverW(DevInstData->hDevInfo, &DevInstData->devInfoData, &DevInstData->drvInfoData);
        if (!Selected)
            ShowSelectError(hwndSheet, GetLastError());
        return Selected;
    }

    Detail = GetDriverDetail(Data->hClassInfo, NULL, &DriverInfo);
    if (!Detail)
    {
        ShowSelectError(hwndSheet, GetLastError());
        return FALSE;
    }

    hOldCursor = SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_WAIT));
    Selected = FindDriverOnDevice(DevInstData, SPDIT_COMPATDRIVER, &DriverInfo, Detail);
    SetCursor(hOldCursor);

    if (!Selected)
    {
        GetWindowTextW(hwndSheet, Title, _countof(Title));
        LoadStringW(hDllInstance, IDS_NOTCOMPATIBLE, Text, _countof(Text));
        if (MessageBoxW(hwndSheet, Text, Title, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES)
        {
            Selected = FindDriverOnDevice(DevInstData, SPDIT_CLASSDRIVER, &DriverInfo, Detail);
            if (!Selected)
                ShowSelectError(hwndSheet, GetLastError());
        }
    }

    HeapFree(GetProcessHeap(), 0, Detail);

    if (!Selected)
        BuildDeviceDriverList(DevInstData, Data->InfPath, SPDIT_COMPATDRIVER);
    return Selected;
}

static VOID
UpdateSelectButtons(
    IN HWND hwndDlg)
{
    BOOL Selected = ListView_GetNextItem(GetDlgItem(hwndDlg, IDC_MODELLIST), -1, LVNI_SELECTED) != -1;

    PropSheet_SetWizButtons(GetParent(hwndDlg), PSWIZB_BACK | (Selected ? PSWIZB_NEXT : 0));
}

INT_PTR CALLBACK
SelectDrvDlgProc(
    IN HWND hwndDlg,
    IN UINT uMsg,
    IN WPARAM wParam,
    IN LPARAM lParam)
{
    PSELECTDRV Data = (PSELECTDRV)GetWindowLongPtrW(hwndDlg, GWLP_USERDATA);

    if (uMsg == WM_INITDIALOG)
    {
        Data = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Data));
        if (!Data)
            return FALSE;
        SetWindowLongPtrW(hwndDlg, GWLP_USERDATA, (LONG_PTR)Data);

        Data->DevInstData = (PDEVINSTDATA)((LPPROPSHEETPAGEW)lParam)->lParam;
        Data->hClassInfo = INVALID_HANDLE_VALUE;
        Data->ClassGuid = Data->DevInstData->devInfoData.ClassGuid;

        InitDriverListColumn(GetDlgItem(hwndDlg, IDC_MFGLIST), IDS_MANUFACTURER);
        InitDriverListColumn(GetDlgItem(hwndDlg, IDC_MODELLIST), IDS_MODEL);
        GetWindowRect(GetDlgItem(hwndDlg, IDC_MODELLIST), &Data->ModelRect);
        MapWindowPoints(NULL, hwndDlg, (LPPOINT)&Data->ModelRect, 2);

        Data->ImageListData.cbSize = sizeof(Data->ImageListData);
        if (SetupDiGetClassImageList(&Data->ImageListData))
            ListView_SetImageList(GetDlgItem(hwndDlg, IDC_MODELLIST), Data->ImageListData.ImageList, LVSIL_SMALL);
        if (SetupDiLoadClassIcon(&Data->ClassGuid, &Data->hIcon, NULL))
            SendDlgItemMessageW(hwndDlg, IDC_SELDRVICON, STM_SETICON, (WPARAM)Data->hIcon, 0);
        return TRUE;
    }

    if (!Data)
        return FALSE;

    switch (uMsg)
    {
        case WM_COMMAND:
            if (HIWORD(wParam) != BN_CLICKED)
                break;
            if (LOWORD(wParam) == IDC_HAVEDISK)
                HaveDisk(hwndDlg, Data);
            else if (LOWORD(wParam) == IDC_SHOWCOMPAT)
                UpdateDriverLists(hwndDlg, Data, FALSE);
            else
                break;
            UpdateSelectButtons(hwndDlg);
            return TRUE;

        case WM_NOTIFY:
        {
            LPNMHDR lpnm = (LPNMHDR)lParam;

            switch (lpnm->code)
            {
                case LVN_ITEMCHANGED:
                {
                    LPNMLISTVIEW pnmlv = (LPNMLISTVIEW)lParam;

                    if (!((pnmlv->uNewState ^ pnmlv->uOldState) & LVIS_SELECTED))
                        break;
                    if (lpnm->idFrom == IDC_MFGLIST && (pnmlv->uNewState & LVIS_SELECTED))
                        FillModelList(hwndDlg, Data);
                    UpdateSelectButtons(hwndDlg);
                    break;
                }

                case PSN_SETACTIVE:
                    UpdateDriverLists(hwndDlg, Data, TRUE);
                    UpdateSelectButtons(hwndDlg);
                    break;

                case PSN_WIZBACK:
                    SetWindowLongPtrW(hwndDlg, DWLP_MSGRESULT, IDD_CHSOURCE);
                    return TRUE;

                case PSN_WIZNEXT:
                    SetWindowLongPtrW(hwndDlg, DWLP_MSGRESULT, SelectListedDriver(hwndDlg, Data) ? IDD_INSTALLDRV : -1);
                    return TRUE;
            }
            break;
        }

        case WM_DESTROY:
            SetWindowLongPtrW(hwndDlg, GWLP_USERDATA, 0);
            if (Data->hClassInfo != INVALID_HANDLE_VALUE)
                SetupDiDestroyDeviceInfoList(Data->hClassInfo);
            if (Data->ImageListData.ImageList)
            {
                ListView_SetImageList(GetDlgItem(hwndDlg, IDC_MODELLIST), NULL, LVSIL_SMALL);
                SetupDiDestroyClassImageList(&Data->ImageListData);
            }
            if (Data->hIcon)
                DestroyIcon(Data->hIcon);
            HeapFree(GetProcessHeap(), 0, Data);
            break;
    }

    return FALSE;
}
