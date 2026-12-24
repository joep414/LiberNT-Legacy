/*
 * PROJECT:     LiberNT Task Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reuse of account names and program details between processes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

struct SidName
{
    BYTE  sid[SECURITY_MAX_SID_SIZE];
    BOOL  full;
    WCHAR name[96];
};

typedef BOOL (*TM_SID_LOOKUP)(PSID sid, BOOL full, WCHAR* buf, int cch);

static inline BOOL TmCachedSidName(Vec<SidName>& cache, PSID sid, BOOL full,
                                   WCHAR* buf, int cch, TM_SID_LOOKUP lookup)
{
    for (int i = 0; i < cache.n; i++)
    {
        if (cache[i].full == full && EqualSid(cache[i].sid, sid))
        {
            StringCchCopyW(buf, cch, cache[i].name);
            return TRUE;
        }
    }

    SidName entry;
    if (!lookup(sid, full, entry.name, _countof(entry.name)))
        return FALSE;
    StringCchCopyW(buf, cch, entry.name);
    entry.full = full;
    if (CopySid(sizeof(entry.sid), entry.sid, sid))
        cache.Push(entry);
    return TRUE;
}

static inline const ProcExtra* TmFindResolvedImage(const Vec<ProcExtra*>& extras, const ProcExtra* wanted)
{
    for (int i = 0; i < extras.n; i++)
    {
        const ProcExtra* x = extras.p[i];
        if (x != wanted && x->resolved && lstrcmpiW(x->path, wanted->path) == 0)
            return x;
    }
    return NULL;
}
