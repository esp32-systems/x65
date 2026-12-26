// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      x65_program.c
//      Purpose :   Programs : .xex files
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Its monitor loads them, so there is no ROM here. A file is parts, each a start, an end and its bytes. FFFF may come before a
//      part. One from FFFE to FFFE has the number of the bank that the next go to, and one at FC00 in bank 0 is something to read. It
//      starts where the reset vector says, which has to be in the file.
//

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "common_module.h"
#include "storage_module.h"
#include "x65_module.h"

#define MOST            (MCH_MEMORY + 0x10000)
#define PIECE           (0x10000)

static char where[FS_MAXFILENAMESIZE+1] = "";
static uint8_t *file = NULL;
static int fileSize = 0;
static char information[256] = "";

bool PRGInitialise(void) { return true; }
const char *PRGWhere(void) { return where; }
const char *PRGInformation(void) { return information; }
bool PRGIsIn(void) { return file != NULL; }

/**
 * @brief      Go through the parts.
 *
 * @param[in]  to  The memory, or NULL to only see that they make sense
 *
 * @return     false if there is no reset vector
 */
static bool _Parts(const uint8_t *d,int size,uint8_t *to) {
    uint32_t bank = 0;
    int vector = 0;
    for (int p = 0;p + 4 <= size;) {
        const uint32_t start = d[p] | (d[p + 1] << 8),end = d[p + 2] | (d[p + 3] << 8);
        if (start == 0xFFFF) { p += 2;continue; }
        p += 4;
        if (end < start) return false;
        const int n = end - start + 1;
        if (p + n > size) return false;
        if (start == 0xFFFE && end == 0xFFFE) bank = d[p];
        else if (start == 0xFC00 && bank == 0) { if (to != NULL) snprintf(information,sizeof(information),"%.*s",n,(const char *)d + p); }
        else {
            if (bank == 0 && start <= 0xFFFC && end >= 0xFFFC) vector |= 1;
            if (bank == 0 && start <= 0xFFFD && end >= 0xFFFD) vector |= 2;
            if (to != NULL) memcpy(to + (bank << 16) + start,d + p,n);
        }
        p += n;
    }
    return vector == 3;
}

void PRGLoad(void) { information[0] = '\0';if (file != NULL) _Parts(file,fileSize,mchMemory); }

static bool _Keep(const char *name,uint8_t *data,int size) {
    if (data == NULL || !_Parts(data,size,NULL)) { free(data);return false; }
    free(file);
    file = data;fileSize = size;
    snprintf(where,sizeof(where),"%s",name);
    return true;
}

bool PRGInsertData(const char *name,const uint8_t *data,int size) {
    uint8_t *copy = malloc(size);
    if (copy != NULL) memcpy(copy,data,size);
    return _Keep(name,copy,size);
}

bool PRGInsert(const char *name) {
    if (name[0] == '\0') { free(file);file = NULL;where[0] = '\0';return true; }
    const int32_t h = STGIsAvailable() ? FSOpenMode((char *)name,FSMODE_READ) : -1;
    if (h < 0) return false;
    uint8_t *data = NULL;
    int size = 0,space = 0;
    int32_t got = 1;
    while (got > 0 && size < MOST) {
        if (size == space) {
            uint8_t *more = realloc(data,space = space ? space * 2 : PIECE);
            if (more == NULL) break;
            data = more;
        }
        got = FSRead(h,data + size,space - size);
        if (got > 0) size += got;
    }
    FSClose(h);
    return _Keep(name,data,size);
}
