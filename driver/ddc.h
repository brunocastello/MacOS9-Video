/* Reads a monitor's EDID over the two DDC wires (I2C) of a Radeon GPIO register. Both wires are only ever pulled low or let go.
 * Included by the driver and by MonitorCheck. Bits as in Linux's radeon driver. Every wait has an end.
 * Written with the help of Claude (Anthropic). */
#include <MacTypes.h>
#define kDdcData    1UL                     /* output value; << 8: what the wire says; << 16: pull */
#define kDdcClock   2UL

static UInt32 DdcTicks(void) { UInt32 t; __asm__ volatile("mftb %0" : "=r"(t)); return t; }
static void DdcWait(void) { UInt32 from = DdcTicks(); while (DdcTicks() - from < 400) {} }      /* some 10 microseconds */
static UInt32 DdcRead(volatile UInt8 *at) { UInt32 v; __asm__ volatile("lwbrx %0,0,%1\n\teieio" : "=r"(v) : "r"(at) : "memory"); return v; }
static void DdcWrite(volatile UInt8 *at, UInt32 v) { __asm__ volatile("stwbrx %0,0,%1\n\teieio" : : "r"(v), "r"(at) : "memory"); (void)DdcRead(at); }
static void DdcSet(volatile UInt8 *at, UInt32 wire, Boolean high)
{
    UInt32 v = DdcRead(at) & ~(kDdcData | kDdcClock | wire << 16);
    int n = 0;
    DdcWrite(at, high ? v : v | wire << 16);
    DdcWait();
    if (high && wire == kDdcClock) while (!(DdcRead(at) & kDdcClock << 8) && n++ < 200) DdcWait();     /* the monitor may hold it */
}
static void DdcStart(volatile UInt8 *at) { DdcSet(at, kDdcData, true); DdcSet(at, kDdcClock, true); DdcSet(at, kDdcData, false); DdcSet(at, kDdcClock, false); }
static void DdcStop(volatile UInt8 *at) { DdcSet(at, kDdcData, false); DdcSet(at, kDdcClock, true); DdcSet(at, kDdcData, true); }
static Boolean DdcBit(volatile UInt8 *at, Boolean out)
{
    Boolean in;
    DdcSet(at, kDdcData, out);
    DdcSet(at, kDdcClock, true);
    in = (DdcRead(at) & kDdcData << 8) != 0;
    DdcSet(at, kDdcClock, false);
    return in;
}
static Boolean DdcPut(volatile UInt8 *at, UInt8 v)              /* true: acknowledged */
{
    int i;
    for (i = 7; i >= 0; i--) (void)DdcBit(at, (v >> i) & 1);
    return !DdcBit(at, true);
}
static UInt8 DdcGet(volatile UInt8 *at, Boolean last)
{
    UInt8 v = 0;
    int i;
    for (i = 0; i < 8; i++) v = (UInt8)(v << 1 | DdcBit(at, true));
    (void)DdcBit(at, last);
    return v;
}
/* 0: the wires are not at rest, 1: nobody answers, 2: bytes, but not an EDID, 3: an EDID block */
static int ReadEDID(volatile UInt8 *at, UInt8 block, UInt8 *to)
{
    static const UInt8 kHead[8] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };
    UInt32 before = DdcRead(at);
    UInt8 sum = 0;
    int i, result = 1, tries;
    DdcSet(at, kDdcData, true);
    DdcSet(at, kDdcClock, true);
    if ((DdcRead(at) & (kDdcData | kDdcClock) << 8) != (kDdcData | kDdcClock) << 8) { DdcWrite(at, before); return 0; }
    for (tries = 0; tries < 3 && result != 3; tries++) {
        DdcStart(at);
        if (DdcPut(at, 0xA0) && DdcPut(at, (UInt8)(block * 128))) {
            DdcStart(at);
            if (DdcPut(at, 0xA1)) {
                for (sum = 0, i = 0; i < 128; i++) { to[i] = DdcGet(at, i == 127); sum = (UInt8)(sum + to[i]); }
                result = 3;
                if (sum != 0) result = 2;
                for (i = 0; block == 0 && i < 8; i++) if (to[i] != kHead[i]) result = 2;
            }
        }
        DdcStop(at);
    }
    DdcWrite(at, before);
    return result;
}
