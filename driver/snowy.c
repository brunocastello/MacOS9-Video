/* Video driver for the ATI Mobility Radeon 9550 (ATY,M12) of the 12" iBook G4 mid 2005, Mac OS 9.
 * The panel's own resolution and three smaller ones that the card's scaler stretches over it; each in 256,
 * thousands and millions. The panel's timings are never touched.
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

#define CRTC_GEN_CNTL   0x0050
#define PALETTE_INDEX   0x00B0
#define PALETTE_DATA    0x00B4
#define H_TOTAL_DISP    0x0200
#define V_TOTAL_DISP    0x0208
#define CRTC_OFFSET     0x0224
#define CRTC_PITCH      0x022C
#define SURFACE_CNTL    0x0B00
#define kSwapFields     0x00F00000UL        /* SURFACE_CNTL: byte swapping of both memory windows */
#define kSwap16         0x00500000UL
#define kSwap32         0x00A00000UL
#define CRTC_OFFSET_CNTL 0x0228
#define kTiled          0x00008200UL        /* CRTC_OFFSET_CNTL: the screen is read in tiles */
#define SURFACE_LOWER(n) (0x0B04 + (n) * 0x10)
#define SURFACE_UPPER(n) (0x0B08 + (n) * 0x10)
#define SURFACE_INFO(n)  (0x0B0C + (n) * 0x10)
#define FP_HORZ_STRETCH 0x028C
#define FP_VERT_STRETCH 0x0290
#define kStretch        ((1UL << 25) | (1UL << 26))     /* enable, blend */
#define kModes          4                   /* display mode IDs 1..kModes; 1 is the panel's own */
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
static void Color(long index, UInt32 r, UInt32 green, UInt32 b)
{
    SetReg(PALETTE_INDEX, (UInt32)index);
    SetReg(PALETTE_DATA, (r << 16) | (green << 8) | b);
}
/* In 256 colors the palette holds the colors; in the other depths it holds the gamma curves. */
static void LoadPalette(void)
{
    long i;
    for (i = 0; i < 256; i++)
        if (g.depth == 8) Color(i, g.gamma[0][g.clut[i][0]], g.gamma[1][g.clut[i][1]], g.gamma[2][g.clut[i][2]]);
        else Color(i, g.gamma[0][i], g.gamma[1][i], g.gamma[2][i]);
}

/* every resolution keeps the panel's row length, so a change of resolution is only the scaler's business */
static const struct { short width, height; UInt32 timing; } kResolution[kModes] = {
    { 0, 0, timingVESA_1024x768_60hz },     /* the panel itself */
    { 800, 600, timingVESA_800x600_60hz },
    { 640, 480, timingAppleVGA_640x480_60hz },
    { 512, 384, timingApple_512x384_60hz },
};
static long Width(long mode) { return mode == 1 ? g.width : kResolution[mode - 1].width; }
static long Height(long mode) { return mode == 1 ? g.height : kResolution[mode - 1].height; }
static Boolean Offered(long mode) { return mode >= 1 && mode <= kModes && Width(mode) <= g.width && Height(mode) <= g.height; }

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
static void Swapping(long depth)
{
    SetReg(SURFACE_CNTL, (g.surface & ~kSwapFields) | (depth == 32 ? kSwap32 : depth == 15 ? kSwap16 : 0));
}

/* A region that covers the screen is moved out of the way: inside one, the region's own byte swapping rules
 * and the depth's setting in SURFACE_CNTL is ignored. The unused regions are 0 to 0x1F, so is this one then. */
static void MakeLinear(void)
{
    int n;
    if (g.linear) return;
    Swapping(g.depth);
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
    g.offsetControl = Reg(CRTC_OFFSET_CNTL);
    SetReg(CRTC_OFFSET_CNTL, g.offsetControl & ~kTiled);
    g.linear = true;
    FillGray(g.depth);
}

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

static void SetDepth(long depth)
{
    UInt32 format = depth == 8 ? 0x200 : depth == 15 ? 0x300 : 0x600;
    g.depth = depth;
    Swapping(depth);
    FillGray(depth);
    SetReg(CRTC_GEN_CNTL, (Reg(CRTC_GEN_CNTL) & ~0xF00UL) | format);
    LoadPalette();
}

/* depth modes as the Display Manager numbers them */
static long DepthOf(long mode) { return mode == kDepthMode1 ? 8 : mode == kDepthMode2 ? 15 : mode == kDepthMode3 ? 32 : 0; }
static short ModeOf(long depth) { return depth == 8 ? kDepthMode1 : depth == 15 ? kDepthMode2 : kDepthMode3; }

/* ---- vertical blanking: a 60 Hz timer (the cursor moves on it) ---- */
static OSStatus Tick(void *p1, void *p2);
static void Schedule(void)
{
    AbsoluteTime when = AddDurationToAbsolute(kFrameMs * durationMillisecond, UpTime());
    (void)SetInterruptTimer(&when, Tick, 0, &g.timer);
}
static OSStatus Tick(void *p1, void *p2)
{
    (void)p1; (void)p2;
    if (!g.running) return noErr;
    g.frames++;
    if (g.interrupts && g.vbl) (void)VSLDoInterruptService(g.vbl);
    Schedule();
    return noErr;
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
    }
    (void)RegistryEntryIterateDispose(&cookie);
    return err;
}

/* Only the built-in panel's node: the second output's node shares the same hardware. */
static Boolean IsPanel(const RegEntryID *node)
{
    char name[32];
    static const char want[] = "ATY,Snowy_A";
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
    if (!IsPanel(node)) return paramErr;
    if (RegistryEntryIDInit(&g.node) != noErr || RegistryEntryIDCopy(node, &g.node) != noErr) return paramErr;
    if (FindCard() != noErr) return paramErr;

    g.width = (long)(((Reg(H_TOTAL_DISP) >> 16) & 0x1FF) + 1) * 8;
    g.height = (long)((Reg(V_TOTAL_DISP) >> 16) & 0xFFF) + 1;
    g.pitch = (long)(Reg(CRTC_PITCH) & 0x7FF) * 8;
    g.offset = (long)(Reg(CRTC_OFFSET) & 0x07FFFFFF);
    g.surface = Reg(SURFACE_CNTL);
    format = (Reg(CRTC_GEN_CNTL) >> 8) & 0xF;
    g.depth = format == 2 ? 8 : format == 3 ? 15 : 32;
    g.stretchH = Reg(FP_HORZ_STRETCH);
    g.stretchV = Reg(FP_VERT_STRETCH);
    g.mode = 1;
    if (g.pitch < g.width) return paramErr;
    for (i = 0; i < 256; i++) {
        g.gamma[0][i] = g.gamma[1][i] = g.gamma[2][i] = (UInt8)i;
        g.clut[i][0] = g.clut[i][1] = g.clut[i][2] = (UInt8)i;
    }
    g.vbl = 0;
    g.linear = false;
    g.running = g.interrupts = g.gray = false;
    g.frames = 0;
    return noErr;
}

static OSStatus OpenVideo(void)
{
    if (g.running) return noErr;
    MakeLinear();
    if (VSLNewInterruptService(&g.node, kVBLInterruptServiceType, &g.vbl) != noErr) g.vbl = 0;
    g.running = g.interrupts = true;
    Schedule();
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
static void LoadGamma(const GammaTbl *table)
{
    long c, i;
    if (table && table->gDataWidth == 8 && table->gDataCnt == 256 && (table->gChanCnt == 1 || table->gChanCnt == 3)) {
        const UInt8 *data = (const UInt8 *)table->gFormulaData + table->gFormulaSize;
        for (c = 0; c < 3; c++)
            for (i = 0; i < 256; i++) g.gamma[c][i] = data[(table->gChanCnt == 3 ? c * 256 : 0) + i];
    } else {
        for (c = 0; c < 3; c++)
            for (i = 0; i < 256; i++) g.gamma[c][i] = (UInt8)i;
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
    }
}

/* ---- Control and Status ---- */
static OSStatus DoControl(short code, void *p)
{
    Note(code, p);
    switch (code) {
    case cscKillIO:
        return noErr;
    case cscSetMode: {
        VDPageInfo *v = p;
        long depth = DepthOf(v->csMode);
        if (!depth || v->csPage != 0) return paramErr;
        if (depth != g.depth) SetDepth(depth);
        v->csBaseAddr = Base();
        return noErr;
    }
    case cscSwitchMode: {
        VDSwitchInfoRec *v = p;
        long depth = DepthOf(v->csMode);
        if (!depth || !Offered((long)v->csData) || v->csPage != 0) return paramErr;
        if (depth != g.depth) SetDepth(depth);
        if ((long)v->csData != g.mode) {
            FillGray(g.depth);
            Stretch((long)v->csData);
        }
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
    default:
        return controlErr;
    }
}

static OSStatus DoStatus(short code, void *p)
{
    switch (code) {
    case kDiagCode: {
        Diag *to = *(Diag **)&p;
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
        v->csDisplayType = kPanelConnect;
        v->csConnectTaggedType = 0;
        v->csConnectTaggedData = 0;
        v->csConnectFlags = (1 << kAllModesValid) | (1 << kAllModesSafe);
        v->csDisplayComponent = 0;
        return noErr;
    }
    case cscGetModeTiming: {
        VDTimingInfoRec *v = p;
        if (!Offered((long)v->csTimingMode)) return paramErr;
        v->csTimingFormat = kDeclROMtables;
        v->csTimingData = kResolution[v->csTimingMode - 1].timing;
        v->csTimingFlags = (1 << kModeValid) | (1 << kModeSafe) | (v->csTimingMode == 1 ? 1 << kModeDefault : 0);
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
            v->csRefreshRate = 60L << 16;
            v->csMaxDepthMode = kDepthMode3;
        }
        return noErr;
    }
    case cscGetVideoParameters: {
        VDVideoParametersInfoRec *v = p;
        VPBlock *b = (VPBlock *)v->csVPBlockPtr;
        long depth = DepthOf(v->csDepthMode);
        if (!depth || !Offered((long)v->csDisplayModeID)) return paramErr;
        b->vpBaseOffset = 0;
        b->vpRowBytes = (short)RowBytes(depth);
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
DriverDescription TheDriverDescription = {
    kTheDescriptionSignature,
    kInitialDriverDescriptor,
    { "\pATY,Snowy", { 1, 0, developStage, 1 } },
    { kDriverIsOpenedUponLoad | kDriverIsUnderExpertControl, "\p.Display_Snowy" },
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
    case kReplaceCommand:       err = InitVideo(&contents.replaceInfo->deviceEntry); break;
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
