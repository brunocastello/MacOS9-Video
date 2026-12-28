/* How the screen driver and the extension Sleep Support work together over a sleep. The driver knows the picture, the
 * extension knows the chip. Status kSleepPartnerCode fills in a SleepPartner; from then on the extension calls its routines directly:
 *   ready     before a sleep, while everything still runs (it may allocate memory)
 *   leave     the picture is saved, and the driver touches the card no more
 *   (the extension turns the chip off; the Mac sleeps; the extension starts the chip again)
 *   back      the picture is put back. lost: the card's memory was without power. light: LVDS_GEN_CNTL as before the sleep
 *   settled   the other display handlers are awake too
 * If the chip cannot be started, back is never called: the driver stays away from the card and the Mac goes on without a picture. */
#include <MacTypes.h>
#include <NameRegistry.h>
#define kSleepReportCode  202               /* Status: a DriverReport, for SleepLog; it changes nothing */
#define kSleepPartnerCode 203
#define kPartnerMagic     'SlP1'
#define kChipRV350        0x350
typedef struct {
    UInt32 magic, chip;
    volatile UInt8 *regs, *memory;
    const UInt32 *table;                    /* ATY,MRT: how to set up the card's memory */
    long tableCount;
    RegEntryID *card, *display;             /* the PCI function; the display's node */
    void (*ready)(void);
    void (*leave)(void);
    void (*back)(Boolean lost, UInt32 light);
    void (*settled)(void);
} SleepPartner;
typedef struct { UInt32 leaves, returns, frames, interrupts, timerError, revived, offAtWake; } DriverReport;
