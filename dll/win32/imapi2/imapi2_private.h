/*
 * PROJECT:     LiberNT Image Mastering API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Shared declarations of version 2
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#pragma once

#define COBJMACROS
#include <stdarg.h>
#include <stdlib.h>

#include <windef.h>
#include <winbase.h>
#include <winerror.h>
#include <objbase.h>
#include <oleauto.h>
#include <olectl.h>
#include <imapi2.h>
#include <wine/debug.h>

extern LONG module_ref;

HRESULT disc_master_create(REFIID iid, void **out);
HRESULT disc_recorder_create(REFIID iid, void **out);

/* The type description of an interface or class of the type library */
HRESULT get_type_info(REFGUID guid, ITypeInfo **info);
