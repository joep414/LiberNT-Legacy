/*
* PROJECT:     ReactOS Device Manager
* LICENSE:     GPL - See COPYING in the top level directory
* FILE:        dll/win32/devmgr/devmgmt/RootNode.cpp
* PURPOSE:     Root object for
* COPYRIGHT:   Copyright 2015 Ged Murphy <gedmurphy@reactos.org>
*
*/

#include "precomp.h"
#include "devmgmt.h"
#include "RootNode.h"


CRootNode::CRootNode(_In_ PSP_CLASSIMAGELIST_DATA ImageListData, _In_ INT RootImage) :
    CNode(RootNode, ImageListData),
    m_DevInst(0)
{
    m_ClassImage = RootImage;
}


CRootNode::~CRootNode()
{
}


bool
CRootNode::SetupNode()
{
    // Get the root instance
    CONFIGRET cr;
    cr = CM_Locate_DevNodeW(&m_DevInst,
                            NULL,
                            CM_LOCATE_DEVNODE_NORMAL);
    if (cr != CR_SUCCESS)
    {
        return false;
    }

    // The root name is the computer name
    DWORD Size = _countof(m_DisplayName);
    GetComputerNameW(m_DisplayName, &Size);

    return true;
}
