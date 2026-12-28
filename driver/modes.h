/* What an external monitor can show: from its EDID, or a careful guess without one; and the numbers the chip needs for it.
 * Only arithmetic, no hardware: tools/test_modes.c tests it on any computer. Written with the help of Claude (Anthropic). */
#ifndef MODES_H
#define MODES_H
#ifdef MODES_TEST
#include <stdint.h>
typedef uint32_t UInt32; typedef uint8_t UInt8; typedef unsigned char Boolean;
enum { false, true };
#else
#include <MacTypes.h>
#endif
typedef struct {
    short width, height;
    UInt32 clock;                           /* kHz */
    short hStart, hEnd, hTotal, vStart, vEnd, vTotal;       /* the sync pulses */
    Boolean hPlus, vPlus;                   /* their polarity */
    short code;                             /* Mac OS's name for the timing, 0 if it has none */
} Timing;
typedef struct {
    Timing timing;
    Boolean offered, safe;
} Mode;
/* The display mode ID is the place in the list plus one. Mac OS stores it, so places never change: the standard timings first,
 * then the ones of the monitor itself. */
#define kStandards  22
#define kOwn        6
#define kModeCount  (kStandards + kOwn)
typedef struct { Mode mode[kModeCount]; int best; Boolean known; } ModeList;     /* best: a place. known: there was an EDID */

void MakeModes(ModeList *list, const UInt8 *edid, int blocks, UInt32 room);
int Refresh(const Timing *t);               /* Hz */
long Pitch(const Timing *t);                /* pixels from row to row */

typedef struct { UInt32 reference, feedback, postCode, gain, clock; } Clock;     /* clock: kHz, what it comes to */
Boolean MakeClock(UInt32 kHz, Clock *to);
typedef struct { UInt32 hTotalDisp, hSync, vTotalDisp, vSync; } CrtcWords;
void MakeCrtc(const Timing *t, CrtcWords *to);
#endif
