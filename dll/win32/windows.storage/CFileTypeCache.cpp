/*
 * PROJECT:     LiberNT windows.storage
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cache of what the registry says about file types
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define FILE_TYPE_BUCKETS 256
#define FILE_TYPE_MAX_EXTENSION 32

static const struct
{
    HKEY Root;
    PCWSTR Path;
} s_WatchedKeys[] =
{
    { HKEY_LOCAL_MACHINE, L"Software\\Classes" },
    { HKEY_CURRENT_USER, L"Software\\Classes" },
    { HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts" },
};

struct FILE_TYPE_ENTRY
{
    HRESULT Result;
    PCWSTR Name;
    PWSTR Value;
    WCHAR Extension[FILE_TYPE_MAX_EXTENSION];
};

class CFileTypeCache
{
    SRWLOCK m_Lock;
    BOOL m_Started;
    BOOL m_Watching;
    ULONG m_Generation;
    HKEY m_Keys[_countof(s_WatchedKeys)];
    HANDLE m_Events[_countof(s_WatchedKeys)];
    FILE_TYPE_ENTRY *m_Entries[FILE_TYPE_BUCKETS];

    static UINT Hash(PCWSTR Extension, PCWSTR Name)
    {
        UINT Value = 0;

        for (; *Name; Name++)
            Value = Value * 31 + *Name;
        for (; *Extension; Extension++)
            Value = Value * 31 + (*Extension >= 'A' && *Extension <= 'Z' ? *Extension + ('a' - 'A') : *Extension);
        return (Value ^ (Value >> 16)) % FILE_TYPE_BUCKETS;
    }

    void Flush()
    {
        for (UINT i = 0; i < _countof(m_Entries); i++)
        {
            HeapFree(GetProcessHeap(), 0, m_Entries[i]);
            m_Entries[i] = NULL;
        }
        m_Generation++;
    }

    void StopWatching()
    {
        for (UINT i = 0; i < _countof(s_WatchedKeys); i++)
        {
            if (m_Keys[i])
                RegCloseKey(m_Keys[i]);
            if (m_Events[i])
                CloseHandle(m_Events[i]);
            m_Keys[i] = NULL;
            m_Events[i] = NULL;
        }
        m_Watching = FALSE;
    }

    BOOL Watch(UINT Index)
    {
        return ResetEvent(m_Events[Index]) &&
               RegNotifyChangeKeyValue(m_Keys[Index], TRUE,
                                       REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET | REG_NOTIFY_THREAD_AGNOSTIC,
                                       m_Events[Index], TRUE) == ERROR_SUCCESS;
    }

    BOOL StartWatching()
    {
        for (UINT i = 0; i < _countof(s_WatchedKeys); i++)
        {
            LSTATUS Status = RegOpenKeyExW(s_WatchedKeys[i].Root, s_WatchedKeys[i].Path, 0, KEY_NOTIFY, &m_Keys[i]);

            if (Status == ERROR_FILE_NOT_FOUND)
                Status = RegCreateKeyExW(s_WatchedKeys[i].Root, s_WatchedKeys[i].Path, 0, NULL, 0, KEY_NOTIFY, NULL, &m_Keys[i], NULL);
            if (Status != ERROR_SUCCESS)
            {
                m_Keys[i] = NULL;
                return FALSE;
            }
            m_Events[i] = CreateEventW(NULL, TRUE, FALSE, NULL);
            if (!m_Events[i] || !Watch(i))
                return FALSE;
        }
        return TRUE;
    }

    /* The watch is set again before anything is read, so a later change is never missed */
    BOOL Synchronize()
    {
        DWORD Wait;

        if (!m_Started)
        {
            m_Started = TRUE;
            m_Watching = StartWatching();
            if (!m_Watching)
                StopWatching();
        }
        while (m_Watching && (Wait = WaitForMultipleObjects(_countof(m_Events), m_Events, FALSE, 0)) != WAIT_TIMEOUT)
        {
            Flush();
            if (Wait >= WAIT_OBJECT_0 + _countof(m_Events) || !Watch(Wait - WAIT_OBJECT_0))
                StopWatching();
        }
        return m_Watching;
    }

    static BOOL Matches(const FILE_TYPE_ENTRY *Entry, PCWSTR Extension, PCWSTR Name)
    {
        return Entry && !wcscmp(Entry->Name, Name) &&
               CompareStringOrdinal(Entry->Extension, -1, Extension, -1, TRUE) == CSTR_EQUAL;
    }

    static FILE_TYPE_ENTRY *CreateEntry(PCWSTR Extension, PCWSTR Name, PCWSTR Value, HRESULT Result)
    {
        SIZE_T NameSize = (wcslen(Name) + 1) * sizeof(WCHAR), ValueSize = (wcslen(Value) + 1) * sizeof(WCHAR);
        FILE_TYPE_ENTRY *Entry = (FILE_TYPE_ENTRY *)HeapAlloc(GetProcessHeap(), 0, sizeof(*Entry) + NameSize + ValueSize);

        if (!Entry)
            return NULL;
        Entry->Result = Result;
        Entry->Value = (PWSTR)(Entry + 1);
        CopyMemory(Entry->Value, Value, ValueSize);
        Entry->Name = (PCWSTR)((PBYTE)Entry->Value + ValueSize);
        CopyMemory((PBYTE)Entry->Value + ValueSize, Name, NameSize);
        StringCchCopyW(Entry->Extension, _countof(Entry->Extension), Extension);
        return Entry;
    }

public:
    CFileTypeCache() : m_Started(FALSE), m_Watching(FALSE), m_Generation(0), m_Keys(), m_Events(), m_Entries()
    {
        InitializeSRWLock(&m_Lock);
    }

    ~CFileTypeCache()
    {
        StopWatching();
        Flush();
    }

    HRESULT Get(PCWSTR Extension, PCWSTR Name, FILE_TYPE_READER Reader, PWSTR Buffer, UINT Length)
    {
        WCHAR Value[MAX_PATH];
        UINT Bucket;
        ULONG Generation;
        BOOL Keep;
        HRESULT Result;

        if (wcslen(Extension) >= FILE_TYPE_MAX_EXTENSION)
            return Reader(Extension, Name, Buffer, Length);

        Bucket = Hash(Extension, Name);
        AcquireSRWLockExclusive(&m_Lock);
        Keep = Synchronize();
        Generation = m_Generation;
        if (Keep && Matches(m_Entries[Bucket], Extension, Name))
        {
            Result = m_Entries[Bucket]->Result;
            HRESULT Copied = StringCchCopyW(Buffer, Length, m_Entries[Bucket]->Value);
            ReleaseSRWLockExclusive(&m_Lock);
            return FAILED(Copied) ? Copied : Result;
        }
        ReleaseSRWLockExclusive(&m_Lock);

        Value[0] = UNICODE_NULL;
        Result = Reader(Extension, Name, Value, _countof(Value));
        if (FAILED(Result))
            return Result;

        if (Keep)
        {
            FILE_TYPE_ENTRY *Entry = CreateEntry(Extension, Name, Value, Result);

            AcquireSRWLockExclusive(&m_Lock);
            if (Entry && m_Watching && Generation == m_Generation)
            {
                FILE_TYPE_ENTRY *Previous = m_Entries[Bucket];
                m_Entries[Bucket] = Entry;
                Entry = Previous;
            }
            ReleaseSRWLockExclusive(&m_Lock);
            HeapFree(GetProcessHeap(), 0, Entry);
        }

        HRESULT Copied = StringCchCopyW(Buffer, Length, Value);
        return FAILED(Copied) ? Copied : Result;
    }
};

static CFileTypeCache s_FileTypeCache;

EXTERN_C HRESULT SHELL_GetFileTypeString(PCWSTR Extension, PCWSTR Name, FILE_TYPE_READER Reader, PWSTR Buffer, UINT Length)
{
    ASSERT(Extension != NULL);
    ASSERT(Name != NULL);
    ASSERT(Reader != NULL);
    ASSERT(Buffer != NULL);
    ASSERT(Length != 0);
    return s_FileTypeCache.Get(Extension, Name, Reader, Buffer, Length);
}
