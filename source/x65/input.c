// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      input.c
//      Purpose :   Keys for the emulator itself, -press, and starting programs
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Ctrl-Escape     Turn it off and on
//      Ctrl-F12        Turbo
//
//      -press is for tests : "60:s 70:- 100:ra/l" holds player 1's start from frame 60 to 70, then right and A from frame 100,
//      when player 2 has left. The letters are u d l r a b x y s (start) e (select).
//

#include <stdlib.h>
#include <string.h>
#include "x65.h"
#include "x65_module.h"
#include "usb_keycodes.h"
#include "input.h"
#include "menu.h"
#ifdef CPU_DEBUGGER
#include "c816_debugger.h"
#endif

#define CTRL            (0x11)                                                      // Either

static volatile bool resetWanted = false,turboWanted = false;
static const char *presses = NULL;                                                  // What is left of -press

static void _KeyChanged(uint8_t code,uint8_t modifiers,bool isDown) {               // (This is in the keyboard's task.)
    if (!isDown || MENKey(code)) return;
    #ifdef CPU_DEBUGGER
    DBGKeyPressed(code);
    #endif
    if (code == KEY_ESC && (modifiers & CTRL)) resetWanted = true;
    if (code == KEY_F12 && (modifiers & CTRL)) turboWanted = true;
}

void INPInitialise(void) { KBDSetKeyHandler(_KeyChanged); }

bool INPStartFile(const char *name) {
    if (!PRGInsert(name)) return false;
    MCHReset();
    return true;
}

static const char letters[] = "udlrabxyse";
static const uint32_t bits[] = { PAD_UP,PAD_DOWN,PAD_LEFT,PAD_RIGHT,PAD_A,PAD_B,PAD_X,PAD_Y,PAD_START,PAD_SELECT };

bool INPSetPresses(const char *text) {
    for (const char *p = text;*p != '\0';) {
        if (strtol(p,(char **)&p,10) < 0 || *p++ != ':') return false;
        p += strspn(p,"udlrabxyse/-");
        if (*p != '\0' && *p++ != ' ') return false;
    }
    presses = text;
    return true;
}

void INPFrame(uint32_t frame) {
    while (presses != NULL && *presses != '\0') {
        char *p;
        if (frame < strtoul(presses,&p,10)) return;
        uint32_t held[2] = { 0,0 };
        int n = 0;
        for (p++;*p != '\0' && *p != ' ';p++) {
            if (*p == '/') n = 1;
            const char *letter = strchr(letters,*p);
            if (letter != NULL) held[n] |= bits[letter - letters];
        }
        PADHold(0,held[0]);PADHold(1,held[1]);
        presses = (*p == ' ') ? p + 1 : p;
    }
}

void INPUpdate(void) {
    if (turboWanted) { turboWanted = false;MCHSetTurbo(!MCHGetTurbo()); }
    if (resetWanted) { resetWanted = false;MCHReset(); }
}
