/* ScaleTest: shows 800x600 and 640x480 stretched to the panel by the card's scaler, three ways each, then puts
 * every register back. Draws 8 MB into the video memory, away from the desktop. A restart also undoes it all.
 * Log: "Scale Test" on the desktop. Written with the help of Claude (Anthropic). */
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

#define H_SYNC          0x0204
#define V_SYNC          0x020C
#define FP_HORZ         0x028C
#define FP_VERT         0x0290
#define kPage           0x00800000UL
#define kStride         1024

static short gFile = 0, gVol = 0;
static void Log(const char *what, unsigned long v)
{
    static const char h[] = "0123456789ABCDEF";
    char line[80];
    long n = 0;
    int i;
    while (*what && n < 60) line[n++] = *what++;
    line[n++] = ' ';
    for (i = 28; i >= 0; i -= 4) line[n++] = h[(v >> i) & 15];
    line[n++] = '\r';
    (void)FSWrite(gFile, &n, line);
    (void)FlushVol(NULL, gVol);
}

/* white frame, color bands, thin diagonals, and one to three black squares that number the try */
static void Draw(long width, long height, int number)
{
    static UInt32 row[kStride];
    long x, y;
    for (y = 0; y < height; y++) {
        volatile UInt32 *line = (volatile UInt32 *)(g.memory + kPage + y * kStride * 4);
        int band = (int)(y * 4 / height);
        for (x = 0; x < width; x++) {
            UInt32 v = (UInt32)(x * 256 / width);
            UInt32 c = band == 0 ? v << 16 : band == 1 ? v << 8 : band == 2 ? v : v * 0x010101UL;
            if (x < 6 || y < 6 || x >= width - 6 || y >= height - 6 || (x + y) % 96 == 0) c = 0x00FFFFFFUL;
            if (y >= 30 && y < 70 && x >= 30 && x < 30 + number * 60 && (x - 30) % 60 < 40) c = 0;
            row[x] = c;
        }
        for (x = 0; x < width; x++) line[x] = row[x];
    }
    __asm__ volatile("eieio");
}

/* way 1: the scaler only; way 2: also the displayed size; way 3: the totals shrink with it, as radeonfb does */
static void Try(long width, long height, int way)
{
    static const UInt32 kSaved[] = { CRTC_OFFSET, CRTC_OFFSET_CNTL, SURFACE_CNTL, H_TOTAL_DISP, V_TOTAL_DISP,
                                     H_SYNC, V_SYNC, FP_HORZ, FP_VERT };
    UInt32 saved[9], htd, vtd, horz, vert, t;
    int i;
    for (i = 0; i < 9; i++) saved[i] = Reg(kSaved[i]);
    htd = saved[3];
    vtd = saved[4];
    Log("width", width); Log("way", way);
    Draw(width, height, way);

    horz = ((UInt32)(g.width / 8 - 1) << 16) | ((width * 4096 + g.width / 2) / g.width) | (1UL << 25) | (1UL << 26);
    vert = ((UInt32)(g.height - 1) << 12) | ((height * 4096 + g.height / 2) / g.height) | (1UL << 25) | (1UL << 26);
    SetReg(SURFACE_CNTL, (saved[2] & ~kSwapFields) | kSwap32);
    SetReg(CRTC_OFFSET_CNTL, saved[1] & ~kTiled);
    SetReg(CRTC_OFFSET, kPage);
    if (way >= 2) {
        UInt32 htotal = htd & 0xFFFF, vtotal = vtd & 0xFFFF;
        if (way == 3) {
            UInt32 moveH = (UInt32)(g.width - width) / 8, moveV = (UInt32)(g.height - height);
            UInt32 hs = saved[5], vs = saved[6];
            htotal -= moveH;
            vtotal -= moveV;
            SetReg(H_SYNC, (hs & ~0x1FFFUL) | ((hs & 0x1FFF) - moveH * 8));
            SetReg(V_SYNC, (vs & ~0xFFFUL) | ((vs & 0xFFF) - moveV));
        }
        SetReg(H_TOTAL_DISP, htotal | ((UInt32)(width / 8 - 1) << 16));
        SetReg(V_TOTAL_DISP, vtotal | ((UInt32)(height - 1) << 16));
    }
    SetReg(FP_HORZ, horz);
    SetReg(FP_VERT, vert);
    Log("  H", Reg(H_TOTAL_DISP)); Log("  V", Reg(V_TOTAL_DISP));
    Log("  stretch H", Reg(FP_HORZ)); Log("  stretch V", Reg(FP_VERT));
    Delay(6 * 60, &t);
    for (i = 8; i >= 0; i--) SetReg(kSaved[i], saved[i]);
    Log("restored", way);
    Delay(2 * 60, &t);
}

static void Run(void)
{
    UInt32 gen, offsetControl;
    int way;
    if (FindCard() != noErr) { Log("card not found", 0); return; }
    gen = Reg(CRTC_GEN_CNTL);
    offsetControl = Reg(CRTC_OFFSET_CNTL);
    g.width = (long)(((Reg(H_TOTAL_DISP) >> 16) & 0x1FF) + 1) * 8;
    g.height = (long)((Reg(V_TOTAL_DISP) >> 16) & 0xFFF) + 1;
    Log("CRTC_GEN_CNTL", gen); Log("CRTC_OFFSET_CNTL", offsetControl);
    Log("H", Reg(H_TOTAL_DISP)); Log("H sync", Reg(H_SYNC)); Log("V", Reg(V_TOTAL_DISP)); Log("V sync", Reg(V_SYNC));
    Log("stretch H", Reg(FP_HORZ)); Log("stretch V", Reg(FP_VERT));
    if ((gen & 0xF00) != 0x600 || g.width != 1024 || g.height != 768) {
        Log("needs 1024x768 in millions: nothing was changed", 0);
        return;
    }
    HideCursor();
    for (way = 1; way <= 3; way++) Try(800, 600, way);
    for (way = 1; way <= 3; way++) Try(640, 480, way);
    ShowCursor();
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
        (void)FSMakeFSSpec(gVol, dir, "\pScale Test", &spec);
        (void)FSpDelete(&spec);
        if (FSpCreate(&spec, 'ttxt', 'TEXT', smSystemScript) == noErr && FSpOpenDF(&spec, fsWrPerm, &gFile) == noErr) {
            Run();
            Log("end", 0);
            (void)FSClose(gFile);
            saved = 1;
        }
    }

    SetRect(&r, 60, 80, 460, 160);
    w = NewWindow(NULL, &r, "\pScale Test", true, noGrowDocProc, (WindowPtr)-1L, false, 0);
    SetPort(w);
    TextSize(12);
    MoveTo(16, 30);
    DrawString(saved ? "\pSaved: Scale Test, on the desktop." : "\pThe file could not be written.");
    MoveTo(16, 52);
    DrawString("\pClick or press a key to quit.");
    FlushEvents(everyEvent, 0);
    while (!(WaitNextEvent(everyEvent, &e, 30, NULL) && (e.what == mouseDown || e.what == keyDown))) {}
    return 0;
}
