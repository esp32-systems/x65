// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      c816_debugger.h
//      Purpose :   CPU debugger, on the board and in the runtime.
//      Date :      24th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Compiled when CPU_DEBUGGER is defined. The machine calls
//      DBGExecute() to run the CPU, which calls C816Execute() at full speed, with the
//      breakpoints in c816.breakAddress[] : the CPU stops before running one. Scroll Lock
//      stops it and shows the debugger's screen ; the runtime's -debug option starts it stopped.
//      See documents/components/README.md.
//
//      The screen is drawn in the middle of the display's frame buffer, over what is there,
//      which is put back when it goes. While it shows, the machine should not draw
//      (DBGIsShowing()).
//

#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "cpu65816.h"

typedef void (*DBGINFOFUNCTION)(int line,char *buffer);                             // "NAME\tVALUE\tNAME\tVALUE", 0-6

void DBGSetMachine(uint8_t (*peek)(uint32_t address),DBGINFOFUNCTION info,void (*reset)(void));
void DBGSetIdle(void (*function)(void));                                            // Called all the time while stopped
void DBGStartStopped(void);                                                         // Start in the debugger (-debug)
int DBGExecute(int cycles);                                                         // C816Execute(), under the debugger
void DBGNewFrame(void);                                                             // The machine : a frame begins (CY counts from it)
bool DBGIsShowing(void);                                                            // The debugger's screen is on the display.
void DBGKeyPressed(uint8_t code);                                                   // For every key, as it goes down, that isn't the menu's
bool DBGIsStopped(void);
int DBGStepOverAddress(uint32_t address);                                           // After a JSR or JSL there, else -1.
void DBGAfterReset(void);                                                           // Call it when the CPU has been reset.
