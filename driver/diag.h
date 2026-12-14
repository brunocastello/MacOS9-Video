/* What the driver remembers about Mac OS's requests; DriverCheck reads it with Status code kDiagCode. */
#define kDiagCode   200
#define kDiagSlots  128
typedef struct {
    short code, depth;          /* the Control code, and the depth when it arrived */
    long a, b;                  /* entries: csStart, csCount; gamma: channels << 16 | count, width << 16 | formula */
    unsigned long s0, s1, s2;   /* entries: first, middle, last color; gamma: red, green, blue at 0, 128, 255 */
} DiagRecord;
typedef struct {
    long calls;                 /* all of them; the slots hold the latest */
    unsigned long genControl, surfaceControl, offsetControl, surfaceInfo7;
    short depth;
    DiagRecord record[kDiagSlots];
} Diag;
