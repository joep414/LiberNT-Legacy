/*
 * PROJECT:     LiberNT Media Foundation Platform
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Lets other threads of the process use an object directly
 */

#pragma once

/* What an object returns when it is asked for IMarshal */
HRESULT mf_create_marshaler(void *object, void **out);
