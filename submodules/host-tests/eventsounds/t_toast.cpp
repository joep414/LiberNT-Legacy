/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A toast plays its own sound event, or the notification sound when the scheme does not have that event
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "eventsounds.h"

typedef void *HKEY;
#define HKEY_CURRENT_USER ((HKEY)1)
#define KEY_READ 0x20019
#define ARRAYSIZE _countof
#define wcsicmp wcscasecmp
#define wcsnicmp wcsncasecmp
#define swprintf(Text, Size, Format, Name) swprintf(Text, Size, L"AppEvents\\Schemes\\Apps\\.Default\\%ls", Name)

struct popup
{
    BOOL silent;
    WCHAR *audio;
};

static PCWSTR Registered;
static int Keys;

static __attribute__((unused)) int RegOpenKeyExW(HKEY Root, PCWSTR Path, DWORD Options, DWORD Access, HKEY *Key)
{
    if (!Registered || wcscmp(Path, Registered))
        return 2;
    Keys++;
    return 0;
}

static __attribute__((unused)) int RegCloseKey(HKEY Key)
{
    Keys--;
    return 0;
}

#include "toast.inc"

static void Show(const char *What, BOOL Silent, PCWSTR Audio, PCWSTR Expected)
{
    WCHAR Text[128];
    struct popup Popup = { Silent, Audio ? wcscpy(Text, Audio) : NULL };

    play_audio(&Popup);
    Expect(What, Expected);
    HOST_CHECK(!Keys);
}

int main()
{
    Show("no sound named", FALSE, NULL, L"SystemNotification");
    Show("silent", TRUE, NULL, L"");
    Show("event the scheme does not have", FALSE, L"ms-winsoundevent:Notification.Reminder", L"SystemNotification");
    Show("mail", FALSE, L"ms-winsoundevent:Notification.Mail", L"MailBeep");
    Registered = L"AppEvents\\Schemes\\Apps\\.Default\\Notification.Reminder";
    Show("event the scheme has", FALSE, L"ms-winsoundevent:Notification.Reminder", L"Notification.Reminder");
    Registered = L"AppEvents\\Schemes\\Apps\\.Default\\Notification.Default";
    Show("scheme with the default event", FALSE, NULL, L"Notification.Default");
    return HOST_CHECK_DONE();
}
