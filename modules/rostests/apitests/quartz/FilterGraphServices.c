/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the services that a program registers with the filter graph
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <ole2.h>
#include <dshow.h>
#include <servprov.h>

static const GUID IID_RegisterServiceProvider =
    {0x7b3a2f01, 0x0751, 0x48dd, {0xb5, 0x56, 0x00, 0x47, 0x85, 0x17, 0x1c, 0x54}};
static const GUID service1 = {0x5f2c1f01, 0x1f0e, 0x4d1c, {0x9a, 0x11, 0x2b, 0x61, 0x5e, 0x9c, 0x10, 0x01}};
static const GUID service2 = {0x5f2c1f01, 0x1f0e, 0x4d1c, {0x9a, 0x11, 0x2b, 0x61, 0x5e, 0x9c, 0x10, 0x02}};

typedef HRESULT (WINAPI *REGISTER_SERVICE)(IUnknown *, REFGUID, IUnknown *);

struct service_object
{
    IUnknown IUnknown_iface;
    LONG ref;
};

static HRESULT WINAPI service_object_QueryInterface(IUnknown *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown))
    {
        *out = iface;
        IUnknown_AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI service_object_AddRef(IUnknown *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, struct service_object, IUnknown_iface)->ref);
}

static ULONG WINAPI service_object_Release(IUnknown *iface)
{
    return InterlockedDecrement(&CONTAINING_RECORD(iface, struct service_object, IUnknown_iface)->ref);
}

static const IUnknownVtbl service_object_vtbl =
{
    service_object_QueryInterface,
    service_object_AddRef,
    service_object_Release,
};

static void check_service(IServiceProvider *provider, const GUID *service, IUnknown *expected, int line)
{
    IUnknown *object = (IUnknown *)0xdeadbeef;
    HRESULT hr;

    hr = IServiceProvider_QueryService(provider, service, &IID_IUnknown, (void **)&object);
    ok_(__FILE__, line)(hr == (expected ? S_OK : E_NOINTERFACE), "Got hr %#lx.\n", hr);
    ok_(__FILE__, line)(object == expected, "Got object %p, expected %p.\n", object, expected);
    if (hr == S_OK && object == expected)
        IUnknown_Release(object);
}

static void test_services(const CLSID *clsid)
{
    struct service_object first = {{&service_object_vtbl}, 1}, second = {{&service_object_vtbl}, 1};
    IUnknown *registrar = NULL, *object;
    REGISTER_SERVICE register_service;
    IServiceProvider *provider = NULL;
    IFilterGraph *graph;
    HRESULT hr;

    hr = CoCreateInstance(clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IFilterGraph, (void **)&graph);
    ok(hr == S_OK, "Got hr %#lx.\n", hr);
    if (FAILED(hr))
        return;

    hr = IFilterGraph_QueryInterface(graph, &IID_RegisterServiceProvider, (void **)&registrar);
    ok(hr == S_OK, "Got hr %#lx.\n", hr);
    hr = IFilterGraph_QueryInterface(graph, &IID_IServiceProvider, (void **)&provider);
    ok(hr == S_OK, "Got hr %#lx.\n", hr);
    if (!registrar || !provider)
    {
        skip("The graph takes no services.\n");
        if (registrar)
            IUnknown_Release(registrar);
        if (provider)
            IServiceProvider_Release(provider);
        IFilterGraph_Release(graph);
        return;
    }
    register_service = (*(REGISTER_SERVICE **)registrar)[3];

    check_service(provider, &service1, NULL, __LINE__);

    hr = register_service(registrar, &service1, &first.IUnknown_iface);
    ok(hr == S_OK, "Got hr %#lx.\n", hr);
    ok(first.ref == 2, "Got refcount %ld.\n", first.ref);
    check_service(provider, &service1, &first.IUnknown_iface, __LINE__);
    check_service(provider, &service2, NULL, __LINE__);

    object = (IUnknown *)0xdeadbeef;
    hr = IServiceProvider_QueryService(provider, &service1, &IID_IStream, (void **)&object);
    ok(hr == E_NOINTERFACE, "Got hr %#lx.\n", hr);
    ok(!object, "Got object %p.\n", object);

    /* A service has to be removed before it can be replaced. */
    hr = register_service(registrar, &service1, &first.IUnknown_iface);
    ok(hr == E_FAIL, "Got hr %#lx.\n", hr);
    hr = register_service(registrar, &service1, &second.IUnknown_iface);
    ok(hr == E_FAIL, "Got hr %#lx.\n", hr);
    ok(second.ref == 1, "Got refcount %ld.\n", second.ref);
    check_service(provider, &service1, &first.IUnknown_iface, __LINE__);

    hr = register_service(registrar, &service2, &second.IUnknown_iface);
    ok(hr == S_OK, "Got hr %#lx.\n", hr);
    hr = register_service(registrar, &service1, NULL);
    ok(hr == S_OK, "Got hr %#lx.\n", hr);
    ok(first.ref == 1, "Got refcount %ld.\n", first.ref);
    check_service(provider, &service1, NULL, __LINE__);
    check_service(provider, &service2, &second.IUnknown_iface, __LINE__);

    hr = register_service(registrar, &service1, NULL);
    ok(hr == S_OK, "Got hr %#lx.\n", hr);
    hr = register_service(registrar, &service1, &first.IUnknown_iface);
    ok(hr == S_OK, "Got hr %#lx.\n", hr);

    IServiceProvider_Release(provider);
    IUnknown_Release(registrar);
    ok(!IFilterGraph_Release(graph), "The graph is still in use.\n");
    ok(first.ref == 1, "Got refcount %ld.\n", first.ref);
    ok(second.ref == 1, "Got refcount %ld.\n", second.ref);
}

START_TEST(FilterGraphServices)
{
    CoInitialize(NULL);
    test_services(&CLSID_FilterGraph);
    test_services(&CLSID_FilterGraphNoThread);
    CoUninitialize();
}
