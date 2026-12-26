/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Load options of the startup settings chosen from the boot menu
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

#define BM_PROFILE_DEBUGGING          1
#ifdef REMOTE_ASSISTANCE
#define BM_PROFILE_REMOTE_DEBUGGING   2
#endif
#define BM_PROFILE_ISOLATED_DEBUGGING 3
#define BM_PROFILE_SAFE_MODE          4
#define BM_PROFILE_SAFE_MODE_NETWORK  5
#define BM_PROFILE_SERIAL_DEBUGGING   6
#define BM_PROFILE_NETWORK_DEBUGGING  7
#define BM_PROFILE_SCREEN_DEBUGGING   8
#define BM_PROFILE_FILE_DEBUGGING     9
#define BM_PROFILE_WINDBG_SERIAL      10

#define BM_PROFILE_SINGLE_PORT_REMOVE "/NODEBUG/DEBUG/DEBUGGER=/DEBUGPORT=/LOCAL_BROADCAST=/CRASH_RELAY="

static inline
BOOLEAN
BlStartupProfileOptions(
    _In_ ULONG Profile,
    _Out_ PCSTR *Options,
    _Out_ PCSTR *Remove)
{
    switch (Profile)
    {
        case BM_PROFILE_DEBUGGING:
            *Options = "DEBUG DEBUGPORT=NET DEBUGPORT=COM1 DEBUGPORT=FILE DEBUGPORT=SCREEN LOCAL_BROADCAST=1 CRASH_RELAY=1";
            *Remove = "/NODEBUG/DEBUGPORT=NET/DEBUGPORT=COM1/DEBUGPORT=FILE/DEBUGPORT=SCREEN/LOCAL_BROADCAST=/CRASH_RELAY=";
            return TRUE;

#ifdef REMOTE_ASSISTANCE
        case BM_PROFILE_REMOTE_DEBUGGING:
            *Options = "DEBUG DEBUGPORT=NET DEBUGPORT=COM1 DEBUGPORT=SCREEN";
            *Remove = "/NODEBUG/DEBUGPORT=NET/DEBUGPORT=COM1/DEBUGPORT=SCREEN/LOCAL_BROADCAST=/CRASH_RELAY=";
            return TRUE;
#endif

        case BM_PROFILE_ISOLATED_DEBUGGING:
            *Options = "DEBUG DEBUGPORT=NET DEBUGPORT=COM1 DEBUGPORT=FILE DEBUGPORT=SCREEN LOCAL_BROADCAST=1 SANPOLICY=OFFLINEALL";
            *Remove = "/NODEBUG/DEBUGPORT=NET/DEBUGPORT=COM1/DEBUGPORT=FILE/DEBUGPORT=SCREEN/LOCAL_BROADCAST=/CRASH_RELAY=/SANPOLICY=";
            return TRUE;

        case BM_PROFILE_SAFE_MODE:
            *Options = "SAFEBOOT:MINIMAL";
            *Remove = "/SAFEBOOT:";
            return TRUE;

        case BM_PROFILE_SAFE_MODE_NETWORK:
            *Options = "SAFEBOOT:NETWORK";
            *Remove = "/SAFEBOOT:";
            return TRUE;

        case BM_PROFILE_SERIAL_DEBUGGING:
            *Options = "DEBUG DEBUGGER=LIBERNT DEBUGPORT=COM1";
            *Remove = BM_PROFILE_SINGLE_PORT_REMOVE;
            return TRUE;

        case BM_PROFILE_NETWORK_DEBUGGING:
            *Options = "DEBUG DEBUGGER=LIBERNT DEBUGPORT=NET LOCAL_BROADCAST=1";
            *Remove = BM_PROFILE_SINGLE_PORT_REMOVE;
            return TRUE;

        case BM_PROFILE_SCREEN_DEBUGGING:
            *Options = "DEBUG DEBUGGER=LIBERNT DEBUGPORT=SCREEN";
            *Remove = BM_PROFILE_SINGLE_PORT_REMOVE;
            return TRUE;

        case BM_PROFILE_FILE_DEBUGGING:
            *Options = "DEBUG DEBUGGER=LIBERNT DEBUGPORT=FILE";
            *Remove = BM_PROFILE_SINGLE_PORT_REMOVE;
            return TRUE;

        case BM_PROFILE_WINDBG_SERIAL:
            *Options = "DEBUG DEBUGGER=WINDBG DEBUGPORT=COM1";
            *Remove = BM_PROFILE_SINGLE_PORT_REMOVE;
            return TRUE;
    }

    *Options = NULL;
    *Remove = NULL;
    return FALSE;
}

static inline
BOOLEAN
BlStartupOptionMatches(
    _In_ PCSTR Option,
    _In_ SIZE_T OptionLength,
    _In_ PCSTR Remove)
{
    PCSTR Name, End;
    SIZE_T Length;

    for (Name = Remove; *Name == '/'; Name = End)
    {
        Name++;
        End = strchr(Name, '/');
        if (!End)
            End = Name + strlen(Name);

        Length = End - Name;
        if (Length == 0 || Length > OptionLength)
            continue;

        if (_strnicmp(Option, Name, Length) == 0 &&
            (Length == OptionLength || Name[Length - 1] == '=' || Name[Length - 1] == ':'))
        {
            return TRUE;
        }
    }

    return FALSE;
}

static inline
VOID
BlStartupUpdateOptions(
    _Inout_updates_z_(Size) PSTR Options,
    _In_ SIZE_T Size,
    _In_opt_ PCSTR Add,
    _In_opt_ PCSTR Remove)
{
    PSTR Read = Options;
    PSTR Write = Options;
    PSTR End;

    while (Remove && *Read)
    {
        while (*Read == ' ')
            Read++;

        End = Read;
        while (*End && *End != ' ')
            End++;

        if (End != Read && !BlStartupOptionMatches(Read, End - Read, Remove))
        {
            if (Write != Options)
                *Write++ = ' ';

            RtlMoveMemory(Write, Read, End - Read);
            Write += End - Read;
        }

        Read = End;
    }

    if (Remove)
        *Write = ANSI_NULL;

    if (Add)
    {
        if (Options[0] != ANSI_NULL)
            RtlStringCbCatA(Options, Size, " ");

        RtlStringCbCatA(Options, Size, Add);
    }
}

static inline
VOID
BlApplyStartupProfile(
    _Inout_updates_z_(Size) PSTR Options,
    _In_ SIZE_T Size,
    _In_ ULONG Profile)
{
    PCSTR Add, Remove;

    if (Size < sizeof(CHAR))
        return;

    if (BlStartupProfileOptions(Profile, &Add, &Remove))
        BlStartupUpdateOptions(Options, Size, Add, Remove);
}
