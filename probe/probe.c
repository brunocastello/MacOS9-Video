/* VideoProbe: writes the graphics card's registry properties and display registers to "Video Probe" on the
 * desktop. It never writes to the card. Written with the help of Claude (Anthropic). */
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
#include <NameRegistry.h>

static short gFile = 0, gVol = 0;
static char gLine[400];
static int gLen = 0;
static void Put(const char *s) { while (*s && gLen < 390) gLine[gLen++] = *s++; }
static void Hex(UInt32 v, int digits)
{
    static const char h[] = "0123456789ABCDEF";
    while (digits-- && gLen < 390) gLine[gLen++] = h[(v >> (digits * 4)) & 15];
}
/* flushed line by line: a crash still leaves everything up to it */
static void End(void)
{
    long n;
    gLine[gLen++] = '\r';
    n = gLen;
    (void)FSWrite(gFile, &n, gLine);
    (void)FlushVol(NULL, gVol);
    gLen = 0;
}

static UInt32 Read32LE(volatile UInt8 *base, UInt32 at)
{
    UInt32 v;
    __asm__ volatile("lwbrx %0,0,%1" : "=r"(v) : "r"(base + at));
    __asm__ volatile("eieio");
    return v;
}

static long Property(const RegEntryID *entry, const char *name, UInt32 *value, long room)
{
    RegPropertyValueSize size = room;
    long i, words;
    if (RegistryPropertyGet(entry, name, value, &size) != noErr) return 0;
    words = size / 4;
    Put("    "); Put(name); Put(":");
    for (i = 0; i < words; i++) { Put(" "); Hex(value[i], 8); }
    End();
    return words;
}

static const struct { UInt16 at; const char *name; } kRegisters[] = {
    { 0x0050, "CRTC_GEN_CNTL" }, { 0x0054, "CRTC_EXT_CNTL" }, { 0x0058, "DAC_CNTL" }, { 0x007C, "DAC_CNTL2" },
    { 0x00F8, "CONFIG_MEMSIZE" }, { 0x0200, "CRTC_H_TOTAL_DISP" }, { 0x0204, "CRTC_H_SYNC" },
    { 0x0208, "CRTC_V_TOTAL_DISP" }, { 0x020C, "CRTC_V_SYNC" }, { 0x0224, "CRTC_OFFSET" },
    { 0x0228, "CRTC_OFFSET_CNTL" }, { 0x022C, "CRTC_PITCH" }, { 0x023C, "DISPLAY_BASE_ADDR" },
    { 0x0284, "FP_GEN_CNTL" }, { 0x028C, "FP_HORZ_STRETCH" }, { 0x0290, "FP_VERT_STRETCH" },
    { 0x02D0, "LVDS_GEN_CNTL" }, { 0x03F8, "CRTC2_GEN_CNTL" }, { 0x0B00, "SURFACE_CNTL" },
    { 0x0B04, "SURFACE0_LOWER" }, { 0x0B08, "SURFACE0_UPPER" }, { 0x0B0C, "SURFACE0_INFO" },
};

/* The registers are the card's third address (configuration offset 0x18). */
static void Card(const RegEntryID *entry)
{
    static UInt32 assigned[40], mapped[8];
    long cells, count, i;
    UInt32 base = 0;
    cells = Property(entry, "assigned-addresses", assigned, sizeof(assigned));
    count = Property(entry, "AAPL,address", mapped, sizeof(mapped));
    for (i = 0; i * 5 + 4 < cells; i++)
        if ((assigned[i * 5] & 0xFF) == 0x18 && i < count && assigned[i * 5 + 4] >= 0x1000) base = mapped[i];
    if (!base) return;
    Put("registers at "); Hex(base, 8); End();
    for (i = 0; i < (long)(sizeof(kRegisters) / sizeof(kRegisters[0])); i++) {
        Put("    "); Hex(kRegisters[i].at, 4); Put(" "); Put(kRegisters[i].name); Put(" = ");
        End();                                      /* the name is on disk before the read */
        Put("        "); Hex(Read32LE((volatile UInt8 *)base, kRegisters[i].at), 8);
        End();
    }
}

static void Registry(void)
{
    RegEntryIter cookie;
    RegEntryID entry;
    RegEntryIterationOp op = kRegIterSubTrees;
    Boolean done = false;
    static char path[512];
    static UInt32 value[8];
    if (RegistryEntryIDInit(&entry) != noErr || RegistryEntryIterateCreate(&cookie) != noErr) return;
    while (RegistryEntryIterate(&cookie, op, &entry, &done) == noErr && !done) {
        RegPathNameSize size = 0;
        const char *p;
        int ours = 0;
        op = kRegIterContinue;
        if (RegistryEntryToPathSize(&entry, &size) == noErr && size < sizeof(path) &&
            RegistryCStrEntryToPath(&entry, path, sizeof(path)) == noErr) {
            for (p = path; *p; p++)
                if (p[0] == 'S' && p[1] == 'n' && p[2] == 'o' && p[3] == 'w' && p[4] == 'y') ours = 1;
            if (ours) {
                Put(path); End();
                (void)Property(&entry, "vendor-id", value, sizeof(value));
                (void)Property(&entry, "device-id", value, sizeof(value));
                Card(&entry);
            }
        }
        (void)RegistryEntryIDDispose(&entry);
    }
    (void)RegistryEntryIterateDispose(&cookie);
}

static void Screen(void)
{
    GDHandle device = GetMainDevice();
    PixMapHandle map = (**device).gdPMap;
    Put("screen: base "); Hex((UInt32)(**map).baseAddr, 8);
    Put(" rowBytes "); Hex((**map).rowBytes & 0x3FFF, 4);
    Put(" depth "); Hex((**map).pixelSize, 2);
    Put(" width "); Hex((**map).bounds.right - (**map).bounds.left, 4);
    Put(" height "); Hex((**map).bounds.bottom - (**map).bounds.top, 4);
    End();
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
        (void)FSMakeFSSpec(gVol, dir, "\pVideo Probe", &spec);
        (void)FSpDelete(&spec);
        if (FSpCreate(&spec, 'ttxt', 'TEXT', smSystemScript) == noErr && FSpOpenDF(&spec, fsWrPerm, &gFile) == noErr) {
            Screen();
            Registry();
            Put("end"); End();
            (void)FSClose(gFile);
            saved = 1;
        }
    }

    SetRect(&r, 60, 80, 460, 160);
    w = NewWindow(NULL, &r, "\pVideo Probe", true, noGrowDocProc, (WindowPtr)-1L, false, 0);
    SetPort(w);
    TextSize(12);
    MoveTo(16, 30);
    DrawString(saved ? "\pSaved: Video Probe, on the desktop." : "\pThe file could not be written.");
    MoveTo(16, 52);
    DrawString("\pClick or press a key to quit.");
    FlushEvents(everyEvent, 0);
    while (!(WaitNextEvent(everyEvent, &e, 30, NULL) && (e.what == mouseDown || e.what == keyDown))) {}
    return 0;
}
