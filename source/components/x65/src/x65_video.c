// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      x65_video.c
//      Purpose :   The picture, on the display
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The machine queues a copy of each row. A task on core 1 makes the display's lines from it. The PC does it at once. A row the
//      same as it was in the last frame isn't drawn. (The queue is from sam-coupe's sam_video.c.)
//
//      Its 384 x 240 are shown 3 x 3, as 1152 x 720.
//

#include <string.h>
#include <stdlib.h>
#include "common_module.h"
#include "display_module.h"
#include "x65_module.h"
#ifndef RUNTIME
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#endif

#define SCALE           (3)
#define LEFT            ((DSP_WIDTH - MCH_WIDTH * SCALE) / 2)
#define TOP             ((DSP_HEIGHT - MCH_ROWS * SCALE) / 2)

static volatile bool redraw = true;                                                 // The next frame, all of it
static MCHLINE *seen;                                                               // What is on the display
static uint32_t colours[256];                                                       // As the display has them : blue, green, red (it has to be on the chip)

static void *_Allocate(int size) {
    #ifdef RUNTIME
    return calloc(1,size);
    #else
    return heap_caps_calloc(1,size,MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM);
    #endif
}

/**
 * @brief      4 pixels, 3 across : 9 words.
 */
static inline uint32_t *_Three(uint32_t *to,uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    to[0] = a | (a << 24);to[1] = (a >> 8) | (a << 16);to[2] = (a >> 16) | (b << 8);to[3] = (b >> 24) | b | (b << 24);
    to[4] = (b >> 8) | (c << 16);to[5] = (c >> 16) | (c << 8);to[6] = c | (d << 24);to[7] = (d >> 8) | (d << 16);
    to[8] = (d >> 16) | (d << 8);
    return to + 9;
}

/**
 * @brief      Draw a row, if it isn't what is there already.
 */
static void KEEPINRAM(_Do)(const MCHLINE *l) {
    static bool all = false;
    if (l->row == 0) { all = redraw;redraw = false; }
    const int size = MCH_LINE_SIZE(l);
    if (!all && memcmp(&seen[l->row],l,size) == 0) return;
    memcpy(&seen[l->row],l,size);
    uint8_t *buffer = DSPRowBuffer();
    uint32_t *to = (uint32_t *)(buffer + LEFT * DSP_BYTES_PER_PIXEL);               // (It starts on a word.)
    if (l->isDeep) for (int x = 0;x < MCH_WIDTH;x += 4) to = _Three(to,l->deep[x],l->deep[x + 1],l->deep[x + 2],l->deep[x + 3]);
    else for (int x = 0;x < MCH_WIDTH;x += 4) to = _Three(to,colours[l->pixels[x]],colours[l->pixels[x + 1]],colours[l->pixels[x + 2]],colours[l->pixels[x + 3]]);
    DSPRowOutput(buffer,LEFT * DSP_BYTES_PER_PIXEL,MCH_WIDTH * SCALE * DSP_BYTES_PER_PIXEL,TOP + l->row * SCALE,SCALE);
}

// *******************************************************************************************
//
//                                          The queue
//
// *******************************************************************************************

#ifdef RUNTIME

static bool _QueueInitialise(void) { return true; }
void VIDLine(const MCHLINE *l) { _Do(l); }
bool VIDReady(void) { return true; }
void VIDFlush(void) { }

#else

#define JOBS            (64)                                                        // A power of 2. They are on the chip, as HAM's are 2K each
#define WAKE_AT         (8)                                                         // Waking the task costs more than queueing.
#define VIDEO_CORE      (1)
#define VIDEO_PRIORITY  (4)                                                         // Below the sound's and USB's, above the sound processor's

static MCHLINE *jobs;
static uint32_t added = 0,taken = 0;                                                // Ever
static bool sleeping = false;
static TaskHandle_t task = NULL;

#define GET(v)      __atomic_load_n(&(v),__ATOMIC_SEQ_CST)
#define SET(v,n)    __atomic_store_n(&(v),n,__ATOMIC_SEQ_CST)

static void KEEPINRAM(_Task)(void *arg) {
    while (true) {
        while (taken != GET(added)) { _Do(&jobs[taken % JOBS]);SET(taken,taken + 1); }
        SET(sleeping,true);                                                         // None : sleep, unless one came just now
        if (taken == GET(added)) ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        SET(sleeping,false);
    }
}

static void KEEPINRAM(_Wake)(void) { if (GET(sleeping)) xTaskNotifyGive(task); }

void KEEPINRAM(VIDLine)(const MCHLINE *l) {
    if (added - GET(taken) >= JOBS) { _Wake();while (added - GET(taken) >= JOBS) { } }
    memcpy(&jobs[added % JOBS],l,MCH_LINE_SIZE(l));
    SET(added,added + 1);
    if (l->row == MCH_ROWS - 1 || added - GET(taken) >= WAKE_AT) _Wake();
}

bool KEEPINRAM(VIDReady)(void) { return GET(taken) == GET(added); }

/**
 * @brief      Wait until everything queued is drawn, as the frame buffer is wanted.
 */
void VIDFlush(void) {
    if (xTaskGetCurrentTaskHandle() == task) return;                                // (It is the drawing that wants it.)
    _Wake();
    while (!VIDReady()) vTaskDelay(1);
}

static bool _QueueInitialise(void) {
    jobs = heap_caps_calloc(JOBS,sizeof(MCHLINE),MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL);
    if (jobs == NULL) return false;
    xTaskCreatePinnedToCore(_Task,"video",4096,NULL,VIDEO_PRIORITY,&task,VIDEO_CORE);
    DSPSetWait(VIDFlush);
    return true;
}

#endif

bool VIDInitialise(void) {
    seen = _Allocate(MCH_ROWS * sizeof(MCHLINE));
    for (int i = 0;i < 256;i++) colours[i] = x65Palette[i];
    return seen != NULL && _QueueInitialise();
}

void VIDRedraw(void) { redraw = true; }
