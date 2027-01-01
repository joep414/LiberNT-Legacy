/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display driver surfaces that DirectDraw shares with wined3d
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

struct wined3d_device;
struct wined3d_texture;
struct xddm_device;
struct xddm_storage;

struct xddm_device *__cdecl wined3d_xddm_device_acquire(struct wined3d_device *device);
void __cdecl wined3d_xddm_device_release(struct xddm_device *kernel);
HANDLE __cdecl wined3d_xddm_device_object(const struct xddm_device *kernel);
BOOL __cdecl wined3d_xddm_device_refresh(struct xddm_device *kernel, DWORD *mode);
void __cdecl wined3d_xddm_device_show_desktop(struct xddm_device *kernel);

HRESULT __cdecl wined3d_xddm_chain_create(struct wined3d_device *device, const DDPIXELFORMAT *format, DWORD caps,
        DWORD width, DWORD height, unsigned int count, struct xddm_storage **chain);
void __cdecl wined3d_xddm_chain_incref(struct xddm_storage *chain);
void __cdecl wined3d_xddm_chain_decref(struct xddm_storage *chain);
HRESULT __cdecl wined3d_xddm_chain_restore(struct xddm_storage *chain);
HANDLE __cdecl wined3d_xddm_chain_surface(const struct xddm_storage *chain, unsigned int index, LONG *pitch);
HRESULT __cdecl wined3d_xddm_chain_flip(struct xddm_storage *chain, unsigned int index, DWORD flags);

void __cdecl wined3d_xddm_texture_attach(struct wined3d_texture *texture, struct xddm_storage *chain, unsigned int index);
void __cdecl wined3d_xddm_texture_sync(struct wined3d_texture *texture, BOOL write);
