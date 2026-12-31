/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A printed job plays the print sound of the user who submitted it; a cancelled or failed one is silent
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "eventsounds.h"

#define ERROR_SUCCESS 0
#define ERROR_INVALID_PARAMETER 87
#define ERROR_INVALID_HANDLE 6
#define PRINTER_ATTRIBUTE_DIRECT 2
#define PRINTER_CHANGE_SET_JOB 0x200
#define NOTIFY_JOB_STATUS 1
#define JOB_CONTROL_CANCEL 3
#define JOB_CONTROL_DELETE 5
#define JOB_CONTROL_SENT_TO_PRINTER 6
#define JOB_STATUS_ERROR 0x2
#define JOB_STATUS_DELETING 0x4
#define JOB_STATUS_PRINTING 0x10
#define JOB_STATUS_OFFLINE 0x20
#define JOB_STATUS_PAPEROUT 0x40
#define TOKEN_IMPERSONATE 4
#define TOKEN_QUERY 8
#define USER_TOKEN ((HANDLE)0x10)
#define CALLER_TOKEN ((HANDLE)0x20)

typedef enum { HandleType_Port, HandleType_Printer } HANDLE_TYPE;
typedef struct { BOOL (*pfnControlPrintProcessor)(HANDLE, DWORD); } LOCAL_PRINT_PROCESSOR;
typedef struct { DWORD dwAttributes; } LOCAL_PRINTER, *PLOCAL_PRINTER;
typedef struct
{
    DWORD dwJobID, dwStatus;
    HANDLE hPrintProcessor, hUserToken;
    PLOCAL_PRINTER pPrinter;
    LOCAL_PRINT_PROCESSOR *pPrintProcessor;
} LOCAL_JOB, *PLOCAL_JOB;
typedef struct { PLOCAL_PRINTER pPrinter; } LOCAL_PRINTER_HANDLE, *PLOCAL_PRINTER_HANDLE;
typedef struct { HANDLE_TYPE HandleType; void *pSpecificHandle; } LOCAL_HANDLE, *PLOCAL_HANDLE;
typedef void *PJOB_INFO_1W, *PJOB_INFO_2W;

static struct JOB_LIST { PLOCAL_JOB Job; operator PLOCAL_JOB() { return Job; } } GlobalJobList;
static HANDLE ThreadToken;
static int Tokens, Freed;

struct ANY_POINTER { void *Value; template<class T> operator T *() { return (T *)Value; } };
static ANY_POINTER LookupElementSkiplist(JOB_LIST *List, DWORD *Id, void *Index) { return { List->Job }; }
static DWORD _LocalSetJobLevel1(PLOCAL_PRINTER_HANDLE, PLOCAL_JOB, PJOB_INFO_1W, PDWORD) { return ERROR_SUCCESS; }
static DWORD _LocalSetJobLevel2(PLOCAL_PRINTER_HANDLE, PLOCAL_JOB, PJOB_INFO_2W, PDWORD) { return ERROR_SUCCESS; }
static void NotifyChange(DWORD, PLOCAL_PRINTER, DWORD, PLOCAL_JOB, DWORD) { }
static DWORD GetJobFilePath(PCWSTR Extension, DWORD Id, PWSTR Path) { Path[0] = 0; return 0; }
static BOOL WriteJobShadowFile(PWSTR Path, PLOCAL_JOB Job) { return TRUE; }
static void FreeJob(PLOCAL_JOB Job) { Freed++; }
static void SetLastError(DWORD Error) { }
static __attribute__((unused)) HANDLE GetCurrentThread() { return NULL; }

static __attribute__((unused)) BOOL OpenThreadToken(HANDLE Thread, DWORD Access, BOOL AsSelf, HANDLE *Token)
{
    *Token = ThreadToken;
    Tokens += !!ThreadToken;
    return ThreadToken != NULL;
}

static __attribute__((unused)) BOOL ImpersonateLoggedOnUser(HANDLE Token) { ThreadToken = Token; return TRUE; }
static __attribute__((unused)) BOOL SetThreadToken(HANDLE *Thread, HANDLE Token) { ThreadToken = Token; return TRUE; }
static __attribute__((unused)) BOOL CloseHandle(HANDLE Handle) { Tokens--; return TRUE; }

#define PlaySoundW(Name, Module, Flags) \
    (HOST_CHECK_MSG(ThreadToken == USER_TOKEN, "the sound was not looked up for the user"), PlaySoundW(Name, Module, Flags))
#undef HOST_CHECK_MSG
#define HOST_CHECK_MSG(e, ...) (HostChecks++, (e) ? (void)0 : (HostCheckFailures++, fprintf(stderr, __VA_ARGS__), (void)fputc('\n', stderr)))

#include "print.inc"

static void Finish(const char *What, HANDLE UserToken, DWORD Status, HANDLE Caller, DWORD Command, PCWSTR Expected)
{
    LOCAL_PRINTER Printer = { 0 };
    LOCAL_JOB Job = { 1, Status, NULL, UserToken, &Printer, NULL };
    LOCAL_PRINTER_HANDLE Specific = { &Printer };
    LOCAL_HANDLE Handle = { HandleType_Printer, &Specific };

    GlobalJobList.Job = &Job;
    ThreadToken = Caller;
    Freed = 0;
    LocalSetJob(&Handle, 1, 0, NULL, Command);
    Expect(What, Expected);
    HOST_CHECK_MSG(ThreadToken == Caller && !Tokens, "%s: the caller's identity was not restored", What);
    HOST_CHECK_MSG(Freed == (Command == JOB_CONTROL_SENT_TO_PRINTER), "%s: freed %d times", What, Freed);
}

int main()
{
    const DWORD Printing = JOB_STATUS_PRINTING, Sent = JOB_CONTROL_SENT_TO_PRINTER;

    Finish("printed", USER_TOKEN, Printing, NULL, Sent, L"PrintComplete");
    Finish("printed, reported by an impersonating thread", USER_TOKEN, Printing, CALLER_TOKEN, Sent, L"PrintComplete");
    Finish("cancel", USER_TOKEN, Printing, NULL, JOB_CONTROL_CANCEL, L"");
    Finish("cancelled while printing", USER_TOKEN, Printing | JOB_STATUS_DELETING, NULL, Sent, L"");
    Finish("printer error", USER_TOKEN, Printing | JOB_STATUS_ERROR, NULL, Sent, L"");
    Finish("out of paper", USER_TOKEN, Printing | JOB_STATUS_PAPEROUT, NULL, Sent, L"");
    Finish("job left from before a restart", NULL, Printing, NULL, Sent, L"");
    return HOST_CHECK_DONE();
}
