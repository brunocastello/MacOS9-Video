/* Video driver for the ATI Mobility Radeon 9550 (ATY,M12) of the 12" iBook G4 mid 2005, Mac OS 9.
 * The panel's own resolution and three smaller ones that the card's scaler stretches over it; each in 256,
 * thousands and millions. The panel's timings are never touched.
 * Built with SECOND_OUTPUT it is the driver for an external monitor instead, on the chip's second picture generator; there every
 * resolution is a timing of its own, and which ones there are comes from the monitor (modes.c). What a clock needs is as in
 * the Radeon drivers of X.Org (MIT) and Linux.
 * A sleep of the whole Mac is the business of the extension Sleep Support; see partner.h for this driver's part.
 * Written with the help of Claude (Anthropic). */
#include <VideoServices.h>
#include <Video.h>
#include <Displays.h>
#include <DriverGestalt.h>
#include <DriverServices.h>
#include <NameRegistry.h>
#include <Devices.h>
#include <Errors.h>
#include "diag.h"
#include "partner.h"
#ifdef SECOND_OUTPUT
#include "ddc.h"
#include "modes.h"
#endif

#ifdef SECOND_OUTPUT
#define kNodeName       "ATY,Snowy_B"
#define CRTC_GEN_CNTL   0x03F8
#define H_TOTAL_DISP    0x0300
#define H_SYNC          0x0304
#define V_TOTAL_DISP    0x0308
#define V_SYNC          0x030C
#define CRTC_OFFSET     0x0324
#define CRTC_OFFSET_CNTL 0x0328
#define CRTC_PITCH      0x032C
#define GRPH_BUFFER_CNTL 0x02F0
#define GRPH2_BUFFER_CNTL 0x03F0
#define CNFG_MEMSIZE    0x00F8
#define CLOCK_INDEX     0x0008
#define CLOCK_DATA      0x000C
#define kNoPicture      0x00800000UL        /* CRTC_GEN_CNTL: black, */
#define kNoSyncs        0x30000000UL        /* neither sync signal, */
#define kNoFetch        0x04000000UL        /* and the picture is not read from memory */
#else
#define kNodeName       "ATY,Snowy_A"
#define CRTC_GEN_CNTL   0x0050
#define H_TOTAL_DISP    0x0200
#define V_TOTAL_DISP    0x0208
#define CRTC_OFFSET     0x0224
#define CRTC_OFFSET_CNTL 0x0228
#define CRTC_PITCH      0x022C
#endif
#define DAC_CNTL2       0x007C
#define kPalette2       0x00000020UL        /* DAC_CNTL2: the palette registers reach the second output's palette */
#define kSpare          0x00800000L         /* so far behind the picture the card's memory is free */
#define PALETTE_INDEX   0x00B0
#define PALETTE_DATA    0x00B4
#define SURFACE_CNTL    0x0B00
#define kSwapFields     0x00F00000UL        /* SURFACE_CNTL: byte swapping of both memory windows */
#define kSwap16         0x00500000UL
#define kSwap32         0x00A00000UL
#define kTiled          0x00008200UL        /* CRTC_OFFSET_CNTL: the screen is read in tiles */
#define SURFACE_LOWER(n) (0x0B04 + (n) * 0x10)
#define SURFACE_UPPER(n) (0x0B08 + (n) * 0x10)
#define SURFACE_INFO(n)  (0x0B0C + (n) * 0x10)
#define FP_HORZ_STRETCH 0x028C
#define FP_VERT_STRETCH 0x0290
#define kStretch        ((1UL << 25) | (1UL << 26))     /* enable, blend */
#define LVDS_GEN_CNTL   0x02D0
#define kLightLevel     0x0000FF00UL        /* LVDS_GEN_CNTL: the panel light's level, */
#define kLightPulse     0x00010000UL        /* its modulation */
#define kLightOn        0x00080000UL        /* and its switch */
#define kLeastLight     0x20                /* never darker than this while the light is on */
#define cscPanelLight   192                 /* private: how the ROM's backlight driver reaches a display driver */
#ifdef SECOND_OUTPUT
#define kModes          kModeCount          /* display mode IDs 1..kModes, see modes.h */
#else
#define kModes          4                   /* display mode IDs 1..kModes; 1 is the panel's own */
#endif
#define kFrameMs        16

static struct {
    volatile UInt8 *regs, *memory;
    RegEntryID node;
    long width, height, pitch, offset;      /* of the panel; pitch in pixels, offset of the picture in the memory */
    long mode;                              /* display mode ID in use */
    UInt32 stretchH, stretchV;              /* the scaler as Open Firmware left it */
    long depth;                             /* 8, 15 or 32 */
    UInt32 surface;
    UInt32 offsetControl, lower[8], upper[8], info[8];      /* as Open Firmware left them */
    Boolean moved[8];
    Boolean linear;
    UInt8 gamma[3][256], clut[256][3];
    InterruptServiceIDType vbl;
    TimerID timer;
    volatile Boolean running, interrupts;
    volatile long frames;
    Boolean gray;
    Boolean dark;                           /* the Power Manager has the display asleep */
    UInt32 chain, revived, offAtWake;       /* of the timer */
    AbsoluteTime lastTick;
    volatile Boolean timerSet;
    Boolean wantInterrupts;                 /* before the sleep */
    OSStatus timerError;
    /* a sleep of the whole Mac */
    RegEntryID card;                        /* the display node's parent: the PCI function */
    volatile Boolean asleep;                /* the card may be without power: nothing may touch it */
    Boolean pictureSaved, lightWaits;
    UInt32 table[64], tableCount;
    UInt32 waitingLight[3];
    UInt32 *picture;                        /* the screen's contents during the sleep */
    long pictureWords;                      /* room there */
    Boolean keepPicture;                    /* no gray when the tiling goes */
#ifdef SECOND_OUTPUT
    ModeList list;
    UInt32 room;                            /* of the card's memory */
    int region;                             /* the surface region that is ours */
    int answer;                             /* the EDID's, see ddc.h */
#endif
    UInt32 leaves, returns;
} g;

static Diag gDiag;

static struct { GammaTbl head; UInt8 more[3 * 256]; } gGammaCopy;

/* ---- the card ---- */
static UInt32 Reg(UInt32 at)
{
    UInt32 v;
    __asm__ volatile("lwbrx %0,0,%1" : "=r"(v) : "r"(g.regs + at));
    __asm__ volatile("eieio");
    return v;
}
static void SetReg(UInt32 at, UInt32 v)
{
    __asm__ volatile("stwbrx %0,0,%1" : : "r"(v), "r"(g.regs + at) : "memory");
    __asm__ volatile("eieio");
}
/* Both outputs' palettes are behind the same registers; the other output's driver sets this too. */
static void OurPalette(void)
{
    UInt32 v = Reg(DAC_CNTL2);
#ifdef SECOND_OUTPUT
    UInt32 want = v | kPalette2;
#else
    UInt32 want = v & ~kPalette2;
#endif
    if (v != want) SetReg(DAC_CNTL2, want);
}
static void Color(long index, UInt32 r, UInt32 green, UInt32 b)
{
    SetReg(PALETTE_INDEX, (UInt32)index);
    SetReg(PALETTE_DATA, (r << 16) | (green << 8) | b);
}
/* In 256 colors the palette holds the colors; in the other depths it holds the gamma curves. */
static void LoadPalette(void)
{
    long i;
    OurPalette();
    for (i = 0; i < 256; i++)
        if (g.depth == 8) Color(i, g.gamma[0][g.clut[i][0]], g.gamma[1][g.clut[i][1]], g.gamma[2][g.clut[i][2]]);
        else Color(i, g.gamma[0][i], g.gamma[1][i], g.gamma[2][i]);
}

#ifdef SECOND_OUTPUT
static const Timing *TimingOf(long mode) { return &g.list.mode[mode - 1].timing; }
static long Width(long mode) { return TimingOf(mode)->width; }
static long Height(long mode) { return TimingOf(mode)->height; }
static Boolean Offered(long mode) { return mode >= 1 && mode <= kModes && g.list.mode[mode - 1].offered; }
static long PixelBytes(long depth) { return depth == 8 ? 1 : depth == 15 ? 2 : 4; }
static long RowOf(long mode, long depth) { return Pitch(TimingOf(mode)) * PixelBytes(depth); }
static Boolean Fits(long mode, long depth) { return (UInt32)(RowOf(mode, depth) * Height(mode)) <= g.room; }
#else
/* every resolution keeps the panel's row length, so a change of resolution is only the scaler's business */
static const struct { short width, height; UInt32 timing; } kResolution[kModes] = {
    { 0, 0, timingVESA_1024x768_60hz },     /* the panel itself */
    { 800, 600, timingVESA_800x600_60hz },
    { 640, 480, timingApple_640x480_67hz },
    { 512, 384, timingApple_512x384_60hz },
};
static long Width(long mode) { return mode == 1 ? g.width : kResolution[mode - 1].width; }
static long Height(long mode) { return mode == 1 ? g.height : kResolution[mode - 1].height; }
static Boolean Offered(long mode) { return mode >= 1 && mode <= kModes && Width(mode) <= g.width && Height(mode) <= g.height; }

static long RowOf(long mode, long depth) { (void)mode; return g.pitch * (depth == 8 ? 1 : depth == 15 ? 2 : 4); }
static Boolean Fits(long mode, long depth) { (void)mode; (void)depth; return true; }

static void Stretch(long mode)
{
    g.mode = mode;
    if (mode == 1) {
        SetReg(FP_HORZ_STRETCH, g.stretchH);
        SetReg(FP_VERT_STRETCH, g.stretchV);
    } else {
        SetReg(FP_HORZ_STRETCH, ((UInt32)(g.width / 8 - 1) << 16) | (UInt32)((Width(mode) * 4096 + g.width / 2) / g.width) | kStretch);
        SetReg(FP_VERT_STRETCH, ((UInt32)(g.height - 1) << 12) | (UInt32)((Height(mode) * 4096 + g.height / 2) / g.height) | kStretch);
    }
}

#endif

static long RowBytes(long depth) { return g.pitch * (depth == 8 ? 1 : depth == 15 ? 2 : 4); }
static char *Base(void) { return (char *)g.memory + g.offset; }

static void FillGray(long depth)
{
    UInt32 v = depth == 8 ? 0x7F7F7F7FUL : depth == 15 ? 0x3DEF3DEFUL : 0x007F7F7FUL;
    volatile UInt32 *p = (volatile UInt32 *)Base();
    long n = RowBytes(depth) / 4 * g.height;
    while (n--) *p++ = v;
    __asm__ volatile("eieio");
}

/* Open Firmware leaves the screen tiled, with a surface region that rearranges and byte swaps the
 * processor's accesses for 32 bits. Other depths need plain rows, so the tiling goes away. */
static UInt32 SwapBits(long depth) { return depth == 32 ? kSwap32 : depth == 15 ? kSwap16 : 0; }
#ifdef SECOND_OUTPUT
/* SURFACE_CNTL belongs to the panel's driver. Our picture has a region with its own byte swapping, and plain rows. */
static void Swapping(long depth)
{
    SetReg(SURFACE_INFO(g.region), SwapBits(depth) | (UInt32)(RowBytes(depth) / 16));
    SetReg(SURFACE_LOWER(g.region), (UInt32)g.offset);
    SetReg(SURFACE_UPPER(g.region), (UInt32)g.offset + g.room - 1);
}
#else
static void Swapping(long depth)
{
    SetReg(SURFACE_CNTL, (g.surface & ~kSwapFields) | SwapBits(depth));
}
#endif

/* A region that covers the screen is moved out of the way: inside one, the region's own byte swapping rules
 * and the depth's setting in SURFACE_CNTL is ignored. The unused regions are 0 to 0x1F, so is this one then. */
static void MakeLinear(void)
{
    int n;
    if (g.linear) return;
#ifndef SECOND_OUTPUT
    Swapping(g.depth);
#endif
    for (n = 0; n < 8; n++) {
        g.lower[n] = Reg(SURFACE_LOWER(n));
        g.upper[n] = Reg(SURFACE_UPPER(n));
        g.info[n] = Reg(SURFACE_INFO(n));
        g.moved[n] = g.lower[n] <= (UInt32)g.offset && (UInt32)g.offset <= g.upper[n];
        if (g.moved[n]) {
            SetReg(SURFACE_INFO(n), 0);
            SetReg(SURFACE_LOWER(n), 0);
            SetReg(SURFACE_UPPER(n), 0x1F);
        }
    }
#ifdef SECOND_OUTPUT
    for (g.region = 0; g.region < 7 && !g.moved[g.region] && g.upper[g.region] > 0x1F; g.region++) {}       /* ours, or an unused one */
    Swapping(g.depth);
#endif
    g.offsetControl = Reg(CRTC_OFFSET_CNTL);
    SetReg(CRTC_OFFSET_CNTL, g.offsetControl & ~kTiled);
    g.linear = true;
    if (!g.keepPicture) FillGray(g.depth);
}

#ifdef SECOND_OUTPUT
static void RestoreTiling(void) {}          /* the picture stays as it is */
#else
static void RestoreTiling(void)
{
    int n;
    if (!g.linear) return;
    Stretch(1);
    SetReg(CRTC_OFFSET_CNTL, g.offsetControl);
    for (n = 0; n < 8; n++)
        if (g.moved[n]) {
            SetReg(SURFACE_LOWER(n), g.lower[n]);
            SetReg(SURFACE_UPPER(n), g.upper[n]);
            SetReg(SURFACE_INFO(n), g.info[n]);
        }
    SetReg(SURFACE_CNTL, g.surface);
    g.linear = false;
}
#endif

static void SetDepth(long depth)
{
    UInt32 format = depth == 8 ? 0x200 : depth == 15 ? 0x300 : 0x600;
    g.depth = depth;
    Swapping(depth);
    FillGray(depth);
    SetReg(CRTC_GEN_CNTL, (Reg(CRTC_GEN_CNTL) & ~0xF00UL) | format);
    LoadPalette();
}

#ifdef SECOND_OUTPUT
static UInt32 ClockReg(UInt32 at) { g.regs[CLOCK_INDEX] = (UInt8)at; __asm__ volatile("eieio"); return Reg(CLOCK_DATA); }
static void SetClockReg(UInt32 at, UInt32 clear, UInt32 set)
{
    UInt32 v = (ClockReg(at) & ~clear) | set;
    g.regs[CLOCK_INDEX] = (UInt8)(at | 0x80);
    __asm__ volatile("eieio");
    SetReg(CLOCK_DATA, v);
    g.regs[CLOCK_INDEX] = (UInt8)at;
    __asm__ volatile("eieio");
}
static void Wait(long ms) { (void)DelayForHardware(DurationToAbsolute(ms * durationMillisecond)); }
#define P2PLL_CNTL      0x2A
#define P2PLL_REF_DIV   0x2B
#define P2PLL_DIV_0     0x2C
#define PIXCLKS_CNTL    0x2D
#define HTOTAL2_CNTL    0x2E
static void SetClock(const Clock *c)
{
    int n;
    SetClockReg(PIXCLKS_CNTL, 3, 0);                        /* another clock while ours changes */
    SetClockReg(P2PLL_CNTL, 0, 0x30001);                    /* reset; changes together */
    SetClockReg(P2PLL_REF_DIV, 0x3FF, c->reference);
    SetClockReg(P2PLL_DIV_0, 0x7FF, c->feedback);
    SetClockReg(P2PLL_DIV_0, 0x70000, c->postCode << 16);
    for (n = 0; n < 20 && (ClockReg(P2PLL_REF_DIV) & 0x8000); n++) Wait(1);
    SetClockReg(P2PLL_REF_DIV, 0, 0x8000);                  /* take them over */
    for (n = 0; n < 20 && (ClockReg(P2PLL_REF_DIV) & 0x8000); n++) Wait(1);
    SetClockReg(HTOTAL2_CNTL, 0xFFFFFFFFUL, 0);
    SetClockReg(P2PLL_CNTL, 0x3800, c->gain << 11);
    SetClockReg(P2PLL_CNTL, 0x30003, 0);                    /* go */
    Wait(10);
    SetClockReg(PIXCLKS_CNTL, 0, 3);
}
/* Another resolution, another depth, or both. The caller has checked that it fits. */
static OSStatus SetTiming(long mode, long depth)
{
    const Timing *t = TimingOf(mode);
    UInt32 format = depth == 8 ? 0x200 : depth == 15 ? 0x300 : 0x600, control = Reg(CRTC_GEN_CNTL), buffer, rate;
    CrtcWords w;
    Clock c;
    if (!MakeClock(t->clock, &c)) return paramErr;
    MakeCrtc(t, &w);
    SetReg(CRTC_GEN_CNTL, control | kNoPicture | kNoSyncs | kNoFetch);
    Wait(20);
    g.mode = mode;
    g.depth = depth;
    g.width = t->width;
    g.height = t->height;
    g.pitch = Pitch(t);
    Swapping(depth);
    FillGray(depth);
    SetClock(&c);
    SetReg(H_TOTAL_DISP, w.hTotalDisp);
    SetReg(H_SYNC, w.hSync);
    SetReg(V_TOTAL_DISP, w.vTotalDisp);
    SetReg(V_SYNC, w.vSync);
    SetReg(CRTC_OFFSET, (UInt32)g.offset);
    SetReg(CRTC_PITCH, (UInt32)(g.pitch / 8));
    /* How early the next pixels are asked for: the lengths that serve the panel, and the urgent point rises with the data rate.
     * Open Firmware has 0x20 for both of its pictures. */
    rate = t->clock / 1000 * (UInt32)PixelBytes(depth);
    buffer = 0x20 * rate / 260;
    if (buffer < 0x20) buffer = 0x20;
    if (buffer > 0x50) buffer = 0x50;
    SetReg(GRPH2_BUFFER_CNTL, (Reg(GRPH2_BUFFER_CNTL) & 0xFF800000UL) | (Reg(GRPH_BUFFER_CNTL) & 0xFFFFUL) | buffer << 16);
    control = (control & ~(0xF00UL | kNoPicture | kNoSyncs | kNoFetch)) | format;
    LoadPalette();
    SetReg(CRTC_GEN_CNTL, g.dark ? control | kNoPicture | kNoSyncs | kNoFetch : control);
    return noErr;
}
#endif

/* depth modes as the Display Manager numbers them */
static long DepthOf(long mode) { return mode == kDepthMode1 ? 8 : mode == kDepthMode2 ? 15 : mode == kDepthMode3 ? 32 : 0; }
static short ModeOf(long depth) { return depth == 8 ? kDepthMode1 : depth == 15 ? kDepthMode2 : kDepthMode3; }

/* ---- vertical blanking: a 60 Hz timer (the cursor moves on it) ---- */
static OSStatus Tick(void *p1, void *p2);
static void Schedule(void)
{
    AbsoluteTime when = AddDurationToAbsolute(kFrameMs * durationMillisecond, UpTime());
    g.timerError = SetInterruptTimer(&when, Tick, (void *)g.chain, &g.timer);
    g.timerSet = g.timerError == noErr;
}
static OSStatus Tick(void *p1, void *p2)
{
    (void)p2;
    if (!g.running || (UInt32)p1 != g.chain) return noErr;
    g.timerSet = false;
    g.frames++;
    g.lastTick = UpTime();
    if (g.interrupts && g.vbl && !g.asleep) (void)VSLDoInterruptService(g.vbl);
    Schedule();
    return noErr;
}
/* Each tick sets the next, so one that is lost, or set by a clock that has changed since, stops the cursor for good
 * (first real sleep, 2026-12-27). A new chain; what is left of the old one knows by its number that it is over. */
static void Restart(void)
{
    AbsoluteTime left;
    g.chain++;
    if (g.timerSet) (void)CancelTimer(g.timer, &left);
    g.lastTick = UpTime();
    Schedule();
}
static UInt64 Whole(AbsoluteTime t) { return ((UInt64)t.hi << 32) | t.lo; }
static void KeepTicking(void)
{
    if (Whole(UpTime()) - Whole(g.lastTick) < Whole(DurationToAbsolute(300 * durationMillisecond))) return;
    g.revived++;
    Restart();
}

/* ---- finding the card: the addresses are in the display node's parent ---- */
static OSStatus FindCard(void)
{
    RegEntryIter cookie;
    RegEntryID entry;
    Boolean done = false;
    UInt32 assigned[40], mapped[8];
    RegPropertyValueSize size = sizeof(assigned), mappedSize = sizeof(mapped);
    long i, cells, count;
    OSStatus err = paramErr;

    g.regs = g.memory = 0;
    if (RegistryEntryIDInit(&entry) != noErr || RegistryEntryIterateCreate(&cookie) != noErr) return err;
    if (RegistryEntrySearch(&cookie, kRegIterSubTrees, &entry, &done, "name", "ATY,SnowyParent", 16) == noErr && !done &&
        RegistryPropertyGet(&entry, "assigned-addresses", assigned, &size) == noErr &&
        RegistryPropertyGet(&entry, "AAPL,address", mapped, &mappedSize) == noErr) {
        cells = size / 4;
        count = mappedSize / 4;
        for (i = 0; i * 5 + 4 < cells && i < count; i++) {
            UInt32 reg = assigned[i * 5] & 0xFF, length = assigned[i * 5 + 4];
            if (reg == 0x10 && length >= 0x01000000) g.memory = (volatile UInt8 *)mapped[i];
            if (reg == 0x18 && length >= 0x1000) g.regs = (volatile UInt8 *)mapped[i];
        }
        if (g.regs && g.memory) err = noErr;
        size = sizeof(g.table);
        g.tableCount = RegistryPropertyGet(&entry, "ATY,MRT", g.table, &size) == noErr ? size / 4 : 0;
        if (RegistryEntryIDInit(&g.card) != noErr || RegistryEntryIDCopy(&entry, &g.card) != noErr) err = paramErr;
    }
    (void)RegistryEntryIterateDispose(&cookie);
    return err;
}

/* The panel and the second output have a node each and share the same hardware. */
static Boolean IsOurs(const RegEntryID *node)
{
    char name[32];
    static const char want[] = kNodeName;
    RegPropertyValueSize size = sizeof(name);
    int i;
    if (RegistryPropertyGet(node, "name", name, &size) != noErr || size < sizeof(want)) return false;
    for (i = 0; i < (int)sizeof(want); i++)
        if (name[i] != want[i]) return false;
    return true;
}

static OSStatus InitVideo(const RegEntryID *node)
{
    long i, format;
    if (!IsOurs(node)) return paramErr;
    if (RegistryEntryIDInit(&g.node) != noErr || RegistryEntryIDCopy(node, &g.node) != noErr) return paramErr;
    if (FindCard() != noErr) return paramErr;

    g.width = (long)(((Reg(H_TOTAL_DISP) >> 16) & 0x1FF) + 1) * 8;
    g.height = (long)((Reg(V_TOTAL_DISP) >> 16) & 0xFFF) + 1;
    g.pitch = (long)(Reg(CRTC_PITCH) & 0x7FF) * 8;
    g.offset = (long)(Reg(CRTC_OFFSET) & 0x07FFFFFF);
    g.surface = Reg(SURFACE_CNTL);
    format = (Reg(CRTC_GEN_CNTL) >> 8) & 0xF;
    g.depth = format == 2 ? 8 : format == 3 ? 15 : 32;
    if (g.pitch < g.width) return paramErr;
#ifdef SECOND_OUTPUT
    {
        static UInt8 edid[256];
        UInt32 all = Reg(CNFG_MEMSIZE);
        int blocks = 0;
        if (all <= (UInt32)g.offset + 0x200000 || !(Reg(CRTC_GEN_CNTL) & 0x02000000UL)) return paramErr;       /* it is not running */
        g.room = all - (UInt32)g.offset;
        g.answer = ReadEDID(g.regs + 0x60, 0, edid);
        if (g.answer == 3) blocks = edid[126] && ReadEDID(g.regs + 0x60, 1, edid + 128) == 3 ? 2 : 1;
        MakeModes(&g.list, edid, blocks, g.room);
        g.mode = 1;                         /* Open Firmware's 640x480; anything else is given its proper timing */
        if (g.width != 640 || g.height != 480) {
            for (i = 1; i <= kModes; i++) if (Offered(i) && Width(i) == g.width && Height(i) == g.height) g.mode = i;
            if (g.mode == 1) return paramErr;
        }
    }
#else
    g.stretchH = Reg(FP_HORZ_STRETCH);
    g.stretchV = Reg(FP_VERT_STRETCH);
    g.mode = 1;
#endif
    for (i = 0; i < 256; i++) {
        g.gamma[0][i] = g.gamma[1][i] = g.gamma[2][i] = (UInt8)i;
        g.clut[i][0] = g.clut[i][1] = g.clut[i][2] = (UInt8)i;
    }
    g.vbl = 0;
    g.linear = false;
    g.running = g.interrupts = g.gray = g.dark = false;
    g.frames = 0;
    return noErr;
}

static OSStatus OpenVideo(void)
{
    if (g.running) return noErr;
    MakeLinear();
    if (VSLNewInterruptService(&g.node, kVBLInterruptServiceType, &g.vbl) != noErr) g.vbl = 0;
    g.running = g.interrupts = true;
    Restart();
    return noErr;
}

static OSStatus CloseVideo(void)
{
    AbsoluteTime remaining;
    if (!g.running) return noErr;
    g.running = g.interrupts = false;
    (void)CancelTimer(g.timer, &remaining);
    if (g.vbl) (void)VSLDisposeInterruptService(g.vbl);
    g.vbl = 0;
    RestoreTiling();
    return noErr;
}

/* ---- color tables ---- */
/* Mac OS gives every screen "Mac Standard Gamma", which corrects a picture tube: exponent 0.70. This panel needs no such correction,
 * and with it everything is too light. So that table changes nothing here; any other one is used as it is. */
static Boolean ForTubes(const UInt8 *t)
{
    static const struct { UInt8 at, is; } kStandard[] = { { 16, 37 }, { 32, 60 }, { 64, 98 }, { 128, 158 }, { 192, 209 }, { 255, 255 } };
    int i;
    for (i = 0; i < 6; i++) if (t[kStandard[i].at] + 2 < kStandard[i].is || t[kStandard[i].at] > kStandard[i].is + 2) return false;
    return true;
}
static void LoadGamma(const GammaTbl *table)
{
    const UInt8 *data = 0;
    long c, i;
    if (table && table->gDataWidth == 8 && table->gDataCnt == 256 && (table->gChanCnt == 1 || table->gChanCnt == 3))
        data = (const UInt8 *)table->gFormulaData + table->gFormulaSize;
    for (c = 0; c < 3; c++) {
        const UInt8 *from = data && table->gChanCnt == 3 ? data + c * 256 : data;
        Boolean asIs = from && !ForTubes(from);
        for (i = 0; i < 256; i++) g.gamma[c][i] = asIs ? from[i] : (UInt8)i;
    }
    LoadPalette();
}
static GammaTbl *CopyGamma(void)
{
    UInt8 *data = (UInt8 *)gGammaCopy.head.gFormulaData;
    long c, i;
    gGammaCopy.head.gVersion = 0;
    gGammaCopy.head.gType = 0;
    gGammaCopy.head.gFormulaSize = 0;
    gGammaCopy.head.gChanCnt = 3;
    gGammaCopy.head.gDataCnt = 256;
    gGammaCopy.head.gDataWidth = 8;
    for (c = 0; c < 3; c++)
        for (i = 0; i < 256; i++) data[c * 256 + i] = g.gamma[c][i];
    return &gGammaCopy.head;
}

/* csStart < 0: each entry says its own index; else entries csStart..csStart+csCount */
static OSStatus PutEntries(const VDSetEntryRecord *r, Boolean direct)
{
    long i;
    if (!r->csTable || direct != (g.depth != 8)) return controlErr;
    OurPalette();
    for (i = 0; i <= r->csCount; i++) {
        const ColorSpec *c = &r->csTable[i];
        long at = r->csStart < 0 ? c->value : r->csStart + i;
        UInt32 red = c->rgb.red >> 8, green = c->rgb.green >> 8, blue = c->rgb.blue >> 8;
        if (at < 0 || at > 255) return controlErr;
        if (!direct) {
            g.clut[at][0] = (UInt8)red; g.clut[at][1] = (UInt8)green; g.clut[at][2] = (UInt8)blue;
            Color(at, g.gamma[0][red], g.gamma[1][green], g.gamma[2][blue]);
        } else if (g.depth == 15 && r->csCount <= 31) {     /* 32 levels, each covering 8 of the palette */
            long k;
            for (k = 0; k < 8 && at < 32; k++) Color(at * 8 + k, g.gamma[0][red], g.gamma[1][green], g.gamma[2][blue]);
        } else {
            Color(at, g.gamma[0][red], g.gamma[1][green], g.gamma[2][blue]);
        }
    }
    return noErr;
}

/* ---- what was asked, for DriverCheck ---- */
static unsigned long Packed(const RGBColor *c)
{
    return ((unsigned long)(c->red >> 8) << 16) | (c->green & 0xFF00) | (c->blue >> 8);
}
static void Note(short code, const void *p)
{
    DiagRecord *d = &gDiag.record[gDiag.calls++ % kDiagSlots];
    d->code = code;
    d->depth = (short)g.depth;
    d->a = d->b = 0;
    d->s0 = d->s1 = d->s2 = 0;
    if (code == cscSetEntries || code == cscDirectSetEntries) {
        const VDSetEntryRecord *r = p;
        d->a = r->csStart;
        d->b = r->csCount;
        if (r->csTable && r->csCount >= 0 && r->csCount <= 255) {
            d->s0 = Packed(&r->csTable[0].rgb);
            d->s1 = Packed(&r->csTable[r->csCount / 2].rgb);
            d->s2 = Packed(&r->csTable[r->csCount].rgb);
        }
    } else if (code == cscSetGamma) {
        const GammaTbl *t = (const GammaTbl *)((const VDGammaRecord *)p)->csGTable;
        if (t) {
            d->a = ((long)t->gChanCnt << 16) | (UInt16)t->gDataCnt;
            d->b = ((long)t->gDataWidth << 16) | (UInt16)t->gFormulaSize;
            if (t->gDataWidth == 8 && t->gDataCnt == 256) {
                const UInt8 *data = (const UInt8 *)t->gFormulaData + t->gFormulaSize;
                long last = t->gChanCnt == 3 ? 2 : 0;
                d->s0 = ((unsigned long)data[0] << 16) | ((unsigned long)data[128] << 8) | data[255];
                d->s1 = ((unsigned long)data[last / 2 * 256] << 16) | ((unsigned long)data[last / 2 * 256 + 128] << 8) | data[last / 2 * 256 + 255];
                d->s2 = ((unsigned long)data[last * 256] << 16) | ((unsigned long)data[last * 256 + 128] << 8) | data[last * 256 + 255];
            }
        }
    } else if (code == cscSetMode) {
        d->a = ((const VDPageInfo *)p)->csMode;
    } else if (code == cscSwitchMode) {
        d->a = ((const VDSwitchInfoRec *)p)->csMode;
        d->b = (long)((const VDSwitchInfoRec *)p)->csData;
    } else if (p && code == cscSetSync) {
        d->a = ((const VDSyncInfoRec *)p)->csMode;
        d->b = ((const VDSyncInfoRec *)p)->csFlags;
    } else if (p && code == cscSetPowerState) {
        d->a = (long)((const VDPowerStateRec *)p)->powerState;
    } else if (p && code == cscPanelLight) {
        d->a = ((const long *)p)[0];
        d->b = ((const long *)p)[1];
    }
}

/* The panel: only the light changes, it keeps its power and its picture (checked with LightTest). The level stays
 * in the register while the light is off. */
#ifndef SECOND_OUTPUT
typedef struct { UInt32 state, level, unused; } PanelLight;     /* state 0 is off, 7 on; level 0 to 255 */
static void SetLight(const PanelLight *to)
{
    UInt32 v = Reg(LVDS_GEN_CNTL) & ~(kLightPulse | kLightOn);
    if (to->state != 0) {
        UInt32 level = to->level > 255 ? 255 : to->level < kLeastLight ? kLeastLight : to->level;
        v = (v & ~kLightLevel) | (level << 8) | kLightPulse | kLightOn;
        g.dark = false;         /* a brightness key always brings the light back */
    }
    SetReg(LVDS_GEN_CNTL, v);
}
/* display sleep: the light goes off, and comes back as it was */
static void SetDark(Boolean dark)
{
    UInt32 v = Reg(LVDS_GEN_CNTL);
    if (dark == g.dark) return;
    g.dark = dark;
    SetReg(LVDS_GEN_CNTL, dark ? v & ~(kLightPulse | kLightOn) : v | kLightPulse | kLightOn);
}
#else
/* An external monitor goes to sleep without its sync signals, and wakes when they return. */
static void SetDark(Boolean dark)
{
    UInt32 v = Reg(CRTC_GEN_CNTL) & ~(kNoPicture | kNoSyncs | kNoFetch);
    if (dark == g.dark) return;
    g.dark = dark;
    SetReg(CRTC_GEN_CNTL, dark ? v | kNoPicture | kNoSyncs | kNoFetch : v);
}
#endif
static OSStatus SetSync(const VDSyncInfoRec *s)
{
    UInt8 lines = s->csMode, which = s->csFlags;
    if (which == 0 && lines == 0) which = kDPMSSyncMask;        /* the older way to ask for all of them */
    if (!(which & kDPMSSyncMask)) return noErr;
    SetDark((lines & which & kDPMSSyncMask) != 0);
    return noErr;
}

/* ---- the whole Mac's sleep ---- */
static long PictureWords(long depth) { return RowBytes(depth) / 4 * g.height; }
static void MakeRoom(void)
{
    long n = PictureWords(g.depth);
    if (n <= g.pictureWords) return;
    if (g.picture) (void)PoolDeallocate(g.picture);
    g.picture = PoolAllocateResident((ByteCount)n * 4, false);
    g.pictureWords = g.picture ? n : 0;
}

/* partner.h: called by Sleep Support */
static void Ready(void)
{
    g.wantInterrupts = g.interrupts;
    MakeRoom();
}
static void Leave(void)
{
    volatile UInt32 *from = (volatile UInt32 *)Base();
    long i, n = PictureWords(g.depth);
    if (g.asleep) return;
    g.asleep = true;
    g.lightWaits = false;
    g.leaves++;
    g.pictureSaved = g.picture != 0 && n <= g.pictureWords;
    if (g.pictureSaved) for (i = 0; i < n; i++) g.picture[i] = from[i];
}
static void Back(Boolean lost, UInt32 light)
{
    volatile UInt32 *to = (volatile UInt32 *)Base();
    long i, n = PictureWords(g.depth);
    if (!g.asleep) return;
    if (lost) {
        if (g.pictureSaved) for (i = 0; i < n; i++) to[i] = g.picture[i];
        else FillGray(g.depth);
        __asm__ volatile("eieio");
        LoadPalette();
    }
#ifdef SECOND_OUTPUT
    (void)light;
    g.asleep = false;
    g.dark = !g.dark;                       /* it may have been asked for during the sleep: write it in any case */
    SetDark(!g.dark);
#else
    SetReg(LVDS_GEN_CNTL, light);
    g.asleep = false;
    SetReg(LVDS_GEN_CNTL, g.dark ? light & ~(kLightPulse | kLightOn) : light | kLightPulse | kLightOn);
    if (g.lightWaits) SetLight((const PanelLight *)g.waitingLight);
#endif
    g.returns++;
    if (g.wantInterrupts && !g.interrupts) { g.offAtWake++; g.interrupts = true; }
    Restart();
}
static void Settled(void) { if (!g.asleep) KeepTicking(); }

/* In the place of another driver that is in use (Monitor Support): already open, and the picture on the screen stays. While its
 * rows are put in order the screen shows a copy from an unused part of the card's memory. Both are read and written there with the
 * panel's byte swapping, which is right for 32 bits, as Open Firmware has them. */
static OSStatus TakeOver(const RegEntryID *node)
{
    volatile UInt32 *screen, *spare;
    long i, n;
    int k;
    OSStatus err = InitVideo(node);
    if (err != noErr) return err;
    screen = (volatile UInt32 *)Base();
    spare = (volatile UInt32 *)(Base() + kSpare);
    n = PictureWords(g.depth);
    g.keepPicture = g.depth == 32 && n * 4 <= kSpare;
#ifdef SECOND_OUTPUT
    g.keepPicture = g.keepPicture && g.room >= (UInt32)(kSpare + n * 4) && (Reg(SURFACE_CNTL) & kSwapFields) == kSwap32;
#endif
    for (k = 0; k < 8 && g.keepPicture; k++) {
        UInt32 lower = Reg(SURFACE_LOWER(k)), upper = Reg(SURFACE_UPPER(k));
        if (lower > (UInt32)(g.offset + kSpare + n * 4) || upper < (UInt32)(g.offset + kSpare)) continue;
        if (lower <= (UInt32)g.offset) SetReg(SURFACE_UPPER(k), (UInt32)(g.offset + kSpare - 1));      /* the screen's own: it need not reach so far */
        else g.keepPicture = false;
    }
    if (!g.keepPicture) return OpenVideo();
#ifndef SECOND_OUTPUT
    Swapping(32);
#endif
    for (i = 0; i < n; i++) spare[i] = screen[i];
    __asm__ volatile("eieio");
#ifdef SECOND_OUTPUT
    g.room = kSpare;                        /* the region must not reach the copy yet */
#endif
    SetReg(CRTC_OFFSET, (UInt32)(g.offset + kSpare));
    err = OpenVideo();
    for (i = 0; i < n; i++) screen[i] = spare[i];
    __asm__ volatile("eieio");
    SetReg(CRTC_OFFSET, (UInt32)g.offset);
#ifdef SECOND_OUTPUT
    g.room = Reg(CNFG_MEMSIZE) - (UInt32)g.offset;
    Swapping(g.depth);
#endif
    g.keepPicture = false;
    return err;
}

static OSStatus Partner(SleepPartner *p)
{
    if (!p || !g.running) return statusErr;
    p->magic = kPartnerMagic;
    p->chip = kChipRV350;
    p->regs = g.regs;
    p->memory = g.memory;
    p->table = g.table;
    p->tableCount = (long)g.tableCount;
    p->card = &g.card;
    p->display = &g.node;
    p->ready = Ready;
    p->leave = Leave;
    p->back = Back;
    p->settled = Settled;
    return noErr;
}

/* While the card sleeps, requests are remembered or let go; none may reach it. */
static OSStatus WhileAsleep(short code, const void *p)
{
    if (code == cscPanelLight && p) {
        g.waitingLight[0] = ((const UInt32 *)p)[0];
        g.waitingLight[1] = ((const UInt32 *)p)[1];
        g.lightWaits = true;
    } else if (code == cscSetPowerState && p) {
        g.dark = ((const VDPowerStateRec *)p)->powerState != kAVPowerOn;
    } else if (code == cscSetInterrupt && p) {
        g.interrupts = !((const VDFlagRecord *)p)->csMode;
    } else if (code == cscSetMode || code == cscSwitchMode) {
        return controlErr;
    }
    return noErr;
}

static OSStatus Report(DriverReport *r)
{
    if (!r) return paramErr;
    r->leaves = g.leaves;
    r->returns = g.returns;
    r->frames = g.frames;
    r->interrupts = g.interrupts;
    r->timerError = (UInt32)g.timerError;
    r->revived = g.revived;
    r->offAtWake = g.offAtWake;
    return noErr;
}

/* ---- Control and Status ---- */
static OSStatus DoControl(short code, void *p)
{
    Note(code, p);
    if (g.asleep) return WhileAsleep(code, p);
    if (g.running) KeepTicking();
    switch (code) {
    case cscKillIO:
        return noErr;
    case cscSetMode: {
        VDPageInfo *v = p;
        long depth = DepthOf(v->csMode);
        if (!depth || v->csPage != 0 || !Fits(g.mode, depth)) return paramErr;
        if (depth != g.depth) SetDepth(depth);
        v->csBaseAddr = Base();
        return noErr;
    }
    case cscSwitchMode: {
        VDSwitchInfoRec *v = p;
        long depth = DepthOf(v->csMode);
        if (!depth || !Offered((long)v->csData) || v->csPage != 0 || !Fits((long)v->csData, depth)) return paramErr;
#ifdef SECOND_OUTPUT
        if ((long)v->csData != g.mode) {
            OSStatus err = SetTiming((long)v->csData, depth);
            if (err != noErr) return err;
        }
#endif
        if (depth != g.depth) SetDepth(depth);
#ifndef SECOND_OUTPUT
        if ((long)v->csData != g.mode) {
            FillGray(g.depth);
            Stretch((long)v->csData);
        }
#endif
        v->csBaseAddr = Base();
        return noErr;
    }
    case cscSetEntries:
        return PutEntries(p, false);
    case cscDirectSetEntries:
        return PutEntries(p, true);
    case cscSetGamma:
        LoadGamma((const GammaTbl *)((VDGammaRecord *)p)->csGTable);
        return noErr;
    case cscGrayPage:
        if (((VDPageInfo *)p)->csPage != 0) return paramErr;
        FillGray(g.depth);
        return noErr;
    case cscSetGray:
        g.gray = ((VDGrayRecord *)p)->csMode != 0;
        return noErr;
    case cscSetInterrupt:
        g.interrupts = !((VDFlagRecord *)p)->csMode;
        return noErr;
    case cscSavePreferredConfiguration:
        return noErr;
#ifndef SECOND_OUTPUT
    case cscPanelLight:
        if (!p) return paramErr;
        SetLight(p);
        return noErr;
#endif
    case cscSetSync:
        if (!p) return paramErr;
        return SetSync(p);
    case cscSetPowerState:
        if (!p) return paramErr;
        SetDark(((VDPowerStateRec *)p)->powerState != kAVPowerOn);
        ((VDPowerStateRec *)p)->powerFlags = 0;
        return noErr;
    default:
        return controlErr;
    }
}

static OSStatus DoStatus(short code, void *p)
{
    switch (code) {
    case kSleepReportCode:
        return g.asleep ? statusErr : Report(p);
    case kSleepPartnerCode:
        return g.asleep ? statusErr : Partner(p);
    case kDiagCode: {
        Diag *to = *(Diag **)&p;
        if (g.asleep) return statusErr;
        gDiag.genControl = Reg(CRTC_GEN_CNTL);
        gDiag.surfaceControl = Reg(SURFACE_CNTL);
        gDiag.offsetControl = Reg(CRTC_OFFSET_CNTL);
        gDiag.surfaceInfo7 = Reg(SURFACE_INFO(7));
        gDiag.depth = (short)g.depth;
        {
            const UInt8 *from = (const UInt8 *)&gDiag;
            UInt8 *out = (UInt8 *)to;
            long i;
            for (i = 0; i < (long)sizeof(Diag); i++) out[i] = from[i];
        }
        return noErr;
    }
    case cscGetSync: {
        VDSyncInfoRec *v = p;
        v->csMode = v->csMode == 0xFF || g.dark ? kDPMSSyncMask : 0;    /* 0xFF asks what can be done */
        v->csFlags = 0;
        return noErr;
    }
    case cscGetPowerState:
        ((VDPowerStateRec *)p)->powerState = g.dark ? kAVPowerStandby : kAVPowerOn;
        ((VDPowerStateRec *)p)->powerFlags = 0;
        return noErr;
#ifndef SECOND_OUTPUT
    case cscPanelLight:         /* asked once: does this driver control the light? */
        return noErr;
#endif
    case cscGetMode: {
        VDPageInfo *v = p;
        v->csMode = ModeOf(g.depth); v->csPage = 0; v->csBaseAddr = Base();
        return noErr;
    }
    case cscGetCurMode:
    case cscGetPreferredConfiguration: {
        VDSwitchInfoRec *v = p;
        v->csMode = ModeOf(g.depth); v->csData = g.mode; v->csPage = 0; v->csBaseAddr = Base();
        return noErr;
    }
    case cscGetEntries: {
        VDSetEntryRecord *v = p;
        long i;
        if (!v->csTable) return paramErr;
        for (i = 0; i <= v->csCount; i++) {
            ColorSpec *c = &v->csTable[i];
            long at = v->csStart < 0 ? c->value : v->csStart + i;
            if (at < 0 || at > 255) return paramErr;
            c->rgb.red = (UInt16)(g.clut[at][0] * 0x101);
            c->rgb.green = (UInt16)(g.clut[at][1] * 0x101);
            c->rgb.blue = (UInt16)(g.clut[at][2] * 0x101);
        }
        return noErr;
    }
    case cscGetPages:
        ((VDPageInfo *)p)->csPage = 1;
        return noErr;
    case cscGetBaseAddr:
        if (((VDPageInfo *)p)->csPage != 0) return paramErr;
        ((VDPageInfo *)p)->csBaseAddr = Base();
        return noErr;
    case cscGetGray:
        ((VDGrayRecord *)p)->csMode = g.gray;
        return noErr;
    case cscGetInterrupt:
        ((VDFlagRecord *)p)->csMode = !g.interrupts;
        return noErr;
    case cscGetGamma:
        ((VDGammaRecord *)p)->csGTable = (Ptr)CopyGamma();
        return noErr;
    case cscGetConnection: {
        VDDisplayConnectInfoRec *v = p;
#ifdef SECOND_OUTPUT
        v->csDisplayType = g.list.known ? kGenericCRT : kVGAConnect;
#else
        v->csDisplayType = kPanelConnect;
#endif
        v->csConnectTaggedType = 0;
        v->csConnectTaggedData = 0;
        v->csConnectFlags = (1 << kAllModesValid) | (1 << kAllModesSafe);
#ifdef SECOND_OUTPUT
        if (!g.list.known) v->csConnectFlags = 1 << kAllModesValid;
#endif
        v->csDisplayComponent = 0;
        return noErr;
    }
    case cscGetModeTiming: {
        VDTimingInfoRec *v = p;
        if (!Offered((long)v->csTimingMode)) return paramErr;
        v->csTimingFormat = kDeclROMtables;
#ifdef SECOND_OUTPUT
        {
            const Mode *m = &g.list.mode[v->csTimingMode - 1];
            v->csTimingData = m->timing.code ? (UInt32)m->timing.code : g.list.known ? 1000 + v->csTimingMode : 0;    /* 0: confirm */
            v->csTimingFlags = (1 << kModeValid) | (1 << kModeShowNow) | (m->safe ? 1 << kModeSafe : 0) | ((long)v->csTimingMode - 1 == g.list.best ? 1 << kModeDefault : 0);
        }
#else
        v->csTimingData = kResolution[v->csTimingMode - 1].timing;
        v->csTimingFlags = (1 << kModeValid) | (1 << kModeSafe) | (v->csTimingMode == 1 ? 1 << kModeDefault : 0);
#endif
        return noErr;
    }
    case cscGetNextResolution: {
        VDResolutionInfoRec *v = p;
        UInt32 previous = (UInt32)v->csPreviousDisplayModeID;
        long next;
        if (previous == (UInt32)kDisplayModeIDFindFirstResolution) next = 1;
        else if (previous == (UInt32)kDisplayModeIDCurrent) next = g.mode;
        else if (previous >= 1 && previous <= kModes) next = (long)previous + 1;
        else return paramErr;
        while (next <= kModes && !Offered(next)) next++;
        if (next > kModes) {
            v->csDisplayModeID = kDisplayModeIDNoMoreResolutions;
        } else {
            v->csDisplayModeID = next;
            v->csHorizontalPixels = Width(next);
            v->csVerticalLines = Height(next);
#ifdef SECOND_OUTPUT
            v->csRefreshRate = (long)Refresh(TimingOf(next)) << 16;
#else
            v->csRefreshRate = 60L << 16;
#endif
            v->csMaxDepthMode = Fits(next, 32) ? kDepthMode3 : Fits(next, 15) ? kDepthMode2 : kDepthMode1;
        }
        return noErr;
    }
    case cscGetVideoParameters: {
        VDVideoParametersInfoRec *v = p;
        VPBlock *b = (VPBlock *)v->csVPBlockPtr;
        long depth = DepthOf(v->csDepthMode);
        if (!depth || !Offered((long)v->csDisplayModeID) || !Fits((long)v->csDisplayModeID, depth)) return paramErr;
        b->vpBaseOffset = 0;
        b->vpRowBytes = (short)RowOf((long)v->csDisplayModeID, depth);
        b->vpBounds.top = 0; b->vpBounds.left = 0;
        b->vpBounds.bottom = (short)Height((long)v->csDisplayModeID);
        b->vpBounds.right = (short)Width((long)v->csDisplayModeID);
        b->vpVersion = 0; b->vpPackType = 0; b->vpPackSize = 0;
        b->vpHRes = 0x00480000; b->vpVRes = 0x00480000;
        b->vpPlaneBytes = 0;
        b->vpPixelType = depth == 8 ? 0 : 16;
        b->vpPixelSize = (short)(depth == 15 ? 16 : depth);
        b->vpCmpCount = depth == 8 ? 1 : 3;
        b->vpCmpSize = depth == 15 ? 5 : 8;
        v->csPageCount = 1;
        v->csDeviceType = depth == 8 ? clutType : directType;
        return noErr;
    }
    case cscSupportsHardwareCursor:
        ((VDSupportsHardwareCursorRec *)p)->csSupportsHardwareCursor = 0;
        return noErr;
    default:
        return statusErr;
    }
}

#ifndef SNOWY_IN_APPLICATION
#ifdef SECOND_OUTPUT
#define kDriverName "\p.Display_Snowy_2"
#else
#define kDriverName "\p.Display_Snowy"
#endif
DriverDescription TheDriverDescription = {
    kTheDescriptionSignature,
    kInitialDriverDescriptor,
    { "\pATY,Snowy", { 1, 0, developStage, 1 } },
    { kDriverIsOpenedUponLoad | kDriverIsUnderExpertControl, kDriverName },
    { 1, { { kServiceCategoryNdrvDriver, kNdrvTypeIsVideo, { 1, 0, developStage, 1 } } } }
};

static OSStatus DriverGestaltCall(DriverGestaltParam *pb)
{
    switch (pb->driverGestaltSelector) {
    case kdgSync:               pb->driverGestaltResponse = 1; break;
    case kdgVersion:            pb->driverGestaltResponse = 0x01004001; break;
    case kdgDeviceType:         pb->driverGestaltResponse = 'disp'; break;
    case kdgInterface:          pb->driverGestaltResponse = 'pci '; break;
    case kdgSupportsSwitching:
    case kdgSupportsPowerCtl:   pb->driverGestaltResponse = 0; break;
    default:                    return statusErr;
    }
    return noErr;
}

OSStatus DoDriverIO(AddressSpaceID space, IOCommandID id, IOCommandContents contents,
                    IOCommandCode code, IOCommandKind kind)
{
    OSStatus err;
    (void)space;
    switch (code) {
    case kInitializeCommand:    err = InitVideo(&contents.initialInfo->deviceEntry); break;
    case kReplaceCommand:       err = TakeOver(&contents.replaceInfo->deviceEntry); break;
    case kFinalizeCommand:
    case kSupersededCommand:    err = CloseVideo(); break;
    case kOpenCommand:          err = OpenVideo(); break;
    case kCloseCommand:         err = noErr; break;      /* the screen stays in use */
    case kKillIOCommand:        err = noErr; break;
    case kControlCommand: {
        CntrlParam *pb = (CntrlParam *)contents.pb;
        err = DoControl(pb->csCode, *(void **)pb->csParam);
        break;
    }
    case kStatusCommand: {
        CntrlParam *pb = (CntrlParam *)contents.pb;
        err = pb->csCode == kDriverGestaltCode ? DriverGestaltCall((DriverGestaltParam *)pb)
                                               : DoStatus(pb->csCode, *(void **)pb->csParam);
        break;
    }
    default:                    err = paramErr; break;
    }
    if (kind & kImmediateIOCommandKind) return err;
    return IOCommandIsComplete(id, (OSErr)err);
}
#endif
