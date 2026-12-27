// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      x65_machine.c
//      Purpose :   The memory, the processor, and a frame of lines
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      All of the 16M is memory but FEC0 to FFFF in bank 0 : the SGU-1, the CGIA, and the rest (x65_ria.c). So there is no memory
//      map to change. Each line is drawn, then the processor runs until the next. The vertical blank is at line 240.
//
//      There are 60 frames a second of 250 lines, so 209 and a third cycles in each : a line's end is worked out from how many there
//      have been.
//

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "common_module.h"
#include "sgu1_module.h"
#include "x65_module.h"
#ifndef RUNTIME
#include "esp_heap_caps.h"
#endif
#ifdef CPU_DEBUGGER
#include "c816_debugger.h"
#define EXECUTE         DBGExecute
#else
#define EXECUTE         C816Execute
#endif

uint8_t *mchMemory = NULL;
static int64_t lines = 0;                                                           // Ever
static int64_t clock = 0;                                                           // Cycles, at the start of what is being run
static int line = 0;
static bool isTurbo = false;
static int times = 1,owed = 0;                                                      // Turbo : its cycles in one of the time's

// *******************************************************************************************
//
//                                         Its memory
//
// *******************************************************************************************

static uint8_t _ReadIO(uint32_t address);
static void _WriteIO(uint32_t address,uint8_t data);

#define IS_IO(a)            ((uint32_t)((a) - MCH_IO) < 0x10000 - MCH_IO)
#define C816_READ(a)        (__builtin_expect(IS_IO(a),0) ? _ReadIO(a) : memory[(a)])
#define C816_WRITE(a,d)     { const uint32_t _a = (a);if (__builtin_expect(IS_IO(_a),0)) _WriteIO(_a,(d)); else memory[_a] = (d); }
#define memory              mchMemory
#include "c816_execute.h"
#undef memory

static uint8_t __attribute__((noinline)) KEEPINRAM(_ReadIO)(uint32_t a) {
    if (a < 0xFF00) return AUDRead(a & 0x3F,clock);
    if (a < 0xFF80) return CGIARead(a & 0x7F);
    if (a < 0xFF98) return 0xFF;                                                    // The joystick ports : its firmware hasn't got them yet.
    const uint8_t d = RIARead(a);
    C816SetIRQ(RIAInterruptPending());
    return d;
}

static void __attribute__((noinline)) KEEPINRAM(_WriteIO)(uint32_t a,uint8_t d) {
    if (a < 0xFF00) { AUDWrite(AUD_SGU,a & 0x3F,d,clock);return; }
    if (a < 0xFF80) { CGIAWrite(a & 0x7F,d);return; }
    if (a < 0xFF98) return;
    RIAWrite(a,d);
    C816SetIRQ(RIAInterruptPending());
}

uint8_t MCHPeek(uint32_t a) {
    a &= MCH_MEMORY - 1;
    if (!IS_IO(a)) return mchMemory[a];
    return (a < 0xFF00) ? AUDPeek(a & 0x3F) : (a < 0xFF80) ? CGIARead(a & 0x7F) : (a < 0xFF98) ? 0xFF : RIAPeek(a);
}

void MCHPoke(uint32_t a,uint8_t d) {
    a &= MCH_MEMORY - 1;
    if (IS_IO(a)) _WriteIO(a,d); else mchMemory[a] = d;
}

#ifdef CPU_DEBUGGER
static void _DebuggerLines(int n,char *buffer) {                                    // At most 17 characters, or 9 for 1 to 3
    const int dl = 0x38;
    #define WORD(r) (CGIARead(r) | (CGIARead((r) + 1) << 8))
    switch (n) {
        case 0: sprintf(buffer,"PLN\t%02X\tOR\t%02X",CGIARead(0x30),CGIARead(0x31));break;
        case 1: sprintf(buffer,"LN\t%d",line);break;
        case 2: sprintf(buffer,"BK\t%02X",CGIARead(0x32));break;
        case 3: sprintf(buffer,"INT\t%02X %02X",CGIARead(0x1A),CGIARead(0x1B));break;
        case 4: sprintf(buffer,"DL0\t%04X\tD1\t%04X",WORD(dl),WORD(dl + 2));break;
        case 5: sprintf(buffer,"DL2\t%04X\tD3\t%04X",WORD(dl + 4),WORD(dl + 6));break;
        case 6: sprintf(buffer,"TMR\t%02X %02X %02X",RIAPeek(0xFF9D),RIAPeek(0xFF9E),RIAPeek(0xFF9F));break;
    }
}
#endif

// *******************************************************************************************
//
//                                          Running it
//
// *******************************************************************************************

bool MCHInitialise(void) {
    #ifdef RUNTIME
    mchMemory = calloc(1,MCH_MEMORY);
    #else
    mchMemory = heap_caps_calloc(1,MCH_MEMORY,MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM);
    #endif
    if (mchMemory == NULL || !PRGInitialise() || !VIDInitialise()) return false;
    #ifdef CPU_DEBUGGER
    DBGSetMachine(MCHPeek,_DebuggerLines,MCHReset);
    #endif
    return true;
}

void MCHReset(void) {
    memset(mchMemory,0,MCH_MEMORY);
    PRGLoad();
    owed = 0;line = 0;
    CGIAReset();RIAReset();AUDReset(clock);
    C816Reset();
    #ifdef CPU_DEBUGGER
    DBGAfterReset();
    #endif
}

int64_t MCHClock(void) { return clock; }
int MCHGetLine(void) { return line; }
void MCHSetTurbo(int on) { isTurbo = on != 0;if (!isTurbo) { times = 1;owed = 0; } }
int MCHGetTurbo(void) { return isTurbo; }

/**
 * @brief      More, if a frame took less time than there is, or less.
 */
void MCHAdjustTurbo(int taken,int most) {
    if (!isTurbo) return;
    const int was = times;
    if (taken > most && times > 1) times -= (taken > most * 5 / 4 && times > 2) ? 2 : 1;
    else if (times < MCH_MOST_TIMES && taken * (times + 2) / (times + 1) < most) times++;
    if (times != was) owed = 0;
}

/**
 * @brief      Run the processor to a time. It may go a few cycles past, and then has less to do the next time.
 */
static void KEEPINRAM(_RunTo)(int64_t until) {
    owed += (int)(until - clock) * times;
    while (owed > 0) {
        const int run = EXECUTE(owed);
        owed -= run;MCHGetStatistics()->cycles += run;
        if (run == 0 && !COMAppRunning()) owed = 0;                                 // (The debugger, as it is being closed)
    }
    clock = until;
}

/**
 * @brief      Run a frame.
 *
 * @param[in]  draw  Show it
 */
void KEEPINRAM(MCHRunFrame)(bool draw) {
    #ifdef CPU_DEBUGGER
    DBGNewFrame();
    #endif
    static MCHLINE l;
    PADUpdate();
    const bool isIn = PRGIsIn();
    if (isIn) CGIAStartFrame();
    for (line = 0;line < MCH_LINES;line++) {
        lines++;
        const int64_t end = lines * MCH_CLOCK / MCH_LINE_RATE;
        if (line < MCH_ROWS) {
            l.row = line;l.isDeep = false;
            if (isIn) CGIALine(line,&l,draw); else memset(l.pixels,0,MCH_WIDTH);
            if (draw) VIDLine(&l);
        }
        if (isIn) {
            if (line == MCH_ROWS) CGIAVerticalBlank();
            if (CGIAInterruptPending()) C816NMI();
            RIATick(lines * 1000000 / MCH_LINE_RATE - (lines - 1) * 1000000 / MCH_LINE_RATE);
            C816SetIRQ(RIAInterruptPending());
            _RunTo(end);
        } else clock = end;
        AUDAdvance(clock);
    }
    line = 0;
}
