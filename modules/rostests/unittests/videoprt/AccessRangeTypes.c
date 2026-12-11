/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How VideoPortGetAccessRanges treats each assigned descriptor type
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>

#define CmResourceTypeNull             0
#define CmResourceTypePort             1
#define CmResourceTypeInterrupt        2
#define CmResourceTypeMemory           3
#define CmResourceTypeDma              4
#define CmResourceTypeDeviceSpecific   5
#define CmResourceTypeBusNumber        6
#define CmResourceTypeMemoryLarge      7
#define CmResourceTypeConfigData       128
#define CmResourceTypeDevicePrivate    129

#include <vpdesc.h>

START_TEST(AccessRangeTypes)
{
    /* Hardware ranges become access ranges */
    ok_int(VpClassifyAssignedDescriptor(CmResourceTypeMemory), VpDescriptorAccessRange);
    ok_int(VpClassifyAssignedDescriptor(CmResourceTypePort), VpDescriptorAccessRange);
    ok_int(VpClassifyAssignedDescriptor(CmResourceTypeInterrupt), VpDescriptorInterrupt);

    /* The bus driver's own bookkeeping after each BAR is not a hardware range */
    ok_int(VpClassifyAssignedDescriptor(CmResourceTypeDevicePrivate), VpDescriptorIgnored);
    ok_int(VpClassifyAssignedDescriptor(CmResourceTypeDeviceSpecific), VpDescriptorIgnored);
    ok_int(VpClassifyAssignedDescriptor(CmResourceTypeNull), VpDescriptorIgnored);

    /* Types VideoPort cannot describe to a miniport yet */
    ok_int(VpClassifyAssignedDescriptor(CmResourceTypeDma), VpDescriptorUnsupported);
    ok_int(VpClassifyAssignedDescriptor(CmResourceTypeBusNumber), VpDescriptorUnsupported);
    ok_int(VpClassifyAssignedDescriptor(CmResourceTypeMemoryLarge), VpDescriptorUnsupported);
}
