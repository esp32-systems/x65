// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      x65_ria.c
//      Purpose :   The timers, lights, buzzer, sums, clock, serial port and firmware calls
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      FF98 to FFFF, and the vectors, which are memory. The timers are like a 6526's, but count microseconds. They, and the clock, go on
//      a line at a time.
//
//      A firmware call has its arguments pushed to FFF2, then its number written to FFF0. All of them are done at once here. The ones for
//      files aren't in the X65's manual, so they aren't here.
//

#include <string.h>
#include "common_module.h"
#include "x65_module.h"

#define FIRST           (0xFF98)
#define R(a)            regs[(a) - FIRST]
#define CODE_PAGE       (437)
#define SENT            (1024)                                                      // A power of 2
#define TYPED           (256)

#define STATUS_FAILED   (0x01)
#define ERROR_NONE      (2)                                                         // ENOENT
#define ERROR_INVALID   (22)                                                        // EINVAL

typedef struct { uint16_t counter,latch;uint8_t control; } TIMER;

static uint8_t regs[0x10000 - FIRST];
static uint64_t microseconds;
static uint32_t noise = 0x12345678;
static TIMER timers[2];
static uint8_t happened,wanted;                                                     // The timers' interrupts
static uint8_t stack[512];
static int pushed;                                                                  // Bytes on it
static uint16_t result;
static uint8_t status;
static uint8_t selected;                                                            // Of the keyboard, mouse and gamepads
static char sent[SENT];                                                             // By its serial port
static uint32_t sentIn = 0,sentOut = 0;
static uint8_t typed[TYPED];                                                        // To it
static uint32_t typedIn = 0,typedOut = 0;

void RIAReset(void) {
    memset(regs,0,sizeof(regs));memset(timers,0,sizeof(timers));
    timers[0].latch = timers[1].latch = 0xFFFF;
    happened = wanted = 0;microseconds = 0;
    pushed = 0;result = 0;status = 0;selected = 0;
    typedOut = typedIn;
}

void RIAType(uint8_t c) { if (typedIn - typedOut < TYPED) typed[typedIn++ % TYPED] = c; }

int RIATake(char *to,int most) {
    int n = 0;
    if (sentIn - sentOut > SENT) sentOut = sentIn - SENT;                           // Too late for the first of it
    while (n < most && sentOut != sentIn) to[n++] = sent[sentOut++ % SENT];
    return n;
}

static void _Send(uint8_t c) {
    sent[sentIn++ % SENT] = c;
    #ifdef RUNTIME
    putchar(c);if (c == '\n') fflush(stdout);
    #endif
}

bool KEEPINRAM(RIAInterruptPending)(void) { return (happened & wanted) != 0; }

void KEEPINRAM(RIATick)(uint32_t us) {
    microseconds += us;
    uint32_t underflows = 0;                                                        // Of the first, which the second may count
    for (int i = 0;i < 2;i++) {
        TIMER *t = &timers[i];
        if (!(t->control & 0x01)) continue;
        uint32_t count = (i == 1 && (t->control & 0x60) == 0x40) ? underflows : us;
        while (count > 0) {
            if (t->counter >= count) { t->counter -= count;break; }
            count -= t->counter + 1;
            t->counter = t->latch;
            happened |= 1 << i;
            if (i == 0) underflows++;
            if (t->control & 0x08) { t->control &= ~0x01;break; }                   // Only once
        }
    }
}

// *******************************************************************************************
//
//                                      Firmware calls
//
// *******************************************************************************************

static void _Fail(int error) { status = STATUS_FAILED;result = error; }

/**
 * @brief      Put a name where the program can pull it : the first letter comes first.
 */
static void _PushName(const char *name) {
    const int n = strlen(name) + 1;
    for (int i = 0;i < n;i++) stack[i] = name[n - 1 - i];
    pushed = n;result = n;
}

/**
 * @brief      A row of a character : ours, as the menu has. There aren't any but ASCII's, and 128 on are the same, inverted.
 */
static uint8_t _FontRow(int character,int row) {
    const int c = character & 0x7F;
    uint8_t bits = 0;
    if (c >= 0x20 && c < 0x7F) for (int x = 0;x < 5;x++) if (commonFont[(c - 0x20) * 5 + x] & (1 << row)) bits |= 0x40 >> x;
    return (character & 0x80) ? ~bits : bits;
}

static void _Call(uint8_t number) {
    const int given = pushed;
    status = 0;result = 0;pushed = 0;
    switch (number) {
        case 0x00: break;                                                           // Forget what was pushed
        case 0x03: result = CODE_PAGE;break;
        case 0x07: _PushName("US");break;                                           // Its keyboard's layout
        case 0x0C: if (given >= 1 && stack[given - 1] == 0) _PushName("US"); else _Fail(ERROR_NONE);break;
        case 0x10: {                                                                // The characters, to a bank and address
            if (given < 5) { _Fail(ERROR_INVALID);break; }
            const uint32_t a = (stack[0] << 16) | (stack[1] << 8) | stack[2];
            for (int i = 0;i < 2048;i++) mchMemory[(a + i) & (MCH_MEMORY - 1)] = _FontRow(i >> 3,i & 7);
            result = CODE_PAGE;
            break;
        }
        default: _Fail(ERROR_INVALID);break;
    }
}

// *******************************************************************************************
//
//                                       Its registers
//
// *******************************************************************************************

uint8_t RIAPeek(uint32_t a) {
    const uint16_t x = R(0xFFC0) | (R(0xFFC1) << 8),y = R(0xFFC2) | (R(0xFFC3) << 8);
    if (a < 0xFF9C) return timers[(a - 0xFF98) >> 1].counter >> ((a & 1) * 8);
    if (a >= 0xFFB0 && a < 0xFFC0) return PADRead(selected,a & 15);
    if (a >= 0xFFC4 && a < 0xFFC8) return ((uint32_t)x * y) >> ((a & 3) * 8);
    if (a >= 0xFFCA && a < 0xFFD0) return microseconds >> ((a - 0xFFCA) * 8);
    switch (a) {
        case 0xFF9C: case 0xFFAC: case 0xFFAD: case 0xFFAE: case 0xFFAF: return 0xFF;
        case 0xFF9D: return happened | (RIAInterruptPending() ? 0x80 : 0);
        case 0xFF9E: case 0xFF9F: return timers[a & 1].control;
        case 0xFFC8: case 0xFFC9: return (uint16_t)((y == 0) ? 0xFFFF : (int16_t)x / (int32_t)y) >> ((a & 1) * 8); // Only the first has a sign.
        case 0xFFE0: return 0x80 | ((typedIn != typedOut) ? 0x40 : 0);              // It can always send.
        case 0xFFE1: return (typedIn != typedOut) ? typed[typedOut % TYPED] : 0;
        case 0xFFE2: case 0xFFE3: return noise >> 16;
        case 0xFFED: return RIAInterruptPending() ? 0x01 : 0x00;
        case 0xFFF0: return result;
        case 0xFFF1: return result >> 8;
        case 0xFFF2: return (pushed > 0) ? stack[pushed - 1] : 0;
        case 0xFFF3: return status;
        case 0xFFEC: case 0xFFF6: case 0xFFF7: return R(a);
    }
    return (a >= 0xFFE4) ? mchMemory[a] : R(a);                                     // The vectors are memory.
}

uint8_t RIARead(uint32_t a) {
    if (a == 0xFFE2 || a == 0xFFE3) noise = noise * 1103515245 + 12345;
    const uint8_t d = RIAPeek(a);
    if (a == 0xFF9D) happened = 0;
    if (a == 0xFFE1 && typedIn != typedOut) typedOut++;
    if (a == 0xFFF2 && pushed > 0) pushed--;
    return d;
}

void RIAWrite(uint32_t a,uint8_t d) {
    TIMER *t = &timers[(a < 0xFF9C) ? (a - 0xFF98) >> 1 : a & 1];
    switch (a) {
        case 0xFF98: case 0xFF9A: t->latch = (t->latch & 0xFF00) | d;return;
        case 0xFF99: case 0xFF9B:
            t->latch = (t->latch & 0x00FF) | (d << 8);
            if (!(t->control & 0x01)) t->counter = t->latch;
            return;
        case 0xFF9D: if (d & 0x80) wanted |= d & 0x03; else wanted &= ~d;return;
        case 0xFF9E: case 0xFF9F:
            if (d & 0x10) t->counter = t->latch;
            t->control = d & ~0x10;
            return;
        case 0xFFB0: selected = d;return;
        case 0xFFA8: case 0xFFA9: case 0xFFAA: AUDWrite(AUD_BUZZER,a - 0xFFA8,d,MCHClock());break;
        case 0xFFE1: _Send(d);return;
        case 0xFFF0: _Call(d);return;
        case 0xFFF2: if (pushed < (int)sizeof(stack)) stack[pushed++] = d;return;
        case 0xFFED: case 0xFFF1: case 0xFFF3: return;
    }
    if (a >= 0xFFE4 && a != 0xFFEC && a != 0xFFF6 && a != 0xFFF7) mchMemory[a] = d; else R(a) = d;
}
