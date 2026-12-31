/*
 * Copyright 2012 Austin English
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdarg.h>
#include <stddef.h>

#define COBJMACROS
#include "windef.h"
#include "winbase.h"

#include "wmvcore_private.h"
#include "wmsdk.h"
#include "nserror.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wmvcore);

HRESULT WINAPI WMCreateSyncReader(IUnknown *reserved, DWORD rights, IWMSyncReader **reader)
{
    TRACE("reserved %p, rights %#lx, reader %p.\n", reserved, rights, reader);

    return winegstreamer_create_wm_sync_reader(NULL, (void **)reader);
}

HRESULT WINAPI WMCreateSyncReaderPriv(IWMSyncReader **reader)
{
    TRACE("reader %p.\n", reader);

    return winegstreamer_create_wm_sync_reader(NULL, (void **)reader);
}

HRESULT WINAPI WMCheckURLExtension(const WCHAR *url)
{
    /* TODO: the remaining file types the Windows reader accepts are not documented */
    static const WCHAR *const extensions[] = {L"asf", L"wma", L"wmv", L"mp3"};
    const WCHAR *end, *p, *dot = NULL;
    size_t len;
    unsigned int i;

    TRACE("(%s)\n", wine_dbgstr_w(url));

    if (!url)
        return E_INVALIDARG;

    for (end = url; *end && *end != '?' && *end != '#'; ++end)
        ;
    for (p = url; p < end; ++p)
    {
        if (*p == '.')
            dot = p;
        else if (*p == '/' || *p == '\\')
            dot = NULL;
    }
    if (!dot)
        return NS_E_INVALID_NAME;

    len = end - (dot + 1);
    for (i = 0; i < ARRAYSIZE(extensions); ++i)
    {
        if (wcslen(extensions[i]) == len && !wcsnicmp(dot + 1, extensions[i], len))
            return S_OK;
    }
    return NS_E_INVALID_NAME;
}

HRESULT WINAPI WMCheckURLScheme(const WCHAR *scheme)
{
    FIXME("(%s): stub\n", wine_dbgstr_w(scheme));

    return NS_E_INVALID_NAME;
}

HRESULT WINAPI WMCreateBackupRestorer(IUnknown *callback, IWMLicenseBackup **licBackup)
{
    FIXME("(%p %p): stub\n", callback, licBackup);

    if (!callback)
        return E_INVALIDARG;

    *licBackup = NULL;

    return E_NOTIMPL;
}

static const GUID asf_header_guid =
    {0x75b22630, 0x668e, 0x11cf, {0xa6,0xd9,0x00,0xaa,0x00,0x62,0xce,0x6c}};
static const GUID asf_header_extension_guid =
    {0x5fbf03b5, 0xa92e, 0x11cf, {0x8e,0xe3,0x00,0xc0,0x0c,0x20,0x53,0x65}};
static const GUID asf_content_encryption_guid =
    {0x2211b3fb, 0xbd23, 0x11d2, {0xb4,0xb7,0x00,0xa0,0xc9,0x55,0xfc,0x6e}};
static const GUID asf_extended_content_encryption_guid =
    {0x298ae614, 0x2622, 0x4c17, {0xb9,0x35,0xda,0xe0,0x7e,0xe9,0x28,0x9c}};
static const GUID asf_advanced_content_encryption_guid =
    {0x43058533, 0x6981, 0x49e6, {0x9b,0x74,0xad,0x12,0xcb,0x86,0xd5,0x8c}};

struct asf_object
{
    GUID guid;
    ULONGLONG size;
};

/* Header object: object count and reserved bytes. Header extension object: reserved fields and data size */
#define ASF_HEADER_FIELDS_SIZE 6
#define ASF_HEADER_EXTENSION_FIELDS_SIZE 22

static HRESULT read_file_at(HANDLE file, ULONGLONG offset, void *data, DWORD size)
{
    LARGE_INTEGER position;
    DWORD read;

    position.QuadPart = offset;
    if (!SetFilePointerEx(file, position, NULL, FILE_BEGIN) || !ReadFile(file, data, size, &read, NULL))
        return HRESULT_FROM_WIN32(GetLastError());
    return read == size ? S_OK : S_FALSE;
}

/* Only the object headers are read, so this is quick on slow media as well */
static HRESULT find_asf_protection(HANDLE file, ULONGLONG offset, ULONGLONG end,
        BOOL extension, BOOL *protected)
{
    struct asf_object object;
    HRESULT hr;

    while (!*protected && offset < end && end - offset >= sizeof(object))
    {
        if ((hr = read_file_at(file, offset, &object, sizeof(object))) != S_OK)
            return hr;
        if (object.size < sizeof(object) || object.size > end - offset)
            return S_OK;

        if (IsEqualGUID(&object.guid, &asf_content_encryption_guid)
                || IsEqualGUID(&object.guid, &asf_extended_content_encryption_guid)
                || IsEqualGUID(&object.guid, &asf_advanced_content_encryption_guid))
        {
            *protected = TRUE;
        }
        else if (!extension && IsEqualGUID(&object.guid, &asf_header_extension_guid)
                && object.size > sizeof(object) + ASF_HEADER_EXTENSION_FIELDS_SIZE)
        {
            hr = find_asf_protection(file, offset + sizeof(object) + ASF_HEADER_EXTENSION_FIELDS_SIZE,
                    offset + object.size, TRUE, protected);
            if (hr != S_OK)
                return hr;
        }
        offset += object.size;
    }
    return S_OK;
}

HRESULT WINAPI WMIsContentProtected(const WCHAR *filename, BOOL *protected)
{
    struct asf_object header;
    BOOL found = FALSE;
    HANDLE file;
    HRESULT hr;

    TRACE("(%s %p)\n", wine_dbgstr_w(filename), protected);

    if (!filename || !protected)
        return E_INVALIDARG;

    *protected = TRUE;

    file = CreateFileW(filename, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return HRESULT_FROM_WIN32(GetLastError());

    /* Only Windows Media files can be protected. Windows knows MP3 files by their name and fails for all
     * other kinds of files, but its players can still play those with their protected reader. */
    hr = read_file_at(file, 0, &header, sizeof(header));
    if (hr == S_OK && IsEqualGUID(&header.guid, &asf_header_guid))
    {
        hr = find_asf_protection(file, sizeof(header) + ASF_HEADER_FIELDS_SIZE, header.size, FALSE, &found);
        if (hr == S_FALSE)
            hr = NS_E_INVALID_DATA;
    }
    CloseHandle(file);

    if (FAILED(hr))
        return hr;

    *protected = found;
    return found ? S_OK : S_FALSE;
}

typedef struct {
    IWMProfileManager2 IWMProfileManager2_iface;
    LONG ref;
} WMProfileManager;

static inline WMProfileManager *impl_from_IWMProfileManager2(IWMProfileManager2 *iface)
{
    return CONTAINING_RECORD(iface, WMProfileManager, IWMProfileManager2_iface);
}

static HRESULT WINAPI WMProfileManager_QueryInterface(IWMProfileManager2 *iface, REFIID riid, void **ppv)
{
    WMProfileManager *This = impl_from_IWMProfileManager2(iface);

    if(IsEqualGUID(&IID_IUnknown, riid)) {
        TRACE("(%p)->(IID_IUnknown %p)\n", This, ppv);
        *ppv = &This->IWMProfileManager2_iface;
    }else if(IsEqualGUID(&IID_IWMProfileManager, riid)) {
        TRACE("(%p)->(IID_IWMProfileManager %p)\n", This, ppv);
        *ppv = &This->IWMProfileManager2_iface;
    }else if(IsEqualGUID(&IID_IWMProfileManager2, riid)) {
        TRACE("(%p)->(IID_IWMProfileManager2 %p)\n", This, ppv);
        *ppv = &This->IWMProfileManager2_iface;
    }else {
        FIXME("Unsupported iface %s\n", debugstr_guid(riid));
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    IUnknown_AddRef((IUnknown*)*ppv);
    return S_OK;
}

static ULONG WINAPI WMProfileManager_AddRef(IWMProfileManager2 *iface)
{
    WMProfileManager *This = impl_from_IWMProfileManager2(iface);
    LONG ref = InterlockedIncrement(&This->ref);

    TRACE("(%p) ref=%ld\n", This, ref);

    return ref;
}

static ULONG WINAPI WMProfileManager_Release(IWMProfileManager2 *iface)
{
    WMProfileManager *This = impl_from_IWMProfileManager2(iface);
    LONG ref = InterlockedDecrement(&This->ref);

    TRACE("(%p) ref=%ld\n", This, ref);

    if(!ref)
        free(This);

    return ref;
}

static HRESULT WINAPI WMProfileManager_CreateEmptyProfile(IWMProfileManager2 *iface, WMT_VERSION version, IWMProfile **ret)
{
    WMProfileManager *This = impl_from_IWMProfileManager2(iface);
    FIXME("(%p)->(%x %p)\n", This, version, ret);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMProfileManager_LoadProfileByID(IWMProfileManager2 *iface, REFGUID guid, IWMProfile **ret)
{
    WMProfileManager *This = impl_from_IWMProfileManager2(iface);
    FIXME("(%p)->(%s %p)\n", This, debugstr_guid(guid), ret);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMProfileManager_LoadProfileByData(IWMProfileManager2 *iface, const WCHAR *profile, IWMProfile **ret)
{
    WMProfileManager *This = impl_from_IWMProfileManager2(iface);
    FIXME("(%p)->(%s %p)\n", This, debugstr_w(profile), ret);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMProfileManager_SaveProfile(IWMProfileManager2 *iface, IWMProfile *profile, WCHAR *profile_str, DWORD *len)
{
    WMProfileManager *This = impl_from_IWMProfileManager2(iface);
    FIXME("(%p)->(%p %p %p)\n", This, profile, profile_str, len);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMProfileManager_GetSystemProfileCount(IWMProfileManager2 *iface, DWORD *ret)
{
    WMProfileManager *This = impl_from_IWMProfileManager2(iface);
    FIXME("(%p)->(%p)\n", This, ret);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMProfileManager_LoadSystemProfile(IWMProfileManager2 *iface, DWORD index, IWMProfile **ret)
{
    WMProfileManager *This = impl_from_IWMProfileManager2(iface);
    FIXME("(%p)->(%ld %p)\n", This, index, ret);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMProfileManager2_GetSystemProfileVersion(IWMProfileManager2 *iface, WMT_VERSION *version)
{
    WMProfileManager *This = impl_from_IWMProfileManager2(iface);
    FIXME("(%p)->(%p)\n", This, version);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMProfileManager2_SetSystemProfileVersion(IWMProfileManager2 *iface, WMT_VERSION version)
{
    WMProfileManager *This = impl_from_IWMProfileManager2(iface);
    FIXME("(%p)->(%x)\n", This, version);
    return E_NOTIMPL;
}

static const IWMProfileManager2Vtbl WMProfileManager2Vtbl = {
    WMProfileManager_QueryInterface,
    WMProfileManager_AddRef,
    WMProfileManager_Release,
    WMProfileManager_CreateEmptyProfile,
    WMProfileManager_LoadProfileByID,
    WMProfileManager_LoadProfileByData,
    WMProfileManager_SaveProfile,
    WMProfileManager_GetSystemProfileCount,
    WMProfileManager_LoadSystemProfile,
    WMProfileManager2_GetSystemProfileVersion,
    WMProfileManager2_SetSystemProfileVersion
};

HRESULT WINAPI WMCreateProfileManager(IWMProfileManager **ret)
{
    WMProfileManager *profile_mgr;

    TRACE("(%p)\n", ret);

    profile_mgr = malloc(sizeof(*profile_mgr));
    if(!profile_mgr)
        return E_OUTOFMEMORY;

    profile_mgr->IWMProfileManager2_iface.lpVtbl = &WMProfileManager2Vtbl;
    profile_mgr->ref = 1;

    *ret = (IWMProfileManager *)&profile_mgr->IWMProfileManager2_iface;
    return S_OK;
}
