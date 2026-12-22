#pragma once

extern BOOL gbBaseVideo;

NTSTATUS
NTAPI
InitVideo(VOID);

VOID
UserLoadVgaDriver(VOID);

LONG
NTAPI
UserAttachConsole(VOID);

LONG
NTAPI
UserDetachConsole(VOID);
