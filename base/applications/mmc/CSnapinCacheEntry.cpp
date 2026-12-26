/*
 * PROJECT:     ReactOS Management Console
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Snapin cache entry class
 * COPYRIGHT:   Copyright 2026 Eric Kohl (eric.kohl@reactos.org)
 */

#include "precomp.h"

#define NDEBUG
#include <debug.h>

#define IID_PPV_ARG(Itype, ppType) IID_##Itype, reinterpret_cast<void**>((static_cast<Itype**>(ppType)))

CSnapinCacheEntry::CSnapinCacheEntry(const CAtlString& guidString, const CAtlString& aboutGuidString, const CAtlString& name, const CAtlString& viewCommand, const CAtlString& viewIcon, BOOL bStandAlone, HIMAGELIST hImageList)
    :m_GuidString(guidString), m_AboutGuidString(aboutGuidString), m_Name(name), m_ImageNormal(-1), m_ImageOpen(-1), m_hIcon(NULL), m_ViewCommand(viewCommand), m_bStandAlone(bStandAlone)
{
    ::CLSIDFromString(m_GuidString, &m_Guid);
    ::CLSIDFromString(m_AboutGuidString, &m_AboutGuid);

    CComPtr<ISnapinAbout> pSnapinAbout;
    HRESULT hr = CoCreateInstance(m_AboutGuid, NULL, CLSCTX_INPROC, IID_PPV_ARG(ISnapinAbout, &pSnapinAbout));
    DPRINT("CoCreateInstance %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        LPOLESTR Str;

        hr = pSnapinAbout->GetProvider(&Str);
        DPRINT("GetProvider %lx\n", hr);
        if (SUCCEEDED(hr))
        {
            m_Provider = Str;
            CoTaskMemFree(Str);
        }

        hr = pSnapinAbout->GetSnapinDescription(&Str);
        DPRINT("GetDescription %lx\n", hr);
        if (SUCCEEDED(hr))
        {
            m_Description = Str;
            CoTaskMemFree(Str);
        }

        hr = pSnapinAbout->GetSnapinVersion(&Str);
        DPRINT("GetVersion %lx\n", hr);
        if (SUCCEEDED(hr))
        {
            m_Version = Str;
            CoTaskMemFree(Str);
        }

        HBITMAP hSmallImage, hSmallImageOpen, hLargeImage;
        COLORREF colorMask;

        hr = pSnapinAbout->GetStaticFolderImage(&hSmallImage,
                                                &hSmallImageOpen,
                                                &hLargeImage,
                                                &colorMask);
        if (SUCCEEDED(hr))
        {
            m_ImageNormal = ImageList_AddMasked(hImageList,
                                                hSmallImage,
                                                colorMask);

            m_ImageOpen = ImageList_AddMasked(hImageList,
                                              hSmallImageOpen,
                                              colorMask);

            DeleteObject(hSmallImage);
            DeleteObject(hSmallImageOpen);
            DeleteObject(hLargeImage);
        }

        hr = pSnapinAbout->GetSnapinImage(&m_hIcon);
    }

    if (m_ImageNormal == -1)
        LoadViewIcon(viewIcon, hImageList);
}

void
CSnapinCacheEntry::LoadViewIcon(const CAtlString& viewIcon, HIMAGELIST hImageList)
{
    HICON hLargeIcon = NULL, hSmallIcon = NULL;

    if (!viewIcon.IsEmpty())
    {
        WCHAR szPath[MAX_PATH];
        StringCchCopyW(szPath, _countof(szPath), viewIcon.GetString());
        int nIcon = PathParseIconLocationW(szPath);
        ExtractIconExW(szPath, nIcon, &hLargeIcon, &hSmallIcon, 1);
    }

    if (!hSmallIcon)
    {
        hSmallIcon = (HICON)LoadImageW(_AtlBaseModule.GetModuleInstance(), MAKEINTRESOURCEW(IDI_FOLDERICON), IMAGE_ICON,
                                       GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    }

    m_ImageNormal = m_ImageOpen = ImageList_AddIcon(hImageList, hSmallIcon);
    DestroyIcon(hSmallIcon);

    if (!m_hIcon)
        m_hIcon = hLargeIcon;
    else if (hLargeIcon)
        DestroyIcon(hLargeIcon);
}

CSnapinCacheEntry::~CSnapinCacheEntry()
{
    DestroyIcon(m_hIcon);
}
