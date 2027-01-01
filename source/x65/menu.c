// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      menu.c
//      Purpose :   The menu : restarting, programs, and the settings.
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Print Screen opens it, over the machine's display, and the machine stops (and is silent) while it is open.
//
//          Up, down                        Move
//          Return                          Do what is chosen, or change it
//          Left, right                     Change it
//          Print Screen or Escape          Close it
//
//      The keyboard's handler only puts keys in a queue. They are used by the task that runs the machine, so
//      nothing changes in the middle of a frame. (From the BBC emulator's menu.c.)
//

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "menu.h"
#include "input.h"
#include "x65_module.h"
#include "display_module.h"
#include "sound_module.h"
#include "storage_module.h"
#include "usb_keycodes.h"

#define COLUMNS         (40)                                                        // Characters across
#define ROWS            (28)                                                        // and down
#define FIRST_ROW       (2)                                                         // Of the items
#define VALUE_COLUMN    (24)                                                        // Where their values are
#define LIST_ROWS       (ROWS - FIRST_ROW - 3)                                      // Of the list of files
#define MAX_ENTRIES     (512)
#define SCALE           (3)                                                         // Pixel size
#define CELL_WIDTH      (6 * SCALE)                                                 // A character's size
#define CELL_HEIGHT     (8 * SCALE)
#define BOX_WIDTH       ((COLUMNS + 2) * CELL_WIDTH)                                // With a character's border
#define BOX_HEIGHT      ((ROWS + 2) * CELL_HEIGHT)
#define BOX_X           ((DSP_WIDTH - BOX_WIDTH) / 2)
#define BOX_Y           ((DSP_HEIGHT - BOX_HEIGHT) / 2)
#define PROGRAMS        "/software/x65"                                             // Where programs are
#define KEYS            (16)                                                        // In the queue, a power of 2

#define COLOUR_BORDER   (0x404040)
#define COLOUR_PAPER    (0x101018)
#define COLOUR_INK      (0xFFFFFF)
#define COLOUR_TITLE    (0xFFD800)
#define COLOUR_OTHER    (0x808080)

typedef struct {
    const char *name;                                                               // NULL for a gap
    void (*value)(char *buffer,int size);                                           // What it is now, or NULL
    void (*change)(int direction);                                                  // Left (-1) or right (1), or NULL
    void (*choose)(void);                                                           // Return, or NULL : the same as right
} ITEM;

typedef struct {
    char name[FS_MAXFILENAMESIZE+1];
    bool isDirectory;
    bool isOther;                                                                   // Not one that this can use
} ENTRY;

static bool open = false;
static bool changed = false;                                                        // It needs drawing.
static bool settingsChanged = false;                                                // They need saving.
static bool wasPaused = false;                                                      // Before it was opened
static int selected = 0;
static uint8_t keyQueue[KEYS];                                                      // From the keyboard's handler
static uint32_t keysIn = 0,keysOut = 0;
static bool browsing = false;                                                       // Choosing a file
static ENTRY *entries = NULL;                                                       // What is in the directory
static int entryCount,entry,top;                                                    // How many, the one chosen, the first shown
static char directory[FS_MAXFILENAMESIZE+1] = "";                                   // Where it is looking
static char message[COLUMNS*2+1] = "";                                              // Said until the next key
static char text[ROWS][COLUMNS+1];                                                  // What is shown
static char shown[ROWS][COLUMNS];                                                   // What is on the display already
static uint8_t shownLit[ROWS];                                                         // and the row that is chosen
static bool drawBox = true;                                                         // None of it is

static void _Close(void);

// *******************************************************************************************
//
//                                      What it can do
//
// *******************************************************************************************

static void _ChooseEntry(void);
static void _Draw(void);
static void _Open(void);
static void _Close(void);
static void _MenuKey(uint8_t code);
#include "menu_shared.h"

static void _Reset(void) { _Close();MCHReset(); }

static void _Program(char *buffer,int size) {
    const char *where = PRGWhere();
    snprintf(buffer,size,"%s",where[0] ? _Last(where) : "None");
}

static void _Speed(char *buffer,int size) {
    const int speed = MCHGetSpeed();
    if (speed > 1) snprintf(buffer,size,"%d times",speed);                          // (-speed or control.py)
    else snprintf(buffer,size,"%s",(speed == 0) ? "Flat out" : "Normal");
}
static void _ChangeSpeed(int direction) { MCHSetSpeed(MCHGetSpeed() == 1 ? 0 : 1); }

static void _Turbo(char *buffer,int size) { snprintf(buffer,size,"%s",MCHGetTurbo() ? "Turbo" : "Real"); }
static void _ChangeTurbo(int direction) { MCHSetTurbo(!MCHGetTurbo()); }

static void _Keys(char *buffer,int size) { snprintf(buffer,size,"%s",PADKeysName(PADGetKeys())); }
static void _ChangeKeys(int direction) { PADSetKeys((PADGetKeys() + direction + PAD_LAYOUTS) % PAD_LAYOUTS); }

static void _Old(char *buffer,int size) { snprintf(buffer,size,"%s",CGIAGetOld() ? "Before Nov 2025" : "Today's"); }
static void _ChangeOld(int direction) { CGIASetOld(!CGIAGetOld());_Say("Restart it now"); }

static void _About(void) { _Say("%s",PRGInformation()[0] ? PRGInformation() : "It says nothing"); }

static void _Browse(void);

static const ITEM items[] = {
    { "Program",_Program,NULL,_Browse },
    { "About it",NULL,NULL,_About },
    { "Restart",NULL,NULL,_Reset },
    { NULL,NULL,NULL,NULL },
    { "Keys",_Keys,_ChangeKeys,NULL },
    { "Volume",_Volume,_ChangeVolume,NULL },
    { NULL,NULL,NULL,NULL },
    { "Processor",_Turbo,_ChangeTurbo,NULL },
    { "Display chip",_Old,_ChangeOld,NULL },
    { "Speed",_Speed,_ChangeSpeed,NULL },
    { NULL,NULL,NULL,NULL },
    { "Close",NULL,NULL,_Close }
};

#define ITEMS           ((int)(sizeof(items) / sizeof(ITEM)))

// *******************************************************************************************
//
//                                       Choosing a file
//
// *******************************************************************************************

//
//      It lists the directories, the programs, and "(none)", which takes out the one that is in.
//
#define NOTHING_IN      "(none)"

static bool _IsWanted(const char *name) {
    const char *type = strrchr(name,'.');
    return type != NULL && strcasecmp(type,".xex") == 0;
}

static void _ReadDirectory(void) {
    entryCount = entry = top = 0;
    _AddEntry(NOTHING_IN,false);
    if (strcmp(directory,"/") != 0) _AddEntry("..",true);
    int first = entryCount;
    int32_t h = FSOpenDirectory(directory);
    if (h < 0) return;
    FSOBJECTINFO info;
    int32_t e;
    while (entryCount < MAX_ENTRIES && ((e = FSReadDirectory(h,&info)) == 0 || e == FSERR_BADNAME)) {
        if (e != 0 || info.name[0] == '.' || info.isHidden) continue;
        _AddFound(info.name,info.isDirectory,_IsWanted(info.name));
    }
    FSCloseDirectory(h);
    qsort(entries + first,entryCount - first,sizeof(ENTRY),_Compare);
}

static void _Browse(void) {
    if (!STGIsAvailable()) { _Say("There is no storage");return; }
    if (entries == NULL) entries = malloc(sizeof(ENTRY) * MAX_ENTRIES);
    if (entries == NULL) { _Say("There is no memory for it");return; }
    const char *last = PRGWhere();
    snprintf(directory,sizeof(directory),"%s",(last[0] == '/') ? last : PROGRAMS "/");  // It starts where the last one is,
    const int32_t h = (last[0] == '/') ? -1 : FSOpenDirectory(PROGRAMS);                // or where they are kept.
    if (h >= 0) FSCloseDirectory(h); else if (last[0] != '/') strcpy(directory,"/");
    char *slash = strrchr(directory,'/');
    slash[(slash == directory) ? 1 : 0] = '\0';
    browsing = true;
    _ReadDirectory();
}

/**
 * @brief      Return, on the list.
 */
static void _ChooseEntry(void) {
    if (entryCount == 0) return;
    ENTRY *e = &entries[entry];
    if (e->isOther) { _Say("That file can't be used here");return; }
    char name[FS_MAXFILENAMESIZE+1];
    if (e->isDirectory && strcmp(e->name,"..") == 0) {                              // Up a directory
        char *slash = strrchr(directory,'/');
        slash[slash == directory ? 1 : 0] = '\0';
        _ReadDirectory();
        return;
    }
    if (strlen(directory) + strlen(e->name) + 1 > FS_MAXFILENAMESIZE) { _Say("The name is too long");return; }
    strcpy(name,directory);
    if (name[1] != '\0') strcat(name,"/");
    strcat(name,e->name);
    if (e->isDirectory) { strcpy(directory,name);_ReadDirectory();return; }         // Into one
    if (strcmp(e->name,NOTHING_IN) == 0) name[0] = '\0';
    if (!INPStartFile(name)) { _Say("It isn't a program for it");return; }
    settingsChanged = true;
    if (name[0] == '\0') browsing = false; else _Close();
}

// *******************************************************************************************
//
//                                         Drawing
//
// *******************************************************************************************

/**
 * @brief      Work out what is shown, and draw it.
 */
static void _Draw(void) {
    const char *title = browsing ? "Program" : "X65";
    memset(text,' ',sizeof(text));
    for (int row = 0;row < ROWS;row++) text[row][COLUMNS] = '\0';
    _Print(0,(COLUMNS - (int)strlen(title)) / 2,title);
    if (browsing) {
        _Print(1,0,directory);
        if (entry < top) top = entry;
        if (entry >= top + LIST_ROWS) top = entry - LIST_ROWS + 1;
        for (int i = 0;i < LIST_ROWS && top + i < entryCount;i++) {
            _Print(FIRST_ROW + i,1,entries[top + i].name);
            int length = strlen(entries[top + i].name);
            if (entries[top + i].isDirectory) _Print(FIRST_ROW + i,length + 1,"/");
        }
        if (entryCount == 0) _Print(FIRST_ROW,1,"Nothing here");
    }
    for (int i = 0;i < ITEMS && !browsing;i++) {
        if (items[i].name == NULL) continue;
        _Print(FIRST_ROW + i,1,items[i].name);
        if (items[i].value != NULL) {
            char value[COLUMNS+1];
            items[i].value(value,sizeof(value));
            int column = COLUMNS - (int)strlen(value),first = strlen(items[i].name) + 2;
            if (column > VALUE_COLUMN) column = VALUE_COLUMN;                       // A long one starts further left
            _Print(FIRST_ROW + i,column < first ? first : column,value);
        }
    }
    int split = strlen(message);                                                    // A long one is on two rows.
    if (split > COLUMNS) for (split = COLUMNS;split > 1 && message[split] != ' ';split--) {}
    char half[COLUMNS*2+1];
    strcpy(half,message);half[split] = '\0';
    if (message[split] != '\0') _Print(ROWS - 2,(COLUMNS - (int)strlen(message + split + 1)) / 2,message + split + 1);
    if (split > 0) _Print((message[split] == '\0') ? ROWS - 2 : ROWS - 3,(COLUMNS - split) / 2,half);
    const char *prompt = browsing ? "RETURN chooses, ESC goes back" : "RETURN or arrows change, ESC closes";
    _Print(ROWS - 1,(COLUMNS - (int)strlen(prompt)) / 2,prompt);

    uint8_t *fb = DSPGetFrameBuffer();
    if (fb == NULL) return;
    if (drawBox) DSPFillRect(BOX_X,BOX_Y,BOX_WIDTH,BOX_HEIGHT,COLOUR_BORDER);
    for (int row = 0;row < ROWS;row++) {                                            // Only what has changed, or it flashes
        const bool lit = row == FIRST_ROW + (browsing ? entry - top : selected);
        const bool isOther = _IsOther(row);
        const uint8_t look = lit | (isOther << 1);
        if (!drawBox && look == shownLit[row] && memcmp(shown[row],text[row],COLUMNS) == 0) continue;
        memcpy(shown[row],text[row],COLUMNS);shownLit[row] = look;
        const uint32_t ink = isOther ? COLOUR_OTHER : lit ? COLOUR_PAPER : (row == 0) ? COLOUR_TITLE : COLOUR_INK,paper = lit ? COLOUR_INK : COLOUR_PAPER;
        for (int column = 0;column < COLUMNS;column++) _DrawCharacter(fb,column,row,text[row][column],ink,paper);
        if (!drawBox) DSPFlush(BOX_Y + (row + 1) * CELL_HEIGHT,CELL_HEIGHT);
    }
    if (drawBox) DSPFlush(BOX_Y,BOX_HEIGHT);
    drawBox = false;
}

// *******************************************************************************************
//
//                              Opening, closing, and its keys
//
// *******************************************************************************************

static void _Open(void) {
    if (open) return;
    open = changed = drawBox = true;browsing = false;selected = 0;message[0] = '\0';
    wasPaused = MCHIsPaused();
    MCHPause(true);SNDMute(true);
}

static void _Close(void) {
    if (!open) return;
    open = browsing = false;
    if (settingsChanged && !SETSave()) LOG("Can't save the settings");
    settingsChanged = false;
    MCHPause(wasPaused);SNDMute(wasPaused);
    if (DSPGetFrameBuffer() != NULL) {                                              // (The picture may not cover it.)
        DSPFillRect(BOX_X,BOX_Y,BOX_WIDTH,BOX_HEIGHT,0);
        DSPFlush(BOX_Y,BOX_HEIGHT);
    }
    MCHDrawNextFrame();                                                            // (All of it)
}

void MENClose(void) { _Close(); }

/**
 * @brief      Open it at the list of programs, as there isn't one in.
 */
void MENChooseProgram(void) { _Open();_Browse(); }

static void _Close(void);
#include "menu_keys_shared.h"

