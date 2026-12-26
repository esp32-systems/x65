// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      x65_module.h
//      Purpose :   The X65, interface
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once

#ifndef RUNTIME
#include "sdkconfig.h"
#endif
#include <stdint.h>
#include <stdbool.h>
#include "cpu65816.h"

#define MCH_CLOCK       (3140000)                                                   // The processor's cycles a second
#define MCH_LINES       (250)                                                       // In a frame
#define MCH_ROWS        (240)                                                       // Of the picture
#define MCH_WIDTH       (384)
#define MCH_LINE_RATE   (60 * MCH_LINES)
#define MCH_FRAME_US    (1000000 / 60)
#define MCH_MEMORY      (0x1000000)
#define MCH_IO          (0xFEC0)                                                    // From here to FFFF
#define MCH_MAX_SPEED   (16)
#define MCH_MOST_TIMES  (16)                                                        // Turbo

typedef struct {                                                                    // A row to be drawn
    uint32_t row,isDeep;                                                            // It has colours that aren't in the palette
    uint8_t pixels[MCH_WIDTH];
    uint32_t deep[MCH_WIDTH];                                                       // Then these are what is shown : RRGGBB
} MCHLINE;
#define MCH_LINE_SIZE(l) ((l)->isDeep ? sizeof(MCHLINE) : sizeof(MCHLINE) - sizeof((l)->deep))

typedef struct {
    uint64_t cycles,busy;                                                           // The processor's, and microseconds
    uint32_t frames,drawn;
    int outOfStep;                                                                  // With the display, microseconds. -1 : not kept
} MCHSTATISTICS;

//      x65_machine.c
bool MCHInitialise(void);                                                           // false if there isn't enough memory
void MCHReset(void);                                                                // Turn it off, and on, and start the program again
void MCHSetTurbo(int on);                                                           // The processor has all the time there is
int MCHGetTurbo(void);
void MCHAdjustTurbo(int taken,int most);                                            // After a frame, microseconds
void MCHRunFrame(bool draw);
int64_t MCHClock(void);                                                             // Cycles since it was made
int MCHGetLine(void);                                                               // 0 to MCH_LINES - 1
uint8_t MCHPeek(uint32_t address);                                                  // As the processor sees it, with no effects
void MCHPoke(uint32_t address,uint8_t data);
extern uint8_t *mchMemory;                                                          // All 16M
//      x65_program.c
bool PRGInitialise(void);
bool PRGInsert(const char *name);                                                   // On the storage : an .xex. "" for none. Then reset it
bool PRGInsertData(const char *name,const uint8_t *data,int size);
const char *PRGWhere(void);                                                         // Its name, or ""
const char *PRGInformation(void);                                                   // What it says of itself, or ""
bool PRGIsIn(void);
void PRGLoad(void);                                                                 // Into the memory
//      x65_run.c
bool MCHUpdate(void);                                                               // Run a frame, if it is time for one
void MCHSetSpeed(int times);                                                        // 0 is flat out
int MCHGetSpeed(void);
void MCHPause(bool on);
bool MCHIsPaused(void);
void MCHRunFrames(uint32_t frames);                                                 // Then pause
uint32_t MCHFramesLeft(void);
void MCHDrawNextFrame(void);
MCHSTATISTICS *MCHGetStatistics(void);
//      x65_cgia.c
void CGIAReset(void);
uint8_t CGIARead(int reg);                                                          // $FF00 to $FF7F
void CGIAWrite(int reg,uint8_t data);
void CGIAStartFrame(void);
void CGIALine(int line,MCHLINE *to,bool draw);                                      // Not drawn : everything but the pixels
void CGIAVerticalBlank(void);
void CGIASetOld(int on);                                                            // As it was before November 2025, for its programs. Then reset it
int CGIAGetOld(void);
bool CGIAInterruptPending(void);                                                    // Then it isn't, any more
//      x65_palette.c
extern const uint32_t x65Palette[256];                                              // RRGGBB
//      x65_ria.c
void RIAReset(void);
uint8_t RIARead(uint32_t address);                                                  // $FF98 to $FFFF
void RIAWrite(uint32_t address,uint8_t data);
uint8_t RIAPeek(uint32_t address);                                                  // With no effects
void RIATick(uint32_t microseconds);
bool RIAInterruptPending(void);
void RIAType(uint8_t c);                                                            // To its serial port
int RIATake(char *to,int most);                                                     // What it has sent there since the last time
//      x65_hid.c
enum { PAD_UP = 1,PAD_DOWN = 2,PAD_LEFT = 4,PAD_RIGHT = 8 };                        // And the buttons, above these
enum { PAD_A = 0x100,PAD_B = 0x200,PAD_C = 0x400,PAD_X = 0x800,PAD_Y = 0x1000,PAD_Z = 0x2000,PAD_L1 = 0x4000,PAD_R1 = 0x8000,
       PAD_L2 = 0x10000,PAD_R2 = 0x20000,PAD_SELECT = 0x40000,PAD_START = 0x80000,PAD_HOME = 0x100000,PAD_L3 = 0x200000,PAD_R3 = 0x400000 };
#define PADS            (4)
#define PAD_LAYOUTS     (2)
void PADUpdate(void);                                                               // Once a frame
uint8_t PADRead(int select,int offset);                                             // $FFB0 to $FFBF
void PADHold(int n,uint32_t buttons);                                               // From control.py, and -press
void PADSetKeys(int layout);                                                        // Some keys are a gamepad too
int PADGetKeys(void);
const char *PADKeysName(int layout);
//      x65_video.c
bool VIDInitialise(void);
bool VIDReady(void);                                                                // The last frame has all been drawn
void VIDFlush(void);                                                                // Wait until it has
void VIDRedraw(void);                                                               // All of the next
void VIDLine(const MCHLINE *l);
//      x65_sound.c
enum { AUD_SGU,AUD_BUZZER };
bool AUDInitialise(int sampleRate);
void AUDReset(int64_t now);                                                         // These times are the processor's
void AUDWrite(int what,uint8_t offset,uint8_t data,int64_t now);
uint8_t AUDRead(uint8_t offset,int64_t now);                                        // The SGU-1's
uint8_t AUDPeek(uint8_t offset);                                                    // With no effects
void AUDAdvance(int64_t now);                                                       // It can go as far as this
void AUDCatchUp(void);                                                              // Wait until it has
void AUDFill(int16_t *stereo,int frames);
int AUDTake(int16_t *stereo,int most);                                              // All there is, for -samples
