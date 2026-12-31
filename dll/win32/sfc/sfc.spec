1 stdcall -noname SfcInitProt(long long long long ptr wstr wstr) sfc_os.SfcInitProt
2 stdcall -noname SfcTerminateWatcherThread() sfc_os.SfcTerminateWatcherThread
3 stdcall -noname SfcConnectToServer(wstr) sfc_os.SfcConnectToServer
4 stdcall -noname SfcClose(ptr) sfc_os.SfcClose
5 stdcall -noname SfcFileException(ptr wstr long) sfc_os.SfcFileException
6 stdcall -noname SfcInitiateScan(ptr long) sfc_os.SfcInitiateScan
7 stdcall -noname SfcInstallProtectedFiles(ptr ptr long wstr wstr wstr ptr) sfc_os.SfcInstallProtectedFiles
8 stdcall -noname SfpInstallCatalog(str str ptr) sfc_os.SfpInstallCatalog
9 stdcall -noname SfpDeleteCatalog(str ptr) sfc_os.SfpDeleteCatalog
@ stdcall SRSetRestorePoint(ptr ptr) SRSetRestorePointA
@ stdcall SRSetRestorePointA(ptr ptr)
@ stdcall SRSetRestorePointW(ptr ptr)
@ stdcall SfcGetNextProtectedFile(ptr ptr) sfc_os.SfcGetNextProtectedFile
@ stdcall SfcIsFileProtected(ptr wstr) sfc_os.SfcIsFileProtected
@ stdcall SfcIsKeyProtected(long wstr long) sfc_os.SfcIsKeyProtected
@ stdcall SfpVerifyFile(str str long)
