#pragma once
#include "DeviceNode.h"
#include "ClassNode.h"
#include "RootNode.h"
#include "ResourceNode.h"
#include "ResourceTypeNode.h"

enum ViewType
{
    DevicesByType,
    DevicesByConnection,
    ResourcesByType,
    ResourcesByConnection
};


#define WM_DEVICELISTREADY  (WM_APP + 1)

struct DeviceList
{
    CRootNode *Root;
    CAtlList<CClassNode *> Classes;
    CAtlList<CDeviceNode *> Devices;

    DeviceList();
    ~DeviceList();

    CClassNode* FindClass(
        _In_ LPGUID ClassGuid
        );
    bool IsSame(
        _In_ DeviceList *List
        );
};

struct ExpandState
{
    CAtlStringW Key;
    bool Expanded;
};

class CDeviceView
{

    HWND m_hMainWnd;
    HWND m_hTreeView;
    ViewType m_ViewType;
    bool m_ShowHidden;
    bool m_ScanHardware;
    bool m_RefreshAgain;
    bool m_Building;
    int m_ActionDepth;
    HANDLE m_hRefreshThread;
    int m_RootImage;

    DeviceList *m_Devices;
    DeviceList *m_NewDevices;
    CAtlList<CNode *> m_ResourceNodes;

    CAtlArray<ExpandState> m_ExpandStates;
    CAtlStringW m_SelectedKey;
    CAtlStringW m_FirstVisibleKey;
    HTREEITEM m_hSelectItem;
    HTREEITEM m_hFirstVisibleItem;

    SP_CLASSIMAGELIST_DATA m_ImageListData;

public:
    CDeviceView(
        HWND hMainWnd
        );

    ~CDeviceView(void);

    bool Initialize();
    bool Uninitialize();

    LRESULT OnSize(
        _In_ int x,
        _In_ int y,
        _In_ int cx,
        _In_ int cy
        );

    LRESULT OnDoubleClick(
        _In_ LPNMHDR NmHdr
        );

    LRESULT OnRightClick(
        _In_ LPNMHDR NmHdr
        );

    LRESULT OnContextMenu(
        _In_ LPARAM lParam
        );

    LRESULT OnAction(
        UINT Action
        );

    VOID Refresh(
        _In_ ViewType Type,
        _In_ bool ScanForChanges
        );

    bool OnDeviceListReady();
    bool IsBuilding() const { return m_Building; }

    VOID DisplayPropertySheet();
    VOID SetFocus();

    VOID SetHiddenDevices(_In_ bool ShowHidden)
    {
        m_ShowHidden = ShowHidden;
    }

    ViewType GetCurrentView() { return m_ViewType; }

    bool CreateActionMenu(
        _In_ HMENU OwnerMenu,
        _In_ bool MainMenu
        );

    CNode* GetSelectedNode(
        );

private:
    static unsigned int __stdcall RefreshThread(
        void *Param
        );

    void StartRefreshThread(
        );

    void BuildView(
        _In_ bool KeepState
        );

    void SaveTreeState(
        );
    void SaveExpandStates(
        _In_ HTREEITEM hItem
        );
    void ExpandItem(
        _In_ HTREEITEM hItem,
        _In_ CNode *Node,
        _In_ bool Default
        );

    void ListDevicesByType(
        );
    bool ListChildDevices(
        _In_ DEVINST ParentDevice,
        _In_ HTREEITEM hParentItem,
        _In_ CNode *ParentNode
        );

    void ListResources(
        _In_ bool ByConnection
        );
    void AddResourceNodes(
        _In_ CDeviceNode *DeviceNode,
        _Inout_ CAtlArray<CResourceNode *> &Resources
        );
    void InsertResources(
        _In_ HTREEITEM hParentItem,
        _In_ INT Parent,
        _In_ UINT TypeId,
        _In_ CAtlArray<CResourceNode *> &Resources,
        _In_ CAtlArray<INT> &Parents
        );

    bool EnableSelectedDevice(
        _In_ bool Enable,
        _Out_ bool &NeedsReboot
        );

    bool UpdateSelectedDevice(
        _Out_ bool &NeedsReboot
        );

    bool UninstallSelectedDevice(
        );

    bool RunAddHardwareWizard(
        );

    HTREEITEM InsertIntoTreeView(
        _In_opt_ HTREEITEM hParent,
        _In_ CNode *Node
        );

    void BuildActionMenuForNode(
        _In_ HMENU OwnerMenu,
        _In_ CNode *Node,
        _In_ bool MainMenu
        );

    void EmptyDeviceView(
        );

    CNode* GetNode(
        _In_ HTREEITEM hItem
        );
};

