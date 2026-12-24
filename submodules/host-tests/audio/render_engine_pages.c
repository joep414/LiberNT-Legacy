/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Page protection for the render engine check, built apart from the headers that hide the host ones
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
#include "render_engine_pages.h"

static char *First;
static size_t ElementSize;
static unsigned Count, Open;
static unsigned long Switches;

static char *PageOf(unsigned Element)
{
    return (char *)((uintptr_t)(First + Element * ElementSize) & ~((uintptr_t)sysconf(_SC_PAGESIZE) - 1));
}

static void Protect(unsigned Element, int Access)
{
    if (mprotect(PageOf(Element), PageOf(Element + 1) - PageOf(Element), Access))
        abort();
}

static void Touched(int Signal, siginfo_t *Info, void *Context)
{
    unsigned Element;

    for (Element = 0; Element < Count; ++Element)
    {
        if ((char *)Info->si_addr >= PageOf(Element) && (char *)Info->si_addr < PageOf(Element + 1))
            break;
    }
    if (Element == Count || Element == Open)
        abort();
    if (Open < Count)
        Protect(Open, PROT_NONE);
    Protect(Element, PROT_READ | PROT_WRITE);
    Open = Element;
    ++Switches;
}

void *AllocatePages(size_t Size)
{
    void *Memory = mmap(NULL, Size + sysconf(_SC_PAGESIZE), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (Memory == MAP_FAILED)
        abort();
    return Memory;
}

void WatchPages(char *Base, size_t Size, unsigned Elements)
{
    struct sigaction Action = { .sa_sigaction = Touched, .sa_flags = SA_SIGINFO | SA_NODEFER };
    unsigned Element;

    First = Base;
    ElementSize = Size;
    Count = Open = Elements;
    Switches = 0;
    if (sigaction(SIGSEGV, &Action, NULL) || sigaction(SIGBUS, &Action, NULL))
        abort();
    for (Element = 0; Element < Count; ++Element)
        Protect(Element, PROT_NONE);
}

unsigned long StopWatchingPages(void)
{
    unsigned Element;

    for (Element = 0; Element < Count; ++Element)
        Protect(Element, PROT_READ | PROT_WRITE);
    signal(SIGSEGV, SIG_DFL);
    signal(SIGBUS, SIG_DFL);
    return Switches;
}
