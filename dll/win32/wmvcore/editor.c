/*
 * PROJECT:     LiberNT Windows Media SDK
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Metadata editor
 */

#include <stdarg.h>
#include <stddef.h>

#define COBJMACROS
#include "windef.h"
#include "winbase.h"

#include "wmvcore_private.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wmvcore);

/* wmsdkidl.h only declares the functions of this interface */
struct IWMMetadataEditor2
{
    const struct IWMMetadataEditor2Vtbl *lpVtbl;
};

static const GUID iid_metadata_editor2 =
        {0x203cffe3, 0x2e18, 0x4fdf, {0xb5, 0x9d, 0x6e, 0x71, 0x53, 0x05, 0x34, 0xcf}};

/* The attributes come from a synchronous reader, which only supports reading them. */
/* TODO: changing the attributes */
struct editor
{
    IWMMetadataEditor2 iface;
    LONG refcount;

    IUnknown *reader_inner;
    IWMSyncReader2 *reader;
    BOOL open;
    BOOL read_only;
};

static struct editor *impl_from_IWMMetadataEditor2(IWMMetadataEditor2 *iface)
{
    return CONTAINING_RECORD(iface, struct editor, iface);
}

static HRESULT WINAPI editor_QueryInterface(IWMMetadataEditor2 *iface, REFIID iid, void **out)
{
    struct editor *editor = impl_from_IWMMetadataEditor2(iface);

    TRACE("editor %p, iid %s, out %p.\n", editor, debugstr_guid(iid), out);

    if (IsEqualIID(iid, &IID_IUnknown)
            || IsEqualIID(iid, &IID_IWMMetadataEditor)
            || IsEqualIID(iid, &iid_metadata_editor2))
    {
        *out = iface;
        editor->iface.lpVtbl->AddRef(iface);
        return S_OK;
    }

    if (IsEqualIID(iid, &IID_IWMHeaderInfo)
            || IsEqualIID(iid, &IID_IWMHeaderInfo2)
            || IsEqualIID(iid, &IID_IWMHeaderInfo3)
            || IsEqualIID(iid, &IID_IWMLanguageList))
        return IUnknown_QueryInterface(editor->reader_inner, iid, out);

    WARN("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI editor_AddRef(IWMMetadataEditor2 *iface)
{
    struct editor *editor = impl_from_IWMMetadataEditor2(iface);
    ULONG refcount = InterlockedIncrement(&editor->refcount);

    TRACE("%p increasing refcount to %lu.\n", editor, refcount);
    return refcount;
}

static ULONG WINAPI editor_Release(IWMMetadataEditor2 *iface)
{
    struct editor *editor = impl_from_IWMMetadataEditor2(iface);
    ULONG refcount = InterlockedDecrement(&editor->refcount);

    TRACE("%p decreasing refcount to %lu.\n", editor, refcount);

    if (!refcount)
    {
        if (editor->open)
            IWMSyncReader2_Close(editor->reader);
        IUnknown_Release(editor->reader_inner);
        free(editor);
    }
    return refcount;
}

static HRESULT WINAPI editor_Close(IWMMetadataEditor2 *iface)
{
    struct editor *editor = impl_from_IWMMetadataEditor2(iface);

    TRACE("editor %p.\n", editor);

    if (editor->open)
        IWMSyncReader2_Close(editor->reader);
    editor->open = FALSE;
    return S_OK;
}

static HRESULT WINAPI editor_OpenEx(IWMMetadataEditor2 *iface, const WCHAR *filename, DWORD access, DWORD share)
{
    struct editor *editor = impl_from_IWMMetadataEditor2(iface);
    HRESULT hr;

    TRACE("editor %p, filename %s, access %#lx, share %#lx.\n", editor, debugstr_w(filename), access, share);

    if (!filename)
        return E_POINTER;

    editor_Close(iface);
    if (SUCCEEDED(hr = IWMSyncReader2_Open(editor->reader, filename)))
    {
        editor->open = TRUE;
        editor->read_only = !(access & GENERIC_WRITE);
    }
    return hr;
}

static HRESULT WINAPI editor_Open(IWMMetadataEditor2 *iface, const WCHAR *filename)
{
    return editor_OpenEx(iface, filename, GENERIC_READ | GENERIC_WRITE, 0);
}

static HRESULT WINAPI editor_Flush(IWMMetadataEditor2 *iface)
{
    struct editor *editor = impl_from_IWMMetadataEditor2(iface);

    TRACE("editor %p.\n", editor);

    /* Changing an attribute fails, so there is never anything to write */
    return editor->open && editor->read_only ? NS_E_FILE_WRITE : S_OK;
}

static const struct IWMMetadataEditor2Vtbl editor_vtbl =
{
    editor_QueryInterface,
    editor_AddRef,
    editor_Release,
    editor_Open,
    editor_Close,
    editor_Flush,
    editor_OpenEx,
};

HRESULT WINAPI WMCreateEditor(IWMMetadataEditor **out)
{
    struct editor *editor;
    HRESULT hr;

    TRACE("out %p.\n", out);

    if (!out)
        return E_INVALIDARG;
    *out = NULL;

    if (!(editor = calloc(1, sizeof(*editor))))
        return E_OUTOFMEMORY;
    editor->iface.lpVtbl = &editor_vtbl;
    editor->refcount = 1;

    if (FAILED(hr = winegstreamer_create_wm_sync_reader((IUnknown *)&editor->iface, (void **)&editor->reader_inner)))
    {
        free(editor);
        return hr;
    }
    if (FAILED(hr = IUnknown_QueryInterface(editor->reader_inner, &IID_IWMSyncReader2, (void **)&editor->reader)))
    {
        IUnknown_Release(editor->reader_inner);
        free(editor);
        return hr;
    }
    /* The reader holds no reference to the object it is part of */
    editor_Release(&editor->iface);

    *out = (IWMMetadataEditor *)&editor->iface;
    return S_OK;
}
