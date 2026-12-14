/* ColorFix: moves the surface region off the screen while the system runs, to check the colors before the
 * driver in the ROM is changed. A restart undoes it. Written with the help of Claude (Anthropic). */
#include <Quickdraw.h>
#include <Fonts.h>
#include <Windows.h>
#include <Menus.h>
#include <TextEdit.h>
#include <Dialogs.h>
#include <Events.h>

#define SNOWY_IN_APPLICATION
#include "../driver/snowy.c"

int main(void)
{
    Rect r;
    WindowPtr w;
    EventRecord e;
    int n, moved = 0;

    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();

    if (FindCard() == noErr) {
        UInt32 offset = Reg(CRTC_OFFSET) & 0x07FFFFFF;
        for (n = 0; n < 8; n++)
            if (Reg(SURFACE_LOWER(n)) <= offset && offset <= Reg(SURFACE_UPPER(n))) {
                SetReg(SURFACE_INFO(n), 0);
                SetReg(SURFACE_LOWER(n), 0);
                SetReg(SURFACE_UPPER(n), 0x1F);
                moved++;
            }
        PaintBehind(FrontWindow(), GetGrayRgn());
        DrawMenuBar();
    }

    SetRect(&r, 60, 80, 480, 180);
    w = NewWindow(NULL, &r, "\pColorFix", true, noGrowDocProc, (WindowPtr)-1L, false, 0);
    SetPort(w);
    TextSize(12);
    MoveTo(16, 30);
    DrawString(moved ? "\pDone. Now switch the depth in Monitors." : "\pNo region over the screen: nothing done.");
    MoveTo(16, 52);
    DrawString("\pClick or press a key to quit.");
    FlushEvents(everyEvent, 0);
    while (!(WaitNextEvent(everyEvent, &e, 30, NULL) && (e.what == mouseDown || e.what == keyDown))) {}
    return 0;
}
