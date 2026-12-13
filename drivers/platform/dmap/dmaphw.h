/*
 * PROJECT:     LiberNT DMap direct memory mapper
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reference string, PCI slot and compatibility alias rules, shared with the unit test
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

#define DMAP_MAX_BARS               2
#define DMAP_ALIAS_CHARS            192
#define DMAP_ALIAS_ROOT             L"\\DosDevices\\"
#define DMAP_GALILEO_PCI_PREFIX     L"3&b1bfb68&0&"
#define DMAP_INTERFACE_SUFFIX       L"#{109b86ad-f53d-4b76-aa5f-821e2ddf2141}"

static __inline BOOLEAN
DmapParseReference(
    IN const WCHAR *Name,
    IN ULONG Chars,
    IN ULONG BarCount,
    OUT PULONG Bar)
{
    ASSERT(BarCount <= DMAP_MAX_BARS);

    if (Chars != 0 && Name[0] == L'\\')
    {
        Name++;
        Chars--;
    }

    if (Chars == 0)
    {
        *Bar = 0;
        return BarCount != 0;
    }

    if (Chars != 1 || Name[0] < L'0' || Name[0] > L'9')
        return FALSE;

    *Bar = (ULONG)(Name[0] - L'0');
    return *Bar < BarCount;
}

static __inline ULONG
DmapPciSlot(
    IN ULONG Address)
{
    return (((Address >> 16) & 0x1F) << 3) | (Address & 0x7);
}

static __inline BOOLEAN
DmapAppend(
    IN OUT PWCHAR Buffer,
    IN ULONG BufferChars,
    IN OUT PULONG Used,
    IN const WCHAR *Text)
{
    while (*Text != 0)
    {
        if (*Used + 1 >= BufferChars)
            return FALSE;
        Buffer[(*Used)++] = *Text++;
    }
    Buffer[*Used] = 0;
    return TRUE;
}

static __inline BOOLEAN
DmapBuildAliasUnchecked(
    IN const WCHAR *HardwareId,
    IN ULONG Address,
    OUT PWCHAR Buffer,
    IN ULONG BufferChars)
{
    static const WCHAR Hex[] = L"0123456789ABCDEF";
    WCHAR Slot[3];
    ULONG Used = 0;
    ULONG Separators = 0;
    ULONG Value = DmapPciSlot(Address);

    if (HardwareId[0] != L'P' || HardwareId[1] != L'C' || HardwareId[2] != L'I' || HardwareId[3] != L'\\')
        return FALSE;
    if (!DmapAppend(Buffer, BufferChars, &Used, DMAP_ALIAS_ROOT))
        return FALSE;

    for (; *HardwareId != 0; HardwareId++)
    {
        WCHAR Char = *HardwareId;

        if (Char == L'#')
            return FALSE;
        if (Char == L'\\')
        {
            Separators++;
            Char = L'#';
        }
        if (Used + 1 >= BufferChars)
            return FALSE;
        Buffer[Used++] = Char;
    }
    Buffer[Used] = 0;
    if (Separators != 1)
        return FALSE;

    Slot[0] = Hex[(Value >> 4) & 0xF];
    Slot[1] = Hex[Value & 0xF];
    Slot[2] = 0;

    return DmapAppend(Buffer, BufferChars, &Used, L"#") &&
           DmapAppend(Buffer, BufferChars, &Used, DMAP_GALILEO_PCI_PREFIX) &&
           DmapAppend(Buffer, BufferChars, &Used, Slot) &&
           DmapAppend(Buffer, BufferChars, &Used, DMAP_INTERFACE_SUFFIX);
}

static __inline BOOLEAN
DmapFits32(
    IN ULONG64 Address,
    IN ULONG Length)
{
    return Length != 0 && Address + Length - 1 <= 0xFFFFFFFFULL && Address + Length - 1 >= Address;
}

static __inline BOOLEAN
DmapBuildAlias(
    IN const WCHAR *HardwareId,
    IN ULONG Address,
    OUT PWCHAR Buffer,
    IN ULONG BufferChars)
{
    if (BufferChars == 0)
        return FALSE;
    Buffer[0] = 0;
    if (DmapBuildAliasUnchecked(HardwareId, Address, Buffer, BufferChars))
        return TRUE;
    Buffer[0] = 0;
    return FALSE;
}
