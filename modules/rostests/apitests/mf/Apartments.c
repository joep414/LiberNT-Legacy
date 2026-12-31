/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Media Foundation objects reach other apartments through the global interface table
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>

DEFINE_GUID(CLSID_GlobalTable, 0x00000323, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46);
static const GUID NoType;

typedef struct _FETCH
{
    IGlobalInterfaceTable *Table;
    DWORD Cookie;
    const IID *Iid;
    HRESULT Result;
    HRESULT Identity;
} FETCH;

static DWORD WINAPI FetchThread(PVOID Parameter)
{
    FETCH *Fetch = Parameter;
    IUnknown *Object = NULL, *Unknown = NULL;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    Fetch->Result = IGlobalInterfaceTable_GetInterfaceFromGlobal(Fetch->Table, Fetch->Cookie, Fetch->Iid, (void **)&Object);
    if (SUCCEEDED(Fetch->Result))
    {
        Fetch->Identity = IUnknown_QueryInterface(Object, &IID_IUnknown, (void **)&Unknown);
        if (Unknown)
            IUnknown_Release(Unknown);
        IUnknown_Release(Object);
    }
    CoUninitialize();
    return 0;
}

static void Test_Object(IGlobalInterfaceTable *Table, PCSTR Name, void *Object, const IID *Iid)
{
    FETCH Fetch = { Table, 0, Iid, E_FAIL, E_FAIL };
    ULONG Before, After;
    HANDLE Thread;
    HRESULT hr;
    MSG Msg;

    if (!Object)
    {
        skip("No %s\n", Name);
        return;
    }

    IUnknown_AddRef((IUnknown *)Object);
    Before = IUnknown_Release((IUnknown *)Object);

    hr = IGlobalInterfaceTable_RegisterInterfaceInGlobal(Table, Object, Iid, &Fetch.Cookie);
    ok(hr == S_OK, "%s: register %#lx\n", Name, hr);

    Thread = CreateThread(NULL, 0, FetchThread, &Fetch, 0, NULL);
    while (MsgWaitForMultipleObjects(1, &Thread, FALSE, 10000, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
    CloseHandle(Thread);

    ok(Fetch.Result == S_OK, "%s: fetch %#lx\n", Name, Fetch.Result);
    ok(Fetch.Identity == S_OK, "%s: identity %#lx\n", Name, Fetch.Identity);

    hr = IGlobalInterfaceTable_RevokeInterfaceFromGlobal(Table, Fetch.Cookie);
    ok(hr == S_OK, "%s: revoke %#lx\n", Name, hr);

    IUnknown_AddRef((IUnknown *)Object);
    After = IUnknown_Release((IUnknown *)Object);
    ok(After == Before, "%s: %lu references, were %lu\n", Name, After, Before);
}

START_TEST(Apartments)
{
    IMFPresentationDescriptor *Presentation = NULL;
    IMFStreamDescriptor *Stream = NULL;
    IMFPresentationClock *Clock = NULL;
    IMFSourceResolver *Resolver = NULL;
    IGlobalInterfaceTable *Table;
    IMFAttributes *Attributes = NULL;
    IMFSequencerSource *Sequencer = NULL;
    IMFMediaSession *Session = NULL;
    IMFTopologyNode *Node = NULL;
    IMFTopology *Topology = NULL;
    IMFActivate *Renderer = NULL;
    IMFMediaEvent *Event = NULL;
    IMFMediaType *Type = NULL;
    HRESULT hr;

    CoInitialize(NULL);
    hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    ok_hex(hr, S_OK);
    hr = CoCreateInstance(&CLSID_GlobalTable, NULL, CLSCTX_INPROC_SERVER, &IID_IGlobalInterfaceTable, (void **)&Table);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    MFCreateTopology(&Topology);
    MFCreateTopologyNode(MF_TOPOLOGY_OUTPUT_NODE, &Node);
    MFCreateMediaType(&Type);
    MFCreateAttributes(&Attributes, 1);
    MFCreateStreamDescriptor(1, 1, &Type, &Stream);
    MFCreatePresentationDescriptor(1, &Stream, &Presentation);
    MFCreateMediaEvent(MEError, &NoType, S_OK, NULL, &Event);
    MFCreateMediaSession(NULL, &Session);
    MFCreateAudioRendererActivate(&Renderer);
    MFCreateSequencerSource(NULL, &Sequencer);
    MFCreateSourceResolver(&Resolver);
    MFCreatePresentationClock(&Clock);

    Test_Object(Table, "topology", Topology, &IID_IMFTopology);
    Test_Object(Table, "topology node", Node, &IID_IMFTopologyNode);
    Test_Object(Table, "media type", Type, &IID_IMFMediaType);
    Test_Object(Table, "attributes", Attributes, &IID_IMFAttributes);
    Test_Object(Table, "stream descriptor", Stream, &IID_IMFStreamDescriptor);
    Test_Object(Table, "presentation descriptor", Presentation, &IID_IMFPresentationDescriptor);
    Test_Object(Table, "event", Event, &IID_IMFMediaEvent);
    Test_Object(Table, "session", Session, &IID_IMFMediaSession);
    Test_Object(Table, "audio renderer", Renderer, &IID_IMFActivate);
    Test_Object(Table, "sequencer", Sequencer, &IID_IMFSequencerSource);
    Test_Object(Table, "source resolver", Resolver, &IID_IMFSourceResolver);
    Test_Object(Table, "presentation clock", Clock, &IID_IMFPresentationClock);

    if (Session)
        IMFMediaSession_Shutdown(Session);
    IGlobalInterfaceTable_Release(Table);
    MFShutdown();
    CoUninitialize();
}
