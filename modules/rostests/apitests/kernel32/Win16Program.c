/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     16-bit Windows programs run on 32-bit systems
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#if defined(_M_IX86) && defined(__GNUC__)

#define WOW_KEY         L"System\\CurrentControlSet\\Control\\WOW"
#define POLICY_VALUE    L"DisallowedPolicyDefault"

#define NE_OFFSET       0x40
#define SECTOR_SHIFT    9
#define STACK_SIZE      0x2000
#define HEAP_SIZE       0x400

#define EXIT_CODE       42
#define MAX_RESULTS     40

#define MODULE_KERNEL   1
#define MODULE_USER     2
#define MODULE_GDI      3

typedef struct _FAR_CALL
{
    ULONG Offset;
    WORD Module;
    WORD Ordinal;
} FAR_CALL;

typedef struct _PROGRAM
{
    PCSTR Name;
    const BYTE *Code;
    const BYTE *CodeEnd;
    const BYTE *Data;
    const BYTE *DataEnd;
    const FAR_CALL *Calls;
    const FAR_CALL *CallsEnd;
} PROGRAM;

asm(
    ".macro begin_program name\n"
    "    .section .rdata$ne\\name, \"dr\"\n"
    "    .globl _\\name\\()_calls\n"
    "_\\name\\()_calls:\n"
    "    .section .rdata$dt\\name, \"dr\"\n"
    "    .globl _\\name\\()_data\n"
    "_\\name\\()_data:\n"
    "    .space 2 * 40\n"
    "    .section .rdata$cd\\name, \"dr\"\n"
    "    .globl _\\name\\()_code\n"
    "_\\name\\()_code:\n"
    "    .code16\n"
    ".endm\n"

    ".macro end_program name\n"
    "    .code32\n"
    "    .globl _\\name\\()_code_end\n"
    "_\\name\\()_code_end:\n"
    "    .section .rdata$ne\\name, \"dr\"\n"
    "    .globl _\\name\\()_calls_end\n"
    "_\\name\\()_calls_end:\n"
    "    .section .rdata$dt\\name, \"dr\"\n"
    "    .globl _\\name\\()_data_end\n"
    "_\\name\\()_data_end:\n"
    "    .text\n"
    ".endm\n"

    ".macro farcall name, module, ordinal\n"
    "    .byte 0x9A\n"
    "771:\n"
    "    .word 0xFFFF, 0\n"
    "    .pushsection .rdata$ne\\name, \"dr\"\n"
    "    .long 771b - _\\name\\()_code\n"
    "    .word \\module, \\ordinal\n"
    "    .popsection\n"
    ".endm\n"

    ".macro result index\n"
    "    movw %ax, 2 * \\index\n"
    ".endm\n"

    /* InitTask, WaitEvent and InitApp, and then the arguments are at argseg:argoff */
    ".macro startup name\n"
    "    farcall \\name, 1, 91\n"
    "    result 0\n"
    "    movw %di, instance_\\name - _\\name\\()_data\n"
    "    movw %es, argseg_\\name - _\\name\\()_data\n"
    "    movw %bx, argoff_\\name - _\\name\\()_data\n"
    "    pushw $0\n"
    "    farcall \\name, 1, 30\n"
    "    pushw %di\n"
    "    farcall \\name, 2, 5\n"
    "    result 1\n"
    ".endm\n"

    /* Writes the results to the file named by the arguments and exits with code 42 */
    ".macro finish name\n"
    "    pushw argseg_\\name - _\\name\\()_data\n"
    "    pushw argoff_\\name - _\\name\\()_data\n"
    "    pushw $0\n"
    "    farcall \\name, 1, 83\n"
    "    movw %ax, %si\n"
    "    pushw %si\n"
    "    pushw %ds\n"
    "    pushw $0\n"
    "    pushw $80\n"
    "    farcall \\name, 1, 86\n"
    "    pushw %si\n"
    "    farcall \\name, 1, 81\n"
    "    movw $0x4C2A, %ax\n"
    "    int $0x21\n"
    ".endm\n"
);

/* Memory, files, DOS calls and exports with a fixed value */
asm(
    "begin_program ne_kernel\n"
    "    startup ne_kernel\n"

    "    farcall ne_kernel, 1, 3\n"             /* GetVersion */
    "    result 2\n"
    "    movb $0x30, %ah\n"                     /* DOS version */
    "    int $0x21\n"
    "    result 3\n"

    "    pushw $2\n"                            /* GlobalAlloc(GMEM_MOVEABLE, 0x18000) */
    "    pushw $1\n"
    "    pushw $0x8000\n"
    "    farcall ne_kernel, 1, 15\n"
    "    result 4\n"
    "    movw %ax, %si\n"
    "    pushw %si\n"
    "    farcall ne_kernel, 1, 20\n"            /* GlobalSize */
    "    movw %dx, %ax\n"
    "    result 5\n"
    "    pushw %si\n"
    "    farcall ne_kernel, 1, 18\n"            /* GlobalLock */
    "    movw %dx, %es\n"
    "    movw %ax, %bx\n"
    "    movw $0x1234, %es:(%bx)\n"
    "    addw $8, %dx\n"                        /* the second 64 KB have the next selector */
    "    movw %dx, %es\n"
    "    movw $0x5678, %es:0x7FF0\n"
    "    movw %es:0x7FF0, %ax\n"
    "    result 6\n"
    "    subw $8, %dx\n"
    "    movw %dx, %es\n"
    "    movw %es:(%bx), %ax\n"
    "    result 7\n"
    "    pushw %si\n"
    "    farcall ne_kernel, 1, 19\n"            /* GlobalUnlock */
    "    pushw %si\n"
    "    farcall ne_kernel, 1, 17\n"            /* GlobalFree */
    "    result 8\n"

    "    pushw %ds\n"                           /* GetModuleHandle("KERNEL") */
    "    pushw $(kernel_name - _ne_kernel_data)\n"
    "    farcall ne_kernel, 1, 47\n"
    "    result 9\n"
    "    pushw %ax\n"                           /* GetProcAddress(kernel, "GetVersion") */
    "    pushw %ds\n"
    "    pushw $(version_name - _ne_kernel_data)\n"
    "    farcall ne_kernel, 1, 50\n"
    "    movw %ax, function - _ne_kernel_data\n"
    "    movw %dx, function + 2 - _ne_kernel_data\n"
    "    lcallw *function - _ne_kernel_data\n"
    "    result 10\n"

    "    movb $0x3D, %ah\n"                     /* DOS open of a file that does not exist sets carry */
    "    xorb %al, %al\n"
    "    movw $(no_file - _ne_kernel_data), %dx\n"
    "    int $0x21\n"
    "    sbbw %cx, %cx\n"
    "    result 11\n"
    "    movw %cx, %ax\n"
    "    result 12\n"

    "    pushl $0x12345678\n"                   /* 32-bit registers survive calls into the system */
    "    popl %esi\n"
    "    farcall ne_kernel, 1, 3\n"
    "    movl %esi, %eax\n"
    "    shrl $16, %eax\n"
    "    result 13\n"

    "    pushw %ds\n"                           /* the heap list of TOOLHELP has only blocks that exist */
    "    pushw $(toolhelp_name - _ne_kernel_data)\n"
    "    farcall ne_kernel, 1, 95\n"            /* LoadLibrary */
    "    result 14\n"
    "    movw %ax, %si\n"
    ".irp name, first_name, next_name\n"
    "    pushw %si\n"
    "    pushw %ds\n"
    "    pushw $(\\name - _ne_kernel_data)\n"
    "    farcall ne_kernel, 1, 50\n"
    "    movw %ax, function - _ne_kernel_data\n"
    "    movw %dx, function + 2 - _ne_kernel_data\n"
    "    movw $32, heap_entry - _ne_kernel_data\n"
    "1:\n"
    "    pushw %ds\n"
    "    pushw $(heap_entry - _ne_kernel_data)\n"
    "    pushw $0\n"
    "    lcallw *function - _ne_kernel_data\n"
    "    testw %ax, %ax\n"
    "    jz 3f\n"
    "    incw 2 * 15\n"
    "    cmpl $0, heap_entry + 8 - _ne_kernel_data\n"
    "    jne 2f\n"
    "    incw 2 * 16\n"
    "2:\n"
    "    cmpw $1, 2 * 15\n"
    "    ja 1b\n"
    "3:\n"
    ".endr\n"
    "    pushw %si\n"
    "    farcall ne_kernel, 1, 96\n"            /* FreeLibrary */

    "    pushw %ds\n"                           /* a limit of 4 GB ends with the memory of the program */
    "    farcall ne_kernel, 1, 175\n"           /* AllocSelector */
    "    movw %ax, %bx\n"
    "    movw $0xFFFF, %cx\n"
    "    movw %cx, %dx\n"
    "    movw $8, %ax\n"
    "    int $0x31\n"
    "    lsll %ebx, %eax\n"
    "    shrl $16, %eax\n"
    "    result 17\n"
    "    pushw %bx\n"
    "    farcall ne_kernel, 1, 176\n"           /* FreeSelector */
    "    finish ne_kernel\n"

    "    .pushsection .rdata$dtne_kernel, \"dr\"\n"
    "instance_ne_kernel: .word 0\n"
    "argseg_ne_kernel: .word 0\n"
    "argoff_ne_kernel: .word 0\n"
    "function: .long 0\n"
    "heap_entry: .space 32\n"
    "toolhelp_name: .asciz \"TOOLHELP.DLL\"\n"
    "first_name: .asciz \"GLOBALFIRST\"\n"
    "next_name: .asciz \"GLOBALNEXT\"\n"
    "kernel_name: .asciz \"KERNEL\"\n"
    "version_name: .asciz \"GETVERSION\"\n"
    "no_file: .asciz \"C:\\\\nofile.xyz\"\n"
    "    .popsection\n"
    "end_program ne_kernel\n"
);

/* A window with 16-bit and system window procedures, 16-bit control messages, a dialog and a message loop */
asm(
    "begin_program ne_window\n"
    "    startup ne_window\n"

    "    movw %cs, class_proc + 2 - _ne_window_data\n"
    "    movw instance_ne_window - _ne_window_data, %ax\n"
    "    movw %ax, class_instance - _ne_window_data\n"
    "    movw %ds, class_name_ptr + 2 - _ne_window_data\n"
    "    pushw %ds\n"
    "    pushw $(class - _ne_window_data)\n"
    "    farcall ne_window, 2, 57\n"            /* RegisterClass */
    "    result 2\n"

    "    pushw %ds\n"                           /* CreateWindow, WS_OVERLAPPEDWINDOW | WS_VISIBLE */
    "    pushw $(class_name - _ne_window_data)\n"
    "    pushw %ds\n"
    "    pushw $(title - _ne_window_data)\n"
    "    pushl $0x10CF0000\n"
    "    pushw $50\n"
    "    pushw $60\n"
    "    pushw $300\n"
    "    pushw $200\n"
    "    pushw $0\n"
    "    pushw $0\n"
    "    pushw instance_ne_window - _ne_window_data\n"
    "    pushl $0x00C0FFEE\n"
    "    farcall ne_window, 2, 41\n"
    "    result 3\n"
    "    movw %ax, window - _ne_window_data\n"
    "    pushw %ax\n"                           /* SetWindowPos, HWND_TOPMOST, so that nothing covers the pixels */
    "    pushw $-1\n"
    "    pushl $0\n"
    "    pushl $0\n"
    "    pushw $3\n"
    "    farcall ne_window, 2, 232\n"
    "    pushw window - _ne_window_data\n"
    "    farcall ne_window, 2, 38\n"            /* GetWindowTextLength */
    "    result 4\n"

    ".macro child class, style, id\n"
    "    pushw %ds\n"
    "    pushw $(\\class - _ne_window_data)\n"
    "    pushw %ds\n"
    "    pushw $(title - _ne_window_data)\n"
    "    pushl $(0x50000000 + \\style)\n"
    "    pushw $10\n"
    "    pushw $10\n"
    "    pushw $100\n"
    "    pushw $60\n"
    "    pushw window - _ne_window_data\n"
    "    pushw $\\id\n"
    "    pushw instance_ne_window - _ne_window_data\n"
    "    pushl $0\n"
    "    farcall ne_window, 2, 41\n"
    "    movw %ax, %si\n"
    ".endm\n"
    ".macro send window, message, wparam, lphigh, lplow\n"
    "    pushw \\window\n"
    "    pushw $\\message\n"
    "    pushw $\\wparam\n"
    "    pushw \\lphigh\n"
    "    pushw \\lplow\n"
    "    farcall ne_window, 2, 111\n"
    ".endm\n"

    "    child button, 3, 5\n"                  /* BS_AUTOCHECKBOX */
    "    send %si, 0x401, 1, $0, $0\n"          /* BM_SETCHECK */
    "    send %si, 0x400, 0, $0, $0\n"          /* BM_GETCHECK */
    "    result 5\n"
    "    pushw %si\n"                           /* subclass the button */
    "    pushw $-4\n"
    "    farcall ne_window, 2, 135\n"
    "    movw %ax, old_proc - _ne_window_data\n"
    "    movw %dx, old_proc + 2 - _ne_window_data\n"
    "    pushw %si\n"
    "    pushw $-4\n"
    "    pushw %cs\n"
    "    pushw $(button_proc - _ne_window_code)\n"
    "    farcall ne_window, 2, 136\n"
    "    cmpw old_proc - _ne_window_data, %ax\n"
    "    sete %al\n"
    "    xorb %ah, %ah\n"
    "    result 6\n"
    "    send %si, 0x400, 0, $0, $0\n"
    "    result 7\n"
    "    send %si, 0x7E8, 0, $0, $0\n"
    "    result 8\n"

    "    child listbox, 0, 6\n"
    "    send %si, 0x401, 0, %ds, $(title - _ne_window_data)\n" /* LB_ADDSTRING */
    "    send %si, 0x401, 0, %ds, $(class_name - _ne_window_data)\n"
    "    send %si, 0x40C, 0, $0, $0\n"          /* LB_GETCOUNT */
    "    result 9\n"
    "    send %si, 0x40A, 0, %ds, $(buffer - _ne_window_data)\n" /* LB_GETTEXT */
    "    result 10\n"
    "    movw buffer - _ne_window_data, %ax\n"
    "    result 11\n"

    "    child edit, 0, 7\n"
    "    send %si, 0x401, 0, $5, $2\n"          /* EM_SETSEL */
    "    send %si, 0x400, 0, $0, $0\n"          /* EM_GETSEL */
    "    result 12\n"
    "    movw %dx, %ax\n"
    "    result 13\n"
    "    pushw $13\n"                           /* WM_SETFONT with GetStockObject(SYSTEM_FONT), and WM_GETFONT */
    "    farcall ne_window, 3, 87\n"
    "    movw %ax, %di\n"
    "    pushw %si\n"
    "    pushw $0x30\n"
    "    pushw %di\n"
    "    pushl $0\n"
    "    farcall ne_window, 2, 111\n"
    "    send %si, 0x31, 0, $0, $0\n"
    "    cmpw %di, %ax\n"
    "    sete %al\n"
    "    xorb %ah, %ah\n"
    "    result 31\n"

    "    pushw window - _ne_window_data\n"
    "    farcall ne_window, 2, 66\n"            /* GetDC */
    "    movw %ax, %si\n"
    "    pushw %si\n"
    "    pushw $200\n"
    "    pushw $100\n"
    "    pushl $0x0000FF00\n"
    "    farcall ne_window, 3, 31\n"            /* SetPixel */
    "    pushw %si\n"
    "    pushw $200\n"
    "    pushw $100\n"
    "    farcall ne_window, 3, 83\n"            /* GetPixel */
    "    result 14\n"
    "    pushw $4\n"                            /* FillRect with GetStockObject(BLACK_BRUSH) */
    "    farcall ne_window, 3, 87\n"
    "    result 29\n"
    "    pushw %si\n"
    "    pushw %ds\n"
    "    pushw $(rect - _ne_window_data)\n"
    "    pushw %ax\n"
    "    farcall ne_window, 2, 81\n"
    "    pushw %si\n"
    "    pushw $225\n"
    "    pushw $95\n"
    "    farcall ne_window, 3, 83\n"
    "    result 30\n"
    "    pushw window - _ne_window_data\n"
    "    pushw %si\n"
    "    farcall ne_window, 2, 68\n"            /* ReleaseDC */
    "    pushw %si\n"
    "    pushw $200\n"
    "    pushw $100\n"
    "    farcall ne_window, 3, 83\n"            /* a DC still works right after its release */
    "    result 15\n"

    "    pushw $2\n"                            /* DialogBoxIndirect with a template in global memory */
    "    pushl $(dialog_end - dialog)\n"
    "    farcall ne_window, 1, 15\n"
    "    movw %ax, template - _ne_window_data\n"
    "    pushw %ax\n"
    "    farcall ne_window, 1, 18\n"
    "    movw %dx, %es\n"
    "    movw %ax, %di\n"
    "    movw $(dialog - _ne_window_data), %si\n"
    "    movw $(dialog_end - dialog), %cx\n"
    "    cld\n"
    "    rep movsb\n"
    "    pushw template - _ne_window_data\n"
    "    farcall ne_window, 1, 19\n"
    "    pushw instance_ne_window - _ne_window_data\n"
    "    pushw template - _ne_window_data\n"
    "    pushw window - _ne_window_data\n"
    "    pushw %cs\n"
    "    pushw $(dialog_proc - _ne_window_code)\n"
    "    farcall ne_window, 2, 218\n"
    "    result 16\n"

    "    pushw window - _ne_window_data\n"      /* PostMessage, a message loop, and then DestroyWindow */
    "    pushw $0x464\n"
    "    pushw $7\n"
    "    pushl $0x00080009\n"
    "    farcall ne_window, 2, 110\n"
    "1:\n"
    "    pushw %ds\n"
    "    pushw $(message - _ne_window_data)\n"
    "    pushw $0\n"
    "    pushw $0\n"
    "    pushw $0\n"
    "    farcall ne_window, 2, 108\n"
    "    testw %ax, %ax\n"
    "    jz 2f\n"
    "    pushw %ds\n"
    "    pushw $(message - _ne_window_data)\n"
    "    farcall ne_window, 2, 113\n"
    "    pushw %ds\n"
    "    pushw $(message - _ne_window_data)\n"
    "    farcall ne_window, 2, 114\n"
    "    jmp 1b\n"
    "2:\n"
    "    movw message + 4 - _ne_window_data, %ax\n" /* the exit code in WM_QUIT */
    "    result 17\n"
    "    finish ne_window\n"

    ".macro wndproc_prolog\n"
    "    pushw %bp\n"
    "    movw %sp, %bp\n"
    "    pushw %ds\n"
    "    pushw %si\n"
    "    movw %ss, %cx\n"
    "    movw %cx, %ds\n"
    ".endm\n"
    ".macro wndproc_epilog\n"
    "    popw %si\n"
    "    popw %ds\n"
    "    popw %bp\n"
    "    lretw $10\n"
    ".endm\n"

    "window_proc:\n"
    "    wndproc_prolog\n"
    "    cmpw %cx, %ax\n"                       /* AX must hold the instance handle */
    "    je 1f\n"
    "    incw 2 * 20\n"
    "1:\n"
    "    movw 12(%bp), %ax\n"
    "    cmpw $1, %ax\n"
    "    je 3f\n"
    "    cmpw $2, %ax\n"
    "    je 4f\n"
    "    cmpw $0x464, %ax\n"
    "    je 5f\n"
    "    pushw 14(%bp)\n"
    "    pushw 12(%bp)\n"
    "    pushw 10(%bp)\n"
    "    pushl 6(%bp)\n"
    "    farcall ne_window, 2, 107\n"           /* DefWindowProc */
    "    jmp 9f\n"
    "3:\n"                                      /* WM_CREATE with a CREATESTRUCT */
    "    lesw 6(%bp), %bx\n"
    "    movw %es:(%bx), %ax\n"
    "    result 21\n"
    "    movw %es:4(%bx), %ax\n"
    "    subw instance_ne_window - _ne_window_data, %ax\n"
    "    result 22\n"
    "    movw %es:10(%bx), %ax\n"
    "    result 23\n"
    "    jmp 8f\n"
    "4:\n"                                      /* WM_DESTROY */
    "    pushw $33\n"
    "    farcall ne_window, 2, 6\n"
    "    jmp 8f\n"
    "5:\n"                                      /* the posted message */
    "    movw 10(%bp), %ax\n"
    "    result 24\n"
    "    movw 6(%bp), %ax\n"
    "    result 25\n"
    "    movw 8(%bp), %ax\n"
    "    result 26\n"
    "    pushw 14(%bp)\n"
    "    farcall ne_window, 2, 53\n"
    "8:\n"
    "    xorw %ax, %ax\n"
    "    xorw %dx, %dx\n"
    "9:\n"
    "    wndproc_epilog\n"

    "button_proc:\n"
    "    wndproc_prolog\n"
    "    cmpw $0x7E8, 12(%bp)\n"
    "    jne 1f\n"
    "    movw $0x4321, %ax\n"
    "    xorw %dx, %dx\n"
    "    jmp 2f\n"
    "1:\n"
    "    pushl old_proc - _ne_window_data\n"
    "    pushw 14(%bp)\n"
    "    pushw 12(%bp)\n"
    "    pushw 10(%bp)\n"
    "    pushl 6(%bp)\n"
    "    farcall ne_window, 2, 122\n"           /* CallWindowProc */
    "2:\n"
    "    wndproc_epilog\n"

    "dialog_proc:\n"
    "    wndproc_prolog\n"
    "    cmpw $0x110, 12(%bp)\n"                /* WM_INITDIALOG */
    "    je 1f\n"
    "    cmpw $0x111, 12(%bp)\n"                /* WM_COMMAND */
    "    je 2f\n"
    "    xorw %ax, %ax\n"
    "    jmp 3f\n"
    "1:\n"
    "    incw 2 * 27\n"
    "    pushw 14(%bp)\n"
    "    pushw $0x111\n"
    "    pushw $1\n"
    "    pushl $0\n"
    "    farcall ne_window, 2, 110\n"
    "    movw $1, %ax\n"
    "    jmp 3f\n"
    "2:\n"
    "    movw 10(%bp), %ax\n"
    "    result 28\n"
    "    pushw 14(%bp)\n"
    "    pushw $77\n"
    "    farcall ne_window, 2, 88\n"            /* EndDialog */
    "    movw $1, %ax\n"
    "3:\n"
    "    xorw %dx, %dx\n"
    "    wndproc_epilog\n"

    "    .pushsection .rdata$dtne_window, \"dr\"\n"
    "instance_ne_window: .word 0\n"
    "argseg_ne_window: .word 0\n"
    "argoff_ne_window: .word 0\n"
    "window: .word 0\n"
    "template: .word 0\n"
    "old_proc: .long 0\n"
    "class: .word 3\n"
    "class_proc: .word window_proc - _ne_window_code, 0\n"
    "    .word 0, 0\n"
    "class_instance: .word 0\n"
    "    .word 0, 0, 6\n"
    "    .long 0\n"
    "class_name_ptr: .word class_name - _ne_window_data, 0\n"
    "message: .space 18\n"
    "rect: .word 220, 90, 240, 110\n"
    "buffer: .space 64\n"
    "class_name: .asciz \"Win16Test\"\n"
    "title: .asciz \"Sixteen bits\"\n"
    "button: .asciz \"button\"\n"
    "listbox: .asciz \"listbox\"\n"
    "edit: .asciz \"edit\"\n"
    "dialog:\n"
    "    .long 0x90C80000\n"
    "    .byte 1\n"
    "    .word 10, 10, 100, 60\n"
    "    .byte 0, 0\n"
    "    .asciz \"Dialog\"\n"
    "    .word 10, 10, 40, 14, 1\n"
    "    .long 0x50010001\n"
    "    .byte 0x80\n"
    "    .asciz \"OK\"\n"
    "    .byte 0\n"
    "dialog_end:\n"
    "    .popsection\n"
    "end_program ne_window\n"
);

/* Loads every system module, and counts the ones that fail */
asm(
    "begin_program ne_modules\n"
    "    startup ne_modules\n"
    "    movw $(module_names - _ne_modules_data), %si\n"
    "1:\n"
    "    cmpb $0, (%si)\n"
    "    je 5f\n"
    "    pushw %ds\n"
    "    pushw %si\n"
    "    farcall ne_modules, 1, 95\n"          /* LoadLibrary */
    "    cmpw $32, %ax\n"
    "    jae 2f\n"
    "    movw 2 * 9, %bx\n"
    "    cmpw $10, %bx\n"
    "    jae 6f\n"
    "    shlw $2, %bx\n"
    "    movw %ax, 2 * 11(%bx)\n"
    "    movw 2 * 8, %ax\n"
    "    movw %ax, 2 * 10(%bx)\n"
    "6:\n"
    "    incw 2 * 9\n"
    "    jmp 3f\n"
    "2:\n"
    "    pushw %ax\n"
    "    farcall ne_modules, 1, 96\n"          /* FreeLibrary */
    "3:\n"
    "    incw 2 * 8\n"
    "4:\n"
    "    lodsb\n"
    "    testb %al, %al\n"
    "    jnz 4b\n"
    "    jmp 1b\n"
    "5:\n"
    "    finish ne_modules\n"

    "    .pushsection .rdata$dtne_modules, \"dr\"\n"
    "instance_ne_modules: .word 0\n"
    "argseg_ne_modules: .word 0\n"
    "argoff_ne_modules: .word 0\n"
    "module_names:\n"
    "    .asciz \"AVIFILE.DLL\"\n"
    "    .asciz \"COMMDLG.DLL\"\n"
    "    .asciz \"COMPOBJ.DLL\"\n"
    "    .asciz \"CTL3D.DLL\"\n"
    "    .asciz \"CTL3DV2.DLL\"\n"
    "    .asciz \"DDEML.DLL\"\n"
    "    .asciz \"DISPDIB.DLL\"\n"
    "    .asciz \"IMM.DLL\"\n"
    "    .asciz \"LZEXPAND.DLL\"\n"
    "    .asciz \"MMSYSTEM.DLL\"\n"
    "    .asciz \"MSACM.DLL\"\n"
    "    .asciz \"MSVIDEO.DLL\"\n"
    "    .asciz \"OLE2.DLL\"\n"
    "    .asciz \"OLE2CONV.DLL\"\n"
    "    .asciz \"OLE2DISP.DLL\"\n"
    "    .asciz \"OLE2NLS.DLL\"\n"
    "    .asciz \"OLE2PROX.DLL\"\n"
    "    .asciz \"OLE2THK.DLL\"\n"
    "    .asciz \"OLECLI.DLL\"\n"
    "    .asciz \"OLESVR.DLL\"\n"
    "    .asciz \"RASAPI16.DLL\"\n"
    "    .asciz \"SETUPX.DLL\"\n"
    "    .asciz \"SHELL.DLL\"\n"
    "    .asciz \"STORAGE.DLL\"\n"
    "    .asciz \"STRESS.DLL\"\n"
    "    .asciz \"TOOLHELP.DLL\"\n"
    "    .asciz \"TWAIN.DLL\"\n"
    "    .asciz \"TYPELIB.DLL\"\n"
    "    .asciz \"VER.DLL\"\n"
    "    .asciz \"W32SYS.DLL\"\n"
    "    .asciz \"WIN32S16.DLL\"\n"
    "    .asciz \"WIN87EM.DLL\"\n"
    "    .asciz \"WINDEBUG.DLL\"\n"
    "    .asciz \"WING.DLL\"\n"
    "    .asciz \"WINNLS.DLL\"\n"
    "    .asciz \"WINSOCK.DLL\"\n"
    "    .asciz \"WINTAB.DLL\"\n"
    "    .byte 0\n"
    "    .popsection\n"
    "end_program ne_modules\n"
);

/* Timers with a callback, and the messages of the blinking caret, whose callback belongs to the system */
asm(
    "begin_program ne_timer\n"
    "    startup ne_timer\n"
    "    pushw %ds\n"                           /* CreateWindow, WS_POPUP | WS_VISIBLE | WS_BORDER */
    "    pushw $(timer_edit - _ne_timer_data)\n"
    "    pushl $0\n"
    "    pushl $0x90800000\n"
    "    pushw $50\n"
    "    pushw $60\n"
    "    pushw $100\n"
    "    pushw $40\n"
    "    pushl $0\n"
    "    pushw instance_ne_timer - _ne_timer_data\n"
    "    pushl $0\n"
    "    farcall ne_timer, 2, 41\n"
    "    result 2\n"
    "    movw %ax, %si\n"
    "    pushw %si\n"
    "    farcall ne_timer, 2, 22\n"             /* SetFocus */

    "    pushw $0\n"                            /* SetTimer */
    "    pushw $0\n"
    "    pushw $50\n"
    "    pushw %cs\n"
    "    pushw $(timer_proc - _ne_timer_code)\n"
    "    farcall ne_timer, 2, 10\n"
    "    result 3\n"
    "    pushw %si\n"                           /* SetSystemTimer */
    "    pushw $9\n"
    "    pushw $50\n"
    "    pushw %cs\n"
    "    pushw $(system_timer_proc - _ne_timer_code)\n"
    "    farcall ne_timer, 2, 11\n"

    "1:\n"
    "    cmpw $80, 2 * 4\n"                     /* four seconds are enough for the caret to blink */
    "    jae 3f\n"
    "    pushw %ds\n"
    "    pushw $(timer_message - _ne_timer_data)\n"
    "    pushw $0\n"
    "    pushl $0\n"
    "    farcall ne_timer, 2, 108\n"            /* GetMessage */
    "    pushw %ds\n"
    "    pushw $(timer_message - _ne_timer_data)\n"
    "    farcall ne_timer, 2, 114\n"            /* DispatchMessage */
    "    cmpw $0x118, timer_message + 2 - _ne_timer_data\n"
    "    jne 1b\n"
    "    cmpw $9, timer_message + 4 - _ne_timer_data\n"
    "    je 1b\n"
    "    incw 2 * 7\n"
    "    jmp 1b\n"
    "3:\n"
    "    finish ne_timer\n"

    "timer_proc:\n"
    "    wndproc_prolog\n"
    "    incw 2 * 4\n"
    "    movw 12(%bp), %ax\n"
    "    result 5\n"
    "    movw 10(%bp), %ax\n"
    "    result 6\n"
    "    wndproc_epilog\n"

    "system_timer_proc:\n"
    "    wndproc_prolog\n"
    "    movw 12(%bp), %ax\n"
    "    result 8\n"
    "    movw 10(%bp), %ax\n"
    "    result 9\n"
    "    wndproc_epilog\n"

    "    .pushsection .rdata$dtne_timer, \"dr\"\n"
    "instance_ne_timer: .word 0\n"
    "argseg_ne_timer: .word 0\n"
    "argoff_ne_timer: .word 0\n"
    "timer_message: .space 18\n"
    "timer_edit: .asciz \"edit\"\n"
    "    .popsection\n"
    "end_program ne_timer\n"
);

/* Starts itself a second time. The second task goes to another directory, and the first one must stay in its own. */
asm(
    "begin_program ne_task\n"
    "    startup ne_task\n"
    "    cmpb $0x2B, %es:(%bx)\n"
    "    jne 1f\n"
    "    movb $0x3B, %ah\n"
    "    movw $(other_directory - _ne_task_data), %dx\n"
    "    int $0x21\n"
    "    farcall ne_task, 1, 29\n"
    "    movw $0x4C07, %ax\n"
    "    int $0x21\n"

    "1:\n"
    "    pushw instance_ne_task - _ne_task_data\n" /* GetModuleFileName */
    "    pushw %ds\n"
    "    pushw $(command - _ne_task_data)\n"
    "    pushw $120\n"
    "    farcall ne_task, 1, 49\n"
    "    result 2\n"
    "    movw %ax, %bx\n"
    "    movw $0x2B20, (command - _ne_task_data)(%bx)\n"
    "    movb $0x47, %ah\n"
    "    xorb %dl, %dl\n"
    "    movw $(directory1 - _ne_task_data), %si\n"
    "    int $0x21\n"
    "    movw directory1 - _ne_task_data, %ax\n"
    "    result 3\n"

    "    pushw %ds\n"                           /* WinExec */
    "    pushw $(command - _ne_task_data)\n"
    "    pushw $1\n"
    "    farcall ne_task, 1, 166\n"
    "    result 4\n"
    "    movw $0, 2 * 5\n"
    "2:\n"
    "    pushw instance_ne_task - _ne_task_data\n" /* GetModuleUsage */
    "    farcall ne_task, 1, 48\n"
    "    cmpw 2 * 5, %ax\n"
    "    jbe 3f\n"
    "    result 5\n"
    "3:\n"
    "    cmpw $1, %ax\n"
    "    je 4f\n"
    "    farcall ne_task, 1, 29\n"              /* Yield */
    "    jmp 2b\n"
    "4:\n"
    "    movb $0x47, %ah\n"
    "    xorb %dl, %dl\n"
    "    movw $(directory2 - _ne_task_data), %si\n"
    "    int $0x21\n"
    "    pushw %ds\n"
    "    popw %es\n"
    "    movw $(directory1 - _ne_task_data), %si\n"
    "    movw $(directory2 - _ne_task_data), %di\n"
    "    movw $64, %cx\n"
    "    cld\n"
    "    repe cmpsb\n"
    "    sete %al\n"
    "    xorb %ah, %ah\n"
    "    result 6\n"
    "    finish ne_task\n"

    "    .pushsection .rdata$dtne_task, \"dr\"\n"
    "instance_ne_task: .word 0\n"
    "argseg_ne_task: .word 0\n"
    "argoff_ne_task: .word 0\n"
    "command: .space 128\n"
    "directory1: .space 64\n"
    "directory2: .space 64\n"
    "other_directory: .asciz \"\\\\\"\n"
    "    .popsection\n"
    "end_program ne_task\n"
);

/* Two tasks of one process, and the first one must keep running while the second one waits for it. The last result
 * word selects what the second one does: DDE, clipboard, file dialog, window style, sockets, many messages, or released DCs. */
asm(
    ".macro report index\n"
    "    pushw wait_window - _ne_wait_data\n"
    "    pushw $0x464\n"
    "    pushw $\\index\n"
    "    pushw $0\n"
    "    pushw %ax\n"
    "    farcall ne_wait, 2, 111\n"
    ".endm\n"

    "begin_program ne_wait\n"
    "    startup ne_wait\n"
    "    cmpb $0x2B, %es:(%bx)\n"
    "    je 50f\n"

    "    movw $(wait_proc - _ne_wait_code), wait_class + 2 - _ne_wait_data\n"
    "    movw %cs, wait_class + 4 - _ne_wait_data\n"
    "    movw instance_ne_wait - _ne_wait_data, %ax\n"
    "    movw %ax, wait_class + 10 - _ne_wait_data\n"
    "    movw $(wait_name - _ne_wait_data), wait_class + 22 - _ne_wait_data\n"
    "    movw %ds, wait_class + 24 - _ne_wait_data\n"
    "    pushw %ds\n"                               /* RegisterClass */
    "    pushw $(wait_class - _ne_wait_data)\n"
    "    farcall ne_wait, 2, 57\n"
    "    result 2\n"
    "    call create_wait_window\n"
    "    movw %ax, wait_window - _ne_wait_data\n"
    "    result 3\n"

    "    cmpw $1, 2 * 39\n"
    "    jne 1f\n"
    "    pushw %ds\n"                               /* DdeInitialize */
    "    pushw $(wait_dde - _ne_wait_data)\n"
    "    pushw %cs\n"
    "    pushw $(wait_dde_proc - _ne_wait_code)\n"
    "    pushl $0\n"
    "    pushl $0\n"
    "    farcall ne_wait, 5, 2\n"
    "    result 8\n"
    "    call create_wait_service\n"
    "    pushl wait_dde - _ne_wait_data\n"          /* DdeNameService(DNS_REGISTER) */
    "    pushl wait_service - _ne_wait_data\n"
    "    pushl $0\n"
    "    pushw $1\n"
    "    farcall ne_wait, 5, 27\n"
    "    result 9\n"
    "1:\n"
    "    cmpw $2, 2 * 39\n"
    "    jne 1f\n"
    "    pushw wait_window - _ne_wait_data\n"       /* the data comes when somebody asks for it */
    "    farcall ne_wait, 2, 137\n"
    "    result 8\n"
    "    farcall ne_wait, 2, 139\n"
    "    pushw $1\n"
    "    pushw $0\n"
    "    farcall ne_wait, 2, 141\n"
    "    farcall ne_wait, 2, 138\n"
    "    result 9\n"
    "1:\n"

    "    pushw instance_ne_wait - _ne_wait_data\n"  /* GetModuleFileName, WinExec */
    "    pushw %ds\n"
    "    pushw $(wait_command - _ne_wait_data)\n"
    "    pushw $120\n"
    "    farcall ne_wait, 1, 49\n"
    "    movw %ax, %bx\n"
    "    movw $0x2B20, (wait_command - _ne_wait_data)(%bx)\n"
    "    pushw %ds\n"
    "    pushw $(wait_command - _ne_wait_data)\n"
    "    pushw $1\n"
    "    farcall ne_wait, 1, 166\n"
    "    result 4\n"

    "10:\n"
    "    pushw %ds\n"                               /* PeekMessage(PM_REMOVE) */
    "    pushw $(wait_message - _ne_wait_data)\n"
    "    pushw $0\n"
    "    pushl $0\n"
    "    pushw $1\n"
    "    farcall ne_wait, 2, 109\n"
    "    testw %ax, %ax\n"
    "    jz 11f\n"
    "    pushw %ds\n"
    "    pushw $(wait_message - _ne_wait_data)\n"
    "    farcall ne_wait, 2, 114\n"
    "    jmp 10b\n"

    "11:\n"
    "    cmpw $3, 2 * 39\n"
    "    jne 12f\n"
    "    cmpw $0, 2 * 9\n"
    "    jne 15f\n"
    "    pushl $0\n"                                /* FindWindow, and then the Cancel button */
    "    pushw %ds\n"
    "    pushw $(wait_title - _ne_wait_data)\n"
    "    farcall ne_wait, 2, 50\n"
    "    testw %ax, %ax\n"
    "    jz 15f\n"
    "    result 9\n"
    "    pushw %ax\n"
    "    pushw $0x111\n"
    "    pushw $2\n"
    "    pushl $0\n"
    "    farcall ne_wait, 2, 110\n"
    "    jmp 15f\n"

    "12:\n"
    "    cmpw $5, 2 * 39\n"
    "    jne 13f\n"
    "    cmpw $1, 2 * 10\n"
    "    jne 15f\n"
    "    incw 2 * 10\n"
    "    call create_wait_socket\n"
    "    pushw %ax\n"
    "    pushw %ds\n"
    "    pushw $(wait_address - _ne_wait_data)\n"
    "    pushw $16\n"
    "    farcall ne_wait, 6, 4\n"
    "    result 9\n"
    "    jmp 15f\n"

    "13:\n"
    "    cmpw $6, 2 * 39\n"
    "    jne 15f\n"
    "    movw $200, %di\n"
    "14:\n"
    "    pushw %ds\n"                               /* a copy of DS must stay one until it is freed */
    "    farcall ne_wait, 1, 175\n"
    "    movw %ax, %es\n"
    "    movw %es:instance_ne_wait - _ne_wait_data, %cx\n"
    "    cmpw instance_ne_wait - _ne_wait_data, %cx\n"
    "    je 16f\n"
    "    incw 2 * 9\n"
    "16:\n"
    "    xorw %cx, %cx\n"
    "    movw %cx, %es\n"
    "    pushw %ax\n"
    "    farcall ne_wait, 1, 176\n"
    "    decw %di\n"
    "    jnz 14b\n"

    "15:\n"
    "    farcall ne_wait, 1, 29\n"                  /* Yield */
    "    pushw instance_ne_wait - _ne_wait_data\n"
    "    farcall ne_wait, 1, 48\n"
    "    cmpw $1, %ax\n"
    "    ja 10b\n"
    "    finish ne_wait\n"

    /* The second task */
    "50:\n"
    "    pushw %ds\n"
    "    pushw $(wait_name - _ne_wait_data)\n"
    "    pushl $0\n"
    "    farcall ne_wait, 2, 50\n"
    "    movw %ax, wait_window - _ne_wait_data\n"

    "    cmpw $1, 2 * 39\n"
    "    jne 1f\n"
    "    pushw %ds\n"
    "    pushw $(wait_dde - _ne_wait_data)\n"
    "    pushw %cs\n"
    "    pushw $(wait_dde_proc - _ne_wait_code)\n"
    "    pushl $0x10\n"
    "    pushl $0\n"
    "    farcall ne_wait, 5, 2\n"
    "    call create_wait_service\n"
    "    pushl wait_dde - _ne_wait_data\n"          /* DdeConnect */
    "    pushl wait_service - _ne_wait_data\n"
    "    pushl wait_service - _ne_wait_data\n"
    "    pushl $0\n"
    "    farcall ne_wait, 5, 7\n"
    "    movw %ax, %si\n"
    "    movw %dx, %di\n"
    "    orw %dx, %ax\n"
    "    setne %al\n"
    "    xorb %ah, %ah\n"
    "    report 11\n"
    "    pushw %di\n"
    "    pushw %si\n"
    "    farcall ne_wait, 5, 8\n"
    "    pushl wait_dde - _ne_wait_data\n"
    "    farcall ne_wait, 5, 3\n"
    "1:\n"
    "    cmpw $2, 2 * 39\n"
    "    jne 1f\n"
    "    pushw $0\n"
    "    farcall ne_wait, 2, 137\n"
    "    pushw $1\n"
    "    farcall ne_wait, 2, 142\n"
    "    testw %ax, %ax\n"
    "    jz 2f\n"
    "    pushw %ax\n"
    "    farcall ne_wait, 1, 18\n"
    "    movw %dx, %es\n"
    "    movw %ax, %bx\n"
    "    movw %es:(%bx), %ax\n"
    "2:\n"
    "    report 11\n"
    "    farcall ne_wait, 2, 138\n"
    "1:\n"
    "    cmpw $3, 2 * 39\n"
    "    jne 1f\n"
    "    movw $(wait_file - _ne_wait_data), wait_open + 24 - _ne_wait_data\n"
    "    movw %ds, wait_open + 26 - _ne_wait_data\n"
    "    movw $(wait_title - _ne_wait_data), wait_open + 44 - _ne_wait_data\n"
    "    movw %ds, wait_open + 46 - _ne_wait_data\n"
    "    pushw %ds\n"
    "    pushw $(wait_open - _ne_wait_data)\n"
    "    farcall ne_wait, 4, 1\n"
    "    addw $0x100, %ax\n"
    "    report 11\n"
    "1:\n"
    "    cmpw $4, 2 * 39\n"
    "    jne 1f\n"
    "    pushw wait_window - _ne_wait_data\n"       /* SetWindowLong(GWL_STYLE) */
    "    pushw $-16\n"
    "    pushl $0x88000000\n"
    "    farcall ne_wait, 2, 136\n"
    "    movw %dx, %ax\n"
    "    report 11\n"
    "1:\n"
    "    cmpw $5, 2 * 39\n"
    "    jne 1f\n"
    "    call create_wait_socket\n"
    "    movw %ax, %si\n"
    "    pushw %si\n"
    "    pushw %ds\n"
    "    pushw $(wait_address - _ne_wait_data)\n"
    "    pushw $16\n"
    "    farcall ne_wait, 6, 2\n"
    "    pushw %si\n"
    "    pushw $1\n"
    "    farcall ne_wait, 6, 13\n"
    "    incw %ax\n"
    "    report 10\n"
    "    pushw %si\n"
    "    pushl $0\n"
    "    pushl $0\n"
    "    farcall ne_wait, 6, 1\n"
    "    cmpw $0xFFFF, %ax\n"
    "    setne %al\n"
    "    xorb %ah, %ah\n"
    "    report 11\n"
    "1:\n"
    "    cmpw $6, 2 * 39\n"
    "    jne 1f\n"
    "    call create_wait_window\n"
    "    movw %ax, %si\n"
    "    farcall ne_wait, 2, 13\n"                  /* GetTickCount */
    "    movw %ax, %di\n"
    "    xorw %bx, %bx\n"
    "2:\n"
    "    incw wait_moves - _ne_wait_data\n"
    "    movw wait_moves - _ne_wait_data, %ax\n"
    "    andw $63, %ax\n"
    "    pushw %si\n"                               /* MoveWindow */
    "    pushw %ax\n"
    "    pushw %ax\n"
    "    pushw $100\n"
    "    pushw $100\n"
    "    pushw $0\n"
    "    farcall ne_wait, 2, 56\n"
    "    farcall ne_wait, 2, 13\n"
    "    subw %di, %ax\n"
    "    cmpw $5000, %ax\n"
    "    jb 2b\n"
    "    movw wait_moves - _ne_wait_data, %ax\n"
    "    report 11\n"
    "1:\n"
    "    cmpw $7, 2 * 39\n"
    "    jne 1f\n"
    "    call create_wait_window\n"
    "    movw %ax, %si\n"
    "    pushw %si\n"                          /* the DC of a destroyed window goes to another one */
    "    farcall ne_wait, 2, 66\n"
    "    pushw %si\n"
    "    pushw %ax\n"
    "    farcall ne_wait, 2, 68\n"
    "    pushw %si\n"
    "    farcall ne_wait, 2, 53\n"
    "    call create_wait_window\n"
    "    pushw %ax\n"
    "    farcall ne_wait, 2, 66\n"
    "    movw %ax, %si\n"
    "    movw $0x100, %di\n"
    "    movw $20, wait_moves - _ne_wait_data\n"
    "2:\n"
    "    pushw $0\n"
    "    farcall ne_wait, 2, 66\n"
    "    cmpw %si, %ax\n"
    "    jne 3f\n"
    "    incw %di\n"
    "3:\n"
    "    pushw $0\n"
    "    pushw %ax\n"
    "    farcall ne_wait, 2, 68\n"
    "    decw wait_moves - _ne_wait_data\n"
    "    jnz 2b\n"
    "    movw %di, %ax\n"
    "    report 11\n"
    "1:\n"
    "    farcall ne_wait, 1, 29\n"
    "    movw $0x4C07, %ax\n"
    "    int $0x21\n"

    "create_wait_window:\n"
    "    pushw %ds\n"
    "    pushw $(wait_name - _ne_wait_data)\n"
    "    pushl $0\n"
    "    pushl $0x80000000\n"
    "    pushl $0\n"
    "    pushl $0x00640064\n"
    "    pushl $0\n"
    "    pushw instance_ne_wait - _ne_wait_data\n"
    "    pushl $0\n"
    "    farcall ne_wait, 2, 41\n"
    "    ret\n"

    "create_wait_service:\n"
    "    pushl wait_dde - _ne_wait_data\n"
    "    pushw %ds\n"
    "    pushw $(wait_name - _ne_wait_data)\n"
    "    pushw $0\n"
    "    farcall ne_wait, 5, 21\n"
    "    movw %ax, wait_service - _ne_wait_data\n"
    "    movw %dx, wait_service + 2 - _ne_wait_data\n"
    "    ret\n"

    "create_wait_socket:\n"
    "    pushw $0x101\n"
    "    pushw %ds\n"
    "    pushw $(wait_sockets - _ne_wait_data)\n"
    "    farcall ne_wait, 6, 115\n"
    "    pushw $2\n"
    "    pushw $1\n"
    "    pushw $0\n"
    "    farcall ne_wait, 6, 23\n"
    "    ret\n"

    "wait_proc:\n"
    "    wndproc_prolog\n"
    "    movw 12(%bp), %ax\n"
    "    cmpw $0x464, %ax\n"
    "    jne 1f\n"
    "    movw 10(%bp), %si\n"                       /* a result of the second task */
    "    addw %si, %si\n"
    "    movw 6(%bp), %ax\n"
    "    movw %ax, (%si)\n"
    "    jmp 8f\n"
    "1:\n"
    "    cmpw $0x305, %ax\n"                        /* WM_RENDERFORMAT */
    "    jne 1f\n"
    "    pushw $0x2002\n"
    "    pushl $8\n"
    "    farcall ne_wait, 1, 15\n"
    "    movw %ax, %si\n"
    "    pushw %si\n"
    "    farcall ne_wait, 1, 18\n"
    "    movw %dx, %es\n"
    "    movw %ax, %bx\n"
    "    movw $0x6261, %es:(%bx)\n"
    "    movw $0, %es:2(%bx)\n"
    "    pushw %si\n"
    "    farcall ne_wait, 1, 19\n"
    "    pushw $1\n"
    "    pushw %si\n"
    "    farcall ne_wait, 2, 141\n"
    "    incw 2 * 12\n"
    "    jmp 8f\n"
    "1:\n"
    "    pushw 14(%bp)\n"
    "    pushw 12(%bp)\n"
    "    pushw 10(%bp)\n"
    "    pushl 6(%bp)\n"
    "    farcall ne_wait, 2, 107\n"
    "    jmp 9f\n"
    "8:\n"
    "    xorw %ax, %ax\n"
    "    xorw %dx, %dx\n"
    "9:\n"
    "    wndproc_epilog\n"

    "wait_dde_proc:\n"
    "    pushw %bp\n"
    "    movw %sp, %bp\n"
    "    pushw %ds\n"
    "    movw %ss, %ax\n"
    "    movw %ax, %ds\n"
    "    xorw %ax, %ax\n"
    "    cmpw $0x1062, 32(%bp)\n"                   /* the type is a word, and so is the format */
    "    jne 1f\n"
    "    incw 2 * 12\n"
    "    incw %ax\n"
    "1:\n"
    "    xorw %dx, %dx\n"
    "    popw %ds\n"
    "    popw %bp\n"
    "    lretw $28\n"

    "    .pushsection .rdata$dtne_wait, \"dr\"\n"
    "instance_ne_wait: .word 0\n"
    "argseg_ne_wait: .word 0\n"
    "argoff_ne_wait: .word 0\n"
    "wait_window: .word 0\n"
    "wait_moves: .word 0\n"
    "wait_dde: .long 0\n"
    "wait_service: .long 0\n"
    "wait_class: .space 26\n"
    "wait_message: .space 18\n"
    "wait_open: .long 72\n"
    "    .space 24\n"
    "    .long 80\n"
    "    .space 40\n"
    "wait_file: .space 80\n"
    "wait_address: .word 2\n"
    "    .byte 0x3A, 0x61, 127, 0, 0, 1\n"
    "    .space 8\n"
    "wait_sockets: .space 400\n"
    "wait_command: .space 128\n"
    "wait_name: .asciz \"W16WAIT\"\n"
    "wait_title: .asciz \"W16DIALOG\"\n"
    "    .popsection\n"
    "end_program ne_wait\n"
);

#define DECLARE_PROGRAM(Name) \
    extern const BYTE Name##_code[], Name##_code_end[], Name##_data[], Name##_data_end[]; \
    extern const FAR_CALL Name##_calls[], Name##_calls_end[]; \
    static const PROGRAM Program_##Name = \
        { #Name, Name##_code, Name##_code_end, Name##_data, Name##_data_end, Name##_calls, Name##_calls_end }

DECLARE_PROGRAM(ne_kernel);
DECLARE_PROGRAM(ne_window);
DECLARE_PROGRAM(ne_modules);
DECLARE_PROGRAM(ne_timer);
DECLARE_PROGRAM(ne_task);
DECLARE_PROGRAM(ne_wait);

static VOID PutWord(PBYTE Image, ULONG Offset, ULONG Value)
{
    Image[Offset] = LOBYTE(Value);
    Image[Offset + 1] = HIBYTE(Value);
}

/* Builds a new executable with one code and one data segment. ExeType 2 is Windows, 1 is OS/2. */
static BOOL WriteProgram(PCWSTR Path, const PROGRAM *Program, BYTE ExeType, WORD Scenario)
{
    static const char Imports[] = "\0\6KERNEL\4USER\3GDI\7COMMDLG\5DDEML\7WINSOCK";
    static const WORD ImportOffsets[] = { 1, 8, 13, 17, 25, 31 };
    const WORD ModuleCount = Scenario ? ARRAYSIZE(ImportOffsets) : 3;
    ULONG CodeSize = Program->CodeEnd - Program->Code, DataSize = Program->DataEnd - Program->Data;
    ULONG CallCount = Program->CallsEnd - Program->Calls;
    ULONG CodeOffset = 1 << SECTOR_SHIFT, DataOffset, Size, Next, Index;
    const ULONG SegmentTable = 0x40, ResidentTable = 0x50;
    ULONG ResidentSize, ModuleTable, ImportTable, EntryTable, Relocations;
    PBYTE Image, Ne;
    HANDLE File;
    DWORD Written = 0;

    DataOffset = CodeOffset + CodeSize + 2 + CallCount * 8;
    DataOffset = (DataOffset + (1 << SECTOR_SHIFT) - 1) & ~((1 << SECTOR_SHIFT) - 1);
    Size = DataOffset + DataSize;
    Image = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (!Image) return FALSE;

    PutWord(Image, 0, IMAGE_DOS_SIGNATURE);
    PutWord(Image, 0x18, 0x40);
    PutWord(Image, 0x3C, NE_OFFSET);
    Ne = Image + NE_OFFSET;

    ResidentSize = 1 + strlen(Program->Name) + 2 + 1;
    ModuleTable = ResidentTable + ResidentSize;
    ImportTable = ModuleTable + sizeof(ImportOffsets);
    EntryTable = ImportTable + sizeof(Imports);

    PutWord(Ne, 0x00, IMAGE_OS2_SIGNATURE);
    Ne[0x02] = 5;
    PutWord(Ne, 0x04, EntryTable);
    PutWord(Ne, 0x06, 2);
    PutWord(Ne, 0x0C, 0x0302);                  /* own data segment for each instance, uses the Windows API */
    PutWord(Ne, 0x0E, 2);
    PutWord(Ne, 0x10, HEAP_SIZE);
    PutWord(Ne, 0x12, STACK_SIZE);
    PutWord(Ne, 0x16, 1);                       /* CS:IP */
    PutWord(Ne, 0x1A, 2);                       /* SS:SP */
    PutWord(Ne, 0x1C, 2);
    PutWord(Ne, 0x1E, ModuleCount);
    PutWord(Ne, 0x22, SegmentTable);
    PutWord(Ne, 0x24, ResidentTable);           /* no resources */
    PutWord(Ne, 0x26, ResidentTable);
    PutWord(Ne, 0x28, ModuleTable);
    PutWord(Ne, 0x2A, ImportTable);
    PutWord(Ne, 0x2C, NE_OFFSET + ResidentTable + ResidentSize - 1);
    PutWord(Ne, 0x32, SECTOR_SHIFT);
    Ne[0x36] = ExeType;
    PutWord(Ne, 0x3E, 0x030A);

    PutWord(Ne, SegmentTable, CodeOffset >> SECTOR_SHIFT);
    PutWord(Ne, SegmentTable + 2, CodeSize);
    PutWord(Ne, SegmentTable + 4, 0x0140);      /* code with relocations, loaded at once */
    PutWord(Ne, SegmentTable + 6, CodeSize);
    PutWord(Ne, SegmentTable + 8, DataOffset >> SECTOR_SHIFT);
    PutWord(Ne, SegmentTable + 10, DataSize);
    PutWord(Ne, SegmentTable + 12, 0x0041);
    PutWord(Ne, SegmentTable + 14, DataSize);

    Ne[ResidentTable] = (BYTE)strlen(Program->Name);
    CopyMemory(Ne + ResidentTable + 1, Program->Name, strlen(Program->Name));
    CopyMemory(Ne + ModuleTable, ImportOffsets, sizeof(ImportOffsets));
    CopyMemory(Ne + ImportTable, Imports, sizeof(Imports));

    CopyMemory(Image + CodeOffset, Program->Code, CodeSize);
    CopyMemory(Image + DataOffset, Program->Data, DataSize);
    PutWord(Image, DataOffset + 2 * (MAX_RESULTS - 1), Scenario);

    Relocations = CodeOffset + CodeSize;
    PutWord(Image, Relocations, CallCount);
    for (Index = 0; Index < CallCount; Index++)
    {
        Next = Relocations + 2 + Index * 8;
        Image[Next] = 3;                        /* far pointer */
        Image[Next + 1] = 1;                    /* to an ordinal of another module */
        PutWord(Image, Next + 2, Program->Calls[Index].Offset);
        PutWord(Image, Next + 4, Program->Calls[Index].Module);
        PutWord(Image, Next + 6, Program->Calls[Index].Ordinal);
    }

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File != INVALID_HANDLE_VALUE)
    {
        WriteFile(File, Image, Size, &Written, NULL);
        CloseHandle(File);
    }
    HeapFree(GetProcessHeap(), 0, Image);
    return Written == Size;
}

static BOOL RunScenario(const PROGRAM *Program, WORD Scenario, PWORD Results)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH], Output[MAX_PATH], CommandLine[2 * MAX_PATH];
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION Process;
    DWORD Wait, ExitCode = 0, Read = 0;
    HANDLE File;
    BOOL Success;

    GetTempPathW(ARRAYSIZE(Directory), Directory);
    GetShortPathNameW(Directory, Directory, ARRAYSIZE(Directory));
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%lsw16test.exe", Directory);
    StringCchPrintfW(Output, ARRAYSIZE(Output), L"%lsw16test.out", Directory);
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" %ls", Path, Output);
    ok(WriteProgram(Path, Program, 2, Scenario), "%s: cannot write the program, error %lu\n", Program->Name, GetLastError());
    DeleteFileW(Output);

    Success = CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &Process);
    ok(Success, "%s: CreateProcess failed with %lu\n", Program->Name, GetLastError());
    if (!Success) goto Cleanup;

    Wait = WaitForSingleObject(Process.hProcess, Scenario ? 20000 : 60000);
    ok(Wait == WAIT_OBJECT_0, "%s: the program did not end\n", Program->Name);
    if (Wait != WAIT_OBJECT_0) TerminateProcess(Process.hProcess, 1);
    ok(GetExitCodeProcess(Process.hProcess, &ExitCode), "GetExitCodeProcess failed with %lu\n", GetLastError());
    ok(ExitCode == EXIT_CODE, "%s: exit code is 0x%lx\n", Program->Name, ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

    File = CreateFileW(Output, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s: no results, error %lu\n", Program->Name, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ReadFile(File, Results, MAX_RESULTS * sizeof(WORD), &Read, NULL);
        CloseHandle(File);
    }
    Success = Read == MAX_RESULTS * sizeof(WORD);
    ok(Success, "%s: got %lu bytes of results\n", Program->Name, Read);

Cleanup:
    DeleteFileW(Path);
    DeleteFileW(Output);
    return Success;
}

static BOOL RunProgram(const PROGRAM *Program, PWORD Results)
{
    return RunScenario(Program, 0, Results);
}

#define ok_result(Index, Value) \
    ok(Results[Index] == (Value), "result %u is 0x%x, expected 0x%x\n", Index, Results[Index], Value)

static VOID TestKernel(VOID)
{
    WORD Results[MAX_RESULTS];

    if (!RunProgram(&Program_ne_kernel, Results)) return;
    ok(Results[0], "InitTask failed\n");
    ok(Results[1], "InitApp failed\n");
    ok(LOBYTE(Results[2]) == 3, "GetVersion returned 0x%x\n", Results[2]);
    ok(LOBYTE(Results[3]) >= 5, "The DOS version is 0x%x\n", Results[3]);
    ok(Results[4], "GlobalAlloc failed\n");
    ok_result(5, 1);
    ok_result(6, 0x5678);
    ok_result(7, 0x1234);
    ok_result(8, 0);
    ok(Results[9], "GetModuleHandle failed\n");
    ok_result(10, Results[2]);
    ok_result(11, 2);
    ok_result(12, 0xFFFF);
    ok_result(13, 0x1234);
    ok(Results[14] >= 32, "LoadLibrary returned %u\n", Results[14]);
    ok(Results[15] >= 10, "The heap list has %u blocks\n", Results[15]);
    ok_result(16, 0);
    ok(Results[17] >= 0x100 && Results[17] < 0x8000, "The high word of the limit is 0x%x\n", Results[17]);
}

static VOID TestWindow(VOID)
{
    WORD Results[MAX_RESULTS];

    if (!RunProgram(&Program_ne_window, Results)) return;
    ok(Results[2], "RegisterClass failed\n");
    ok(Results[3], "CreateWindow failed\n");
    ok_result(4, 12);
    ok_result(5, 1);
    ok_result(6, 1);
    ok_result(7, 1);
    ok_result(8, 0x4321);
    ok_result(9, 2);
    ok_result(10, 12);
    ok_result(11, 'S' | 'i' << 8);
    ok_result(12, 2);
    ok_result(13, 5);
    ok_result(14, 0xFF00);
    ok_result(15, 0xFF00);
    ok(Results[29] >= 32, "The stock brush is 0x%x, which is a system color\n", Results[29]);
    ok_result(30, 0);
    ok_result(31, 1);
    ok_result(16, 77);
    ok_result(17, 33);
    ok(!Results[20], "%u messages came without the instance handle\n", Results[20]);
    ok_result(21, 0xFFEE);
    ok_result(22, 0);
    ok_result(23, 200);
    ok_result(24, 7);
    ok_result(25, 9);
    ok_result(26, 8);
    ok_result(27, 1);
    ok_result(28, 1);
}

static VOID TestModules(VOID)
{
    WORD Results[MAX_RESULTS];
    ULONG Index;

    if (!RunProgram(&Program_ne_modules, Results)) return;
    ok_result(8, 37);
    ok_result(9, 0);
    for (Index = 0; Index < min(Results[9], 10); Index++)
        ok(FALSE, "Module %u does not load, error %u\n", Results[10 + 2 * Index], Results[11 + 2 * Index]);
}

static VOID TestTimers(VOID)
{
    WORD Results[MAX_RESULTS];

    if (!RunProgram(&Program_ne_timer, Results)) return;
    ok(Results[2], "CreateWindow failed\n");
    ok(Results[3], "SetTimer failed\n");
    ok(Results[4] >= 80, "The timer ran %u times\n", Results[4]);
    ok_result(5, 0x113);
    ok_result(6, Results[3]);
    ok(Results[7] >= 2, "The caret timer ran %u times\n", Results[7]);
    ok_result(8, 0x118);
    ok_result(9, 9);
}

static VOID TestTasks(VOID)
{
    WORD Results[MAX_RESULTS];

    if (!RunProgram(&Program_ne_task, Results)) return;
    ok(Results[2] > 0 && Results[2] < 120, "GetModuleFileName returned %u\n", Results[2]);
    ok(Results[3], "The current directory is the root directory\n");
    ok(Results[4] >= 32, "WinExec returned %u\n", Results[4]);
    ok_result(5, 2);
    ok_result(6, 1);
}

static VOID TestWaitingTasks(VOID)
{
    WORD Results[MAX_RESULTS], Scenario;

    for (Scenario = 1; Scenario <= 7; Scenario++)
    {
        trace("Scenario %u\n", Scenario);
        if (!RunScenario(&Program_ne_wait, Scenario, Results)) continue;
        ok(Results[2], "RegisterClass failed\n");
        ok(Results[3], "CreateWindow failed\n");
        ok(Results[4] >= 32, "WinExec returned %u\n", Results[4]);
        switch (Scenario)
        {
            case 1:
                ok_result(8, 0);
                ok(Results[9], "DdeNameService failed\n");
                ok_result(11, 1);
                ok_result(12, 1);
                break;
            case 2:
                ok_result(8, 1);
                ok_result(11, 'a' | 'b' << 8);
                ok_result(12, 1);
                break;
            case 3:
                ok(Results[9], "The dialog did not open\n");
                ok_result(11, 0x100);
                break;
            case 4:
                ok_result(11, 0x8400);              /* with WS_CLIPSIBLINGS, which a top-level window always has */
                break;
            case 5:
                ok_result(9, 0);
                ok_result(11, 1);
                break;
            case 6:
                ok_result(9, 0);
                ok(Results[11], "The window did not move\n");
                break;
            case 7:
                ok_result(11, 0x100);
                break;
        }
    }
}

/* DOS programs are not supported, and starting one fails at once */
static VOID TestDosProgram(VOID)
{
    static const BYTE Code[] = { 0xB8, 0x2A, 0x4C, 0xCD, 0x21 };
    WCHAR Path[MAX_PATH];
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION Process;
    DWORD Written;
    HANDLE File;
    BOOL Success;

    GetTempPathW(ARRAYSIZE(Path) - 12, Path);
    wcscat(Path, L"w16test.com");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "cannot create the program, error %lu\n", GetLastError());
    WriteFile(File, Code, sizeof(Code), &Written, NULL);
    CloseHandle(File);

    SetLastError(0xdeadbeef);
    Success = CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &Process);
    ok(!Success, "CreateProcess started a DOS program\n");
    ok(GetLastError() == ERROR_BAD_EXE_FORMAT, "the error is %lu\n", GetLastError());
    if (Success)
    {
        TerminateProcess(Process.hProcess, 1);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    DeleteFileW(Path);
}

/* The policy of the administrator stops 16-bit programs before they start */
static VOID TestPolicy(VOID)
{
    static const WCHAR PolicyKey[] = L"Software\\Policies\\Microsoft\\Windows\\AppCompat";
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION Process;
    DWORD Value = 1, Size = sizeof(Value);
    WCHAR Path[MAX_PATH];
    BOOL Success;
    HKEY Key;

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, PolicyKey, 0, NULL, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &Key, NULL)) return;
    if (RegQueryValueExW(Key, L"VDMDisallowed", NULL, NULL, NULL, &Size) == ERROR_FILE_NOT_FOUND)
    {
        RegSetValueExW(Key, L"VDMDisallowed", 0, REG_DWORD, (PBYTE)&Value, sizeof(Value));
        GetTempPathW(ARRAYSIZE(Path) - 12, Path);
        wcscat(Path, L"w16test.exe");
        WriteProgram(Path, &Program_ne_kernel, 2, 0);

        SetLastError(0xdeadbeef);
        Success = CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &Process);
        ok(!Success, "CreateProcess started a program that the policy does not allow\n");
        ok(GetLastError() == ERROR_VDM_DISALLOWED, "the error is %lu\n", GetLastError());
        if (Success)
        {
            TerminateProcess(Process.hProcess, 1);
            CloseHandle(Process.hThread);
            CloseHandle(Process.hProcess);
        }
        DeleteFileW(Path);
        RegDeleteValueW(Key, L"VDMDisallowed");
    }
    RegCloseKey(Key);
}

START_TEST(Win16Program)
{
    WCHAR Path[MAX_PATH];
    DWORD OldValue, Value = 0, Size = sizeof(OldValue);
    LONG Error, OldError;
    BOOL IsWow64 = FALSE;
    HKEY Key;

    IsWow64Process(GetCurrentProcess(), &IsWow64);
    GetSystemDirectoryW(Path, ARRAYSIZE(Path) - 12);
    wcscat(Path, L"\\ntvdm.exe");
    if (IsWow64 || GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
    {
        skip("This system does not run 16-bit programs\n");
        return;
    }

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, WOW_KEY, 0, NULL, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &Key, NULL);
    if (Error != ERROR_SUCCESS)
    {
        skip("Cannot turn on 16-bit programs, error %ld\n", Error);
        return;
    }
    OldError = RegQueryValueExW(Key, POLICY_VALUE, NULL, NULL, (PBYTE)&OldValue, &Size);
    RegSetValueExW(Key, POLICY_VALUE, 0, REG_DWORD, (PBYTE)&Value, sizeof(Value));

    TestKernel();
    TestWindow();
    TestModules();
    TestTimers();
    TestTasks();
    TestWaitingTasks();
    TestDosProgram();
    TestPolicy();

    if (OldError == ERROR_SUCCESS) RegSetValueExW(Key, POLICY_VALUE, 0, REG_DWORD, (PBYTE)&OldValue, sizeof(OldValue));
    else RegDeleteValueW(Key, POLICY_VALUE);
    RegCloseKey(Key);
}

#else

START_TEST(Win16Program)
{
    skip("16-bit programs run only on 32-bit x86\n");
}

#endif
