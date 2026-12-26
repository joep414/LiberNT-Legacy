#pragma once
#include "Node.h"
#include "DeviceNode.h"
#include "restypes.h"

class CResourceNode : public CNode
{
public:

    CResourceNode(
        _In_ CDeviceNode *Node,
        _In_ INTERFACE_TYPE InterfaceType,
        _In_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor,
        _In_ PSP_CLASSIMAGELIST_DATA ImageListData
        );

    ~CResourceNode();

    virtual bool SetupNode();

    ULONGLONG GetSortKey() const { return m_SortKey; }
    ULONGLONG GetLength() const { return m_Length; }
    UCHAR GetResourceType() const { return m_ResourceType; }
    DEVINST GetDeviceInst() const { return m_DevInst; }
    DEVINST GetParentInst() const { return m_ParentInst; }

    bool Contains(_In_ const CResourceNode *Node) const;

private:
    ULONGLONG m_SortKey;
    ULONGLONG m_Length;
    UCHAR m_ResourceType;
    DEVINST m_DevInst;
    DEVINST m_ParentInst;
};
