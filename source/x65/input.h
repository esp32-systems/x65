// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      input.h
//      Purpose :   Keys for the emulator itself, gamepads, and starting programs
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once

#include <stdint.h>
#include <stdbool.h>

void INPInitialise(void);
void INPUpdate(void);                                                               // All the time,
void INPFrame(uint32_t frame);                                                      // and after each frame
bool INPSetPresses(const char *text);                                               // -press. false if it makes no sense
bool INPStartFile(const char *name);                                                // A program on the storage, or "" for none, and restart
