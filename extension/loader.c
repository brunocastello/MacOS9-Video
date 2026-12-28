/* The INIT of "Sleep Support": 68K code that puts the PowerPC part in the system heap, where it stays, and calls it once.
 * From a resource and not from the data fork, so that no part of it can ever have to be read from disk during a sleep.
 * Written with the help of Claude (Anthropic). */
#include <MacTypes.h>
#include <MacMemory.h>
#include <Memory.h>
#include <Resources.h>
#include <Gestalt.h>
#include <CodeFragments.h>
#include "Retro68Runtime.h"
#ifndef LOAD_SELECTOR                       /* another extension may be made with the same loader */
#define LOAD_SELECTOR 'SlpS'
#define LOAD_RESOURCE 'SlpP'
#define LOAD_ENTRY    "\pSleepSupportEntry"
#define LOAD_NAME     "\pSleep Support"
#endif

void _start(void)
{
    Handle h;
    Ptr room, at, start, entry;
    long size, value;
    THz zone;
    CFragConnectionID id;
    CFragSymbolClass kind;
    Str255 message;
    OSErr err;

    RETRO68_RELOCATE();
    if (Gestalt(gestaltSysArchitecture, &value) != noErr || value != gestaltPowerPC) return;
    if (Gestalt(LOAD_SELECTOR, &value) == noErr) return;               /* there already */
    h = Get1Resource(LOAD_RESOURCE, 128);
    if (!h) return;
    size = GetHandleSize(h);
    room = NewPtrSys(size + 16);
    if (!room) return;
    at = (Ptr)(((unsigned long)room + 15) & ~15UL);
    BlockMove(*h, at, size);
    ReleaseResource(h);
    zone = GetZone();
    SetZone(SystemZone());
    err = GetMemFragment(at, size, LOAD_NAME, kPrivateCFragCopy, &id, &start, message);
    SetZone(zone);
    if (err != noErr) { DisposePtr(room); return; }
    if (FindSymbol(id, LOAD_ENTRY, &entry, &kind) == noErr) ((void (*)(void))entry)();
}
