// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      x65_sound.c
//      Purpose :   The SGU-1 and the buzzer, beside the processor
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      What is written to the SGU-1 is queued with its time, and a task on core 1 makes the sound up to where the processor has got.
//      Half a millisecond is made at once, which is 1570 cycles exactly. The PC does it in the same task as the rest.
//
//      The samples wait in a ring for AUDFill(), which is called by the sound's own task. It goes through them slightly faster or slower to
//      keep the ring about as full as it should be.
//

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "common_module.h"
#include "sgu1_module.h"
#include "x65_module.h"
#ifndef RUNTIME
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#endif

#define BLOCK_CYCLES    (MCH_CLOCK / (SGU_RATE / SGU_BLOCK))
#define RING            (SGU_BLOCK * 512)                                           // Pairs of samples
#define BEHIND_MS       (40)                                                        // More than a frame and a block
#define MOST_MS         (130)                                                       // Any more, and miss some out
#define MOST_CHANGE     (0.015f)
#define BUZZER_LEVEL    (3000)

#define GET(v)          __atomic_load_n(&(v),__ATOMIC_ACQUIRE)
#define SET(v,n)        __atomic_store_n(&(v),n,__ATOMIC_RELEASE)

static int16_t *ring = NULL;
static uint32_t in = 0,out = 0;                                                     // Ever. They start again at a multiple of its size
static float usualStep = 1.0f;                                                      // The X65's samples in one that is played

// *******************************************************************************************
//
//                                  Making it
//
// *******************************************************************************************

static int64_t made = 0;                                                            // As far as this, cycles
static uint8_t buzzer[3];                                                           // Its frequency, and how much of the time it is high
static uint32_t buzzerStep = 0,buzzerAt = 0;

static void _BuzzerWrite(int offset,uint8_t data) {
    buzzer[offset] = data;
    const float hertz = 20.0f * powf(1000.0f,(buzzer[0] | (buzzer[1] << 8)) / 65535.0f);
    buzzerStep = (uint32_t)(hertz / SGU_RATE * 4294967296.0f);
}

static void KEEPINRAM(_Write)(int what,uint8_t offset,uint8_t data) {
    if (what == AUD_BUZZER) _BuzzerWrite(offset,data); else SGUWrite(offset,data);
}

static void KEEPINRAM(_MakeBlock)(void) {
    int16_t block[SGU_BLOCK * 2];
    SGUGetBlock(block);
    if (buzzer[2] != 0) {
        for (int i = 0;i < SGU_BLOCK;i++,buzzerAt += buzzerStep) {
            const int level = ((buzzerAt >> 24) < buzzer[2]) ? BUZZER_LEVEL : -BUZZER_LEVEL;
            for (int s = 0;s < 2;s++) {
                const int v = block[i * 2 + s] + level;
                block[i * 2 + s] = (v > 32767) ? 32767 : (v < -32768) ? -32768 : v;
            }
        }
    }
    if (ring == NULL || in - GET(out) > RING - SGU_BLOCK) return;                   // (Full : it is running flat out.)
    memcpy(ring + (in % RING) * 2,block,sizeof(block));
    SET(in,in + SGU_BLOCK);
}

static void KEEPINRAM(_MakeTo)(int64_t now) { while (now - made >= BLOCK_CYCLES) { _MakeBlock();made += BLOCK_CYCLES; } }

// *******************************************************************************************
//
//                                  Playing it
//
// *******************************************************************************************

int AUDTake(int16_t *stereo,int most) {
    int count = 0;
    for (;count < most && out != GET(in);count++) {
        const int16_t *p = ring + (out % RING) * 2;
        *stereo++ = p[0];*stereo++ = p[1];
        SET(out,out + 1);
    }
    return count;
}

void AUDFill(int16_t *stereo,int frames) {
    static float average = 0.0f,part = 0.0f;                                        // How far it is between two of them
    static bool isWaiting = true;
    const int usual = SGU_RATE * BEHIND_MS / 1000;
    const int ready = GET(in) - out;
    if (ready > SGU_RATE * MOST_MS / 1000) { SET(out,out + ready - usual);average = usual; } // Faster than real
    if (isWaiting && ready >= usual) { isWaiting = false;average = usual; }
    average += ((float)ready - average) * 0.02f;
    float change = (average - usual) / usual * MOST_CHANGE * 2;
    change = (change > MOST_CHANGE) ? MOST_CHANGE : (change < -MOST_CHANGE) ? -MOST_CHANGE : change;
    const float step = usualStep * (1.0f + change);
    for (;frames > 0;frames--) {
        if (GET(in) - out < 4) isWaiting = true;
        if (isWaiting) { *stereo++ = 0;*stereo++ = 0;continue; }
        const int16_t *a = ring + (out % RING) * 2,*b = ring + ((out + 1) % RING) * 2;
        for (int s = 0;s < 2;s++) *stereo++ = (int16_t)(a[s] + (b[s] - a[s]) * part);
        part += step;
        const int whole = (int)part;
        part -= whole;SET(out,out + whole);
    }
}

// *******************************************************************************************
//
//                                  Beside the processor
//
// *******************************************************************************************

#ifdef RUNTIME

static bool _QueueInitialise(void) { return true; }
void AUDAdvance(int64_t now) { _MakeTo(now); }
void AUDCatchUp(void) { }
uint8_t AUDRead(uint8_t offset,int64_t now) { _MakeTo(now);return SGURead(offset); }
void AUDWrite(int what,uint8_t offset,uint8_t data,int64_t now) { _MakeTo(now);_Write(what,offset,data); }

#else

#define EVENTS          (4096)                                                      // A power of 2
#define SOUND_CORE      (1)
#define SOUND_PRIORITY  (3)                                                         // Below drawing, which mostly waits. It can be late, and that can't
#define WAKE_CYCLES     (BLOCK_CYCLES * 4)                                          // Waking it costs more than going on.

typedef struct { int64_t time;uint8_t what,offset,data; } EVENT;

static EVENT *events;
static uint32_t eventsIn = 0,eventsOut = 0;                                         // Ever
static uint32_t reached = 0;                                                        // How far the processor has got. (32 bits, so that both
static uint32_t done = 0;                                                           // cores can use it.) How far this has
static int64_t reachedAll = 0,wokenAt = 0;
static bool sleeping = false;
static TaskHandle_t task = NULL;

static void KEEPINRAM(_Work)(void) {
    static int64_t mainTime = 0;                                                    // "reached", as 64 bits
    while (true) {
        const uint32_t to = GET(reached);
        const bool isEvent = eventsOut != GET(eventsIn);
        if (isEvent) {
            const EVENT *e = &events[eventsOut % EVENTS];
            _MakeTo(e->time);
            _Write(e->what,e->offset,e->data);
            SET(eventsOut,eventsOut + 1);
            continue;
        }
        if (to == done) return;
        mainTime += (int32_t)(to - (uint32_t)mainTime);
        _MakeTo(mainTime);
        if (eventsOut == GET(eventsIn)) SET(done,to);                               // (Or something came for before then : again)
    }
}

static void KEEPINRAM(_Task)(void *arg) {
    while (true) {
        _Work();
        SET(sleeping,true);
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        if (GET(reached) == done && eventsOut == GET(eventsIn)) ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        SET(sleeping,false);
    }
}

static void KEEPINRAM(_Wake)(void) {
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (GET(sleeping)) xTaskNotifyGive(task);
}

void KEEPINRAM(AUDAdvance)(int64_t now) {
    reachedAll = now;
    SET(reached,(uint32_t)now);
    if (now - wokenAt >= WAKE_CYCLES) { wokenAt = now;_Wake(); }
}

void KEEPINRAM(AUDCatchUp)(void) {
    _Wake();
    while (GET(done) != (uint32_t)reachedAll || GET(eventsOut) != eventsIn) { }
}

void KEEPINRAM(AUDWrite)(int what,uint8_t offset,uint8_t data,int64_t now) {
    if (eventsIn - GET(eventsOut) >= EVENTS) { _Wake();while (eventsIn - GET(eventsOut) >= EVENTS) { } }
    events[eventsIn % EVENTS] = (EVENT){ now,what,offset,data };
    SET(eventsIn,eventsIn + 1);
}

uint8_t AUDRead(uint8_t offset,int64_t now) { AUDAdvance(now);AUDCatchUp();return SGURead(offset); }

static bool _QueueInitialise(void) {
    events = heap_caps_malloc(EVENTS * sizeof(EVENT),MALLOC_CAP_SPIRAM);
    if (events == NULL) return false;
    xTaskCreatePinnedToCore(_Task,"sgu1",4096,NULL,SOUND_PRIORITY,&task,SOUND_CORE);
    return true;
}

#endif

uint8_t AUDPeek(uint8_t offset) { return SGURead(offset); }                         // (It may be a moment behind.)

bool AUDInitialise(int sampleRate) {
    #ifdef RUNTIME
    ring = malloc(RING * 2 * sizeof(int16_t));
    #else
    ring = heap_caps_malloc(RING * 2 * sizeof(int16_t),MALLOC_CAP_SPIRAM);
    #endif
    usualStep = (float)SGU_RATE / sampleRate;
    return ring != NULL && _QueueInitialise();
}

void AUDReset(int64_t now) {
    AUDAdvance(now);AUDCatchUp();                                                   // So it is doing nothing
    SGUReset();
    memset(buzzer,0,sizeof(buzzer));buzzerStep = buzzerAt = 0;
    made = now;
}
