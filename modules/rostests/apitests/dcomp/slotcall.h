/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Calls a COM method by its slot with a prototype, since stdcall takes no variable arguments on i386
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef HRESULT (STDMETHODCALLTYPE *SLOT_CALL_0)(void *);
typedef HRESULT (STDMETHODCALLTYPE *SLOT_CALL_1)(void *, ULONG_PTR);
typedef HRESULT (STDMETHODCALLTYPE *SLOT_CALL_2)(void *, ULONG_PTR, ULONG_PTR);
typedef HRESULT (STDMETHODCALLTYPE *SLOT_CALL_3)(void *, ULONG_PTR, ULONG_PTR, ULONG_PTR);
typedef HRESULT (STDMETHODCALLTYPE *SLOT_CALL_4)(void *, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR);
typedef HRESULT (STDMETHODCALLTYPE *SLOT_CALL_5)(void *, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR);

#define SLOT(Object, Slot) ((*(void ***)(Object))[Slot])
#define CALL_0(o, s) ((SLOT_CALL_0)SLOT(o, s))(o)
#define CALL_1(o, s, a) ((SLOT_CALL_1)SLOT(o, s))(o, (ULONG_PTR)(a))
#define CALL_2(o, s, a, b) ((SLOT_CALL_2)SLOT(o, s))(o, (ULONG_PTR)(a), (ULONG_PTR)(b))
#define CALL_3(o, s, a, b, c) ((SLOT_CALL_3)SLOT(o, s))(o, (ULONG_PTR)(a), (ULONG_PTR)(b), (ULONG_PTR)(c))
#define CALL_4(o, s, a, b, c, d) \
    ((SLOT_CALL_4)SLOT(o, s))(o, (ULONG_PTR)(a), (ULONG_PTR)(b), (ULONG_PTR)(c), (ULONG_PTR)(d))
#define CALL_5(o, s, a, b, c, d, e) \
    ((SLOT_CALL_5)SLOT(o, s))(o, (ULONG_PTR)(a), (ULONG_PTR)(b), (ULONG_PTR)(c), (ULONG_PTR)(d), (ULONG_PTR)(e))
#define CALL_PICK(o, s, a, b, c, d, e, Name, ...) Name
#define CALL(...) CALL_PICK(__VA_ARGS__, CALL_5, CALL_4, CALL_3, CALL_2, CALL_1, CALL_0, )(__VA_ARGS__)
