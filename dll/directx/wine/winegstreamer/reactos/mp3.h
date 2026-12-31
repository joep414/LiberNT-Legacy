/*
 * PROJECT:     LiberNT Windows Media reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MPEG audio layer 3 files for the Windows Media reader
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#pragma once

#include "asf.h"

struct mp3_file;

/* Describes the file as a single audio stream in 'file', which asf_free_file() releases. */
HRESULT mp3_open(struct mp3_file **out, struct asf_file *file, asf_read_callback read,
        void *context, UINT64 file_size);
void mp3_close(struct mp3_file *mp3);

/* Decodes to 'output', or returns the compressed frames when it is NULL. Restarts at the beginning. */
HRESULT mp3_set_output(struct mp3_file *mp3, const struct wg_format *output);
HRESULT mp3_seek(struct mp3_file *mp3, UINT64 time);

/* The data stays valid until the next call. Returns S_FALSE at the end of the file. */
HRESULT mp3_read(struct mp3_file *mp3, const BYTE **data, DWORD *size, UINT64 *pts, UINT64 *duration);
