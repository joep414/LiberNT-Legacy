
list(APPEND SOURCE
    AntialiasFill.c
    AntialiasPixelOffset.c
    ClearTypeText.c
    EncoderParameters.c
    FillPixels.c
    FlattenPath.c
    FontFamilyLookup.c
    FontFamilyName.c
    PenPixels.c
    PenUnit.c
    ScaleOnScreen.c
    ScalePixels.c
    SourceCopyLines.c
    WidenPath.c
    testlist.c)

add_executable(gdiplus_apitest ${SOURCE})
target_link_libraries(gdiplus_apitest uuid)
set_module_type(gdiplus_apitest win32cui)
add_importlibs(gdiplus_apitest gdiplus user32 gdi32 msvcrt kernel32)
add_rostests_file(TARGET gdiplus_apitest)
