/*
 * PROJECT:     LiberNT VideoPort
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Classifies the assigned descriptors VideoPortGetAccessRanges reports
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

typedef enum _VP_DESCRIPTOR_KIND
{
    VpDescriptorAccessRange = 0,
    VpDescriptorInterrupt,
    VpDescriptorIgnored,
    VpDescriptorUnsupported
} VP_DESCRIPTOR_KIND;

static inline
VP_DESCRIPTOR_KIND
VpClassifyAssignedDescriptor(
    _In_ UCHAR Type)
{
    switch (Type)
    {
        case CmResourceTypeMemory:
        case CmResourceTypePort:
            return VpDescriptorAccessRange;

        case CmResourceTypeInterrupt:
            return VpDescriptorInterrupt;

        case CmResourceTypeNull:
        case CmResourceTypeDeviceSpecific:
        case CmResourceTypeDevicePrivate:
            return VpDescriptorIgnored;

        default:
            return VpDescriptorUnsupported;
    }
}
