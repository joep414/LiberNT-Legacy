/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Test for the drive list and drive objects of the Image Mastering API version 2
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 * NOTES:       The empty list is only checked on computers without an optical drive
 */

#define COBJMACROS
#include <apitest.h>

#include <initguid.h>
#include <objbase.h>
#include <oleauto.h>
#include <olectl.h>
#include <imapi2.h>

#define E_NULL_REFERENCE HRESULT_FROM_WIN32(RPC_X_NULL_REF_POINTER)

static const GUID NullId;

/* Event sink that counts its references */

static LONG SinkRefs;

static HRESULT WINAPI Sink_QueryInterface(DDiscMaster2Events *This, REFIID Id, void **Out)
{
    if (IsEqualIID(Id, &IID_IUnknown) || IsEqualIID(Id, &IID_IDispatch) || IsEqualIID(Id, &IID_DDiscMaster2Events))
    {
        *Out = This;
        SinkRefs++;
        return S_OK;
    }
    *Out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Sink_AddRef(DDiscMaster2Events *This)
{
    return ++SinkRefs;
}

static ULONG WINAPI Sink_Release(DDiscMaster2Events *This)
{
    return --SinkRefs;
}

static HRESULT WINAPI Sink_GetTypeInfoCount(DDiscMaster2Events *This, UINT *Count)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Sink_GetTypeInfo(DDiscMaster2Events *This, UINT Index, LCID Locale, ITypeInfo **Info)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Sink_GetIDsOfNames(DDiscMaster2Events *This, REFIID Id, LPOLESTR *Names, UINT Count,
                                         LCID Locale, DISPID *Ids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Sink_Invoke(DDiscMaster2Events *This, DISPID Member, REFIID Id, LCID Locale, WORD Flags,
                                  DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception, UINT *Error)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Sink_NotifyDevice(DDiscMaster2Events *This, IDispatch *Object, BSTR Id)
{
    return S_OK;
}

static DDiscMaster2EventsVtbl SinkVtbl =
{
    Sink_QueryInterface,
    Sink_AddRef,
    Sink_Release,
    Sink_GetTypeInfoCount,
    Sink_GetTypeInfo,
    Sink_GetIDsOfNames,
    Sink_Invoke,
    Sink_NotifyDevice,
    Sink_NotifyDevice,
};

static DDiscMaster2Events Sink = {&SinkVtbl};

static void Test_Interfaces(IUnknown *Object, const char *Name, const IID *const *Ids, const HRESULT *Results,
                            unsigned int Count)
{
    IUnknown *Unknown;
    unsigned int i;
    HRESULT hr;

    for (i = 0; i < Count; ++i)
    {
        hr = IUnknown_QueryInterface(Object, Ids[i], (void **)&Unknown);
        ok(hr == Results[i], "%s %u: got hr 0x%lx\n", Name, i, hr);
        if (SUCCEEDED(hr))
            IUnknown_Release(Unknown);
    }
}

static void Test_EmptyList(IDiscMaster2 *Master)
{
    IEnumVARIANT *Drives, *Clone;
    VARIANT Drive[2];
    VARIANT_BOOL Supported;
    ULONG Fetched;
    HRESULT hr;
    BSTR Id;

    Supported = 9;
    hr = IDiscMaster2_get_IsSupportedEnvironment(Master, &Supported);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(Supported == VARIANT_FALSE, "Got %d\n", Supported);

    Id = (BSTR)1;
    hr = IDiscMaster2_get_Item(Master, 0, &Id);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    ok(Id == NULL, "Got %p\n", Id);
    hr = IDiscMaster2_get_Item(Master, -1, &Id);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);

    hr = IDiscMaster2_get__NewEnum(Master, &Drives);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    memset(Drive, 0x55, sizeof(Drive));
    Fetched = 9;
    hr = IEnumVARIANT_Next(Drives, 1, Drive, &Fetched);
    ok(hr == S_FALSE, "Got hr 0x%lx\n", hr);
    ok(Fetched == 0, "Got %lu\n", Fetched);
    ok(V_VT(&Drive[0]) == VT_EMPTY, "Got type %u\n", V_VT(&Drive[0]));
    hr = IEnumVARIANT_Next(Drives, 0, Drive, &Fetched);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IEnumVARIANT_Next(Drives, 0, NULL, NULL);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IEnumVARIANT_Next(Drives, 1, Drive, NULL);
    ok(hr == S_FALSE, "Got hr 0x%lx\n", hr);
    hr = IEnumVARIANT_Next(Drives, 2, Drive, NULL);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);
    hr = IEnumVARIANT_Next(Drives, 1, NULL, &Fetched);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);
    hr = IEnumVARIANT_Skip(Drives, 0);
    ok(hr == S_FALSE, "Got hr 0x%lx\n", hr);
    hr = IEnumVARIANT_Skip(Drives, 1);
    ok(hr == S_FALSE, "Got hr 0x%lx\n", hr);
    hr = IEnumVARIANT_Reset(Drives);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IEnumVARIANT_Clone(Drives, NULL);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);
    hr = IEnumVARIANT_Clone(Drives, &Clone);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (SUCCEEDED(hr))
        IEnumVARIANT_Release(Clone);
    IEnumVARIANT_Release(Drives);
}

static void Test_Dispatch(IDispatch *Object, const WCHAR *Name, DISPID Expected, HRESULT ExpectedInvoke)
{
    LPOLESTR Names[1] = {(LPOLESTR)Name};
    DISPPARAMS Params = {0};
    ITypeInfo *Info;
    VARIANT Result;
    DISPID Id = 0x7777;
    UINT Count = 9;
    HRESULT hr;

    hr = IDispatch_GetTypeInfoCount(Object, &Count);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(Count == 1, "Got %u\n", Count);
    hr = IDispatch_GetTypeInfo(Object, 0, 0, &Info);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (SUCCEEDED(hr))
        ITypeInfo_Release(Info);
    hr = IDispatch_GetIDsOfNames(Object, &NullId, Names, 1, 0, &Id);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(Id == Expected, "Got id 0x%lx\n", Id);
    VariantInit(&Result);
    hr = IDispatch_Invoke(Object, Expected, &NullId, 0, DISPATCH_PROPERTYGET, &Params, &Result, NULL, NULL);
    ok(hr == ExpectedInvoke, "Got hr 0x%lx\n", hr);
    if (SUCCEEDED(hr))
        ok(V_VT(&Result) == VT_I4, "Got type %u\n", V_VT(&Result));
    VariantClear(&Result);
}

static void Test_Events(IDiscMaster2 *Master)
{
    IConnectionPointContainer *Container;
    IConnectionPoint *Point, *Points[3];
    IEnumConnectionPoints *Enum;
    DWORD Cookie = 0;
    ULONG Fetched;
    HRESULT hr;
    IID Id;

    hr = IDiscMaster2_QueryInterface(Master, &IID_IConnectionPointContainer, (void **)&Container);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    hr = IConnectionPointContainer_FindConnectionPoint(Container, &IID_IDispatch, &Point);
    ok(hr == CONNECT_E_NOCONNECTION, "Got hr 0x%lx\n", hr);
    hr = IConnectionPointContainer_FindConnectionPoint(Container, &IID_DDiscMaster2Events, NULL);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);

    hr = IConnectionPointContainer_EnumConnectionPoints(Container, &Enum);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        Fetched = 9;
        hr = IEnumConnectionPoints_Next(Enum, 3, Points, &Fetched);
        ok(hr == S_FALSE, "Got hr 0x%lx\n", hr);
        ok(Fetched == 1, "Got %lu\n", Fetched);
        if (Fetched == 1)
            IConnectionPoint_Release(Points[0]);
        IEnumConnectionPoints_Release(Enum);
    }

    hr = IConnectionPointContainer_FindConnectionPoint(Container, &IID_DDiscMaster2Events, &Point);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    IConnectionPointContainer_Release(Container);
    if (FAILED(hr))
        return;

    hr = IConnectionPoint_GetConnectionInterface(Point, &Id);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(IsEqualIID(&Id, &IID_DDiscMaster2Events), "Got another interface\n");
    hr = IConnectionPoint_Advise(Point, NULL, &Cookie);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);
    hr = IConnectionPoint_Advise(Point, (IUnknown *)Master, &Cookie);
    ok(hr == CONNECT_E_CANNOTCONNECT, "Got hr 0x%lx\n", hr);
    hr = IConnectionPoint_Unadvise(Point, 77);
    ok(hr == CONNECT_E_NOCONNECTION, "Got hr 0x%lx\n", hr);

    SinkRefs = 1;
    Cookie = 0;
    hr = IConnectionPoint_Advise(Point, (IUnknown *)&Sink, &Cookie);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(Cookie != 0, "Got no cookie\n");
    ok(SinkRefs > 1, "Got %ld references\n", SinkRefs);
    hr = IConnectionPoint_Unadvise(Point, Cookie);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(SinkRefs == 1, "Got %ld references\n", SinkRefs);
    hr = IConnectionPoint_Unadvise(Point, Cookie);
    ok(hr == CONNECT_E_NOCONNECTION, "Got hr 0x%lx\n", hr);
    IConnectionPoint_Release(Point);
}

static void Test_Master(void)
{
    static const IID *const Ids[] =
    {
        &IID_IUnknown, &IID_IDispatch, &IID_IConnectionPointContainer, &IID_ISupportErrorInfo,
        &IID_IProvideClassInfo, &IID_IMarshal, &IID_IPersist, &IID_IDiscRecorder2,
    };
    static const HRESULT Results[] =
    {
        S_OK, S_OK, S_OK, S_OK, S_OK, E_NOINTERFACE, E_NOINTERFACE, E_NOINTERFACE,
    };
    IProvideClassInfo *ClassInfo;
    ISupportErrorInfo *ErrorInfo;
    IDiscMaster2 *Master;
    IUnknown *Unknown;
    ITypeInfo *Info;
    TYPEATTR *Attributes;
    LONG Count;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_MsftDiscMaster2, NULL, CLSCTX_INPROC_SERVER, &IID_IDiscMaster2, (void **)&Master);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    hr = CoCreateInstance(&CLSID_MsftDiscMaster2, (IUnknown *)Master, CLSCTX_INPROC_SERVER, &IID_IUnknown,
                          (void **)&Unknown);
    ok(hr == CLASS_E_NOAGGREGATION, "Got hr 0x%lx\n", hr);

    Test_Interfaces((IUnknown *)Master, "Master", Ids, Results, _countof(Ids));

    hr = IDiscMaster2_get_Count(Master, NULL);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);
    hr = IDiscMaster2_get_IsSupportedEnvironment(Master, NULL);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);
    hr = IDiscMaster2_get_Item(Master, 0, NULL);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);
    hr = IDiscMaster2_get__NewEnum(Master, NULL);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);

    Count = -1;
    hr = IDiscMaster2_get_Count(Master, &Count);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(Count >= 0, "Got %ld\n", Count);
    if (Count == 0)
        Test_EmptyList(Master);
    else
        skip("There are %ld drives\n", Count);

    Test_Dispatch((IDispatch *)Master, L"Count", 1, S_OK);
    Test_Events(Master);

    hr = IDiscMaster2_QueryInterface(Master, &IID_ISupportErrorInfo, (void **)&ErrorInfo);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = ISupportErrorInfo_InterfaceSupportsErrorInfo(ErrorInfo, &IID_IDiscMaster2);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
        hr = ISupportErrorInfo_InterfaceSupportsErrorInfo(ErrorInfo, &IID_IDispatch);
        ok(hr == S_FALSE, "Got hr 0x%lx\n", hr);
        ISupportErrorInfo_Release(ErrorInfo);
    }

    hr = IDiscMaster2_QueryInterface(Master, &IID_IProvideClassInfo, (void **)&ClassInfo);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IProvideClassInfo_GetClassInfo(ClassInfo, &Info);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = ITypeInfo_GetTypeAttr(Info, &Attributes);
            ok(hr == S_OK, "Got hr 0x%lx\n", hr);
            ok(IsEqualGUID(&Attributes->guid, &CLSID_MsftDiscMaster2), "Got another class\n");
            ITypeInfo_ReleaseTypeAttr(Info, Attributes);
            ITypeInfo_Release(Info);
        }
        IProvideClassInfo_Release(ClassInfo);
    }
    IDiscMaster2_Release(Master);
}

static void Test_Recorder(void)
{
    static const IID *const Ids[] =
    {
        &IID_IUnknown, &IID_IDispatch, &IID_IConnectionPointContainer, &IID_ISupportErrorInfo,
        &IID_IProvideClassInfo, &IID_IMarshal, &IID_IPersist, &IID_IDiscMaster2,
    };
    static const HRESULT Results[] =
    {
        S_OK, S_OK, E_NOINTERFACE, S_OK, E_NOINTERFACE, S_OK, E_NOINTERFACE, E_NOINTERFACE,
    };
    static const WCHAR *const BadIds[] = {L"bogus", L"\\\\?\\bogus#{53f56308-b6bf-11d0-94f2-00a0c91efb8b}"};
    ISupportErrorInfo *ErrorInfo;
    IDiscRecorder2 *Recorder;
    VARIANT_BOOL Flag;
    SAFEARRAY *Array;
    unsigned int i;
    LONG Number;
    HRESULT hr;
    BSTR Value;

    hr = CoCreateInstance(&CLSID_MsftDiscRecorder2, NULL, CLSCTX_INPROC_SERVER, &IID_IDiscRecorder2,
                          (void **)&Recorder);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    Test_Interfaces((IUnknown *)Recorder, "Recorder", Ids, Results, _countof(Ids));

    hr = IDiscRecorder2_EjectMedia(Recorder);
    ok(hr == E_FAIL, "Got hr 0x%lx\n", hr);
    hr = IDiscRecorder2_CloseTray(Recorder);
    ok(hr == E_FAIL, "Got hr 0x%lx\n", hr);
    hr = IDiscRecorder2_AcquireExclusiveAccess(Recorder, VARIANT_FALSE, NULL);
    ok(hr == E_FAIL, "Got hr 0x%lx\n", hr);
    hr = IDiscRecorder2_ReleaseExclusiveAccess(Recorder);
    ok(hr == E_FAIL, "Got hr 0x%lx\n", hr);
    hr = IDiscRecorder2_DisableMcn(Recorder);
    ok(hr == E_FAIL, "Got hr 0x%lx\n", hr);
    hr = IDiscRecorder2_EnableMcn(Recorder);
    ok(hr == E_FAIL, "Got hr 0x%lx\n", hr);

    hr = IDiscRecorder2_InitializeDiscRecorder(Recorder, NULL);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    Value = SysAllocString(L"");
    hr = IDiscRecorder2_InitializeDiscRecorder(Recorder, Value);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    SysFreeString(Value);
    for (i = 0; i < _countof(BadIds); ++i)
    {
        Value = SysAllocString(BadIds[i]);
        hr = IDiscRecorder2_InitializeDiscRecorder(Recorder, Value);
        ok(hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), "%u: got hr 0x%lx\n", i, hr);
        SysFreeString(Value);
    }

#define CHECK_VALUE(Method, Variable, Expected) \
    do { \
        hr = IDiscRecorder2_get_##Method(Recorder, NULL); \
        ok(hr == E_NULL_REFERENCE, #Method ": got hr 0x%lx\n", hr); \
        memset(&Variable, 0x55, sizeof(Variable)); \
        hr = IDiscRecorder2_get_##Method(Recorder, &Variable); \
        ok(hr == E_FAIL, #Method ": got hr 0x%lx\n", hr); \
        ok(Variable == Expected, #Method ": got another value\n"); \
    } while (0)

    CHECK_VALUE(ActiveDiscRecorder, Value, NULL);
    CHECK_VALUE(VendorId, Value, NULL);
    CHECK_VALUE(ProductId, Value, NULL);
    CHECK_VALUE(ProductRevision, Value, NULL);
    CHECK_VALUE(VolumeName, Value, NULL);
    CHECK_VALUE(ExclusiveAccessOwner, Value, NULL);
    CHECK_VALUE(VolumePathNames, Array, NULL);
    CHECK_VALUE(SupportedFeaturePages, Array, NULL);
    CHECK_VALUE(CurrentFeaturePages, Array, NULL);
    CHECK_VALUE(SupportedProfiles, Array, NULL);
    CHECK_VALUE(CurrentProfiles, Array, NULL);
    CHECK_VALUE(SupportedModePages, Array, NULL);
    CHECK_VALUE(DeviceCanLoadMedia, Flag, VARIANT_FALSE);
    CHECK_VALUE(LegacyDeviceNumber, Number, -1);

    Test_Dispatch((IDispatch *)Recorder, L"LegacyDeviceNumber", 0x207, DISP_E_EXCEPTION);

    hr = IDiscRecorder2_QueryInterface(Recorder, &IID_ISupportErrorInfo, (void **)&ErrorInfo);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = ISupportErrorInfo_InterfaceSupportsErrorInfo(ErrorInfo, &IID_IDiscRecorder2);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
        ISupportErrorInfo_Release(ErrorInfo);
    }
    ok(IDiscRecorder2_Release(Recorder) == 0, "The object is still referenced\n");
}

START_TEST(DiscMaster2)
{
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    Test_Master();
    Test_Recorder();
    CoUninitialize();
}
