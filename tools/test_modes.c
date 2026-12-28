/* cc -Wall -DMODES_TEST -I driver tools/test_modes.c driver/modes.c -o /tmp/t && /tmp/t */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "modes.h"
#define ROOM (0x02000000 - 0x01008000)
static void show(const char *what, const ModeList *l)
{
    int i, n = 0;
    printf("%s: ", what);
    for (i = 0; i < kModeCount; i++) if (l->mode[i].offered) {
        const Timing *t = &l->mode[i].timing; Clock c;
        assert(MakeClock(t->clock, &c));
        printf("%s%dx%d@%d%s%s", n++ ? ", " : "", t->width, t->height, Refresh(t), l->mode[i].safe ? "" : "?", i == l->best ? "*" : "");
    }
    printf("\n");
}
static void dtd(UInt8 *d, const Timing *t)
{
    int hb = t->hTotal - t->width, vb = t->vTotal - t->height, hf = t->hStart - t->width, hw = t->hEnd - t->hStart, vf = t->vStart - t->height, vw = t->vEnd - t->vStart;
    UInt32 c = t->clock / 10;
    d[0] = c; d[1] = c >> 8; d[2] = t->width; d[3] = hb; d[4] = t->width >> 8 << 4 | hb >> 8; d[5] = t->height; d[6] = vb; d[7] = t->height >> 8 << 4 | vb >> 8;
    d[8] = hf; d[9] = hw; d[10] = (vf & 15) << 4 | (vw & 15); d[11] = hf >> 8 << 6 | hw >> 8 << 4 | vf >> 4 << 2 | vw >> 4; d[17] = 0x18 | t->vPlus << 2 | t->hPlus << 1;
}
int main(void)
{
    static const UInt8 head[8] = { 0, 255, 255, 255, 255, 255, 255, 0 };
    static const UInt8 panel[18] = { 0x64, 0x19, 0x00, 0x40, 0x41, 0x00, 0x26, 0x30, 0x18, 0x88, 0x36, 0x00, 0xF5, 0xB8, 0, 0, 0, 0x18 };
    ModeList l, std; CrtcWords w; Clock c; UInt8 e[256]; int i;
    MakeModes(&std, 0, 0, ROOM); show("no EDID", &std);
    MakeCrtc(&std.mode[0].timing, &w);      /* what Open Firmware put into the iBook for 640x480 */
    assert(w.hTotalDisp == 0x004F0063 && w.hSync == 0x008C0290 && w.vTotalDisp == 0x01DF020C && w.vSync == 0x008201E9);
    for (i = 0; i < kStandards; i++) {
        const Timing *t = &std.mode[i].timing; int hz = Refresh(t);
        assert(MakeClock(t->clock, &c)); assert(c.feedback >= 4 && c.feedback < 2048);
        assert(hz == 60 || (i == 3 && hz == 75) || (i == 21 && hz == 30));
        assert(t->hStart > t->width && t->hEnd > t->hStart && t->hTotal > t->hEnd && t->vStart > t->height && t->vEnd > t->vStart && t->vTotal > t->vEnd && t->width % 8 == 0);
        printf("%4dx%-4d %d Hz clock %u -> %u (ref %u fb %u post %u) error %.2f%%  bytes at 32 bits %ld%s\n", t->width, t->height, hz, t->clock, c.clock, c.reference, c.feedback, c.postCode,
               100.0 * ((double)c.clock - t->clock) / t->clock, Pitch(t) * 4 * t->height, Pitch(t) * 4 * t->height > ROOM ? " too much" : "");
    }
    memset(e, 0, sizeof e); memcpy(e, head, 8); memcpy(e + 54, panel, 18); MakeModes(&l, e, 1, ROOM); show("the iBook's own panel", &l);
    assert(l.mode[l.best].timing.width == 1024);
    memset(e, 0, sizeof e); memcpy(e, head, 8); dtd(e + 54, &std.mode[7].timing); { UInt8 r[] = { 0,0,0,0xFD,0,56,75,30,81,14 }; memcpy(e + 72, r, 10); } MakeModes(&l, e, 1, ROOM); show("17 inch, 1280x1024", &l);
    assert(l.best == 7);
    memset(e, 0, sizeof e); memcpy(e, head, 8); dtd(e + 54, &std.mode[19].timing); { UInt8 r[] = { 0,0,0,0xFD,0,50,75,30,90,30 }; memcpy(e + 72, r, 10); } MakeModes(&l, e, 1, ROOM); show("2560x1440", &l);
    assert(l.best == 19);
    { Timing k = { 3840, 2160, 533250, 3888, 3920, 4000, 2163, 2168, 2222, 1, 0, 0 };
      memset(e, 0, sizeof e); memcpy(e, head, 8); dtd(e + 54, &k); { UInt8 r[] = { 0,0,0,0xFD,0,29,75,30,135,60 }; memcpy(e + 72, r, 10); }
      dtd(e + 90, &std.mode[14].timing); e[128] = 2; e[130] = 4; dtd(e + 132, &std.mode[21].timing); MakeModes(&l, e, 2, ROOM); show("32 inch 4K", &l); assert(l.best == 19); }
    { Timing k = { 1366, 768, 85500, 1436, 1579, 1792, 771, 774, 798, 1, 1, 0 }; memset(e, 0, sizeof e); memcpy(e, head, 8); dtd(e + 54, &k); MakeModes(&l, e, 1, ROOM); show("1366x768", &l); }
    srand(1); for (i = 0; i < 200000; i++) { int k; for (k = 0; k < 256; k++) e[k] = rand() >> 7; if (i & 1) memcpy(e, head, 8); MakeModes(&l, e, 2, ROOM); assert(l.best >= 0 && l.best < kModeCount && l.mode[l.best].offered);
        for (k = 0; k < kModeCount; k++) if (l.mode[k].offered) { const Timing *t = &l.mode[k].timing; assert(t->clock <= 350000 && Pitch(t) * t->height <= ROOM && MakeClock(t->clock, &c)); } }
    puts("ok"); return 0;
}
