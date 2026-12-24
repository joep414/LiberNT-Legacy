/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Counts how often the code under test moves from one element of an array to another
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>

/* The page that holds the first byte of an element belongs to that element; elements are larger than a page */
void *AllocatePages(size_t Size);
void WatchPages(char *First, size_t ElementSize, unsigned Count);
unsigned long StopWatchingPages(void);
