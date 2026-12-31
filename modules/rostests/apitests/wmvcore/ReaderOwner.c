/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Test for the interface that connects a reader with the application that made it
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <objbase.h>
#include <wmsdk.h>
#include <wmsecure.h>

/* Not documented. Media players ask every reader for it, and do without the reader if it is not
 * there: the network page of their options can stay empty then. */
DEFINE_GUID(IID_ReaderOwner, 0x7af7d5ed, 0x4ef9, 0x48da, 0xa4, 0xb6, 0x8e, 0xa7, 0xeb, 0x38, 0xf5, 0xcc);

typedef struct _READER_OWNER READER_OWNER;

typedef struct _READER_OWNER_VTBL
{
    HRESULT (WINAPI *QueryInterface)(READER_OWNER *This, REFIID riid, void **ppv);
    ULONG (WINAPI *AddRef)(READER_OWNER *This);
    ULONG (WINAPI *Release)(READER_OWNER *This);
    HRESULT (WINAPI *SetOwner)(READER_OWNER *This, IUnknown *Owner);
} READER_OWNER_VTBL;

struct _READER_OWNER
{
    const READER_OWNER_VTBL *lpVtbl;
};

static LONG g_References = 1;
static UINT g_ChannelQueries;

static HRESULT WINAPI Owner_QueryInterface(IUnknown *This, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown))
    {
        *ppv = This;
        g_References++;
        return S_OK;
    }
    if (IsEqualIID(riid, &IID_IWMSecureChannel))
        g_ChannelQueries++;

    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Owner_AddRef(IUnknown *This)
{
    return ++g_References;
}

static ULONG WINAPI Owner_Release(IUnknown *This)
{
    return --g_References;
}

static const IUnknownVtbl g_OwnerVtbl = { Owner_QueryInterface, Owner_AddRef, Owner_Release };
static IUnknown g_Owner = { (IUnknownVtbl *)&g_OwnerVtbl };

START_TEST(ReaderOwner)
{
    IWMReader *Reader = NULL;
    IWMSyncReader *SyncReader = NULL;
    READER_OWNER *ReaderOwner = NULL;
    IUnknown *Unknown1 = NULL, *Unknown2 = NULL;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok_hex(hr, S_OK);

    hr = WMCreateReader(NULL, 0, &Reader);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
    {
        CoUninitialize();
        return;
    }

    hr = IWMReader_QueryInterface(Reader, &IID_ReaderOwner, (void **)&ReaderOwner);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        hr = IWMReader_QueryInterface(Reader, &IID_IUnknown, (void **)&Unknown1);
        ok_hex(hr, S_OK);
        hr = ReaderOwner->lpVtbl->QueryInterface(ReaderOwner, &IID_IUnknown, (void **)&Unknown2);
        ok_hex(hr, S_OK);
        ok(Unknown1 == Unknown2, "Another object\n");

        /* The owner needs a secure channel */
        hr = ReaderOwner->lpVtbl->SetOwner(ReaderOwner, &g_Owner);
        ok_hex(hr, E_NOINTERFACE);
        ok(g_ChannelQueries == 1, "The secure channel was asked for %u times\n", g_ChannelQueries);
        ok(g_References == 1, "%ld references\n", g_References);

        if (Unknown1)
            IUnknown_Release(Unknown1);
        if (Unknown2)
            IUnknown_Release(Unknown2);
        ReaderOwner->lpVtbl->Release(ReaderOwner);
    }
    ok(IWMReader_Release(Reader) == 0, "References are left\n");

    /* The other reader does not have it */
    hr = WMCreateSyncReader(NULL, 0, &SyncReader);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        hr = IWMSyncReader_QueryInterface(SyncReader, &IID_ReaderOwner, (void **)&ReaderOwner);
        ok_hex(hr, E_NOINTERFACE);
        IWMSyncReader_Release(SyncReader);
    }

    CoUninitialize();
}
