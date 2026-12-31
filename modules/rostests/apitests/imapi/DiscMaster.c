/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Test for the disc master object of the Image Mastering API version 1
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#define COBJMACROS
#include <apitest.h>

#include <initguid.h>
#include <objbase.h>
#include <imapi.h>
#include <imapierror.h>

#define E_NULL_REFERENCE HRESULT_FROM_WIN32(RPC_X_NULL_REF_POINTER)

static void Test_NotOpen(IDiscMaster *Master)
{
    IEnumDiscMasterFormats *Formats = NULL;
    IEnumDiscRecorders *Recorders = NULL;
    IDiscRecorder *Recorder = NULL;
    IUnknown *Unknown = NULL;
    HRESULT hr;
    IID Id;

    hr = IDiscMaster_GetActiveDiscMasterFormat(Master, &Id);
    ok(hr == IMAPI_E_NOTOPENED, "Got hr 0x%lx\n", hr);
    hr = IDiscMaster_EnumDiscMasterFormats(Master, &Formats);
    ok(hr == IMAPI_E_NOTOPENED, "Got hr 0x%lx\n", hr);
    hr = IDiscMaster_EnumDiscRecorders(Master, &Recorders);
    ok(hr == IMAPI_E_NOTOPENED, "Got hr 0x%lx\n", hr);
    hr = IDiscMaster_ClearFormatContent(Master);
    ok(hr == IMAPI_E_NOTOPENED, "Got hr 0x%lx\n", hr);
    hr = IDiscMaster_SetActiveDiscMasterFormat(Master, &IID_IRedbookDiscMaster, (void **)&Unknown);
    ok(hr == IMAPI_E_NOTOPENED, "Got hr 0x%lx\n", hr);
    hr = IDiscMaster_GetActiveDiscRecorder(Master, &Recorder);
    ok(hr == IMAPI_E_NOTOPENED, "Got hr 0x%lx\n", hr);
    hr = IDiscMaster_ProgressUnadvise(Master, 0);
    ok(hr == IMAPI_E_NOTOPENED, "Got hr 0x%lx\n", hr);
    hr = IDiscMaster_Close(Master);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
}

static void Test_Formats(IDiscMaster *Master, BOOL InProcess)
{
    IEnumDiscMasterFormats *Formats, *Clone;
    IID Ids[3];
    ULONG Fetched;
    HRESULT hr;

    hr = IDiscMaster_EnumDiscMasterFormats(Master, NULL);
    ok(hr == E_NULL_REFERENCE, "Got hr 0x%lx\n", hr);
    hr = IDiscMaster_EnumDiscMasterFormats(Master, &Formats);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    Fetched = 9;
    hr = IEnumDiscMasterFormats_Next(Formats, 3, Ids, &Fetched);
    ok(hr == S_FALSE && Fetched == 2, "Got hr 0x%lx, %lu formats\n", hr, Fetched);
    ok(IsEqualGUID(&Ids[0], &IID_IRedbookDiscMaster), "The first format is not Redbook\n");
    ok(IsEqualGUID(&Ids[1], &IID_IJolietDiscMaster), "The second format is not Joliet\n");
    hr = IEnumDiscMasterFormats_Next(Formats, 1, Ids, &Fetched);
    ok(hr == S_FALSE && !Fetched, "Got hr 0x%lx, %lu formats\n", hr, Fetched);
    hr = IEnumDiscMasterFormats_Skip(Formats, 1);
    ok(hr == S_FALSE, "Got hr 0x%lx\n", hr);
    hr = IEnumDiscMasterFormats_Reset(Formats);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IEnumDiscMasterFormats_Skip(Formats, 1);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IEnumDiscMasterFormats_Clone(Formats, &Clone);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IEnumDiscMasterFormats_Next(Clone, 1, Ids, InProcess ? NULL : &Fetched);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
        ok(IsEqualGUID(&Ids[0], &IID_IJolietDiscMaster), "The clone is at another position\n");
        IEnumDiscMasterFormats_Release(Clone);
    }
    hr = IEnumDiscMasterFormats_Skip(Formats, 5);
    ok(hr == S_FALSE, "Got hr 0x%lx\n", hr);
    IEnumDiscMasterFormats_Release(Formats);
}

static void Test_Recorders(IDiscMaster *Master)
{
    IEnumDiscRecorders *Recorders;
    IDiscRecorder *Recorder;
    ULONG Fetched;
    HRESULT hr;

    hr = IDiscMaster_SetActiveDiscRecorder(Master, NULL);
    ok(hr == E_NULL_REFERENCE, "Got hr 0x%lx\n", hr);
    hr = IDiscMaster_EnumDiscRecorders(Master, NULL);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    hr = IDiscMaster_GetActiveDiscRecorder(Master, &Recorder);
    ok(hr == IMAPI_E_NOACTIVERECORDER, "Got hr 0x%lx\n", hr);

    hr = IDiscMaster_EnumDiscRecorders(Master, &Recorders);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    Fetched = 9;
    Recorder = NULL;
    hr = IEnumDiscRecorders_Next(Recorders, 1, &Recorder, &Fetched);
    ok((hr == S_FALSE && !Fetched) || (hr == S_OK && Fetched == 1), "Got hr 0x%lx, %lu recorders\n", hr, Fetched);
    if (hr == S_OK)
        IDiscRecorder_Release(Recorder);
    hr = IEnumDiscRecorders_Skip(Recorders, 1);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IEnumDiscRecorders_Reset(Recorders);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    IEnumDiscRecorders_Release(Recorders);
}

static void Test_ActiveFormat(IDiscMaster *Master)
{
    IRedbookDiscMaster *Redbook = NULL;
    IJolietDiscMaster *Joliet = NULL;
    HRESULT hr;
    LONG Value;
    IID Id;

    hr = IDiscMaster_GetActiveDiscMasterFormat(Master, &Id);
    ok(hr == S_OK && IsEqualGUID(&Id, &IID_IJolietDiscMaster), "Got hr 0x%lx\n", hr);

    hr = IDiscMaster_SetActiveDiscMasterFormat(Master, &IID_IRedbookDiscMaster, (void **)&Redbook);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IDiscMaster_GetActiveDiscMasterFormat(Master, &Id);
    ok(hr == S_OK && IsEqualGUID(&Id, &IID_IRedbookDiscMaster), "Got hr 0x%lx\n", hr);
    hr = IRedbookDiscMaster_GetTotalAudioTracks(Redbook, NULL);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);
    Value = -1;
    hr = IRedbookDiscMaster_GetTotalAudioTracks(Redbook, &Value);
    ok(hr == S_OK && Value == 0, "Got hr 0x%lx, value %ld\n", hr, Value);
    hr = IRedbookDiscMaster_GetTotalAudioBlocks(Redbook, &Value);
    ok(hr == S_OK && Value == 333000, "Got hr 0x%lx, value %ld\n", hr, Value);
    hr = IRedbookDiscMaster_GetUsedAudioBlocks(Redbook, &Value);
    ok(hr == S_OK && Value == 0, "Got hr 0x%lx, value %ld\n", hr, Value);
    hr = IRedbookDiscMaster_GetAvailableAudioTrackBlocks(Redbook, &Value);
    ok(hr == S_OK && Value == 333000, "Got hr 0x%lx, value %ld\n", hr, Value);
    hr = IRedbookDiscMaster_GetAudioBlockSize(Redbook, &Value);
    ok(hr == S_OK && Value == 2352, "Got hr 0x%lx, value %ld\n", hr, Value);
    hr = IRedbookDiscMaster_CloseAudioTrack(Redbook);
    ok(hr == IMAPI_E_TRACKNOTOPEN, "Got hr 0x%lx\n", hr);

    hr = IDiscMaster_SetActiveDiscMasterFormat(Master, &IID_IJolietDiscMaster, (void **)&Joliet);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IJolietDiscMaster_GetTotalDataBlocks(Joliet, &Value);
        ok(hr == S_OK && Value == 333000, "Got hr 0x%lx, value %ld\n", hr, Value);
        hr = IJolietDiscMaster_GetUsedDataBlocks(Joliet, &Value);
        ok(hr == S_OK && Value == 301, "Got hr 0x%lx, value %ld\n", hr, Value);
        hr = IJolietDiscMaster_GetDataBlockSize(Joliet, &Value);
        ok(hr == S_OK && Value == 2048, "Got hr 0x%lx, value %ld\n", hr, Value);
        hr = IJolietDiscMaster_AddData(Joliet, NULL, 0);
        ok(hr == E_NULL_REFERENCE, "Got hr 0x%lx\n", hr);
        hr = IRedbookDiscMaster_GetTotalAudioTracks(Redbook, &Value);
        ok(hr == IMAPI_E_WRONGFORMAT, "Got hr 0x%lx\n", hr);
        IJolietDiscMaster_Release(Joliet);
    }

    hr = IDiscMaster_Close(Master);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IRedbookDiscMaster_GetTotalAudioTracks(Redbook, &Value);
    ok(hr == IMAPI_E_NOTOPENED, "Got hr 0x%lx\n", hr);
    IRedbookDiscMaster_Release(Redbook);
}

/* Windows XP ran the disc master in its own process, and players of that time ask for that only */
static void Test_LocalServer(void)
{
    IEnumDiscRecorders *Recorders;
    IDiscMaster *Master;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_MSDiscMasterObj, NULL, CLSCTX_LOCAL_SERVER, &IID_IDiscMaster, (void **)&Master);
    if (hr == REGDB_E_CLASSNOTREG)
    {
        skip("The disc master runs in the calling process only\n");
        return;
    }
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    hr = IDiscMaster_Open(Master);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDiscMaster_EnumDiscRecorders(Master, &Recorders);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
        if (SUCCEEDED(hr))
            IEnumDiscRecorders_Release(Recorders);
        Test_Formats(Master, FALSE);
        hr = IDiscMaster_Close(Master);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    }
    IDiscMaster_Release(Master);
}

START_TEST(DiscMaster)
{
    IDiscMaster *Master;
    UINT_PTR Cookie;
    HRESULT hr;
    CLSID Class;

    CoInitialize(NULL);

    hr = CLSIDFromProgID(L"IMAPI.MSDiscMasterObj", &Class);
    ok(hr == S_OK && IsEqualGUID(&Class, &CLSID_MSDiscMasterObj), "Got hr 0x%lx\n", hr);
    hr = CoCreateInstance(&CLSID_MSDiscMasterObj, NULL, CLSCTX_INPROC_SERVER, &IID_IDiscMaster, (void **)&Master);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (FAILED(hr))
    {
        skip("There is no disc master\n");
        CoUninitialize();
        return;
    }

    Test_NotOpen(Master);

    hr = IDiscMaster_Open(Master);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDiscMaster_Open(Master);
        ok(hr == IMAPI_E_ALREADYOPEN, "Got hr 0x%lx\n", hr);
        hr = IDiscMaster_ProgressAdvise(Master, NULL, &Cookie);
        ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);
        hr = IDiscMaster_ProgressUnadvise(Master, 5);
        ok(hr == IMAPI_E_GENERIC, "Got hr 0x%lx\n", hr);
        hr = IDiscMaster_ClearFormatContent(Master);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
        Test_Formats(Master, TRUE);
        Test_Recorders(Master);
        Test_ActiveFormat(Master);
    }

    IDiscMaster_Release(Master);
    Test_LocalServer();
    CoUninitialize();
}
