/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Verify which items of a Settings dropdown menu are in view and how far the page scrolls per step
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include "base/applications/systemsettings/menuview.h"

static int Failures;

static void
Check(int Condition, const char *Message)
{
    if (!Condition)
    {
        fprintf(stderr, "FAIL: %s\n", Message);
        Failures++;
    }
}

static void
TestRows(void)
{
    int Above;

    Check(SettingsMenuRows(5, 400, 100, 32, &Above) == 5 && !Above, "a short menu opens below with every item");
    Check(SettingsMenuRows(40, 4000, 100, 32, &Above) == SETTINGS_MENU_ROWS && !Above, "a long menu is limited");
    Check(SettingsMenuRows(10, 100, 400, 32, &Above) == 10 && Above, "a menu without room below opens above");
    Check(SettingsMenuRows(10, 200, 100, 32, &Above) == 6 && !Above, "a menu keeps to the side with more room");
    Check(SettingsMenuRows(10, 0, 0, 32, &Above) == 1, "a menu always shows an item");
}

static void
TestReveal(void)
{
    Check(SettingsMenuClampTop(-3, 40, 15) == 0, "a menu does not scroll above its first item");
    Check(SettingsMenuClampTop(39, 40, 15) == 25, "a menu does not scroll past its last item");
    Check(SettingsMenuClampTop(4, 5, 15) == 0, "a menu with every item in view does not scroll");
    Check(SettingsMenuReveal(10, 12, 40, 15) == 10, "an item in view does not move the menu");
    Check(SettingsMenuReveal(10, 3, 40, 15) == 3, "an item above the view becomes the first");
    Check(SettingsMenuReveal(10, 25, 40, 15) == 11, "an item below the view becomes the last");
    Check(SettingsMenuReveal(10, -1, 40, 15) == 10, "no selection leaves the menu where it is");
}

static void
TestThumb(void)
{
    int Length, Offset, Top;

    Check(SettingsMenuThumb(0, 40, 15, 400, 20, &Length) == 0 && Length == 150, "the thumb shows the part in view");
    Check(SettingsMenuThumb(25, 40, 15, 400, 20, &Length) == 250, "the last item puts the thumb at the end");
    SettingsMenuThumb(0, 4000, 15, 400, 20, &Length);
    Check(Length == 20, "the thumb of a very long menu can still be grabbed");
    Check(SettingsMenuThumb(0, 15, 15, 400, 20, &Length) == 0 && Length == 400, "a full view fills the track");
    Check(SettingsMenuThumb(0, 40, 15, 10, 20, &Length) == 0 && Length == 10, "the thumb stays in a short track");

    for (Top = 0; Top <= 25; Top++)
    {
        Offset = SettingsMenuThumb(Top, 40, 15, 400, 20, &Length);
        Check(SettingsMenuTopFromThumb(Offset, 40, 15, 400, Length) == Top, "a thumb that is not moved scrolls nothing");
    }
    Check(SettingsMenuTopFromThumb(-50, 40, 15, 400, 150) == 0, "dragging above the track stops at the first item");
    Check(SettingsMenuTopFromThumb(900, 40, 15, 400, 150) == 25, "dragging below the track stops at the last item");
    Check(SettingsMenuTopFromThumb(5, 40, 15, 10, 10) == 0, "a thumb that fills its track scrolls nothing");
}

static void
TestScroll(void)
{
    int Distance, Step, Moves;

    Check(SettingsScrollStep(300, 15, 1) == 100, "one interval covers a third of the way");
    Check(SettingsScrollStep(-300, 15, 1) == -100, "scrolling up mirrors scrolling down");
    Check(SettingsScrollStep(300, 0, 1) == 100, "a step always moves the page");
    Check(SettingsScrollStep(300, 30, 1) == 166, "a late step makes up for the time that passed");
    Check(SettingsScrollStep(300, 5000, 1) == 300, "a very late step arrives");
    Check(SettingsScrollStep(1, 15, 1) == 1 && SettingsScrollStep(-1, 15, 1) == -1, "the last pixel is not lost");
    Check(SettingsScrollStep(0, 15, 1) == 0, "a page that has arrived stays");

    for (Distance = -1000, Moves = 0; Distance && Moves < 100; Distance -= Step, Moves++)
    {
        Step = SettingsScrollStep(Distance, 15, 0);
        Check(Step < 0 && Step >= Distance, "a step moves towards the end and not past it");
    }
    Check(Distance == 0, "the page arrives");
}

int main(void)
{
    TestRows();
    TestReveal();
    TestThumb();
    TestScroll();
    return Failures ? 1 : 0;
}
