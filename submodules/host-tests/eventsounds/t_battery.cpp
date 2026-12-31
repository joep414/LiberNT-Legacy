/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The low and critical battery alarms sound once each time the battery runs down to their levels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include "hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

typedef int BOOL;
typedef uint8_t BYTE;
typedef unsigned int UINT;
typedef uint32_t DWORD;
typedef const wchar_t *PCWSTR;
#define TRUE 1
#define FALSE 0
#define _In_
#define AC_LINE_OFFLINE 0
#define AC_LINE_ONLINE 1
#define AC_LINE_UNKNOWN 255
#define BATTERY_FLAG_NO_BATTERY 128
#define BATTERY_PERCENTAGE_UNKNOWN 255
#define DISCHARGE_POLICY_CRITICAL 0
#define DISCHARGE_POLICY_LOW 1

typedef struct { BYTE ACLineStatus, BatteryFlag, BatteryLifePercent; } SYSTEM_POWER_STATUS;
typedef struct { BYTE Enable; DWORD BatteryLevel; } SYSTEM_POWER_LEVEL;
typedef struct { struct { SYSTEM_POWER_LEVEL DischargePolicy[4]; } user; } GLOBAL_POWER_POLICY;

static GLOBAL_POWER_POLICY Settings;
static int Reads;

static BOOL GetCurrentPowerPolicies(GLOBAL_POWER_POLICY *Policy, void *Scheme)
{
    Reads++;
    *Policy = Settings;
    return TRUE;
}

#include "battery.inc"

static void Expect(const char *What, BYTE Line, BYTE Flag, BYTE Percent, PCWSTR Expected)
{
    SYSTEM_POWER_STATUS Status = { Line, Flag, Percent };
    PCWSTR Sound = Power_GetAlarmSound(&Status);

    HOST_CHECK_MSG(!wcscmp(Sound ? Sound : L"", Expected), "%s: played '%ls'", What, Sound ? Sound : L"");
}

int main()
{
    Settings.user.DischargePolicy[DISCHARGE_POLICY_LOW] = { TRUE, 10 };
    Settings.user.DischargePolicy[DISCHARGE_POLICY_CRITICAL] = { TRUE, 3 };

    Expect("plugged in with an empty battery", AC_LINE_ONLINE, 0, 2, L"");
    Expect("above the levels", AC_LINE_OFFLINE, 0, 11, L"");
    Expect("low level", AC_LINE_OFFLINE, 0, 10, L"LowBatteryAlarm");
    Reads = 0;
    Expect("still at the low level", AC_LINE_OFFLINE, 0, 10, L"");
    HOST_CHECK_MSG(!Reads, "the settings were read although the charge is the same");
    Expect("below the low level", AC_LINE_OFFLINE, 0, 9, L"");
    Expect("the reading wavers", AC_LINE_OFFLINE, 0, 11, L"");
    Expect("the reading wavers back", AC_LINE_OFFLINE, 0, 10, L"");
    Expect("charge not known for a moment", AC_LINE_OFFLINE, 0, BATTERY_PERCENTAGE_UNKNOWN, L"");
    Expect("line not known for a moment", AC_LINE_UNKNOWN, 0, 9, L"");
    Expect("known again", AC_LINE_OFFLINE, 0, 8, L"");
    Expect("critical level", AC_LINE_OFFLINE, 0, 3, L"CriticalBatteryAlarm");
    Expect("below the critical level", AC_LINE_OFFLINE, 0, 1, L"");
    Expect("plugged in", AC_LINE_ONLINE, 0, 1, L"");
    Expect("unplugged while critical", AC_LINE_OFFLINE, 0, 1, L"CriticalBatteryAlarm");
    Expect("battery taken out", AC_LINE_ONLINE, BATTERY_FLAG_NO_BATTERY, BATTERY_PERCENTAGE_UNKNOWN, L"");

    Settings.user.DischargePolicy[DISCHARGE_POLICY_LOW].Enable = FALSE;
    Expect("low alarm off", AC_LINE_OFFLINE, 0, 9, L"");
    Expect("critical alarm with the low one off", AC_LINE_OFFLINE, 0, 2, L"CriticalBatteryAlarm");
    Expect("charging", AC_LINE_ONLINE, 0, 2, L"");
    Settings.user.DischargePolicy[DISCHARGE_POLICY_CRITICAL].Enable = FALSE;
    Expect("both alarms off", AC_LINE_OFFLINE, 0, 1, L"");
    return HOST_CHECK_DONE();
}
