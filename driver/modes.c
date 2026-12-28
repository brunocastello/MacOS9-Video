/* modes.c: see modes.h. Written with the help of Claude (Anthropic). */
#include "modes.h"

#define kMaxClock 350000UL                  /* kHz; the chip's converters are good for 400 */

/* VESA DMT, CEA-861 and CVT timings. New ones only at the end, and kStandards with them. */
static const Timing kStandard[kStandards] = {
    {  640,  480,  25175,  656,  752,  800,  490,  492,  525, 0, 0, 150 },
    {  800,  600,  40000,  840,  968, 1056,  601,  605,  628, 1, 1, 182 },
    { 1024,  768,  65000, 1048, 1184, 1344,  771,  777,  806, 0, 0, 190 },
    { 1152,  864, 108000, 1216, 1344, 1600,  865,  868,  900, 1, 1, 0 },
    { 1280,  720,  74250, 1390, 1430, 1650,  725,  730,  750, 1, 1, 0 },
    { 1280,  800,  83500, 1352, 1480, 1680,  803,  809,  831, 0, 1, 0 },
    { 1280,  960, 108000, 1376, 1488, 1800,  961,  964, 1000, 1, 1, 252 },
    { 1280, 1024, 108000, 1328, 1440, 1688, 1025, 1028, 1066, 1, 1, 260 },
    { 1360,  768,  85500, 1424, 1536, 1792,  771,  777,  795, 1, 1, 0 },
    { 1400, 1050, 121750, 1488, 1632, 1864, 1053, 1057, 1089, 0, 1, 0 },
    { 1440,  900, 106500, 1520, 1672, 1904,  903,  909,  934, 0, 1, 0 },
    { 1600,  900, 108000, 1624, 1704, 1800,  901,  904, 1000, 1, 1, 0 },
    { 1600, 1200, 162000, 1664, 1856, 2160, 1201, 1204, 1250, 1, 1, 280 },
    { 1680, 1050, 146250, 1784, 1960, 2240, 1053, 1059, 1089, 0, 1, 0 },
    { 1920, 1080, 148500, 2008, 2052, 2200, 1084, 1089, 1125, 1, 1, 0 },
    { 1920, 1200, 154000, 1968, 2000, 2080, 1203, 1209, 1235, 1, 0, 0 },
    { 1920, 1440, 234000, 2048, 2256, 2600, 1441, 1444, 1500, 0, 1, 304 },
    { 2048, 1152, 162000, 2074, 2154, 2250, 1153, 1156, 1200, 1, 1, 0 },
    { 2048, 1536, 267250, 2208, 2424, 2800, 1539, 1543, 1592, 0, 1, 0 },
    { 2560, 1440, 241500, 2608, 2640, 2720, 1443, 1448, 1481, 1, 0, 0 },
    { 2560, 1600, 268500, 2608, 2640, 2720, 1603, 1609, 1646, 1, 0, 0 },
    { 3840, 2160, 297000, 4016, 4104, 4400, 2168, 2178, 2250, 1, 1, 0 },    /* 30 Hz */
};

int Refresh(const Timing *t)
{
    UInt32 dots = (UInt32)t->hTotal * (UInt32)t->vTotal;
    return dots ? (int)((t->clock * 1000 + dots / 2) / dots) : 0;
}
long Pitch(const Timing *t) { return ((long)t->width + 63) & ~63L; }

/* The chip takes it, and at least 256 colours of it fit into the memory. */
static Boolean Possible(const Timing *t, UInt32 room)
{
    return t->width >= 640 && t->height >= 480 && t->width <= 4088 && t->height <= 4095 && t->clock >= 20000 && t->clock <= kMaxClock &&
           t->hStart >= t->width && t->hEnd > t->hStart && t->hTotal >= t->hEnd && t->vStart >= t->height && t->vEnd > t->vStart && t->vTotal >= t->vEnd &&
           t->hTotal <= 8192 && t->vTotal <= 4096 && (UInt32)Pitch(t) * (UInt32)t->height <= room;
}

static Boolean Detailed(const UInt8 *d, Timing *t)
{
    int hBlank = d[3] | (d[4] & 15) << 8, vBlank = d[6] | (d[7] & 15) << 8;
    int hFront = d[8] | (d[11] >> 6) << 8, hWide = d[9] | ((d[11] >> 4) & 3) << 8;
    int vFront = d[10] >> 4 | ((d[11] >> 2) & 3) << 4, vWide = (d[10] & 15) | (d[11] & 3) << 4;
    t->clock = (UInt32)(d[0] | d[1] << 8) * 10;
    if (t->clock == 0 || (d[17] & 0x80)) return false;       /* text; or interlaced */
    t->width = (short)(d[2] | (d[4] >> 4) << 8);
    t->height = (short)(d[5] | (d[7] >> 4) << 8);
    t->hStart = (short)(t->width + hFront); t->hEnd = (short)(t->hStart + hWide); t->hTotal = (short)(t->width + hBlank);
    t->vStart = (short)(t->height + vFront); t->vEnd = (short)(t->vStart + vWide); t->vTotal = (short)(t->height + vBlank);
    t->width &= ~7;                                          /* the chip counts in eights: 1366 becomes 1360 */
    t->hPlus = t->vPlus = true;
    if ((d[17] & 0x18) == 0x18) { t->vPlus = (d[17] & 4) != 0; t->hPlus = (d[17] & 2) != 0; }
    t->code = 0;
    return true;
}

typedef struct { int vMin, vMax, hMin, hMax; UInt32 clock; int width, height; Boolean given; } Limits;
static Boolean Within(const Timing *t, const Limits *l)
{
    int v = Refresh(t), h = (int)((t->clock + t->hTotal / 2) / (UInt32)t->hTotal);
    if (t->width > l->width || t->height > l->height || t->clock > l->clock + l->clock / 50) return false;
    return !l->given || (v >= l->vMin && v <= l->vMax && h >= l->hMin && h <= l->hMax);
}

static void Own(ModeList *list, const UInt8 *d, UInt32 room, Limits *l, Boolean first)
{
    Timing t;
    int i;
    if (!Detailed(d, &t) || !Possible(&t, room)) return;
    if (t.width > l->width) l->width = t.width;
    if (t.height > l->height) l->height = t.height;
    if (t.clock > l->clock) l->clock = t.clock;
    for (i = 0; i < kModeCount; i++) {                       /* a standard one gets the monitor's own numbers */
        Mode *m = &list->mode[i];
        if (i >= kStandards && !m->offered) break;
        if (m->timing.width == t.width && m->timing.height == t.height && Refresh(&m->timing) - Refresh(&t) <= 1 && Refresh(&t) - Refresh(&m->timing) <= 1) break;
    }
    if (i == kModeCount) return;
    t.code = list->mode[i].timing.code;
    list->mode[i].timing = t;
    list->mode[i].offered = list->mode[i].safe = true;
    if (first) list->best = i;
}

void MakeModes(ModeList *list, const UInt8 *edid, int blocks, UInt32 room)
{
    static const UInt8 kHead[8] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };
    static const Timing kNone;
    Limits l;
    int i, k;
    l.vMin = l.vMax = l.hMin = l.hMax = l.width = l.height = 0;
    l.clock = 0;
    l.given = false;
    for (i = 0; i < kModeCount; i++) {
        list->mode[i].timing = i < kStandards ? kStandard[i] : kNone;
        list->mode[i].offered = list->mode[i].safe = false;
    }
    list->best = -1;
    list->known = blocks > 0;
    for (i = 0; i < 8 && list->known; i++) if (edid[i] != kHead[i]) list->known = false;
    if (list->known) {
        UInt32 most = 0;
        for (k = 54; k <= 108; k += 18) {
            const UInt8 *d = edid + k;
            Own(list, d, room, &l, k == 54);
            if (d[0] == 0 && d[1] == 0 && d[3] == 0xFD) {
                l.vMin = d[5] + (d[4] & 1 ? 255 : 0); l.vMax = d[6] + (d[4] & 2 ? 255 : 0);
                l.hMin = d[7] + (d[4] & 4 ? 255 : 0); l.hMax = d[8] + (d[4] & 8 ? 255 : 0);
                l.given = l.vMax >= l.vMin && l.hMax >= l.hMin && l.hMax > 0;
                if (d[9] && d[9] != 0xFF) most = (UInt32)d[9] * 10000;
            }
        }
        if (blocks > 1 && edid[128] == 2 && edid[130] >= 4)  /* CEA-861: more detailed timings */
            for (k = 128 + edid[130]; k + 18 <= 255; k += 18) {
                if (edid[k] == 0 && edid[k + 1] == 0) break;
                Own(list, edid + k, room, &l, false);
            }
        for (k = 38; k < 54; k += 2) {                       /* standard timings: how large it goes */
            static const UInt8 up[4] = { 10, 3, 4, 9 }, across[4] = { 16, 4, 5, 16 };
            int w = (edid[k] + 31) * 8, h;
            if (edid[k] <= 1) continue;
            h = w * up[edid[k + 1] >> 6] / across[edid[k + 1] >> 6];
            if (w > l.width && h >= l.height) { l.width = w; l.height = h; }
        }
        if (l.width < 640) l.width = 640;
        if (l.height < 480) l.height = 480;
        if (most) l.clock = most;
        else if (l.clock < 25175 || l.given) l.clock = kMaxClock;
        for (i = 0; i < kStandards; i++) {
            Mode *m = &list->mode[i];
            if (!m->offered && Possible(&m->timing, room) && Within(&m->timing, &l)) m->offered = m->safe = true;
        }
    } else {                                                 /* it does not say: the common ones; beyond 1024x768 the user is asked to confirm */
        for (i = 0; i < kStandards; i++) {
            Mode *m = &list->mode[i];
            m->offered = m->timing.width <= 1920 && m->timing.height <= 1200 && Possible(&m->timing, room);
            m->safe = i < 3;
        }
        list->best = 2;
    }
    list->mode[0].offered = list->mode[0].safe = true;       /* 640x480 always */
    if (list->best < 0 || !list->mode[list->best].offered) {  /* not what the monitor likes best: the largest one of its shape */
        long w = 0, h = 0, area = 0;
        list->best = 0;
        if (list->known) { w = edid[56] | (edid[58] >> 4) << 8; h = edid[59] | (edid[61] >> 4) << 8; }
        for (i = 0; i < kStandards; i++) {
            const Timing *t = &list->mode[i].timing;
            long off = t->width * h - t->height * w, size = (long)t->width * t->height;
            if (!list->mode[i].safe || Refresh(t) < 50 || off > t->width * h / 50 || off < -(t->width * h / 50) || size <= area) continue;
            area = size;
            list->best = i;
        }
    }
}

/* 27 MHz / reference * feedback / post. The chip's own frequency stays between 200 and 405 MHz. */
Boolean MakeClock(UInt32 kHz, Clock *to)
{
    static const UInt8 post[] = { 1, 2, 3, 4, 6, 8, 12, 16 }, code[] = { 0, 1, 4, 2, 6, 3, 7, 5 };
    UInt32 best = 0xFFFFFFFF;
    int p, r;
    for (p = 0; p < 8; p++) {
        UInt32 vco = kHz * post[p];
        if (vco < 200000 || vco > 405000) continue;
        for (r = 12; r <= 24; r++) {
            UInt32 f = (vco * (UInt32)r + 13500) / 27000, is = 27000 * f / (UInt32)r / post[p], off = is > kHz ? is - kHz : kHz - is;
            if (off >= best) continue;
            best = off;
            to->reference = (UInt32)r;
            to->feedback = f;
            to->postCode = code[p];
            to->gain = vco >= 300000 ? 7 : 4;
            to->clock = is;
        }
    }
    return best <= kHz / 200;                                /* half a percent */
}

void MakeCrtc(const Timing *t, CrtcWords *to)
{
    UInt32 hWide = (UInt32)(t->hEnd - t->hStart) / 8, vWide = (UInt32)(t->vEnd - t->vStart);
    if (hWide < 1) hWide = 1;
    if (hWide > 0x3F) hWide = 0x3F;
    if (vWide > 0x1F) vWide = 0x1F;
    to->hTotalDisp = ((UInt32)t->width / 8 - 1) << 16 | ((UInt32)t->hTotal / 8 - 1);
    to->hSync = hWide << 16 | (UInt32)t->hStart | (t->hPlus ? 0 : 0x800000UL);
    to->vTotalDisp = ((UInt32)t->height - 1) << 16 | ((UInt32)t->vTotal - 1);
    to->vSync = vWide << 16 | ((UInt32)t->vStart - 1) | (t->vPlus ? 0 : 0x800000UL);
}
