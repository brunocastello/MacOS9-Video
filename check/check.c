/* DriverCheck: saves what the video driver was asked to do, to "Driver Check" on the desktop. Changes nothing.
 * Written with the help of Claude (Anthropic). */
#include <Quickdraw.h>
#include <Fonts.h>
#include <Windows.h>
#include <Menus.h>
#include <TextEdit.h>
#include <Dialogs.h>
#include <Events.h>
#include <Files.h>
#include <Folders.h>
#include <Script.h>

#include <Devices.h>
#include <Errors.h>
#include "../driver/diag.h"

static short gFile = 0, gVol = 0;
static void Log(const char *what, long v)
{
    char line[120], digits[12];
    long n = 0, d = 0;
    unsigned long u = v < 0 ? -v : v;
    while (*what && n < 90) line[n++] = *what++;
    line[n++] = ' ';
    if (v < 0) line[n++] = '-';
    do { digits[d++] = (char)('0' + u % 10); u /= 10; } while (u);
    while (d) line[n++] = digits[--d];
    line[n++] = '\r';
    (void)FSWrite(gFile, &n, line);
    (void)FlushVol(NULL, gVol);
}

static void Hex(const char *what, unsigned long v)
{
    static const char h[] = "0123456789ABCDEF";
    char line[60];
    long n = 0;
    int i;
    while (*what && n < 40) line[n++] = *what++;
    line[n++] = ' ';
    for (i = 28; i >= 0; i -= 4) line[n++] = h[(v >> i) & 15];
    line[n++] = '\r';
    (void)FSWrite(gFile, &n, line);
}

static void Run(void)
{
    static Diag diag;
    CntrlParam pb;
    long i, first;
    OSErr err;
    Diag *where = &diag;

    pb.ioCompletion = 0;
    pb.ioNamePtr = 0;
    pb.ioVRefNum = 0;
    pb.ioCRefNum = (**GetMainDevice()).gdRefNum;
    pb.csCode = kDiagCode;
    BlockMoveData(&where, pb.csParam, sizeof(where));
    err = PBStatusSync((ParmBlkPtr)&pb);
    Log("status", err);
    if (err) return;
    Log("screen depth", (**(**GetMainDevice()).gdPMap).pixelSize);
    Log("driver depth", diag.depth);
    Hex("CRTC_GEN_CNTL", diag.genControl);
    Hex("SURFACE_CNTL", diag.surfaceControl);
    Hex("CRTC_OFFSET_CNTL", diag.offsetControl);
    Hex("SURFACE7_INFO", diag.surfaceInfo7);
    Log("calls", diag.calls);
    first = diag.calls > kDiagSlots ? diag.calls - kDiagSlots : 0;
    for (i = first; i < diag.calls; i++) {
        const DiagRecord *r = &diag.record[i % kDiagSlots];
        Log("-- code", r->code); Log("   depth", r->depth); Log("   a", r->a); Log("   b", r->b);
        Hex("   s0", r->s0); Hex("   s1", r->s1); Hex("   s2", r->s2);
    }
}

int main(void)
{
    long dir;
    FSSpec spec;
    Rect r;
    WindowPtr w;
    EventRecord e;
    int saved = 0;

    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();

    if (FindFolder(kOnSystemDisk, kDesktopFolderType, kDontCreateFolder, &gVol, &dir) == noErr) {
        (void)FSMakeFSSpec(gVol, dir, "\pDriver Check", &spec);
        (void)FSpDelete(&spec);
        if (FSpCreate(&spec, 'ttxt', 'TEXT', smSystemScript) == noErr && FSpOpenDF(&spec, fsWrPerm, &gFile) == noErr) {
            Run();
            Log("end", 0);
            (void)FSClose(gFile);
            saved = 1;
        }
    }

    SetRect(&r, 60, 80, 460, 160);
    w = NewWindow(NULL, &r, "\pDriver Check", true, noGrowDocProc, (WindowPtr)-1L, false, 0);
    SetPort(w);
    TextSize(12);
    MoveTo(16, 30);
    DrawString(saved ? "\pSaved: Driver Check, on the desktop." : "\pThe file could not be written.");
    MoveTo(16, 52);
    DrawString("\pClick or press a key to quit.");
    FlushEvents(everyEvent, 0);
    while (!(WaitNextEvent(everyEvent, &e, 30, NULL) && (e.what == mouseDown || e.what == keyDown))) {}
    return 0;
}
