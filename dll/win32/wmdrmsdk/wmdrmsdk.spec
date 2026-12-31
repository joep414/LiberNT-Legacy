@ stdcall -private DllCanUnloadNow()
@ stdcall -private DllGetClassObject(ptr ptr ptr)
@ stdcall -private DllRegisterServer() DllCanUnloadNow
@ stdcall -private DllUnregisterServer() DllCanUnloadNow
@ stdcall MFWMDRMOutputTrustAuthority_CreateInstance(ptr) WMDRMCreateProvider
@ stdcall WMDRMCreateProvider(ptr)
@ stdcall WMDRMShutdown() WMDRMStartup
@ stdcall WMDRMStartup()
@ stdcall _WMDRMCreateProvider(ptr) WMDRMCreateProvider
