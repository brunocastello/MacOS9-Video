/* VideoSwitch: shows thousands (15 bit) and 256 colors for some seconds each, then puts every register back.
 * The test picture is drawn 8 MB into the video memory, away from the desktop. A restart also undoes it all.
 * Log: "Video Switch" on the desktop. Written with the help of Claude (Anthropic). */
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


#define CRTC_GEN_CNTL   0x0050
#define PALETTE_INDEX   0x00B0
#define PALETTE_DATA    0x00B4
#define CONFIG_CNTL     0x00E0          /* bits 0-3: byte swapping of the two halves of the memory window */
#define DAC_CNTL2       0x007C
#define H_TOTAL_DISP    0x0200
#define V_TOTAL_DISP    0x0208
#define CRTC_OFFSET     0x0224
#define CRTC_PITCH      0x022C
#define SURFACE_CNTL    0x0B00
#define kPage           0x00800000UL
#define W               1024
#define H               768

static volatile UInt8 *gRegs = 0, *gMemory = 0;

static void Write32LE(UInt32 at, UInt32 v)
{
    __asm__ volatile("stwbrx %0,0,%1" : : "r"(v), "r"(gRegs + at) : "memory");
    __asm__ volatile("eieio");
}
static UInt32 Reg(UInt32 at) { return Read32LE(gRegs, at); }

static void Log(const char *what, UInt32 v) { Put(what); Put(" "); Hex(v, 8); End(); }

/* memory is the first address (configuration offset 0x10), registers the third (0x18) */
static void Find(void)
{
    RegEntryIter cookie;
    RegEntryID entry;
    RegEntryIterationOp op = kRegIterSubTrees;
    Boolean done = false;
    static char path[512];
    static UInt32 assigned[40], mapped[8];
    if (RegistryEntryIDInit(&entry) != noErr || RegistryEntryIterateCreate(&cookie) != noErr) return;
    while (!gRegs && RegistryEntryIterate(&cookie, op, &entry, &done) == noErr && !done) {
        RegPathNameSize size = 0;
        const char *p;
        op = kRegIterContinue;
        if (RegistryEntryToPathSize(&entry, &size) == noErr && size < sizeof(path) &&
            RegistryCStrEntryToPath(&entry, path, sizeof(path)) == noErr) {
            for (p = path; *p; p++)
                if (p[0] == 'S' && p[1] == 'n' && p[2] == 'o' && p[3] == 'w' && p[4] == 'y') break;
            if (*p) {
                long i, cells = Property(&entry, "assigned-addresses", assigned, sizeof(assigned));
                long count = Property(&entry, "AAPL,address", mapped, sizeof(mapped));
                for (i = 0; i * 5 + 4 < cells && i < count; i++) {
                    UInt32 reg = assigned[i * 5] & 0xFF, length = assigned[i * 5 + 4];
                    if (reg == 0x10 && length >= 0x01000000) gMemory = (volatile UInt8 *)mapped[i];
                    if (reg == 0x18 && length >= 0x1000) gRegs = (volatile UInt8 *)mapped[i];
                }
            }
        }
        (void)RegistryEntryIDDispose(&entry);
    }
    (void)RegistryEntryIterateDispose(&cookie);
}

static void Wait(void) { UInt32 t; Delay(8 * 60, &t); }

/* four bands from the top: red, green, blue, gray, each dark on the left and bright on the right */
static void DrawThousands(void)
{
    long x, y;
    for (y = 0; y < H; y++) {
        volatile UInt16 *line = (volatile UInt16 *)(gMemory + kPage + y * W * 2);
        int band = y / (H / 4);
        for (x = 0; x < W; x++) {
            UInt16 v = (UInt16)(x / (W / 32));
            line[x] = band == 0 ? v << 10 : band == 1 ? v << 5 : band == 2 ? v : (UInt16)((v << 10) | (v << 5) | v);
        }
    }
    __asm__ volatile("eieio");
}
static void Draw256(void)
{
    long x, y;
    for (y = 0; y < H; y++) {
        volatile UInt8 *line = gMemory + kPage + y * W;
        for (x = 0; x < W; x++) line[x] = (UInt8)((y / (H / 4)) * 64 + x / (W / 64));
    }
    __asm__ volatile("eieio");
}

static void Run(void)
{
    static UInt32 palette[256];
    UInt32 gen = Reg(CRTC_GEN_CNTL), config = Reg(CONFIG_CNTL), offset = Reg(CRTC_OFFSET);
    UInt32 other = config & ~0xFUL;
    int i, swapped;

    Log("CRTC_GEN_CNTL", gen); Log("CONFIG_CNTL", config); Log("CRTC_OFFSET", offset);
    Log("SURFACE_CNTL", Reg(SURFACE_CNTL)); Log("DAC_CNTL2", Reg(DAC_CNTL2));
    if ((gen & 0xF00) != 0x600 || Reg(H_TOTAL_DISP) >> 16 != 0x7F || Reg(V_TOTAL_DISP) >> 16 != 0x2FF ||
        Reg(CRTC_PITCH) != 0x80 || (Reg(DAC_CNTL2) & 0x20)) {
        Put("not the expected state: nothing was changed"); End();
        return;
    }
    swapped = (config & 3) == 2;                /* 32 bit swapping now: then change it with the depth */

    for (i = 0; i < 256; i++) { Write32LE(PALETTE_INDEX, (UInt32)i << 16); palette[i] = Reg(PALETTE_DATA); }
    HideCursor();

    Put("thousands: start"); End();
    DrawThousands();
    if (swapped) Write32LE(CONFIG_CNTL, other | 0x5);       /* 16 bit */
    DrawThousands();
    Write32LE(CRTC_OFFSET, kPage);
    Write32LE(CRTC_GEN_CNTL, (gen & ~0xF00UL) | 0x300);     /* 555 */
    Wait();
    Write32LE(CRTC_GEN_CNTL, gen);
    Write32LE(CRTC_OFFSET, offset);
    Write32LE(CONFIG_CNTL, config);
    Put("thousands: restored"); End();

    Put("256: start"); End();
    if (swapped) Write32LE(CONFIG_CNTL, other);             /* bytes need no swapping */
    Draw256();
    for (i = 0; i < 256; i++) {
        UInt32 v = (UInt32)(i & 63) * 4 + 3;
        Write32LE(PALETTE_INDEX, (UInt32)i);
        Write32LE(PALETTE_DATA, i < 64 ? v << 16 : i < 128 ? v << 8 : i < 192 ? v : v * 0x010101UL);
    }
    Write32LE(CRTC_OFFSET, kPage);
    Write32LE(CRTC_GEN_CNTL, (gen & ~0xF00UL) | 0x200);     /* indexed */
    Wait();
    Write32LE(CRTC_GEN_CNTL, gen);
    Write32LE(CRTC_OFFSET, offset);
    Write32LE(CONFIG_CNTL, config);
    for (i = 0; i < 256; i++) { Write32LE(PALETTE_INDEX, (UInt32)i); Write32LE(PALETTE_DATA, palette[i]); }
    Put("256: restored"); End();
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
        (void)FSMakeFSSpec(gVol, dir, "\pVideo Switch", &spec);
        (void)FSpDelete(&spec);
        if (FSpCreate(&spec, 'ttxt', 'TEXT', smSystemScript) == noErr && FSpOpenDF(&spec, fsWrPerm, &gFile) == noErr) {
            Find();
            if (gRegs && gMemory) Run();
            Put("end"); End();
            (void)FSClose(gFile);
            saved = 1;
        }
    }

    SetRect(&r, 60, 80, 460, 160);
    w = NewWindow(NULL, &r, "\pVideo Switch", true, noGrowDocProc, (WindowPtr)-1L, false, 0);
    SetPort(w);
    TextSize(12);
    MoveTo(16, 30);
    DrawString(saved ? "\pSaved: Video Switch, on the desktop." : "\pThe file could not be written.");
    MoveTo(16, 52);
    DrawString("\pClick or press a key to quit.");
    FlushEvents(everyEvent, 0);
    while (!(WaitNextEvent(everyEvent, &e, 30, NULL) && (e.what == mouseDown || e.what == keyDown))) {}
    return 0;
}
