// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      menu.h
//      Purpose :   The menu, and its settings.
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once
#include <stdint.h>
#include <stdbool.h>

bool MENKey(uint8_t code);                                                          // One has gone down : true if it is the menu's
bool MENUpdate(void);                                                               // Call it all the time : true if it is open
void MENClose(void);
void MENChooseProgram(void);                                                       // Open it at their list
void SETLoad(void);                                                                 // Before the command line's options
bool SETSave(void);
int SETGetVolume(void);
void SETSetVolume(int percent);
