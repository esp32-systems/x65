// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      settings.c
//      Purpose :   The settings, and keeping them in a file on the storage.
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The file is x65.cfg : a line for each, its name and value. A line that isn't known, or a value that
//      can't be, is ignored. It is written when the menu closes, if something was changed. The command
//      line's options are used after it is read. (From the BBC emulator's settings.c.)
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu.h"
#include "input.h"
#include "x65_module.h"
#include "sound_module.h"
#include "display_module.h"
#include "storage_module.h"

#ifdef RUNTIME
#define DIRECTORY       "/"
#define FILE_NAME       "/x65.cfg"
#else
#define DIRECTORY       "/software/x65"
#define FILE_NAME       "/software/x65/x65.cfg"                                     // The rest of the card is for other things.
#endif
#define FILE_SIZE       (2048)                                                      // The most that is read
#define USUAL_VOLUME    (70)

static int volume = USUAL_VOLUME;

int SETGetVolume(void) { return volume; }
void SETSetVolume(int percent) { volume = percent;SNDSetVolume(percent); }

static const struct {
    const char *name;
    int low,high;                                                                   // What it can be
    int (*get)(void);
    void (*set)(int value);
} settings[] = {
    { "old",0,1,CGIAGetOld,CGIASetOld },
    { "keys",0,PAD_LAYOUTS - 1,PADGetKeys,PADSetKeys },
    { "turbo",0,1,MCHGetTurbo,MCHSetTurbo },
    { "volume",0,100,SETGetVolume,SETSetVolume }
};

#define SETTINGS        ((int)(sizeof(settings) / sizeof(settings[0])))

/**
 * @brief      Read the settings, if there are any. The storage must have been started.
 */
void SETLoad(void) {
    char data[FILE_SIZE+1];
    int32_t h = STGIsAvailable() ? FSOpenMode(FILE_NAME,FSMODE_READ) : -1;
    if (h < 0) return;
    int32_t size = FSRead(h,data,FILE_SIZE);
    FSClose(h);
    data[size < 0 ? 0 : size] = '\0';
    for (char *line = strtok(data,"\r\n");line != NULL;line = strtok(NULL,"\r\n")) {
        char *value = strchr(line,' ');
        if (value == NULL) continue;
        *value++ = '\0';
        const int number = atoi(value);
        if (strcmp(line,"program") == 0 && !PRGInsert(value)) LOG("There is no %s",value);
        for (int i = 0;i < SETTINGS;i++)
            if (strcmp(line,settings[i].name) == 0 && number >= settings[i].low && number <= settings[i].high) settings[i].set(number);
    }
}

/**
 * @brief      Write the settings.
 *
 * @return     false if they can't be.
 */
bool SETSave(void) {
    char data[FILE_SIZE];
    int size = 0;
    for (int i = 0;i < SETTINGS;i++) size += snprintf(data + size,sizeof(data) - size,"%s %d\n",settings[i].name,settings[i].get());
    if (PRGWhere()[0] == '/') size += snprintf(data + size,sizeof(data) - size,"program %s\n",PRGWhere());
    if (size >= (int)sizeof(data)) return false;
    if (STGIsAvailable()) FSCreateDirectory("/software"),FSCreateDirectory(DIRECTORY); // A new card hasn't got it.
    int32_t h = STGIsAvailable() ? FSOpenMode(FILE_NAME,FSMODE_WRITE | FSMODE_CREATE) : -1;
    if (h < 0) return false;
    bool ok = FSWrite(h,data,size) == size;
    return FSClose(h) >= 0 && ok;
}
