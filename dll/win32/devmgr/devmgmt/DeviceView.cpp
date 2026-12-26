/*
 * PROJECT:     ReactOS Device Manager
 * LICENSE:     GPL - See COPYING in the top level directory
 * FILE:        dll/win32/devmgr/devmgmt/DeviceView.cpp
 * PURPOSE:     Implements the tree view which contains the devices
 * COPYRIGHT:   Copyright 2015 Ged Murphy <gedmurphy@reactos.org>
 */



#include "precomp.h"
#include "restypes.h"
#include "devmgmt.h"
#include "DeviceView.h"

// DATA ********************************************/

typedef VOID(WINAPI *PADDHARDWAREWIZARD)(HWND hwnd, LPWSTR lpName);

DeviceList::DeviceList() :
    Root(NULL)
{
}

DeviceList::~DeviceList()
{
    while (!Classes.IsEmpty())
        delete Classes.RemoveTail();
    while (!Devices.IsEmpty())
        delete Devices.RemoveTail();
    delete Root;
}

CClassNode*
DeviceList::FindClass(
    _In_ LPGUID ClassGuid
    )
{
    POSITION Pos = Classes.GetHeadPosition();

    while (Pos != NULL)
    {
        CClassNode *Node = Classes.GetNext(Pos);
        if (IsEqualGUID(*Node->GetClassGuid(), *ClassGuid))
            return Node;
    }
    return nullptr;
}

bool
DeviceList::IsSame(
    _In_ DeviceList *List
    )
{
    if (Devices.GetCount() != List->Devices.GetCount() ||
        Classes.GetCount() != List->Classes.GetCount() ||
        wcscmp(Root->GetDisplayName(), List->Root->GetDisplayName()) != 0)
    {
        return false;
    }

    POSITION Pos = Classes.GetHeadPosition(), OtherPos = List->Classes.GetHeadPosition();
    while (Pos != NULL)
    {
        CClassNode *Node = Classes.GetNext(Pos), *Other = List->Classes.GetNext(OtherPos);
        if (!IsEqualGUID(*Node->GetClassGuid(), *Other->GetClassGuid()) ||
            wcscmp(Node->GetDisplayName(), Other->GetDisplayName()) != 0)
        {
            return false;
        }
    }

    Pos = Devices.GetHeadPosition();
    OtherPos = List->Devices.GetHeadPosition();
    while (Pos != NULL)
    {
        if (!Devices.GetNext(Pos)->IsSame(List->Devices.GetNext(OtherPos)))
            return false;
    }
    return true;
}


// PUBLIC METHODS ************************************/

CDeviceView::CDeviceView(
    HWND hMainWnd
    ) :
    m_hMainWnd(hMainWnd),
    m_hTreeView(NULL),
    m_ViewType(DevicesByType),
    m_ShowHidden(false),
    m_ScanHardware(false),
    m_RefreshAgain(false),
    m_Building(false),
    m_ActionDepth(0),
    m_hRefreshThread(NULL),
    m_RootImage(0),
    m_Devices(NULL),
    m_NewDevices(NULL),
    m_hSelectItem(NULL),
    m_hFirstVisibleItem(NULL)
{
    ZeroMemory(&m_ImageListData, sizeof(SP_CLASSIMAGELIST_DATA));
}

CDeviceView::~CDeviceView(void)
{
}

bool
CDeviceView::Initialize()
{
    // Get the device image list
    m_ImageListData.cbSize = sizeof(SP_CLASSIMAGELIST_DATA);
    BOOL bSuccess = SetupDiGetClassImageList(&m_ImageListData);
    if (bSuccess == FALSE)
        return false;

    // The management console frames the whole view
    BOOL bFramed = (GetWindowLongPtrW(m_hMainWnd, GWL_STYLE) & WS_CHILD) != 0;

    // Create the main treeview
    m_hTreeView = CreateWindowExW(bFramed ? 0 : WS_EX_CLIENTEDGE,
                                  WC_TREEVIEW,
                                  NULL,
                                  WS_CHILD | WS_VISIBLE | (bFramed ? 0 : WS_BORDER) | TVS_HASLINES |
                                  TVS_HASBUTTONS | TVS_SHOWSELALWAYS | TVS_LINESATROOT,
                                  0, 0, 0, 0,
                                  m_hMainWnd,
                                  (HMENU)IDC_TREEVIEW,
                                  g_hThisInstance,
                                  NULL);
    if (m_hTreeView)
    {
        // Set the image list against the treeview
        (void)TreeView_SetImageList(m_hTreeView,
                                    m_ImageListData.ImageList,
                                    TVSIL_NORMAL);

        // Give the treeview arrows instead of +/- boxes (on Win7)
        SetWindowTheme(m_hTreeView, L"explorer", NULL);

        TreeView_SetExtendedStyle(m_hTreeView, TVS_EX_DOUBLEBUFFER, TVS_EX_DOUBLEBUFFER);
    }

    // Add the image of the root node to the device image list
    HBITMAP hRootImage = LoadBitmapW(g_hThisInstance, MAKEINTRESOURCEW(IDB_ROOT_IMAGE));
    if (hRootImage != NULL)
    {
        m_RootImage = ImageList_Add(m_ImageListData.ImageList, hRootImage, NULL);
        DeleteObject(hRootImage);
    }

    return !!(m_hTreeView);
}

bool
CDeviceView::Uninitialize()
{
    if (m_hRefreshThread != NULL)
    {
        WaitForSingleObject(m_hRefreshThread, INFINITE);
        CloseHandle(m_hRefreshThread);
        m_hRefreshThread = NULL;
    }

    m_Building = true;
    EmptyDeviceView();
    delete m_NewDevices;
    m_NewDevices = NULL;
    delete m_Devices;
    m_Devices = NULL;

    if (m_ImageListData.ImageList != NULL)
    {
        SetupDiDestroyClassImageList(&m_ImageListData);
        ZeroMemory(&m_ImageListData, sizeof(SP_CLASSIMAGELIST_DATA));
    }

    return true;
}

LRESULT
CDeviceView::OnSize(
    _In_ int x,
    _In_ int y,
    _In_ int cx,
    _In_ int cy
    )
{
    // Resize the treeview
    SetWindowPos(m_hTreeView,
                 NULL,
                 x,
                 y,
                 cx,
                 cy,
                 SWP_NOZORDER);

    return 0;
}

LRESULT
CDeviceView::OnDoubleClick(
    _In_ LPNMHDR NmHdr
    )
{
    TVHITTESTINFO hitInfo;
    HTREEITEM hItem;

    GetCursorPos(&hitInfo.pt);
    ScreenToClient(m_hTreeView, &hitInfo.pt);

    // Check if we are trying to double-click an item
    hItem = TreeView_HitTest(m_hTreeView, &hitInfo);
    if (hItem != NULL && (hitInfo.flags & (TVHT_ONITEM | TVHT_ONITEMICON)))
    {
        OnAction(IDM_PROPERTIES);
    }

    return 0;
}

LRESULT
CDeviceView::OnRightClick(
    _In_ LPNMHDR NmHdr
    )
{
    TVHITTESTINFO hitInfo;
    HTREEITEM hItem;

    GetCursorPos(&hitInfo.pt);
    ScreenToClient(m_hTreeView, &hitInfo.pt);

    hItem = TreeView_HitTest(m_hTreeView, &hitInfo);
    if (hItem != NULL && (hitInfo.flags & (TVHT_ONITEM | TVHT_ONITEMICON)))
    {
        TreeView_SelectItem(m_hTreeView, hItem);
    }

    return 0;
}

LRESULT
CDeviceView::OnContextMenu(
    _In_ LPARAM lParam
    )
{
    HTREEITEM hSelected = TreeView_GetSelection(m_hTreeView);

    RECT rc;
    if (TreeView_GetItemRect(m_hTreeView,
                             hSelected,
                             &rc,
                             TRUE))
    {
        POINT pt;
        if (GetCursorPos(&pt) &&
            ScreenToClient(m_hTreeView, &pt) &&
            PtInRect(&rc, pt))
        {
            CNode *Node = GetSelectedNode();
            if (Node)
            {
                // Create the context menu
                HMENU hContextMenu = CreatePopupMenu();

                // Add the actions for this node
                BuildActionMenuForNode(hContextMenu, Node, false);

                INT xPos = GET_X_LPARAM(lParam);
                INT yPos = GET_Y_LPARAM(lParam);

                // Display the menu
                TrackPopupMenuEx(hContextMenu,
                                 TPM_RIGHTBUTTON,
                                 xPos,
                                 yPos,
                                 m_hMainWnd,
                                 NULL);

                DestroyMenu(hContextMenu);
            }
        }
    }

    return 0;
}


void
CDeviceView::Refresh(
    _In_ ViewType Type,
    _In_ bool ScanForChanges
    )
{
    bool SameView = (Type == m_ViewType);

    m_ViewType = Type;

    if (!ScanForChanges)
    {
        if (m_Devices != NULL)
            BuildView(SameView);
        return;
    }

    if (m_hRefreshThread != NULL)
        m_RefreshAgain = true;
    else
        StartRefreshThread();
}

// Shows the devices the refresh thread has found; returns true if the tree has changed
bool
CDeviceView::OnDeviceListReady()
{
    // The running action uses the current nodes
    if (m_NewDevices == NULL || m_ActionDepth != 0)
        return false;

    WaitForSingleObject(m_hRefreshThread, INFINITE);
    CloseHandle(m_hRefreshThread);
    m_hRefreshThread = NULL;

    DeviceList *NewDevices = m_NewDevices;
    m_NewDevices = NULL;

    if (m_RefreshAgain)
    {
        m_RefreshAgain = false;
        StartRefreshThread();
    }

    bool DeviceView = (m_ViewType == DevicesByType || m_ViewType == DevicesByConnection);
    if (m_Devices != NULL && DeviceView && NewDevices->IsSame(m_Devices))
    {
        delete NewDevices;
        return false;
    }

    DeviceList *OldDevices = m_Devices;

    SaveTreeState();
    m_Building = true;
    SendMessageW(m_hTreeView, WM_SETREDRAW, FALSE, 0);
    EmptyDeviceView();
    m_Devices = NewDevices;
    delete OldDevices;
    BuildView(true);
    return true;
}

LRESULT
CDeviceView::OnAction(
    _In_ UINT Action
)
{
    bool NeedsReboot = false;
    bool Changed = false;

    m_ActionDepth++;

    switch (Action)
    {
        case IDM_PROPERTIES:
        {
            DisplayPropertySheet();
            break;
        }

        case IDM_SCAN_HARDWARE:
        {
            m_ScanHardware = true;
            Changed = true;
            break;
        }

        case IDM_ENABLE_DRV:
        case IDM_DISABLE_DRV:
        {
            Changed = EnableSelectedDevice(Action == IDM_ENABLE_DRV, NeedsReboot);
            break;
        }

        case IDM_UPDATE_DRV:
        {
            Changed = UpdateSelectedDevice(NeedsReboot);
            break;
        }

        case IDM_UNINSTALL_DRV:
        {
            Changed = UninstallSelectedDevice();
            break;
        }

        case IDM_ADD_HARDWARE:
        {
            Changed = RunAddHardwareWizard();
            break;
        }
    }

    m_ActionDepth--;

    if (Changed)
        Refresh(GetCurrentView(), true);
    PostMessageW(m_hMainWnd, WM_DEVICELISTREADY, 0, 0);

    if (NeedsReboot)
        RestartDialog(GetAncestor(m_hMainWnd, GA_ROOT), NULL, EWX_REBOOT);

    return 0;
}

void
CDeviceView::DisplayPropertySheet()
{
    CNode *Node = GetSelectedNode();
    if (Node && Node->HasProperties())
    {
        CAtlStringW DeviceId(Node->GetDeviceId());

        DevicePropertiesExW(GetAncestor(m_hTreeView, GA_ROOT),
                            NULL,
                            DeviceId,
                            1,//DPF_EXTENDED,
                            FALSE);
    }
}

void
CDeviceView::SetFocus()
{
    ::SetFocus(m_hTreeView);
}

bool
CDeviceView::CreateActionMenu(
    _In_ HMENU OwnerMenu,
    _In_ bool MainMenu
    )
{
    CNode *Node = GetSelectedNode();
    if (Node)
    {
        BuildActionMenuForNode(OwnerMenu, Node, MainMenu);
        return true;
    }

    return false;
}

CNode*
CDeviceView::GetSelectedNode()
{
    return GetNode(TreeView_GetSelection(m_hTreeView));
}



// PRIVATE METHODS *******************************************/

void
CDeviceView::StartRefreshThread()
{
    // Enum devices on a separate thread to keep the gui responsive
    m_hRefreshThread = (HANDLE)_beginthreadex(NULL,
                                              0,
                                              RefreshThread,
                                              this,
                                              CREATE_SUSPENDED,
                                              NULL);
    if (m_hRefreshThread != NULL)
        ResumeThread(m_hRefreshThread);
}

unsigned int __stdcall CDeviceView::RefreshThread(void *Param)
{
    CDeviceView *This = (CDeviceView *)Param;
    SP_DEVINFO_DATA DeviceInfoData;
    HDEVINFO hDevInfo;
    DEVINST Root;
    GUID ClassGuid;
    ULONG i;

    if (This->m_ScanHardware)
    {
        This->m_ScanHardware = false;
        if (CM_Locate_DevNodeW(&Root, NULL, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS)
            CM_Reenumerate_DevNode(Root, CM_REENUMERATE_SYNCHRONOUS);
    }

    DeviceList *List = new DeviceList;
    List->Root = new CRootNode(&This->m_ImageListData, This->m_RootImage);
    List->Root->SetupNode();

    // Loop through all the classes
    for (i = 0; CM_Enumerate_Classes(i, &ClassGuid, 0) == CR_SUCCESS; i++)
    {
        CClassNode *ClassNode = new CClassNode(&ClassGuid, &This->m_ImageListData);
        if (ClassNode->SetupNode())
            List->Classes.AddTail(ClassNode);
        else
            delete ClassNode;
    }

    // Get all the devices on the local machine
    hDevInfo = SetupDiGetClassDevsW(NULL,
                                    0,
                                    0,
                                    DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (hDevInfo != INVALID_HANDLE_VALUE)
    {
        DeviceInfoData.cbSize = sizeof(SP_DEVINFO_DATA);
        for (i = 0; SetupDiEnumDeviceInfo(hDevInfo, i, &DeviceInfoData); i++)
        {
            CDeviceNode *DeviceNode = new CDeviceNode(DeviceInfoData.DevInst, &This->m_ImageListData);
            if (DeviceNode->SetupNode())
                List->Devices.AddTail(DeviceNode);
            else
                delete DeviceNode;
        }
        SetupDiDestroyDeviceInfoList(hDevInfo);
    }

    This->m_NewDevices = List;
    PostMessageW(This->m_hMainWnd, WM_DEVICELISTREADY, 0, 0);

    return 0;
}

void
CDeviceView::SaveExpandStates(
    _In_ HTREEITEM hItem
    )
{
    for (; hItem != NULL; hItem = TreeView_GetNextSibling(m_hTreeView, hItem))
    {
        HTREEITEM hChild = TreeView_GetChild(m_hTreeView, hItem);
        CNode *Node = GetNode(hItem);

        if (hChild == NULL || Node == nullptr)
            continue;

        ExpandState State;
        State.Key = Node->GetKey();
        State.Expanded = (TreeView_GetItemState(m_hTreeView, hItem, TVIS_EXPANDED) & TVIS_EXPANDED) != 0;
        m_ExpandStates.Add(State);
        SaveExpandStates(hChild);
    }
}

void
CDeviceView::SaveTreeState()
{
    CNode *Node;

    m_ExpandStates.SetCount(0);
    SaveExpandStates(TreeView_GetRoot(m_hTreeView));

    Node = GetSelectedNode();
    m_SelectedKey = Node ? Node->GetKey() : CAtlStringW();
    Node = GetNode(TreeView_GetFirstVisible(m_hTreeView));
    m_FirstVisibleKey = Node ? Node->GetKey() : CAtlStringW();
}

void
CDeviceView::ExpandItem(
    _In_ HTREEITEM hItem,
    _In_ CNode *Node,
    _In_ bool Default
    )
{
    if (m_ExpandStates.GetCount() != 0 && TreeView_GetChild(m_hTreeView, hItem) != NULL)
    {
        CAtlStringW Key = Node->GetKey();

        for (size_t i = 0; i < m_ExpandStates.GetCount(); i++)
        {
            if (m_ExpandStates[i].Key == Key)
            {
                Default = m_ExpandStates[i].Expanded;
                break;
            }
        }
    }

    if (Default)
        (void)TreeView_Expand(m_hTreeView, hItem, TVE_EXPAND);
}

void
CDeviceView::BuildView(
    _In_ bool KeepState
    )
{
    // The old nodes may be gone already, along with their items
    if (TreeView_GetRoot(m_hTreeView) != NULL)
        SaveTreeState();
    if (!KeepState)
    {
        m_ExpandStates.SetCount(0);
        m_FirstVisibleKey.Empty();
    }

    m_Building = true;
    m_hSelectItem = NULL;
    m_hFirstVisibleItem = NULL;
    SendMessageW(m_hTreeView, WM_SETREDRAW, FALSE, 0);
    EmptyDeviceView();

    HTREEITEM hRoot = InsertIntoTreeView(NULL, m_Devices->Root);
    if (hRoot != NULL)
    {
        switch (m_ViewType)
        {
            case DevicesByType:
                ListDevicesByType();
                break;

            case DevicesByConnection:
                (void)ListChildDevices(m_Devices->Root->GetDeviceInst(), hRoot, m_Devices->Root);
                break;

            case ResourcesByType:
                ListResources(false);
                break;

            case ResourcesByConnection:
                ListResources(true);
                break;
        }

        ExpandItem(hRoot, m_Devices->Root, true);
        (void)TreeView_SelectItem(m_hTreeView, m_hSelectItem ? m_hSelectItem : hRoot);
        if (m_hFirstVisibleItem != NULL)
            (void)TreeView_Select(m_hTreeView, m_hFirstVisibleItem, TVGN_FIRSTVISIBLE);
    }

    SendMessageW(m_hTreeView, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(m_hTreeView, NULL, TRUE);
    m_Building = false;
}

void
CDeviceView::ListDevicesByType()
{
    HTREEITEM hRoot = TreeView_GetRoot(m_hTreeView);
    POSITION ClassPos = m_Devices->Classes.GetHeadPosition();

    while (ClassPos != NULL)
    {
        CClassNode *ClassNode = m_Devices->Classes.GetNext(ClassPos);
        bool OtherDevices = !!IsEqualGUID(*ClassNode->GetClassGuid(), GUID_DEVCLASS_UNKNOWN);
        POSITION Pos = m_Devices->Devices.GetHeadPosition();
        HTREEITEM hClassItem = NULL;
        bool HasProblem = false;

        while (Pos != NULL)
        {
            CDeviceNode *DeviceNode = m_Devices->Devices.GetNext(Pos);

            if (!IsEqualGUID(*DeviceNode->GetClassGuid(), *ClassNode->GetClassGuid()) &&
                !(OtherDevices && m_Devices->FindClass(DeviceNode->GetClassGuid()) == nullptr))
            {
                continue;
            }
            if (DeviceNode->IsHidden() && !m_ShowHidden)
                continue;

            if (hClassItem == NULL)
                hClassItem = InsertIntoTreeView(hRoot, ClassNode);
            (void)InsertIntoTreeView(hClassItem, DeviceNode);
            HasProblem |= DeviceNode->HasProblem();
        }

        if (hClassItem != NULL)
        {
            (void)TreeView_SortChildren(m_hTreeView, hClassItem, 0);

            // Expand the class if it has a problem device
            ExpandItem(hClassItem, ClassNode, HasProblem);
        }
    }

    (void)TreeView_SortChildren(m_hTreeView, hRoot, 0);
}

// Returns true if one of the descendants has a problem
bool
CDeviceView::ListChildDevices(
    _In_ DEVINST ParentDevice,
    _In_ HTREEITEM hParentItem,
    _In_ CNode *ParentNode
    )
{
    POSITION Pos = m_Devices->Devices.GetHeadPosition();
    bool HasProblem = false;

    while (Pos != NULL)
    {
        CDeviceNode *DeviceNode = m_Devices->Devices.GetNext(Pos);

        if (DeviceNode->GetParentInst() != ParentDevice || (DeviceNode->IsHidden() && !m_ShowHidden))
            continue;

        HTREEITEM hItem = InsertIntoTreeView(hParentItem, DeviceNode);
        if (hItem != NULL && ListChildDevices(DeviceNode->GetDeviceInst(), hItem, DeviceNode))
            HasProblem = true;
        HasProblem |= DeviceNode->HasProblem();
    }

    (void)TreeView_SortChildren(m_hTreeView, hParentItem, 0);
    ExpandItem(hParentItem, ParentNode, HasProblem);
    return HasProblem;
}

static int CALLBACK
ResourceNodeCompare(
    _In_ LPARAM lParam1,
    _In_ LPARAM lParam2,
    _In_ LPARAM lParamSort
    )
{
    CResourceNode *Node1 = dynamic_cast<CResourceNode *>((CNode *)lParam1);
    CResourceNode *Node2 = dynamic_cast<CResourceNode *>((CNode *)lParam2);

    if (Node1 == nullptr || Node2 == nullptr)
        return 0;
    if (Node1->GetSortKey() < Node2->GetSortKey())
        return -1;
    if (Node1->GetSortKey() > Node2->GetSortKey())
        return 1;
    return wcscmp(Node1->GetDisplayName(), Node2->GetDisplayName());
}

static UINT
GetResourceTypeId(
    _In_ CResourceNode *Node
    )
{
    switch (Node->GetResourceType())
    {
        case CmResourceTypeInterrupt:
            return IDS_TYPE_IRQ;
        case CmResourceTypePort:
            return IDS_TYPE_PORT;
        case CmResourceTypeDma:
            return IDS_TYPE_DMA;
        default:
            return Node->GetSortKey() >= 0x100000000ULL ? IDS_TYPE_LARGEMEMORY : IDS_TYPE_MEMORY;
    }
}

void
CDeviceView::InsertResources(
    _In_ HTREEITEM hParentItem,
    _In_ INT Parent,
    _In_ UINT TypeId,
    _In_ CAtlArray<CResourceNode *> &Resources,
    _In_ CAtlArray<INT> &Parents
    )
{
    for (size_t i = 0; i < Resources.GetCount(); i++)
    {
        if (Parents[i] != Parent || GetResourceTypeId(Resources[i]) != TypeId)
            continue;

        HTREEITEM hItem = InsertIntoTreeView(hParentItem, Resources[i]);
        if (hItem != NULL)
        {
            InsertResources(hItem, (INT)i, TypeId, Resources, Parents);
            ExpandItem(hItem, Resources[i], false);
        }
    }

    TVSORTCB SortCb;
    SortCb.hParent = hParentItem;
    SortCb.lpfnCompare = ResourceNodeCompare;
    SortCb.lParam = 0;
    (void)TreeView_SortChildrenCB(m_hTreeView, &SortCb, 0);
}

void
CDeviceView::ListResources(
    _In_ bool ByConnection
    )
{
    static const UINT TypeIds[] =
    {
        IDS_TYPE_MEMORY,
        IDS_TYPE_LARGEMEMORY,
        IDS_TYPE_PORT,
        IDS_TYPE_IRQ,
        IDS_TYPE_DMA
    };
    CAtlArray<CResourceNode *> Resources;
    CAtlArray<INT> Parents;
    HTREEITEM hRoot = TreeView_GetRoot(m_hTreeView);
    POSITION Pos = m_Devices->Devices.GetHeadPosition();
    size_t i, j;

    while (Pos != NULL)
        AddResourceNodes(m_Devices->Devices.GetNext(Pos), Resources);

    // A resource belongs to the range of the nearest parent device it was taken from
    for (i = 0; i < Resources.GetCount(); i++)
    {
        DEVINST Device = ByConnection ? Resources[i]->GetParentInst() : 0;
        INT Parent = -1;

        while (Device != 0 && Parent == -1)
        {
            DEVINST NextDevice = 0;

            for (j = 0; j < Resources.GetCount(); j++)
            {
                if (Resources[j]->GetDeviceInst() == Device &&
                    GetResourceTypeId(Resources[j]) == GetResourceTypeId(Resources[i]) &&
                    Resources[j]->Contains(Resources[i]) &&
                    (Parent == -1 || Resources[j]->GetLength() < Resources[Parent]->GetLength()))
                {
                    Parent = (INT)j;
                }
            }

            Pos = m_Devices->Devices.GetHeadPosition();
            while (Pos != NULL)
            {
                CDeviceNode *DeviceNode = m_Devices->Devices.GetNext(Pos);
                if (DeviceNode->GetDeviceInst() == Device)
                {
                    NextDevice = DeviceNode->GetParentInst();
                    break;
                }
            }
            Device = NextDevice;
        }
        Parents.Add(Parent);
    }

    for (i = 0; i < _countof(TypeIds); i++)
    {
        bool Found = (TypeIds[i] != IDS_TYPE_DMA);

        for (j = 0; j < Resources.GetCount() && !Found; j++)
            Found = (GetResourceTypeId(Resources[j]) == TypeIds[i]);
        if (!Found)
            continue;

        CResourceTypeNode *TypeNode = new CResourceTypeNode(TypeIds[i], &m_ImageListData);
        m_ResourceNodes.AddTail(TypeNode);

        HTREEITEM hTypeItem = InsertIntoTreeView(hRoot, TypeNode);
        if (hTypeItem != NULL)
        {
            InsertResources(hTypeItem, -1, TypeIds[i], Resources, Parents);
            ExpandItem(hTypeItem, TypeNode, false);
        }
    }

    // Sort the resource types alphabetically
    (void)TreeView_SortChildren(m_hTreeView, hRoot, 0);
}

void
CDeviceView::AddResourceNodes(
    _In_ CDeviceNode *DeviceNode,
    _Inout_ CAtlArray<CResourceNode *> &Resources
    )
{
    ULONG Index;

    PCM_RESOURCE_LIST pResourceList = (PCM_RESOURCE_LIST)GetResourceList(DeviceNode->GetDeviceId());
    if (pResourceList == NULL)
        return;

    INTERFACE_TYPE InterfaceType = pResourceList->List[0].InterfaceType;

    for (Index = 0; Index < pResourceList->List[0].PartialResourceList.Count; Index++)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor = &pResourceList->List[0].PartialResourceList.PartialDescriptors[Index];

        if (Descriptor->Type == CmResourceTypeInterrupt ||
            Descriptor->Type == CmResourceTypePort ||
            Descriptor->Type == CmResourceTypeMemory ||
            Descriptor->Type == CmResourceTypeDma)
        {
            CResourceNode *Node = new CResourceNode(DeviceNode, InterfaceType, Descriptor, &m_ImageListData);
            m_ResourceNodes.AddTail(Node);
            Resources.Add(Node);
        }
        else if (Descriptor->Type == CmResourceTypeDeviceSpecific)
        {
            Index += (Descriptor->u.DeviceSpecificData.DataSize + sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR) - 1) / sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR);
        }
    }

    HeapFree(GetProcessHeap(), 0, pResourceList);
}

bool
CDeviceView::EnableSelectedDevice(
    _In_ bool Enable,
    _Out_ bool &NeedsReboot
    )
{
    CDeviceNode *Node = dynamic_cast<CDeviceNode *>(GetSelectedNode());
    if (Node == nullptr)
        return false;

    if (Enable == false)
    {
        CAtlStringW str;
        if (str.LoadStringW(g_hThisInstance, IDS_CONFIRM_DISABLE))
        {
            if (MessageBoxW(m_hMainWnd,
                            str,
                            Node->GetDisplayName(),
                            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
            {
                return false;
            }
        }
    }

    return Node->EnableDevice(Enable, NeedsReboot);
}

bool
CDeviceView::UpdateSelectedDevice(
    _Out_ bool &NeedsReboot
    )
{
    CDeviceNode *Node = dynamic_cast<CDeviceNode *>(GetSelectedNode());
    if (Node == nullptr)
        return false;

    DWORD dwReboot = 0;
    NeedsReboot = false;
    if (InstallDevInst(GetAncestor(m_hMainWnd, GA_ROOT), Node->GetDeviceId(), TRUE, &dwReboot))
    {
        NeedsReboot = (dwReboot & (DI_NEEDRESTART | DI_NEEDREBOOT)) != 0;
        return true;
    }

    return false;
}

bool
CDeviceView::UninstallSelectedDevice(
    )
{
    CDeviceNode *Node = dynamic_cast<CDeviceNode *>(GetSelectedNode());
    if (Node == nullptr)
        return false;

    CAtlStringW str;
    if (str.LoadStringW(g_hThisInstance, IDS_CONFIRM_UNINSTALL))
    {
        if (MessageBoxW(m_hMainWnd,
                        str,
                        Node->GetDisplayName(),
                        MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        {
            return false;
        }
    }

    return Node->UninstallDevice();
}

bool
CDeviceView::RunAddHardwareWizard()
{
    PADDHARDWAREWIZARD pAddHardwareWizard;
    HMODULE hModule;

    hModule = LoadLibraryW(L"hdwwiz.cpl");
    if (hModule == NULL)
        return false;

    pAddHardwareWizard = (PADDHARDWAREWIZARD)GetProcAddress(hModule,
                                                            "AddHardwareWizard");
    if (pAddHardwareWizard == NULL)
    {
        FreeLibrary(hModule);
        return false;
    }

    pAddHardwareWizard(GetAncestor(m_hMainWnd, GA_ROOT), NULL);

    FreeLibrary(hModule);
    return true;
}

HTREEITEM
CDeviceView::InsertIntoTreeView(
    _In_opt_ HTREEITEM hParent,
    _In_ CNode *Node
    )
{
    LPWSTR lpLabel;
    lpLabel = Node->GetDisplayName();

    TV_ITEMW tvi;
    TV_INSERTSTRUCT tvins;
    ZeroMemory(&tvi, sizeof(tvi));
    ZeroMemory(&tvins, sizeof(tvins));

    tvi.mask = TVIF_TEXT | TVIF_PARAM | TVIF_IMAGE | TVIF_SELECTEDIMAGE;
    tvi.pszText = lpLabel;
    tvi.cchTextMax = wcslen(lpLabel);
    tvi.lParam = (LPARAM)Node;
    tvi.iImage = Node->GetClassImage();
    tvi.iSelectedImage = Node->GetClassImage();

    // try to cast it to a device node. This will only succeed if it's the correct type
    CDeviceNode *DeviceNode = dynamic_cast<CDeviceNode *>(Node);
    if (DeviceNode && DeviceNode->GetOverlayImage())
    {
        tvi.mask |= TVIF_STATE;
        tvi.stateMask = TVIS_OVERLAYMASK;
        tvi.state = INDEXTOOVERLAYMASK(DeviceNode->GetOverlayImage());
    }

    tvins.item = tvi;
    tvins.hParent = hParent;

    HTREEITEM hItem = TreeView_InsertItem(m_hTreeView, &tvins);
    if (m_hSelectItem == NULL || m_hFirstVisibleItem == NULL)
    {
        CAtlStringW Key = Node->GetKey();
        if (m_hSelectItem == NULL && Key == m_SelectedKey)
            m_hSelectItem = hItem;
        if (m_hFirstVisibleItem == NULL && Key == m_FirstVisibleKey)
            m_hFirstVisibleItem = hItem;
    }

    return hItem;
}

void
CDeviceView::BuildActionMenuForNode(
    _In_ HMENU OwnerMenu,
    _In_ CNode *Node,
    _In_ bool MainMenu
    )
{
    // Create a separator structure
    MENUITEMINFOW MenuSeparator = { 0 };
    MenuSeparator.cbSize = sizeof(MENUITEMINFOW);
    MenuSeparator.fType = MFT_SEPARATOR;

    // Setup the
    MENUITEMINFOW MenuItemInfo = { 0 };
    MenuItemInfo.cbSize = sizeof(MENUITEMINFOW);
    MenuItemInfo.fMask = MIIM_ID | MIIM_STRING | MIIM_DATA | MIIM_SUBMENU;
    MenuItemInfo.fType = MFT_STRING;

    CAtlStringW String;
    int i = 0;

    // Device nodes have extra data
    if (Node->GetNodeType() == DeviceNode)
    {
        CDeviceNode *DeviceNode = dynamic_cast<CDeviceNode *>(Node);

        if (DeviceNode->CanUpdate())
        {
            String.LoadStringW(g_hThisInstance, IDS_MENU_UPDATE);
            MenuItemInfo.wID = IDM_UPDATE_DRV;
            MenuItemInfo.dwTypeData = String.GetBuffer();
            InsertMenuItemW(OwnerMenu, i, TRUE, &MenuItemInfo);
            i++;
        }

        if (DeviceNode->IsDisabled())
        {
            String.LoadStringW(g_hThisInstance, IDS_MENU_ENABLE);
            MenuItemInfo.wID = IDM_ENABLE_DRV;
            MenuItemInfo.dwTypeData = String.GetBuffer();
            InsertMenuItemW(OwnerMenu, i, TRUE, &MenuItemInfo);
            i++;
        }

        if (DeviceNode->CanDisable() && !DeviceNode->IsDisabled())
        {
            String.LoadStringW(g_hThisInstance, IDS_MENU_DISABLE);
            MenuItemInfo.wID = IDM_DISABLE_DRV;
            MenuItemInfo.dwTypeData = String.GetBuffer();
            InsertMenuItemW(OwnerMenu, i, TRUE, &MenuItemInfo);
            i++;
        }

        if (DeviceNode->CanUninstall())
        {
            String.LoadStringW(g_hThisInstance, IDS_MENU_UNINSTALL);
            MenuItemInfo.wID = IDM_UNINSTALL_DRV;
            MenuItemInfo.dwTypeData = String.GetBuffer();
            InsertMenuItemW(OwnerMenu, i, TRUE, &MenuItemInfo);
            i++;
        }

        InsertMenuItemW(OwnerMenu, i, TRUE, &MenuSeparator);
        i++;
    }

    // All nodes have the scan option
    String.LoadStringW(g_hThisInstance, IDS_MENU_SCAN);
    MenuItemInfo.wID = IDM_SCAN_HARDWARE;
    MenuItemInfo.dwTypeData = String.GetBuffer();
    InsertMenuItemW(OwnerMenu, i, TRUE, &MenuItemInfo);
    i++;

    if ((Node->GetNodeType() == RootNode) || (MainMenu == true))
    {
        String.LoadStringW(g_hThisInstance, IDS_MENU_ADD);
        MenuItemInfo.wID = IDM_ADD_HARDWARE;
        MenuItemInfo.dwTypeData = String.GetBuffer();
        InsertMenuItemW(OwnerMenu, i, TRUE, &MenuItemInfo);
        i++;
    }

    if (Node->HasProperties())
    {
        InsertMenuItemW(OwnerMenu, i, TRUE, &MenuSeparator);
        i++;

        String.LoadStringW(g_hThisInstance, IDS_MENU_PROPERTIES);
        MenuItemInfo.wID = IDM_PROPERTIES;
        MenuItemInfo.dwTypeData = String.GetBuffer();
        InsertMenuItemW(OwnerMenu, i, TRUE, &MenuItemInfo);
        i++;

        SetMenuDefaultItem(OwnerMenu, IDM_PROPERTIES, FALSE);
    }
}

void
CDeviceView::EmptyDeviceView()
{
    (VOID)TreeView_DeleteAllItems(m_hTreeView);
    while (!m_ResourceNodes.IsEmpty())
        delete m_ResourceNodes.RemoveTail();
}

CNode* CDeviceView::GetNode(
    _In_ HTREEITEM hItem
    )
{
    TV_ITEMW TvItem;

    TvItem.mask = TVIF_PARAM;
    TvItem.hItem = hItem;
    if (hItem != NULL && TreeView_GetItem(m_hTreeView, &TvItem))
        return (CNode *)TvItem.lParam;
    return nullptr;
}
