/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Helpers for tests that use segments of the local descriptor table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define LDT_TYPE_DATA 0x13
#define LDT_TYPE_CODE 0x1B

static inline LDT_ENTRY LdtMakeEntry(ULONG Base, ULONG Limit, UCHAR Type, BOOLEAN Present, BOOLEAN Big, BOOLEAN Granular)
{
    LDT_ENTRY Entry;

    memset(&Entry, 0, sizeof(Entry));
    Entry.LimitLow = (WORD)Limit;
    Entry.BaseLow = (WORD)Base;
    Entry.HighWord.Bits.BaseMid = (Base >> 16) & 0xFF;
    Entry.HighWord.Bits.Type = Type;
    Entry.HighWord.Bits.Dpl = 3;
    Entry.HighWord.Bits.Pres = Present;
    Entry.HighWord.Bits.LimitHi = (Limit >> 16) & 0xF;
    Entry.HighWord.Bits.Default_Big = Big;
    Entry.HighWord.Bits.Granularity = Granular;
    Entry.HighWord.Bits.BaseHi = Base >> 24;
    return Entry;
}

static inline NTSTATUS LdtSet(USHORT Selector, LDT_ENTRY Entry)
{
    LDT_ENTRY None;

    memset(&None, 0, sizeof(None));
    return NtSetLdtEntries(Selector, Entry, 0, None);
}

static inline NTSTATUS LdtQuery(USHORT Selector, LDT_ENTRY *Entry)
{
    DESCRIPTOR_TABLE_ENTRY Query;
    NTSTATUS Status;

    memset(&Query, 0, sizeof(Query));
    Query.Selector = Selector;
    Status = NtQueryInformationThread(NtCurrentThread(), ThreadDescriptorTableEntry, &Query, sizeof(Query), NULL);
    *Entry = Query.Descriptor;
    return Status;
}
