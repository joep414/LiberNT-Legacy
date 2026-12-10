/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Startup settings chosen from the boot menu
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <bl.h>
#include <gui.h>
#include <blstartup.h>

#if defined(OSL_HAS_LIBERNT_DEBUGGER) || defined(OSL_HAS_WINDBG)
#define BM_HAS_PORT_PROFILES
#define BM_PROFILE_CHOOSE_PORT MAXULONG
#endif

static PCSTR BmStartupNames[] =
{
    "Safe mode",
    "Safe mode with networking",
    "Debugging",
    "Debugging (isolated)",
#ifdef BM_HAS_PORT_PROFILES
    "Debugging on one port",
#endif
#ifdef REMOTE_ASSISTANCE
    "Remote assistance"
#endif
};

static PCSTR BmStartupDescriptions[] =
{
    "Starts LiberNT with only the drivers it needs to reach the desktop. Use it when LiberNT "
    "stops starting after a driver was installed, then remove or disable that driver.",
    "Like Safe mode, with the network drivers and services as well.",
    "Starts LiberNT with the kernel debugger. The log shows on the screen and goes to a log file, "
    "the serial port and the network cable without encryption. A debugger at the other end can "
    "read it and break in. LiberNT maintainers have one.",
    "Like Debugging but LiberNT only opens the disk it starts from. Other disks stay offline and "
    "read-only even if you plug them in later. Nothing on them can be read or changed. When "
    "LiberNT runs from memory it opens no disk at all.",
#ifdef BM_HAS_PORT_PROFILES
    "Starts LiberNT with the kernel debugger on the one port you choose next: the serial port, the "
    "network cable, the screen or a log file, or with WinDbg on the serial port.",
#endif
#ifdef REMOTE_ASSISTANCE
    "Lets a LiberNT maintainer connect to this computer to help you. The debugger joins the "
    "network and opens an encrypted session. The key to join it shows on the screen. Anyone "
    "with the key controls this PC. Give it only to a maintainer."
#endif
};

static const ULONG BmStartupProfiles[] =
{
    BM_PROFILE_SAFE_MODE,
    BM_PROFILE_SAFE_MODE_NETWORK,
    BM_PROFILE_DEBUGGING,
    BM_PROFILE_ISOLATED_DEBUGGING,
#ifdef BM_HAS_PORT_PROFILES
    BM_PROFILE_CHOOSE_PORT,
#endif
#ifdef REMOTE_ASSISTANCE
    BM_PROFILE_REMOTE_DEBUGGING
#endif
};

C_ASSERT(RTL_NUMBER_OF(BmStartupNames) == RTL_NUMBER_OF(BmStartupProfiles));
C_ASSERT(RTL_NUMBER_OF(BmStartupDescriptions) == RTL_NUMBER_OF(BmStartupProfiles));

#ifdef BM_HAS_PORT_PROFILES
static PCSTR BmPortNames[] =
{
#ifdef OSL_HAS_LIBERNT_DEBUGGER
    "Debugging: serial port",
    "Debugging: network cable",
    "Debugging: screen",
    "Debugging: log file",
#endif
#ifdef OSL_HAS_WINDBG
    "Debugging: WinDbg on the serial port",
#endif
};

static PCSTR BmPortDescriptions[] =
{
#ifdef OSL_HAS_LIBERNT_DEBUGGER
    "Starts LiberNT with the kernel debugger on the first serial port only. A terminal at the other "
    "end of the cable shows the log and can break in.",
    "Starts LiberNT with the kernel debugger on the network cable only, without encryption. Anyone on "
    "that cable can read the log and break in. Use a dedicated cable.",
    "Starts LiberNT with the kernel debugger showing its log on the screen only.",
    "Starts LiberNT with the kernel debugger writing its log to a file only.",
#endif
#ifdef OSL_HAS_WINDBG
    "Starts LiberNT for WinDbg on the first serial port. WinDbg at the other end of the cable "
    "connects with -k com.",
#endif
};

static const ULONG BmPortProfiles[] =
{
#ifdef OSL_HAS_LIBERNT_DEBUGGER
    BM_PROFILE_SERIAL_DEBUGGING,
    BM_PROFILE_NETWORK_DEBUGGING,
    BM_PROFILE_SCREEN_DEBUGGING,
    BM_PROFILE_FILE_DEBUGGING,
#endif
#ifdef OSL_HAS_WINDBG
    BM_PROFILE_WINDBG_SERIAL,
#endif
};

C_ASSERT(RTL_NUMBER_OF(BmPortNames) == RTL_NUMBER_OF(BmPortProfiles));
C_ASSERT(RTL_NUMBER_OF(BmPortDescriptions) == RTL_NUMBER_OF(BmPortProfiles));
#endif

PCSTR
BmStartupName(
    _In_ ULONG Profile)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(BmStartupProfiles); i++)
    {
        if (BmStartupProfiles[i] == Profile)
            return BmStartupNames[i];
    }

#ifdef BM_HAS_PORT_PROFILES
    for (i = 0; i < RTL_NUMBER_OF(BmPortProfiles); i++)
    {
        if (BmPortProfiles[i] == Profile)
            return BmPortNames[i];
    }
#endif

    return NULL;
}

#ifdef BM_HAS_PORT_PROFILES
static
BOOLEAN
BmChooseDebugPort(
    _In_ BOOLEAN Graphical,
    _Out_ PULONG Profile)
{
    PCSTR Names[RTL_NUMBER_OF(BmPortProfiles) + 1];
    PCSTR Descriptions[RTL_NUMBER_OF(BmPortProfiles) + 1] = { NULL };
    ULONG Choice = 0, i;
    BOOLEAN Chosen;

    for (i = 0; i < RTL_NUMBER_OF(BmPortProfiles); i++)
    {
        Names[i] = BmPortNames[i];
        Descriptions[i] = BmPortDescriptions[i];
    }

    Names[i] = "Back";

    if (Graphical)
    {
        UiMenuDescriptions = Descriptions;
        Chosen = UiDisplayMenu("Debugging on one port", NULL, Names, RTL_NUMBER_OF(BmPortProfiles) + 1,
                               0, -1, &Choice, TRUE, NULL, NULL);
        UiMenuDescriptions = NULL;
        if (!Chosen)
            return FALSE;
    }
    else if (!BmUiStartupSettings(Names, Descriptions, RTL_NUMBER_OF(BmPortProfiles), &Choice))
    {
        return FALSE;
    }

    if (Choice >= RTL_NUMBER_OF(BmPortProfiles))
        return FALSE;

    *Profile = BmPortProfiles[Choice];
    return TRUE;
}
#endif

BOOLEAN
BmEditBootOptions(
    _In_ BOOLEAN Graphical,
    _Inout_ PBM_ENTRY Entry,
    _Out_writes_z_(BM_LOAD_OPTIONS_CHARS) PWSTR EditedOptions)
{
    OSL_PARAMETERS Parameters;
    CHAR Text[BM_LOAD_OPTIONS_CHARS];
    CHAR Prompt[BM_DESCRIPTION_CHARS + 80];

    if (Entry->FirmwareDevice)
        return FALSE;

    if (!OslGetParameters(Entry, &Parameters) ||
        !OslNarrow(Text, RTL_NUMBER_OF(Text), Parameters.LoadOptions))
    {
        if (Graphical)
            UiMessageBox("The load options for this entry could not be read.");
        else
        {
            FwPrint(L"The load options for this entry could not be read. Press any key to return.\r\n");
            if (FwReadKey() == KEY_EXTENDED)
                FwReadKey();
        }
        return FALSE;
    }

    if (Graphical)
    {
        RtlStringCbPrintfA(Prompt, sizeof(Prompt), "Edit boot options for %ls\nEnter starts this boot. Esc cancels.",
                           Entry->Description);
        if (!FbGuiVtbl.EditBox(Prompt, Text, RTL_NUMBER_OF(Text)))
            return FALSE;
    }
    else if (!BmUiEditOptions(Entry->Description, Text, RTL_NUMBER_OF(Text)))
    {
        return FALSE;
    }

    if (!NT_SUCCESS(RtlStringCchPrintfW(EditedOptions, BM_LOAD_OPTIONS_CHARS, L"%hs", Text)))
        return FALSE;

    Entry->EditedOptions = EditedOptions;
    return TRUE;
}

BOOLEAN
BmChooseStartupSettings(
    _In_ BOOLEAN Graphical,
    _In_reads_(ToolCount) PCSTR* ToolNames,
    _In_ ULONG ToolCount,
    _Out_ PBM_STARTUP Startup,
    _Out_ PULONG Tool)
{
    PCSTR Names[RTL_NUMBER_OF(BmStartupProfiles) + BM_MAX_TOOLS + 1];
    PCSTR Descriptions[RTL_NUMBER_OF(BmStartupProfiles) + BM_MAX_TOOLS + 1] = { NULL };
    ULONG Choice = 0, Count = 0, i;
    BOOLEAN Chosen;

    RtlZeroMemory(Startup, sizeof(*Startup));
    *Tool = MAXULONG;

    for (i = 0; i < RTL_NUMBER_OF(BmStartupProfiles); i++)
    {
        Descriptions[Count] = BmStartupDescriptions[i];
        Names[Count++] = BmStartupNames[i];
    }

    for (i = 0; i < ToolCount && i < BM_MAX_TOOLS; i++)
        Names[Count++] = ToolNames[i];

    Names[Count] = "Back";

    if (Graphical)
    {
        UiMenuDescriptions = Descriptions;
        Chosen = UiDisplayMenu("Startup options", NULL, Names, Count + 1,
                               0, -1, &Choice, TRUE, NULL, NULL);
        UiMenuDescriptions = NULL;
        if (!Chosen)
            return FALSE;
    }
    else if (!BmUiStartupSettings(Names, Descriptions, Count, &Choice))
    {
        return FALSE;
    }

    if (Choice < RTL_NUMBER_OF(BmStartupProfiles))
    {
#ifdef BM_HAS_PORT_PROFILES
        if (BmStartupProfiles[Choice] == BM_PROFILE_CHOOSE_PORT)
            return BmChooseDebugPort(Graphical, &Startup->Profile);
#endif
        Startup->Profile = BmStartupProfiles[Choice];
        return TRUE;
    }

    if (Choice >= Count)
        return FALSE;

    *Tool = Choice - RTL_NUMBER_OF(BmStartupProfiles);
    return TRUE;
}
