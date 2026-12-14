/* DriverTest: runs the video driver's own code inside an application, before it goes into the ROM.
 * Shows millions, thousands and 256 colors, then puts the desktop back. Log: "Driver Test" on the desktop.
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

#define SNOWY_IN_APPLICATION
#include "../driver/snowy.c"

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

static void Wait(void) { UInt32 t; Delay(7 * 60, &t); }

static int FindPanel(RegEntryID *entry)
{
    RegEntryIter cookie;
    Boolean done = false;
    int found = 0;
    if (RegistryEntryIDInit(entry) != noErr || RegistryEntryIterateCreate(&cookie) != noErr) return 0;
    found = RegistryEntrySearch(&cookie, kRegIterSubTrees, entry, &done, "name", "ATY,Snowy_A", 12) == noErr && !done;
    (void)RegistryEntryIterateDispose(&cookie);
    return found;
}

/* Four bands (red, green, blue, gray) crossed by thin white diagonals and vertical lines. Each row is
 * written 32 bits at a time, as QuickDraw fills: wrong tiling or byte order breaks the lines. */
static void Draw(long depth)
{
    static UInt32 row[1024];
    long x, y, i, bytes = RowBytes(depth);
    for (y = 0; y < g.height; y++) {
        int band = (int)(y * 4 / g.height);
        volatile UInt32 *line = (volatile UInt32 *)(Base() + y * bytes);
        for (x = 0; x < g.width; x++) {
            long step = x * 32 / g.width;
            int white = (x + y) % 96 == 0 || x % 128 == 0;
            if (depth == 8) ((UInt8 *)row)[x] = (UInt8)(white ? 127 : band * 32 + step);
            else if (depth == 15) {
                UInt16 v = (UInt16)step;
                ((UInt16 *)row)[x] = (UInt16)(white ? 0x7FFF : band == 0 ? v << 10 : band == 1 ? v << 5 : band == 2 ? v
                                                                : (v << 10) | (v << 5) | v);
            } else {
                UInt32 v = (UInt32)step * 8 + 7;
                row[x] = white ? 0x00FFFFFFUL : band == 0 ? v << 16 : band == 1 ? v << 8 : band == 2 ? v : v * 0x010101UL;
            }
        }
        for (i = 0; i < bytes / 4; i++) line[i] = row[i];
    }
    __asm__ volatile("eieio");
}

static OSStatus Switch(long depthMode)
{
    VDSwitchInfoRec s;
    OSStatus err;
    s.csMode = (unsigned short)depthMode; s.csData = kModeID; s.csPage = 0; s.csBaseAddr = 0;
    err = DoControl(cscSwitchMode, &s);
    Log("switch to mode", depthMode); Log("  result", err);
    return err;
}

static void Run(void)
{
    RegEntryID panel;
    VDResolutionInfoRec resolution;
    VDVideoParametersInfoRec parameters;
    VPBlock block;
    ColorSpec colors[128];
    VDSetEntryRecord entries;
    long i, depth, err;

    if (!FindPanel(&panel)) { Log("panel node not found", 0); return; }
    err = InitVideo(&panel);
    Log("initialize", err);
    if (err) return;
    Log("width", g.width); Log("height", g.height); Log("pitch", g.pitch); Log("offset", g.offset); Log("depth", g.depth);
    if (g.depth != 32) { Log("not in millions: stopping", 0); return; }
    resolution.csPreviousDisplayModeID = kDisplayModeIDFindFirstResolution;
    Log("next resolution", DoStatus(cscGetNextResolution, &resolution));
    for (depth = kDepthMode1; depth <= kDepthMode3; depth++) {
        parameters.csDisplayModeID = kModeID; parameters.csDepthMode = (DepthMode)depth; parameters.csVPBlockPtr = &block;
        Log("video parameters", DoStatus(cscGetVideoParameters, &parameters));
        Log("  row bytes", block.vpRowBytes); Log("  pixel size", block.vpPixelSize);
    }
    Log("open", OpenVideo());
    Log("interrupt service", g.vbl != 0);

    HideCursor();
    Draw(32);
    Wait();
    if (!Switch(kDepthMode2)) { Draw(15); Wait(); }
    if (!Switch(kDepthMode1)) {
        for (i = 0; i < 128; i++) {
            UInt16 v = (UInt16)((i % 32) * 0x842);
            colors[i].value = (short)i;
            colors[i].rgb.red = i < 32 || i >= 96 ? v : 0;
            colors[i].rgb.green = (i >= 32 && i < 64) || i >= 96 ? v : 0;
            colors[i].rgb.blue = i >= 64 ? v : 0;
        }
        entries.csStart = 0; entries.csCount = 127; entries.csTable = colors;
        Log("set entries", DoControl(cscSetEntries, &entries));
        Draw(8);
        Wait();
    }
    (void)Switch(kDepthMode3);
    Log("frames counted", g.frames);
    Log("close", CloseVideo());
    ShowCursor();
    PaintBehind(FrontWindow(), GetGrayRgn());
    DrawMenuBar();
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
        (void)FSMakeFSSpec(gVol, dir, "\pDriver Test", &spec);
        (void)FSpDelete(&spec);
        if (FSpCreate(&spec, 'ttxt', 'TEXT', smSystemScript) == noErr && FSpOpenDF(&spec, fsWrPerm, &gFile) == noErr) {
            Run();
            Log("end", 0);
            (void)FSClose(gFile);
            saved = 1;
        }
    }

    SetRect(&r, 60, 80, 460, 160);
    w = NewWindow(NULL, &r, "\pDriver Test", true, noGrowDocProc, (WindowPtr)-1L, false, 0);
    SetPort(w);
    TextSize(12);
    MoveTo(16, 30);
    DrawString(saved ? "\pSaved: Driver Test, on the desktop." : "\pThe file could not be written.");
    MoveTo(16, 52);
    DrawString("\pClick or press a key to quit.");
    FlushEvents(everyEvent, 0);
    while (!(WaitNextEvent(everyEvent, &e, 30, NULL) && (e.what == mouseDown || e.what == keyDown))) {}
    return 0;
}
