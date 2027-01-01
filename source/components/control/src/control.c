// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      control.c
//      Purpose :   Control of the X65 from the PC, over the serial link.
//      Date :      24th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      A program on the PC (source/scripts/control.py) sends commands over the serial
//      link : on the board the USB-C port the log uses, in the runtime a TCP port (-control).
//      They are done by CTLUpdate(), between its frames.
//
//      A command is a line of text : a word, then its arguments, separated by spaces. Every
//      number, and every name or data, is in hex (names and data as two digits a byte), so
//      nothing needs quoting. The reply is a line : "OK", perhaps followed by a space and
//      the answer, or "ERR" and a message.
//
//      HELLO                       Start : the log is turned off. OK X65CONTROL <version>
//      BYE                         End : the log is turned on again (also after 10s silence).
//      STATUS                      OK <paused> <frames left to run> <frame count>
//      DIR <dir>                   OK <entries> : each <D or F>:<size>:<name>, comma separated
//      READ <file> <offset> <n>    OK <data> : up to n bytes (n up to 4096) from offset
//      WRITE <file> <offset> <data>   Write into an existing file (extending it at its end)
//      ZERO <file> <offset> <n>    Write zeros, as WRITE
//      CREATE <file>               A new empty file (replacing any)
//      DELETE <file>               Delete a file, or an empty directory
//      RENAME <old> <new>
//      MKDIR <dir>
//      REGS                        OK <a> <x> <y> <s> <d> <dbr> <p> <e> <pc>
//      SETREG <reg> <value>        A X Y S D DBR P E PC
//      SERIAL [<data>]             OK <data> : send this to its serial port, and get what it has sent
//      PEEK <address> <n>          OK <data> : up to 4096 bytes, as the processor sees them now
//      POKE <address> <data>
//      RESET                       Turn it off and on
//      JOYSTICK <n> <bits>         Hold a gamepad's buttons, 0 to 3 : see PAD_xxx in x65_module.h
//      PROGRAM [<name>]            OK <name> : what program is in, or put one in, or - for none, and restart
//      PAUSE, RESUME               Stop and start it
//      RUN <frames>                Run that many frames, then pause
//      TURBO [<n>]                 OK <n> : 0 or 1
//      SPEED [n]                   OK <n> : times real speed, 0 flat out
//      KEYS <modifiers> [codes]    Hold these USB keys (hex pairs, 6 at most), until the next KEYS
//      NETWORK [<in>]              OK <state> <address> : 0 off, 1 broken, 2 no cable, 3 no address,
//                                  4 ready. <in> 0 pretends that the cable is out, 1 in
//      REPORT <type> <id> <data>   Pretend that a USB device sent this : D (its descriptor), G
//                                  (a pad), U (unplugged) or M (mouse). id is its VID and PID
//      STATS                       OK <us> <cycles> <us busy> <frames> <drawn> <free memory> <us in a frame>
//      SOUND                       OK <data> : the last 10ms played, 16 bit samples, left, right
//      TASKS                       OK <name>:<core>:<us>, ... since the last TASKS (the board)
//      LINE <y>                    OK <count><colour>... : a line of the display (720), count 3
//                                  digits, colour 6 (red, green, blue) ; or = as the one above
//

#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include "control_module.h"
#include "hid_module.h"
#include "hid_module_local.h"
#include "x65_module.h"
#include "network_module.h"
#include "keyboard_module.h"
#include "sound_module.h"
#include "storage_module.h"
#include "display_module.h"

#define VERSION         (1)
#define MAX_REPORT      (512)                                                       // and a USB report
#define MAX_DATA        (4096)                                                      // Bytes a command or reply carries
#define LINE_SIZE       (DSP_WIDTH * 9 + 64)                                        // (A LINE, with every pixel different)
#define TIMEOUT_MS      (10000)                                                     // Silence : the log comes back.
#define TIME_SLICE_MS   (20)                                                        // Longest CTLUpdate() runs for

static char *command = NULL;                                                        // The line coming in
static int commandLength = 0;
static char *reply;                                                                 // The line going out
static uint8_t *data;                                                               // (These are malloced : in PSRAM on the board.)
static bool connected = false;
static uint32_t lastCommand;

// *******************************************************************************************
//
//                                      Arguments
//
// *******************************************************************************************

static char *arguments[4];
static int argumentCount;

#define CTL_OWN_CTLSetWaiting
#define CTL_OWN_IsForFiles
#define CTL_NO_IsForFiles
static bool isNew = false;
#include "control_shared.h"

// *******************************************************************************************
//
//                                      The machine's commands
//
// *******************************************************************************************

static void _Registers(void) {
    const uint32_t values[] = { c816.a,c816.x,c816.y,c816.s,c816.d,c816.dbr,c816.p,c816.e,(uint32_t)((c816.pbr << 16) | c816.pc) };
    _Reply("OK");
    for (int i = 0;i < 9;i++) _AddText(" %X",values[i]);
}

static void _SetRegister(void) {
    uint32_t value;
    if (argumentCount < 3 || !_Number(2,&value)) { _Error("arguments",0);return; }
    char *r = arguments[1];
    for (char *p = r;*p != '\0';p++) *p = toupper(*p);
    static const char *names[] = { "A","X","Y","S","D" };
    uint16_t *registers[] = { &c816.a,&c816.x,&c816.y,&c816.s,&c816.d };
    for (int i = 0;i < 5;i++) if (strcmp(r,names[i]) == 0) { *registers[i] = value;_Reply("OK");return; }
    if (strcmp(r,"DBR") == 0) c816.dbr = value;
    else if (strcmp(r,"P") == 0) c816.p = value;
    else if (strcmp(r,"E") == 0) c816.e = value != 0;
    else if (strcmp(r,"PC") == 0) { c816.pc = value;c816.pbr = value >> 16; }
    else { _Error("register",0);return; }
    _Reply("OK");
}

/**
 * @brief      Its serial port : send it this, and get what it has sent since the last time.
 */
static void _Serial(void) {
    const int count = (argumentCount > 1) ? _Bytes(1,data,MAX_DATA) : 0;
    if (count < 0) { _Error("arguments",0);return; }
    for (int i = 0;i < count;i++) RIAType(data[i]);
    _Reply("OK ");
    _AddHex(data,RIATake((char *)data,MAX_DATA));
}

static void _Peek(void) {
    uint32_t address,count;
    if (!_Number(1,&address) || !_Number(2,&count) || count > MAX_DATA) { _Error("arguments",0);return; }
    for (uint32_t i = 0;i < count;i++) data[i] = MCHPeek(address + i);
    _Reply("OK ");
    _AddHex(data,count);
}

static void _Poke(void) {
    uint32_t address;
    int count = _Bytes(2,data,MAX_DATA);
    if (!_Number(1,&address) || count < 0) { _Error("arguments",0);return; }
    for (int i = 0;i < count;i++) MCHPoke(address + i,data[i]);
    _Reply("OK");
}

static void _Joystick(void) {
    uint32_t n,bits;
    if (!_Number(1,&n) || !_Number(2,&bits) || n >= PADS) { _Error("arguments",0);return; }
    PADHold(n,bits);
    _Reply("OK");
}

bool CTLHasNewProgram(void) { const bool was = isNew;isNew = false;return was; }

static void _Program(void) {
    char name[FS_MAXFILENAMESIZE+1];
    if (argumentCount > 1) {
        if (!_Name(1,name) || !PRGInsert((strcmp(name,"-") == 0) ? "" : name)) { _Error("open",0);return; }
        MCHReset();isNew = true;
    }
    _Reply("OK ");
    _AddHex((const uint8_t *)PRGWhere(),strlen(PRGWhere()));
}

static void _Turbo(void) {
    uint32_t n;
    if (_Number(1,&n)) MCHSetTurbo(n != 0);
    _Reply("OK");_AddText(" %X",MCHGetTurbo());
}

static void _Speed(void) {
    uint32_t n;
    if (argumentCount > 1) {
        if (!_Number(1,&n) || n > MCH_MAX_SPEED) { _Error("arguments",0);return; }
        MCHSetSpeed(n);
    }
    _Reply("OK");_AddText(" %X",MCHGetSpeed());
}

static void _Run(void) {
    uint32_t frames;
    if (!_Number(1,&frames)) { _Error("arguments",0);return; }
    MCHRunFrames(frames);
    MCHDrawNextFrame();                                                            // (So a picture is of now.)
    _Reply("OK");
}

static void _Reset(void) { MCHReset();_Reply("OK"); }

static void _Statistics(void) {
    const MCHSTATISTICS *s = MCHGetStatistics();
    snprintf(reply,LINE_SIZE,"OK %llX %llX %llX %X %X %X %X",(unsigned long long)COMClockMicroseconds(),
             (unsigned long long)s->cycles,(unsigned long long)s->busy,(unsigned)s->frames,(unsigned)s->drawn,
             (unsigned)COMGetFreeSystemMemory(),MCH_FRAME_US);
}

// *******************************************************************************************
//
//                                      Commands
//
// *******************************************************************************************

static void _Execute(void) {
    argumentCount = 0;                                                              // Split into words.
    char *p = command;
    while (*p != '\0' && argumentCount < 4) {
        while (*p == ' ') p++;
        if (*p == '\0') break;
        arguments[argumentCount++] = p;
        while (*p != ' ' && *p != '\0') p++;
        if (*p == ' ') *p++ = '\0';
    }
    if (argumentCount == 0) return;                                                 // (Blank : no reply.)
    char *word = arguments[0];
    for (char *q = word;*q != '\0';q++) *q = toupper(*q);
    if (strcmp(word,"HELLO") == 0) {
        connected = true;COMSetLogging(false);
        snprintf(reply,LINE_SIZE,"OK X65CONTROL %d",VERSION);
    } else if (!connected) {                                                        // Anything else first : ignored.
        return;
    } else if (strcmp(word,"BYE") == 0) { _Reply("OK"); }
    else if (strcmp(word,"STATUS") == 0) { _Reply("OK");_AddText(" %d",MCHIsPaused());_AddText(" %X",MCHFramesLeft());_AddText(" %X",MCHGetStatistics()->frames); }
    else if (strcmp(word,"REGS") == 0) _Registers();
    else if (strcmp(word,"SETREG") == 0) _SetRegister();
    else if (strcmp(word,"SERIAL") == 0) _Serial();
    else if (strcmp(word,"PEEK") == 0) _Peek();
    else if (strcmp(word,"POKE") == 0) _Poke();
    else if (strcmp(word,"JOYSTICK") == 0) _Joystick();
    else if (strcmp(word,"PROGRAM") == 0) _Program();
    else if (strcmp(word,"RESET") == 0) _Reset();
    else if (strcmp(word,"PAUSE") == 0) { MCHPause(true);MCHDrawNextFrame();_Reply("OK"); }
    else if (strcmp(word,"RESUME") == 0) { MCHPause(false);_Reply("OK"); }
    else if (strcmp(word,"RUN") == 0) _Run();
    else if (strcmp(word,"SPEED") == 0) _Speed();
    else if (strcmp(word,"TURBO") == 0) _Turbo();
    else if (strcmp(word,"STATS") == 0) _Statistics();
    else if (_SharedCommand(word)) { }
    else _Error("unknown command",0);
    strcat(reply,"\n");
    COMSerialWriteBlock((const uint8_t *)reply,strlen(reply));
    if (strcmp(word,"BYE") == 0) { connected = false;COMSetLogging(true); }
}

/**
 * @brief      Do any commands that have come in, for up to 20ms.
 */
void CTLUpdate(void) {
    uint32_t start = COMClock();
    int c;
    if (command == NULL) {
        char *lines = malloc(LINE_SIZE * 2 + MAX_DATA);
        if (lines == NULL) return;
        command = lines;reply = lines + LINE_SIZE;data = (uint8_t *)(lines + LINE_SIZE * 2);
    }
    while (COMClock() - start < TIME_SLICE_MS && (c = COMSerialRead()) >= 0) {
        if (c == '\n' || c == '\r') {
            command[commandLength] = '\0';
            if (commandLength > 0) {
                _Execute();
                lastCommand = COMClock();                                           // (Afterwards, as some take a while.)
            }
            commandLength = 0;
        } else if (commandLength < LINE_SIZE - 1) {
            command[commandLength++] = c;
        }
    }
    if (connected && COMClock() - lastCommand > TIMEOUT_MS) {                       // Gone quiet : the log back.
        connected = false;COMSetLogging(true);
    }
}
