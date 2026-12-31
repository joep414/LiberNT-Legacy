/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test JScript code which handles the events of the objects of its host
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#define COBJMACROS
#include <apitest.h>
#include <stdio.h>
#include <stddef.h>
#include <ole2.h>
#include <olectl.h>
#include <activscp.h>

#ifdef _WIN64
#define IActiveScriptParse_InitNew IActiveScriptParse64_InitNew
#define IActiveScriptParse_AddScriptlet IActiveScriptParse64_AddScriptlet
#define IActiveScriptParse_ParseScriptText IActiveScriptParse64_ParseScriptText
#define IActiveScriptParse_Release IActiveScriptParse64_Release
#else
#define IActiveScriptParse_InitNew IActiveScriptParse32_InitNew
#define IActiveScriptParse_AddScriptlet IActiveScriptParse32_AddScriptlet
#define IActiveScriptParse_ParseScriptText IActiveScriptParse32_ParseScriptText
#define IActiveScriptParse_Release IActiveScriptParse32_Release
#endif

static const CLSID CLSID_JScriptTest = {0xf414c260,0x6ac0,0x11cf,{0xb6,0xd1,0x00,0xaa,0x00,0xbb,0xbb,0x58}};
static const IID IID_NoneTest = {0};
static const IID IID_TestEvents = {0x3c1d9b10,0x5a52,0x4b0e,{0x9e,0x1c,0x35,0x7a,0x44,0x0b,0x61,0x01}};
static const CLSID CLSID_TestObject = {0x3c1d9b10,0x5a52,0x4b0e,{0x9e,0x1c,0x35,0x7a,0x44,0x0b,0x61,0x02}};
static const GUID LIBID_Test = {0x3c1d9b10,0x5a52,0x4b0e,{0x9e,0x1c,0x35,0x7a,0x44,0x0b,0x61,0x03}};

#define ID_CLICK    10
#define ID_CHANGE   11

#define ID_LOG      1
#define ID_VALUE    2
#define ID_CHILD    3

typedef struct
{
    IDispatch IDispatch_iface;
    IConnectionPointContainer IConnectionPointContainer_iface;
    IConnectionPoint IConnectionPoint_iface;
    IProvideClassInfo IProvideClassInfo_iface;
    LPCWSTR Name;
    BOOL NoClassInfo;
    int Value;
    int Advised;
    IDispatch *Sink;
} OBJECT;

static ITypeInfo *ClassInfo;
static char Log[512];
static IActiveScript *Script;
static IActiveScriptParse *Parse;
static OBJECT Host, Button, Player, Child;

static HRESULT Object_Query(OBJECT *Object, REFIID riid, void **ppv)
{
    *ppv = NULL;
    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IDispatch))
        *ppv = &Object->IDispatch_iface;
    else if (IsEqualGUID(riid, &IID_IConnectionPointContainer))
        *ppv = &Object->IConnectionPointContainer_iface;
    else if (IsEqualGUID(riid, &IID_IProvideClassInfo) && !Object->NoClassInfo)
        *ppv = &Object->IProvideClassInfo_iface;
    return *ppv ? S_OK : E_NOINTERFACE;
}

static ULONG WINAPI Static_AddRef(void *iface) { return 2; }
static ULONG WINAPI Static_Release(void *iface) { return 1; }

static HRESULT WINAPI Disp_QueryInterface(IDispatch *iface, REFIID riid, void **ppv)
{
    return Object_Query(CONTAINING_RECORD(iface, OBJECT, IDispatch_iface), riid, ppv);
}

static HRESULT WINAPI Disp_GetTypeInfoCount(IDispatch *iface, UINT *count) { *count = 0; return S_OK; }
static HRESULT WINAPI Disp_GetTypeInfo(IDispatch *iface, UINT index, LCID lcid, ITypeInfo **ti) { return E_NOTIMPL; }

static HRESULT WINAPI Disp_GetIDsOfNames(IDispatch *iface, REFIID riid, LPOLESTR *names, UINT count, LCID lcid, DISPID *id)
{
    OBJECT *Object = CONTAINING_RECORD(iface, OBJECT, IDispatch_iface);

    if (Object == &Host && !wcscmp(names[0], L"log"))
        *id = ID_LOG;
    else if (Object != &Host && !wcscmp(names[0], L"value"))
        *id = ID_VALUE;
    else if (Object == &Player && !wcscmp(names[0], L"child"))
        *id = ID_CHILD;
    else
    {
        *id = DISPID_UNKNOWN;
        return DISP_E_UNKNOWNNAME;
    }
    return S_OK;
}

static HRESULT WINAPI Disp_Invoke(IDispatch *iface, DISPID id, REFIID riid, LCID lcid, WORD flags,
                                  DISPPARAMS *params, VARIANT *result, EXCEPINFO *ei, UINT *err)
{
    OBJECT *Object = CONTAINING_RECORD(iface, OBJECT, IDispatch_iface);
    VARIANT Text;

    if (result)
        VariantInit(result);
    switch (id)
    {
        case ID_LOG:
            VariantInit(&Text);
            if (SUCCEEDED(VariantChangeType(&Text, &params->rgvarg[params->cArgs - 1], 0, VT_BSTR)))
                sprintf(Log + strlen(Log), "[%ls]", V_BSTR(&Text));
            VariantClear(&Text);
            return S_OK;
        case ID_VALUE:
            if (flags & DISPATCH_PROPERTYPUT)
                Object->Value = V_I4(&params->rgvarg[0]);
            else if (result)
            {
                V_VT(result) = VT_I4;
                V_I4(result) = Object->Value;
            }
            return S_OK;
        case ID_CHILD:
            if (result)
            {
                V_VT(result) = VT_DISPATCH;
                V_DISPATCH(result) = &Child.IDispatch_iface;
            }
            return S_OK;
    }
    return DISP_E_MEMBERNOTFOUND;
}

static IDispatchVtbl DispVtbl =
{
    Disp_QueryInterface, (void *)Static_AddRef, (void *)Static_Release, Disp_GetTypeInfoCount, Disp_GetTypeInfo,
    Disp_GetIDsOfNames, Disp_Invoke
};

static HRESULT WINAPI Container_QueryInterface(IConnectionPointContainer *iface, REFIID riid, void **ppv)
{
    return Object_Query(CONTAINING_RECORD(iface, OBJECT, IConnectionPointContainer_iface), riid, ppv);
}

static HRESULT WINAPI Container_EnumConnectionPoints(IConnectionPointContainer *iface, IEnumConnectionPoints **ret)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Container_FindConnectionPoint(IConnectionPointContainer *iface, REFIID riid, IConnectionPoint **ret)
{
    OBJECT *Object = CONTAINING_RECORD(iface, OBJECT, IConnectionPointContainer_iface);

    ok(IsEqualGUID(riid, &IID_TestEvents), "Asked for another interface\n");
    if (!IsEqualGUID(riid, &IID_TestEvents))
        return CONNECT_E_NOCONNECTION;
    *ret = &Object->IConnectionPoint_iface;
    return S_OK;
}

static IConnectionPointContainerVtbl ContainerVtbl =
{
    Container_QueryInterface, (void *)Static_AddRef, (void *)Static_Release, Container_EnumConnectionPoints,
    Container_FindConnectionPoint
};

static HRESULT WINAPI Point_QueryInterface(IConnectionPoint *iface, REFIID riid, void **ppv) { *ppv = NULL; return E_NOINTERFACE; }
static HRESULT WINAPI Point_GetConnectionInterface(IConnectionPoint *iface, IID *iid) { *iid = IID_TestEvents; return S_OK; }
static HRESULT WINAPI Point_GetConnectionPointContainer(IConnectionPoint *iface, IConnectionPointContainer **ret) { return E_NOTIMPL; }
static HRESULT WINAPI Point_EnumConnections(IConnectionPoint *iface, IEnumConnections **ret) { return E_NOTIMPL; }

static HRESULT WINAPI Point_Advise(IConnectionPoint *iface, IUnknown *unk, DWORD *cookie)
{
    OBJECT *Object = CONTAINING_RECORD(iface, OBJECT, IConnectionPoint_iface);

    ok(!Object->Sink, "%ls is connected already\n", Object->Name);
    ok_hex(IUnknown_QueryInterface(unk, &IID_TestEvents, (void **)&Object->Sink), S_OK);
    Object->Advised++;
    *cookie = 77;
    return S_OK;
}

static HRESULT WINAPI Point_Unadvise(IConnectionPoint *iface, DWORD cookie)
{
    OBJECT *Object = CONTAINING_RECORD(iface, OBJECT, IConnectionPoint_iface);

    ok_int(cookie, 77);
    if (Object->Sink)
        IDispatch_Release(Object->Sink);
    Object->Sink = NULL;
    return S_OK;
}

static IConnectionPointVtbl PointVtbl =
{
    Point_QueryInterface, (void *)Static_AddRef, (void *)Static_Release, Point_GetConnectionInterface,
    Point_GetConnectionPointContainer, Point_Advise, Point_Unadvise, Point_EnumConnections
};

static HRESULT WINAPI Info_QueryInterface(IProvideClassInfo *iface, REFIID riid, void **ppv)
{
    return Object_Query(CONTAINING_RECORD(iface, OBJECT, IProvideClassInfo_iface), riid, ppv);
}

static HRESULT WINAPI Info_GetClassInfo(IProvideClassInfo *iface, ITypeInfo **ret)
{
    *ret = ClassInfo;
    ITypeInfo_AddRef(ClassInfo);
    return S_OK;
}

static IProvideClassInfoVtbl InfoVtbl =
{
    Info_QueryInterface, (void *)Static_AddRef, (void *)Static_Release, Info_GetClassInfo
};

static void InitObject(OBJECT *Object, LPCWSTR Name)
{
    memset(Object, 0, sizeof(*Object));
    Object->IDispatch_iface.lpVtbl = &DispVtbl;
    Object->IConnectionPointContainer_iface.lpVtbl = &ContainerVtbl;
    Object->IConnectionPoint_iface.lpVtbl = &PointVtbl;
    Object->IProvideClassInfo_iface.lpVtbl = &InfoVtbl;
    Object->Name = Name;
}

static HRESULT WINAPI Site_QueryInterface(IActiveScriptSite *iface, REFIID riid, void **ppv)
{
    *ppv = IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IActiveScriptSite) ? iface : NULL;
    return *ppv ? S_OK : E_NOINTERFACE;
}

static HRESULT WINAPI Site_GetItemInfo(IActiveScriptSite *iface, LPCOLESTR name, DWORD mask, IUnknown **unk, ITypeInfo **ti)
{
    OBJECT *Objects[] = { &Host, &Button, &Player };
    UINT i;

    for (i = 0; i < _countof(Objects); i++)
    {
        if (!wcscmp(name, Objects[i]->Name))
        {
            ok_hex(mask, SCRIPTINFO_IUNKNOWN);
            *unk = (IUnknown *)&Objects[i]->IDispatch_iface;
            return S_OK;
        }
    }
    return TYPE_E_ELEMENTNOTFOUND;
}

static HRESULT WINAPI Site_OnScriptError(IActiveScriptSite *iface, IActiveScriptError *error)
{
    strcat(Log, "[error]");
    return S_OK;
}

static HRESULT WINAPI Site_GetLCID(IActiveScriptSite *iface, LCID *plcid) { return E_NOTIMPL; }
static HRESULT WINAPI Site_GetDocVersionString(IActiveScriptSite *iface, BSTR *version) { return E_NOTIMPL; }
static HRESULT WINAPI Site_OnScriptTerminate(IActiveScriptSite *iface, const VARIANT *result, const EXCEPINFO *ei) { return S_OK; }
static HRESULT WINAPI Site_OnStateChange(IActiveScriptSite *iface, SCRIPTSTATE state) { return S_OK; }
static HRESULT WINAPI Site_OnEnterScript(IActiveScriptSite *iface) { return S_OK; }
static HRESULT WINAPI Site_OnLeaveScript(IActiveScriptSite *iface) { return S_OK; }

static IActiveScriptSiteVtbl SiteVtbl =
{
    Site_QueryInterface, (void *)Static_AddRef, (void *)Static_Release, Site_GetLCID, Site_GetItemInfo,
    Site_GetDocVersionString, Site_OnScriptTerminate, Site_OnStateChange, Site_OnScriptError, Site_OnEnterScript,
    Site_OnLeaveScript
};

static IActiveScriptSite Site = { &SiteVtbl };

static BOOL CreateClassInfo(void)
{
    static OLECHAR Click[] = L"onclick", Change[] = L"change", NewValue[] = L"NewValue", Old[] = L"Old";
    static OLECHAR LibName[] = L"EventTest", EventsName[] = L"Events", ClassName[] = L"Object";
    OLECHAR *ClickNames[] = { Click }, *ChangeNames[] = { Change, NewValue, Old };
    ICreateTypeLib2 *Lib;
    ICreateTypeInfo *Events, *Class;
    ITypeInfo *EventsInfo, *Dispatch;
    ITypeLib *StdOle;
    WCHAR Path[MAX_PATH];
    ELEMDESC Params[2] = {{{0}}};
    FUNCDESC Func = {0};
    HREFTYPE Ref;

    GetTempPathW(_countof(Path) - 20, Path);
    wcscat(Path, L"EventScriptlet.tlb");
    if (FAILED(CreateTypeLib2(sizeof(void *) == 8 ? SYS_WIN64 : SYS_WIN32, Path, &Lib)) ||
        FAILED(LoadTypeLib(L"stdole2.tlb", &StdOle)) ||
        FAILED(ITypeLib_GetTypeInfoOfGuid(StdOle, &IID_IDispatch, &Dispatch)))
    {
        return FALSE;
    }
    ICreateTypeLib2_SetGuid(Lib, &LIBID_Test);
    ICreateTypeLib2_SetName(Lib, LibName);

    ok_hex(ICreateTypeLib2_CreateTypeInfo(Lib, EventsName, TKIND_DISPATCH, &Events), S_OK);
    ICreateTypeInfo_SetGuid(Events, &IID_TestEvents);
    ICreateTypeInfo_SetTypeFlags(Events, TYPEFLAG_FDISPATCHABLE);
    ok_hex(ICreateTypeInfo_AddRefTypeInfo(Events, Dispatch, &Ref), S_OK);
    ok_hex(ICreateTypeInfo_AddImplType(Events, 0, Ref), S_OK);
    Params[0].tdesc.vt = Params[1].tdesc.vt = VT_VARIANT;
    Func.funckind = FUNC_DISPATCH;
    Func.invkind = INVOKE_FUNC;
    Func.callconv = CC_STDCALL;
    Func.elemdescFunc.tdesc.vt = VT_VOID;
    Func.memid = ID_CLICK;
    ok_hex(ICreateTypeInfo_AddFuncDesc(Events, 0, &Func), S_OK);
    ok_hex(ICreateTypeInfo_SetFuncAndParamNames(Events, 0, ClickNames, 1), S_OK);
    Func.memid = ID_CHANGE;
    Func.cParams = 2;
    Func.lprgelemdescParam = Params;
    ok_hex(ICreateTypeInfo_AddFuncDesc(Events, 1, &Func), S_OK);
    ok_hex(ICreateTypeInfo_SetFuncAndParamNames(Events, 1, ChangeNames, 3), S_OK);
    ok_hex(ICreateTypeInfo_LayOut(Events), S_OK);

    ok_hex(ICreateTypeLib2_CreateTypeInfo(Lib, ClassName, TKIND_COCLASS, &Class), S_OK);
    ICreateTypeInfo_SetGuid(Class, &CLSID_TestObject);
    ok_hex(ICreateTypeInfo_QueryInterface(Events, &IID_ITypeInfo, (void **)&EventsInfo), S_OK);
    ok_hex(ICreateTypeInfo_AddRefTypeInfo(Class, Dispatch, &Ref), S_OK);
    ok_hex(ICreateTypeInfo_AddImplType(Class, 0, Ref), S_OK);
    ok_hex(ICreateTypeInfo_SetImplTypeFlags(Class, 0, IMPLTYPEFLAG_FDEFAULT), S_OK);
    ok_hex(ICreateTypeInfo_AddRefTypeInfo(Class, EventsInfo, &Ref), S_OK);
    ok_hex(ICreateTypeInfo_AddImplType(Class, 1, Ref), S_OK);
    ok_hex(ICreateTypeInfo_SetImplTypeFlags(Class, 1, IMPLTYPEFLAG_FDEFAULT | IMPLTYPEFLAG_FSOURCE), S_OK);
    ok_hex(ICreateTypeInfo_LayOut(Class), S_OK);
    ok_hex(ICreateTypeInfo_QueryInterface(Class, &IID_ITypeInfo, (void **)&ClassInfo), S_OK);

    ITypeInfo_Release(EventsInfo);
    ITypeInfo_Release(Dispatch);
    ITypeLib_Release(StdOle);
    ICreateTypeInfo_Release(Events);
    ICreateTypeInfo_Release(Class);
    ICreateTypeLib2_Release(Lib);
    return ClassInfo != NULL;
}

static BOOL OpenScript(void)
{
    HRESULT hr;

    InitObject(&Host, L"host");
    InitObject(&Button, L"button");
    InitObject(&Player, L"player");
    InitObject(&Child, L"child");
    Log[0] = 0;

    hr = CoCreateInstance(&CLSID_JScriptTest, NULL, CLSCTX_INPROC_SERVER, &IID_IActiveScript, (void **)&Script);
    if (FAILED(hr))
    {
        skip("No JScript engine: %lx\n", hr);
        return FALSE;
    }
    ok_hex(IActiveScript_QueryInterface(Script, &IID_IActiveScriptParse, (void **)&Parse), S_OK);
    ok_hex(IActiveScriptParse_InitNew(Parse), S_OK);
    ok_hex(IActiveScript_SetScriptSite(Script, &Site), S_OK);
    ok_hex(IActiveScript_AddNamedItem(Script, L"host", SCRIPTITEM_ISVISIBLE | SCRIPTITEM_GLOBALMEMBERS), S_OK);
    ok_hex(IActiveScript_AddNamedItem(Script, L"button", SCRIPTITEM_ISVISIBLE | SCRIPTITEM_ISSOURCE), S_OK);
    ok_hex(IActiveScript_AddNamedItem(Script, L"player", SCRIPTITEM_ISVISIBLE | SCRIPTITEM_ISSOURCE), S_OK);
    return TRUE;
}

static void CloseScript(void)
{
    ok_hex(IActiveScript_Close(Script), S_OK);
    ok(!Button.Sink && !Player.Sink && !Child.Sink, "Still connected\n");
    IActiveScriptParse_Release(Parse);
    ok_int(IActiveScript_Release(Script), 0);
}

static HRESULT Add(LPCWSTR Item, LPCWSTR SubItem, LPCWSTR Event, LPCWSTR Code)
{
    BSTR Name = (BSTR)(ULONG_PTR)0xdeadbeef;
    EXCEPINFO ei = {0};
    HRESULT hr;

    hr = IActiveScriptParse_AddScriptlet(Parse, NULL, Code, Item, SubItem, Event, NULL, 0, 0, SCRIPTTEXT_ISPERSISTENT,
                                         &Name, &ei);
    ok(!Name, "Name is %p\n", Name);
    return hr;
}

static void Run(LPCWSTR Code)
{
    EXCEPINFO ei = {0};

    ok_hex(IActiveScriptParse_ParseScriptText(Parse, Code, NULL, NULL, NULL, 0, 0, SCRIPTTEXT_ISVISIBLE, NULL, &ei), S_OK);
}

#define Fire(Object, Id, Count, Expected, ExpectedLog) Fire_(__LINE__, Object, Id, Count, Expected, ExpectedLog, NULL)
static void Fire_(int Line, OBJECT *Object, DISPID Id, UINT Count, HRESULT Expected, const char *ExpectedLog, VARIANT *Result)
{
    VARIANT Args[2];
    DISPPARAMS Params = { Args, NULL, Count, 0 };
    EXCEPINFO ei = {0};
    HRESULT hr;

    ok_(__FILE__, Line)(Object->Sink != NULL, "%ls is not connected\n", Object->Name);
    if (!Object->Sink)
        return;

    /* The first argument comes last */
    V_VT(&Args[0]) = V_VT(&Args[1]) = VT_I4;
    V_I4(&Args[0]) = 5 + Count - 1;
    V_I4(&Args[1]) = 5;
    Log[0] = 0;
    hr = IDispatch_Invoke(Object->Sink, Id, &IID_NoneTest, 0, DISPATCH_METHOD, &Params, Result, &ei, NULL);
    ok_(__FILE__, Line)(hr == Expected, "Returned %lx, expected %lx\n", hr, Expected);
    ok_(__FILE__, Line)(!strcmp(Log, ExpectedLog), "Got %s, expected %s\n", Log, ExpectedLog);
}

static void Test_Scriptlets(void)
{
    VARIANT Result;

    if (!OpenScript())
        return;

    Run(L"var global = 3; function call() { log('called'); }");
    ok_hex(Add(L"button", NULL, L"onclick", L"log('replaced')"), S_OK);
    ok_hex(Add(L"button", NULL, L"OnClick",
               L"log(global + ' ' + (this === button) + ' ' + arguments.length); call(); return 9;"), S_OK);
    ok_hex(Add(L"player", NULL, L"change(NewValue)", L"log(NewValue + ' ' + arguments.length)"), S_OK);
    ok_hex(Add(L"player", NULL, L"onclick", L"value = value + 1; log(value + ' ' + button.value)"), S_OK);
    ok_hex(Add(L"player", NULL, L"nosuchevent", L"log('never')"), S_OK);

    ok_hex(IActiveScript_SetScriptState(Script, SCRIPTSTATE_STARTED), S_OK);
    ok(!Button.Sink && !Player.Sink, "Connected too early\n");
    ok_hex(IActiveScript_SetScriptState(Script, SCRIPTSTATE_CONNECTED), S_OK);
    ok_int(Button.Advised, 1);
    ok_int(Player.Advised, 1);
    ok_int(Host.Advised, 0);

    Fire(&Button, ID_CLICK, 0, S_OK, "[3 true 0][called]");
    /* What the handler returns is lost */
    V_VT(&Result) = VT_I4;
    V_I4(&Result) = 1;
    Fire_(__LINE__, &Button, ID_CLICK, 0, S_OK, "[3 true 0][called]", &Result);
    ok_int(V_VT(&Result), VT_EMPTY);
    Fire(&Button, ID_CHANGE, 1, DISP_E_MEMBERNOTFOUND, "");
    Fire(&Button, 999, 0, DISP_E_MEMBERNOTFOUND, "");

    Fire(&Player, ID_CHANGE, 1, S_OK, "[5 1]");
    Fire(&Player, ID_CHANGE, 2, S_OK, "[5 2]");
    Fire(&Player, ID_CHANGE, 0, S_OK, "[undefined 0]");

    /* The members of the object need no prefix */
    Player.Value = 7;
    Button.Value = 20;
    Fire(&Player, ID_CLICK, 0, S_OK, "[8 20]");
    ok_int(Player.Value, 8);

    /* Handlers for objects which are connected already */
    ok_hex(Add(L"button", NULL, L"change", L"log('late ' + arguments[0] + arguments[1])"), S_OK);
    Fire(&Button, ID_CHANGE, 2, S_OK, "[late 56]");
    ok_hex(Add(L"button", NULL, L"onclick", L"log('new')"), S_OK);
    Fire(&Button, ID_CLICK, 0, S_OK, "[new]");
    ok_int(Button.Advised, 1);

    ok_hex(Add(L"button", NULL, L"change", L"nosuchfunction()"), S_OK);
    Fire(&Button, ID_CHANGE, 1, SCRIPT_E_REPORTED, "[error]");

    ok_hex(IActiveScript_SetScriptState(Script, SCRIPTSTATE_DISCONNECTED), S_OK);
    Fire(&Button, ID_CLICK, 0, S_OK, "");
    ok_hex(IActiveScript_SetScriptState(Script, SCRIPTSTATE_CONNECTED), S_OK);
    Fire(&Button, ID_CLICK, 0, S_OK, "[new]");
    ok_int(Button.Advised, 1);

    CloseScript();
}

static void Test_Connected(void)
{
    if (!OpenScript())
        return;

    ok_hex(IActiveScript_SetScriptState(Script, SCRIPTSTATE_CONNECTED), S_OK);

    ok_hex(Add(L"player", L"child", L"onclick", L"log('child ' + value)"), S_OK);
    ok(!Player.Sink, "The parent is connected\n");
    Child.Value = 4;
    Fire(&Child, ID_CLICK, 0, S_OK, "[child 4]");

    Run(L"function button::onclick() { log('member'); }");
    Fire(&Button, ID_CLICK, 0, S_OK, "[member]");

    /* Without a description of its events an object is left alone */
    Player.NoClassInfo = TRUE;
    ok_hex(Add(L"player", NULL, L"onclick", L"log('never')"), S_OK);
    ok(!Player.Sink, "Connected without class information\n");

    CloseScript();
}

static void Test_Errors(void)
{
    if (!OpenScript())
        return;

    ok_hex(Add(NULL, NULL, L"onclick", L"log(1)"), E_POINTER);
    ok_hex(Add(L"nosuchitem", NULL, L"onclick", L"log(1)"), E_INVALIDARG);
    ok_int((int)strlen(Log), 0);
    ok_hex(Add(L"button", NULL, L"onclick", L"syntax error here("), SCRIPT_E_REPORTED);
    ok(!strcmp(Log, "[error]"), "Got %s\n", Log);
    ok_hex(IActiveScript_SetScriptState(Script, SCRIPTSTATE_CONNECTED), S_OK);
    ok(!Button.Sink, "Connected without a handler\n");

    CloseScript();
}

START_TEST(EventScriptlet)
{
    CoInitialize(NULL);
    if (CreateClassInfo())
    {
        Test_Scriptlets();
        Test_Connected();
        Test_Errors();
        ITypeInfo_Release(ClassInfo);
    }
    else
    {
        skip("Could not describe the events\n");
    }
    CoUninitialize();
}
