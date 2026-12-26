#include <stdio.h>
// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      sgu1.c
//      Purpose :   SGU-1 emulation, from the X65 Book (Appendix G "SGU-1", Appendix A
//                  "Memory map", chapters 5 "Audio" and 12 "Sound") and the SGU-1 README's
//                  register table. documents/sgu1.md lists what they do not say, and what
//                  is done here instead.
//      Date :      21st December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Sound is made in blocks of SGU_BLOCK (24) samples, half a millisecond. Once a block,
//      for each channel : GATE / TRIG, the sweeps, the envelopes (8 of the chip's 16kHz steps
//      at once), the LFO's effect, each operator's phase increment and its gain (envelope +
//      TL + KSL + tremolo, through a table). Registers are decoded only when written.
//
//      Then each operator is run over the whole block in its own loop (phase, waveform,
//      modulation from the operator before, its gain ramped from the last block's to this
//      one's), summed by OUT, then the filter, VOL and PAN ; the channels are added, the DC
//      removed and the result clamped to 16 bits. A register write takes effect at the next
//      block, at most half a millisecond late.
//
//      Channels whose operators have all finished (and are not playing PCM) are skipped, as
//      are operators that are silent and feed nothing. This is where the time goes on a
//      real tune : most channels are quiet most of the time.
//
// *******************************************************************************************
// *******************************************************************************************

#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "sgu1_module.h"

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define HOT IRAM_ATTR                                                               // Render code in internal RAM
#define HOTDATA                                                                     // (Its data starts as 0, so it is on the chip already.)
#else
#define HOT
#define HOTDATA
#endif

// *******************************************************************************************
//
//                                  Registers (per channel window)
//
// *******************************************************************************************

#define R_FREQ_LO       (0x20)
#define R_FREQ_HI       (0x21)
#define R_VOL           (0x22)
#define R_PAN           (0x23)
#define R_FLAGS0        (0x24)
#define R_FLAGS1        (0x25)
#define R_CUT_LO        (0x26)
#define R_CUT_HI        (0x27)
#define R_DUTY          (0x28)
#define R_RESON         (0x29)
#define R_PCMPOS_LO     (0x2A)
#define R_PCMPOS_HI     (0x2B)
#define R_PCMEND_LO     (0x2C)
#define R_PCMEND_HI     (0x2D)
#define R_PCMRST_LO     (0x2E)
#define R_PCMRST_HI     (0x2F)
#define R_SWF_SPD       (0x30)                                                      // + 1 high byte, then AMT, BOUND
#define R_SWV_SPD       (0x34)
#define R_SWC_SPD       (0x38)
#define R_RESTIMER_LO   (0x3C)
#define R_RESTIMER_HI   (0x3D)
#define R_LFOW          (0x3E)

#define F0_GATE         (0x01)
#define F0_TRIG         (0x02)
#define F0_PCM          (0x08)
#define F0_RINGMOD      (0x10)
#define F0_LOW          (0x20)
#define F0_HIGH         (0x40)
#define F0_BAND         (0x80)

#define F1_PHASERESET   (0x01)
#define F1_FILTERRESET  (0x02)
#define F1_PCMLOOP      (0x04)
#define F1_TIMERSYNC    (0x08)
#define F1_FREQSWEEP    (0x10)
#define F1_VOLSWEEP     (0x20)
#define F1_CUTSWEEP     (0x40)
#define F1_DIAG         (0x80)

//
//      Service bank (CHANNEL_SELECT = $FF)
//
#define S_MAGIC         (0x00)                                                      // "SGU1"
#define S_VERSION       (0x04)                                                      // major, minor
#define S_PCMBANKS      (0x0E)
#define S_STATUS        (0x10)                                                      // bit 0 : clipped (read clears)
#define S_RESET         (0x18)                                                      // $A0 + parts
#define S_PCMOFS_LO     (0x1C)
#define S_PCMOFS_HI     (0x1D)
#define S_PCMBANK       (0x1E)
#define S_PCMDATA       (0x1F)
#define S_MASTERVOL     (0x20)
#define S_SAMPLE_LO     (0x34)                                                      // sample counter

#define RESET_VOICES    (0x01)
#define RESET_TIMEBASE  (0x02)
#define RESET_MIX       (0x04)
#define RESET_SERVICE   (0x08)

// *******************************************************************************************
//
//                                      State
//
// *******************************************************************************************

#define ATT_MAX         (1023)                                                      // 10 bit attenuation, 0.09375dB a step
#define ATT_SHIFT       (16)                                                        // envelope kept as attenuation << 16
#define ENV_DIVIDE      (3)                                                         // 48kHz / 16kHz
#define ENV_TICKS       (SGU_BLOCK / ENV_DIVIDE)                                    // 16kHz steps a block

enum { ENV_ATTACK,ENV_DECAY,ENV_SUSTAIN,ENV_RELEASE,ENV_DELAY,ENV_OFF };

typedef struct _operator {
    uint32_t phase;                                                                 // 32 bit phase accumulator
    uint32_t inc;                                                                   // its increment a sample
    int32_t env;                                                                    // attenuation << ATT_SHIFT
    int32_t gain;                                                                   // Q15, from env + TL + KSL + tremolo : at the block's end
    int32_t gainFrom;                                                               // and at its start (the last block's)
    int32_t delay;                                                                  // samples of DELAY left
    uint8_t state;
    bool wrapped;                                                                   // phase wrapped this sample (SYNC)
    int32_t out;                                                                    // last output (before OUT)
    int32_t lastOut;                                                                // the one before (feedback)
    uint32_t lfsr;                                                                  // noise
    //
    //      Decoded from the registers at 16kHz, so the per sample work does not decode them.
    //
    bool needed;                                                                    // heard, or feeds the next operator
    bool plainSine;                                                                 // sine / triangle / saw, no WPAR : a table
    const int16_t *table;                                                           // and which
    bool sync,ring;                                                                 // from the operator before
    uint8_t wave,wpar;
    int8_t outShift;                                                                // 7 - OUT, or -1 : not heard
    uint8_t modShift;                                                               // phase modulation shift, 0 : none
    //
    //      Decoded only when the channel's registers change (CHANNEL.dirty).
    //
    uint32_t baseInc;                                                               // increment before vibrato
    int16_t vibDepth;                                                               // 0, or 1/16 cents x 128 at full LFO
    int16_t staticAtt;                                                              // TL + KSL
    uint8_t tremDepth;                                                              // 0, 13 or 51
    uint8_t rate[4];                                                                // effective AR DR SR RR (KSR added)
    bool instantAttack;                                                             // AR 31
    int32_t decayTarget;                                                            // SL, as env
    bool heard,feeds,nextSync;
} OPERATOR;

typedef struct _channel {
    OPERATOR op[SGU_OPERATORS];
    bool gate;                                                                      // GATE as last seen
    bool idle;                                                                      // every operator finished
    int32_t src;                                                                    // raw mix, the block's last (diagnostic)
    int32_t srcBlock[2][SGU_BLOCK];                                                 // raw mix, this block and the one before
                                                                                    // (ring modulation uses the next channel's
                                                                                    // block before, so cores never share one)
    int32_t low,band;                                                               // the filter
    uint32_t pcmPos;                                                                // 16.16
    bool pcmPlaying;
    uint16_t sweepCount[3];                                                         // freq, vol, cutoff
    int8_t volStart;                                                                // VOL when its sweep started (LOOP)
    uint16_t resetCount;                                                            // phase reset timer
    int32_t gainL,gainR;                                                            // VOL x PAN, Q14
    bool dirty;                                                                     // registers changed : decode again
} CHANNEL;

static HOTDATA uint8_t regs[SGU_CHANNELS][SGU_WINDOW];
static uint8_t service[SGU_WINDOW];
static uint8_t selected;
static HOTDATA CHANNEL chan[SGU_CHANNELS];
static uint8_t *pcm;                                                                // SGU_PCM_SIZE (allocated : PSRAM on the board)
static uint16_t pcmOffset;

static uint32_t lfoPhase;                                                           // PM : top 8 bits ; AM is half rate
static int8_t lfoNoise;
static uint32_t sampleCount;
static int parity;                                                                  // which srcBlock is this block's
static int32_t dcInL,dcInR,dcOutL,dcOutR;                                           // DC removal
static int32_t dcAlpha;                                                             // Q16


// *******************************************************************************************
//
//                                      Tables
//
// *******************************************************************************************

static HOTDATA int16_t sineTable[1024];
static HOTDATA int16_t triangleTable[1024];
static HOTDATA int16_t sawTable[1024];
static HOTDATA uint16_t gainTable[ATT_MAX+1];                                       // attenuation -> Q15 gain
static int32_t rateTable[64];                                                       // effective rate -> attenuation << 16 a tick
static bool tablesMade = false;

static const uint8_t mulTimes2[16] = { 1,2,4,6,8,10,12,14,16,18,20,20,24,24,30,30 };
static const uint8_t fixedBase[16] = { 8,24,41,57,74,90,107,123,140,156,173,189,206,222,239,255 };
static const uint8_t periodicTaps[4] = { 0x18,0x0C,0x0D,0x2D };                     // bits 3,4 / 2,3 / 0,2,3 / 0,2,3,5

static void MakeTables(void) {
    for (int i = 0; i < 1024; i++) {                                                // as Waveform() makes them
        sineTable[i] = (int16_t)lrint(sin(2.0 * M_PI * i / 1024.0) * 32767.0);
        triangleTable[i] = (int16_t)(i < 512 ? -32767 + i * 128 : 32767 - (i - 512) * 128);
        sawTable[i] = (int16_t)((i << 6) - 32768);
    }
    for (int a = 0; a <= ATT_MAX; a++) gainTable[a] = (uint16_t)lrint(32767.0 * pow(10.0,-a * 0.09375 / 20.0));
    gainTable[ATT_MAX] = 0;
    for (int r = 0; r < 64; r++) {                                                  // full 96dB decay in 136s / 2^((r-2)/4)
        if (r < 2) { rateTable[r] = 0; continue; }
        double seconds = 136.0 / pow(2.0,(r - 2) / 4.0);
        rateTable[r] = (int32_t)lrint(((double)ATT_MAX * 65536.0) / (seconds * (SGU_RATE / ENV_DIVIDE)));
        if (rateTable[r] < 1) rateTable[r] = 1;
        rateTable[r] *= ENV_TICKS;                                                  // a block's worth of steps
    }
    dcAlpha = (int32_t)lrint((1.0 - 2.0 * M_PI * 10.0 / SGU_RATE) * 65536.0);         // one pole, about 10Hz
    tablesMade = true;
}

// *******************************************************************************************
//
//                                      Reset
//
// *******************************************************************************************

static void ResetChannel(int c) {
    memset(regs[c],0,SGU_WINDOW);
    memset(&chan[c],0,sizeof(CHANNEL));
    chan[c].dirty = true;
    for (int o = 0; o < SGU_OPERATORS; o++) {
        chan[c].op[o].state = ENV_OFF;
        chan[c].op[o].env = ATT_MAX << ATT_SHIFT;
        chan[c].op[o].lfsr = 0x1FFFFFu ^ ((uint32_t)(c * 4 + o) << 8);           // (as the X65's SGU-1)
    }
    chan[c].idle = true;
}

static void ResetParts(uint8_t parts) {
    if (parts & RESET_VOICES) for (int c = 0; c < SGU_CHANNELS; c++) ResetChannel(c);
    if (parts & RESET_TIMEBASE) { lfoPhase = 0; lfoNoise = 0; sampleCount = 0; }
    if (parts & RESET_MIX) { dcInL = dcInR = dcOutL = dcOutR = 0; service[S_STATUS] = 0; }
    if (parts & RESET_SERVICE) { service[S_MASTERVOL] = 0; pcmOffset = 0; service[S_PCMBANK] = 0; }
}

/**
 * @brief      Power on : every register 0, everything silent.
 */
static void FlushSamples(void);

void SGUReset(void) {
    if (pcm == NULL) pcm = calloc(1,SGU_PCM_SIZE);
    if (!tablesMade) MakeTables();
    FlushSamples();
    memset(service,0,sizeof(service));
    selected = 0;
    ResetParts(RESET_VOICES | RESET_TIMEBASE | RESET_MIX | RESET_SERVICE);
}

uint8_t *SGUGetPCMMemory(void) {
    return pcm;
}

uint8_t SGUGetRegister(int channel,int offset) {
    return regs[channel][offset & 0x3F];
}

// *******************************************************************************************
//
//                                  CPU writes and reads
//
// *******************************************************************************************

static void ServiceWrite(uint8_t offset,uint8_t data) {
    switch (offset) {
        case S_RESET:
            if ((data & 0xF0) == 0xA0) ResetParts(data & 0x0F);
            break;
        case S_PCMOFS_LO: pcmOffset = (pcmOffset & 0xFF00) | data; break;
        case S_PCMOFS_HI: pcmOffset = (pcmOffset & 0x00FF) | (data << 8); break;
        case S_PCMDATA:
            if (service[S_PCMBANK] == 0) pcm[pcmOffset] = data;                     // bank 0 only
            pcmOffset++;
            break;
        case S_PCMBANK: case S_MASTERVOL:
            service[offset] = data;
            break;
    }
}

static uint8_t ServiceRead(uint8_t offset) {
    static const char magic[4] = { 'S','G','U','1' };
    switch (offset) {
        case 0: case 1: case 2: case 3: return (uint8_t)magic[offset];
        case S_VERSION: return 1;
        case S_VERSION+1: return 0;
        case S_PCMBANKS: return 1;
        case S_STATUS: { uint8_t s = service[S_STATUS]; service[S_STATUS] = 0; return s; }
        case S_PCMOFS_LO: return pcmOffset & 0xFF;
        case S_PCMOFS_HI: return pcmOffset >> 8;
        case S_PCMDATA: return pcm[pcmOffset];
        case S_SAMPLE_LO: return sampleCount & 0xFF;
        case S_SAMPLE_LO+1: return (sampleCount >> 8) & 0xFF;
    }
    return service[offset];
}

/**
 * @brief      A CPU write to the 64 byte window.
 *
 * @param[in]  offset  0-63 ($FEC0-$FEFF on the X65)
 * @param[in]  data    The byte
 */
void SGUWrite(uint8_t offset,uint8_t data) {
    offset &= 0x3F;
    if (offset == SGU_SELECT) { selected = data; return; }
    if (selected == SGU_SERVICE) { ServiceWrite(offset,data); return; }
    if (selected >= SGU_CHANNELS) return;
    CHANNEL *ch = &chan[selected];
    uint8_t *r = regs[selected];
    if (offset == R_FLAGS1 && (data & F1_VOLSWEEP) && !(r[R_FLAGS1] & F1_VOLSWEEP)) {
        ch->volStart = (int8_t)r[R_VOL];                                            // where a LOOP goes back to
    }
    r[offset] = data;
    ch->dirty = true;
    if (offset == R_PCMPOS_LO || offset == R_PCMPOS_HI) {
        ch->pcmPos = (uint32_t)(r[R_PCMPOS_LO] | (r[R_PCMPOS_HI] << 8)) << 16;
    }
    if (offset == R_FLAGS0 && (data & (F0_GATE | F0_TRIG))) ch->idle = false;       // wake up at once
}

/**
 * @brief      A CPU read of the 64 byte window, with the diagnostic reads (FLAGS1 DIAG).
 */
uint8_t SGURead(uint8_t offset) {
    offset &= 0x3F;
    if (offset == SGU_SELECT) return selected;
    if (selected == SGU_SERVICE) return ServiceRead(offset);
    if (selected >= SGU_CHANNELS) return 0;
    uint8_t *r = regs[selected];
    CHANNEL *ch = &chan[selected];
    if (r[R_FLAGS1] & F1_DIAG) {
        if (offset < 0x20) {
            OPERATOR *op = &ch->op[offset >> 3];
            int a = op->env >> ATT_SHIFT;
            switch (offset & 7) {
                case 0: return (a >> 2) > 255 ? 255 : (a >> 2);                     // 0.375dB steps
                case 1: return (op->state == ENV_DELAY) ? (0x04 | ENV_ATTACK) : (op->state == ENV_OFF ? ENV_RELEASE : op->state);
                case 2: return op->out & 0xFF;
                case 3: return (op->out >> 8) & 0xFF;
            }
        }
        int32_t s = ch->src > 32767 ? 32767 : (ch->src < -32768 ? -32768 : ch->src);
        if (offset == R_FREQ_LO) return s & 0xFF;
        if (offset == R_FREQ_HI) return (s >> 8) & 0xFF;
        if (offset == R_VOL) {
            if (r[R_FLAGS0] & F0_PCM) return 0;
            int g = 0;
            for (int o = 0; o < SGU_OPERATORS; o++) {
                int out = r[o * 8 + 7] >> 5;
                if (out) g += (ch->op[o].gain * out / 7) >> 7;
            }
            return g > 255 ? 255 : g;
        }
        if (offset == R_SWV_SPD + 2) return (lfoPhase >> 25) & 0xFF;                // AM phase ($FEF6)
        if (offset == R_SWV_SPD + 3) return (lfoPhase >> 24) & 0xFF;                // PM phase ($FEF7)
    }
    return r[offset];
}

// *******************************************************************************************
//
//                              The slow parts (16kHz)
//
// *******************************************************************************************

static int LFOValue(uint8_t phase,int shape) {                                     // -128..127
    switch (shape) {
        case 0: return (int)phase - 128;                                            // saw
        case 1: return phase < 128 ? 127 : -128;                                    // square
        case 2: return phase < 128 ? phase * 2 - 128 : 383 - phase * 2;             // triangle
        default: return lfoNoise;                                                   // noise
    }
}

static int KeyCode(uint32_t freq) {                                                 // 0-31 : octave and a half
    if (freq == 0) return 0;
    int msb = 31 - __builtin_clz(freq);
    int kc = msb * 2 + (msb > 0 ? (int)((freq >> (msb - 1)) & 1) : 0);
    return kc > 31 ? 31 : kc;
}

static void TriggerEnvelope(OPERATOR *op,uint8_t *opr,bool gate) {                  // TRIG : scrub, DELAY, attack
    op->env = ATT_MAX << ATT_SHIFT;
    op->phase = 0;
    if (!gate) { op->state = ENV_OFF; return; }
    int delay = (opr[5] >> 5) & 7;
    if (delay) { op->state = ENV_DELAY; op->delay = 1 << (delay + 8); }
    else op->state = ENV_ATTACK;
}

static HOT void UpdateEnvelope(OPERATOR *op) {
    switch (op->state) {
        case ENV_DELAY:
            op->delay -= SGU_BLOCK;
            if (op->delay <= 0) op->state = ENV_ATTACK;
            break;
        case ENV_ATTACK:
            if (op->instantAttack) { op->env = 0; op->state = ENV_DECAY; break; }
            if (op->rate[0] == 0) break;
            op->env -= (int32_t)(((int64_t)rateTable[op->rate[0]] * (int32_t)(37 * ((op->env >> ATT_SHIFT) + 128))) >> 10) + 1;
            if (op->env <= 0) { op->env = 0; op->state = ENV_DECAY; }
            break;
        case ENV_DECAY:
            op->env += rateTable[op->rate[1]];
            if (op->env >= op->decayTarget) { op->env = op->decayTarget; op->state = ENV_SUSTAIN; }
            break;
        case ENV_SUSTAIN:
            op->env += rateTable[op->rate[2]];
            if (op->env > (ATT_MAX << ATT_SHIFT)) op->env = ATT_MAX << ATT_SHIFT;
            break;
        case ENV_RELEASE:
            op->env += rateTable[op->rate[3]];
            if (op->env >= (ATT_MAX << ATT_SHIFT)) { op->env = ATT_MAX << ATT_SHIFT; op->state = ENV_OFF; }
            break;
    }
}

static HOT void UpdateGains(CHANNEL *ch,uint8_t *r) {                                 // VOL / 128 x linear balance PAN
    int vol = (int8_t)r[R_VOL];
    int pan = (int8_t)r[R_PAN];
    ch->gainL = vol * (128 - (pan > 0 ? pan : 0));
    ch->gainR = vol * (128 + (pan < 0 ? pan : 0));
}

static void Decode(CHANNEL *ch,uint8_t *r) {                                       // registers -> OPERATOR fields
    uint32_t freq = r[R_FREQ_LO] | (r[R_FREQ_HI] << 8);
    int kc = KeyCode(freq);
    for (int o = 0; o < SGU_OPERATORS; o++) {
        OPERATOR *op = &ch->op[o];
        uint8_t *opr = r + o * 8;
        uint8_t next6 = (o < SGU_OPERATORS - 1) ? opr[8 + 6] : 0;                  // the next operator's R6
        op->nextSync = (next6 & 0x20) != 0;
        op->feeds = (next6 & 0x1E) != 0;                                            // its MOD or RING uses this one
        int ksr = (opr[0] >> 4) & 3;
        int ksrAdd = ksr ? (kc >> (3 - ksr)) : 0;
        int ar = (opr[2] >> 4) | ((opr[7] & 0x10) ? 0x10 : 0);
        int dr = (opr[2] & 15) | ((opr[7] & 0x08) ? 0x10 : 0);
        int sl = opr[3] >> 4;
        int raw[4] = { ar,dr,opr[4] & 31,(opr[3] & 15) * 2 + 1 };
        for (int i = 0; i < 4; i++) {                                               // effective rate 2 x rate + KSR (0 stays 0)
            int e = raw[i] == 0 ? 0 : 2 * raw[i] + ksrAdd;
            op->rate[i] = (uint8_t)(e > 63 ? 63 : e);
        }
        op->instantAttack = (ar == 31);
        op->decayTarget = (sl == 15 ? ATT_MAX : sl * 32) << ATT_SHIFT;              // 3dB a step
        //
        //      Frequency : the channel's, times MUL, detuned ; or fixed. Vibrato is added each tick.
        //
        int mul = opr[0] & 15;
        int dt = opr[4] >> 5;
        uint32_t inc;
        op->vibDepth = 0;
        if (opr[5] & 0x10) {                                                        // fixed frequency
            inc = (((uint32_t)fixedBase[mul] << dt) * 21333u) >> 2;                 // FREQ -> 32 bit phase at 48kHz
        } else {
            uint64_t inc64 = (uint64_t)((freq * 21333u) >> 2) * mulTimes2[mul] >> 1;
            inc = inc64 > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)inc64;
            int mag = dt & 3;
            if (mag) {
                int cents16 = (mag * 3 * 16 * (kc + 1)) >> 5;
                if (dt & 4) cents16 = -cents16;
                int64_t n = (int64_t)inc + (((int64_t)(int32_t)(inc >> 1) * (cents16 * 9697)) >> 27);
                inc = n < 0 ? 0 : (n > 0xFFFFFFFFll ? 0xFFFFFFFFu : (uint32_t)n);
            }
            if (opr[0] & 0x40) op->vibDepth = (opr[6] & 0x40) ? 216 : 108;          // +-13.5 / 6.75 cents
        }
        op->baseInc = inc;
        //
        //      Level : TL + KSL ; tremolo is added each tick.
        //
        int att = ((opr[1] & 0x3F) | ((opr[6] & 1) << 6)) * 8;
        int ksl = opr[1] >> 6;
        if (ksl && kc > 8) {
            static const uint8_t kslPerOctave[4] = { 0,16,32,64 };                  // 0, 1.5, 3, 6 dB (0.09375 dB units)
            att += (kslPerOctave[ksl] * (kc - 8)) >> 1;
        }
        op->staticAtt = (int16_t)att;
        op->tremDepth = (opr[0] & 0x80) ? ((opr[6] & 0x80) ? 51 : 13) : 0;          // 4.8 / 1.2 dB
        //
        //      What the per sample work needs.
        //
        int out = opr[7] >> 5,mod = (opr[6] >> 1) & 7;
        op->wave = opr[7] & 7;
        op->wpar = opr[5] & 15;
        op->plainSine = (op->wave <= 2 && op->wpar == 0);
        op->table = op->wave == 1 ? triangleTable : (op->wave == 2 ? sawTable : sineTable);
        op->heard = out != 0;
        op->outShift = out ? (int8_t)(7 - out) : -1;
        op->modShift = mod ? (uint8_t)((o == 0 ? 11 : 12) + mod) : 0;
        op->sync = (o > 0) && (opr[6] & 0x20);
        op->ring = (o > 0) && (opr[6] & 0x10);
    }
    UpdateGains(ch,r);
    ch->dirty = false;
}

static HOT void SlowUpdate(int c) {
    CHANNEL *ch = &chan[c];
    uint8_t *r = regs[c];
    uint8_t f0 = r[R_FLAGS0];
    bool gate = (f0 & F0_GATE) != 0;
    //
    //      GATE and TRIG.
    //
    if (f0 & F0_TRIG) {
        r[R_FLAGS0] = f0 & ~F0_TRIG;
        for (int o = 0; o < SGU_OPERATORS; o++) TriggerEnvelope(&ch->op[o],r + o * 8,gate);
        ch->pcmPlaying = gate;
        ch->pcmPos = (uint32_t)(r[R_PCMPOS_LO] | (r[R_PCMPOS_HI] << 8)) << 16;
    } else if (gate && !ch->gate) {
        for (int o = 0; o < SGU_OPERATORS; o++) {
            if (ch->op[o].state == ENV_RELEASE || ch->op[o].state == ENV_OFF) ch->op[o].state = ENV_ATTACK;
        }
        ch->pcmPlaying = true;
    } else if (!gate && ch->gate) {
        for (int o = 0; o < SGU_OPERATORS; o++) {
            if (ch->op[o].state != ENV_OFF) ch->op[o].state = ENV_RELEASE;
        }
        ch->pcmPlaying = false;
    }
    ch->gate = gate;
    //
    //      Pitch, envelopes and gains.
    //
    if (ch->dirty) Decode(ch,r);
    int pm = LFOValue((uint8_t)(lfoPhase >> 24),(r[R_LFOW] >> 2) & 3);
    int am = LFOValue((uint8_t)(lfoPhase >> 25),r[R_LFOW] & 3) + 128;               // 0..255
    bool idle = !((f0 & F0_PCM) && ch->pcmPlaying);
    for (int o = 0; o < SGU_OPERATORS; o++) {
        OPERATOR *op = &ch->op[o];
        op->gainFrom = op->gain;
        if (op->state == ENV_OFF) {                                                 // finished
            op->gain = 0;
            op->needed = op->nextSync || (op->gainFrom != 0 && (op->heard || op->feeds));
            op->inc = op->baseInc;
            continue;
        }
        UpdateEnvelope(op);
        if (op->state != ENV_OFF) idle = false;
        uint32_t inc = op->baseInc;
        if (op->vibDepth) {
            int cents16 = (pm * op->vibDepth) >> 7;
            int64_t n = (int64_t)inc + (((int64_t)(int32_t)(inc >> 1) * (cents16 * 9697)) >> 27);
            inc = n < 0 ? 0 : (n > 0xFFFFFFFFll ? 0xFFFFFFFFu : (uint32_t)n);
        }
        op->inc = inc;
        int att = (op->env >> ATT_SHIFT) + op->staticAtt;
        if (op->tremDepth) att += (am * op->tremDepth) >> 8;
        op->gain = (op->state == ENV_OFF) ? 0 : gainTable[att > ATT_MAX ? ATT_MAX : att];
        op->needed = ((op->gain | op->gainFrom) != 0 && (op->heard || op->feeds)) || op->nextSync;
    }
    if (idle) {                                                                     // nothing playing : let the filter
        ch->low = ch->low * 5 / 8;                                                  // die away, then stop
        ch->band = ch->band * 5 / 8;
        if (ch->low > -64 && ch->low < 64 && ch->band > -64 && ch->band < 64) {
            ch->low = ch->band = 0;
            ch->idle = true;
        }
    }
    //
    //      Phase reset requests and the filter reset.
    //
    if (r[R_FLAGS1] & F1_PHASERESET) {
        r[R_FLAGS1] &= ~F1_PHASERESET;
        for (int o = 0; o < SGU_OPERATORS; o++) ch->op[o].phase = 0;
    }
    if (r[R_FLAGS1] & F1_FILTERRESET) {
        r[R_FLAGS1] &= ~F1_FILTERRESET;
        ch->low = ch->band = 0;
    }
}

// *******************************************************************************************
//
//                                      Sweeps
//
// *******************************************************************************************

static HOT int SweepDue(CHANNEL *ch,uint8_t *r,int n,int base) {                 // steps due this block (SPEED samples each)
    uint32_t speed = r[base] | (r[base + 1] << 8);
    if (speed == 0) return 0;
    uint32_t count = ch->sweepCount[n] + SGU_BLOCK;
    int steps = 0;
    while (count >= speed) { count -= speed; steps++; }
    ch->sweepCount[n] = (uint16_t)count;
    return steps;
}

static HOT void Sweeps(int c) {
    CHANNEL *ch = &chan[c];
    uint8_t *r = regs[c];
    uint8_t f1 = r[R_FLAGS1];
    if (!(f1 & (F1_FREQSWEEP | F1_VOLSWEEP | F1_CUTSWEEP | F1_TIMERSYNC))) return;
    for (int n = (f1 & F1_FREQSWEEP) ? SweepDue(ch,r,0,R_SWF_SPD) : 0; n > 0; n--) {
        uint8_t amt = r[R_SWF_SPD + 2];
        uint32_t f = r[R_FREQ_LO] | (r[R_FREQ_HI] << 8);
        uint32_t bound = (uint32_t)r[R_SWF_SPD + 3] << 8;
        if (amt & 0x80) {
            f = f * (128 + (amt & 0x7F)) >> 7;
            if (f == (uint32_t)(r[R_FREQ_LO] | (r[R_FREQ_HI] << 8))) f++;            // always moves
            if (bound == 0) bound = 0xFFFF;
            if (f > bound) f = bound;
        } else {
            f = f * (255 - (amt & 0x7F)) >> 8;
            if (f < bound) f = bound;
        }
        r[R_FREQ_LO] = f & 0xFF; r[R_FREQ_HI] = f >> 8;
        ch->dirty = true;
    }
    for (int n = (f1 & F1_VOLSWEEP) ? SweepDue(ch,r,1,R_SWV_SPD) : 0; n > 0; n--) {
        uint8_t amt = r[R_SWV_SPD + 2];
        int bound = (int8_t)r[R_SWV_SPD + 3];
        int v = (int8_t)r[R_VOL];
        bool up = (amt & 0x20) != 0;
        v += up ? (amt & 0x1F) : -(amt & 0x1F);
        if (up ? v >= bound : v <= bound) {
            if (amt & 0x80) { v = bound; r[R_SWV_SPD + 2] ^= 0x20; }               // bounce : turn round
            else if (amt & 0x40) v = ch->volStart;                                  // loop : start again
            else v = bound;                                                         // one shot : stay
        }
        if (v > 127) v = 127;
        if (v < -128) v = -128;
        r[R_VOL] = (uint8_t)v;
        UpdateGains(ch,r);
    }
    for (int n = (f1 & F1_CUTSWEEP) ? SweepDue(ch,r,2,R_SWC_SPD) : 0; n > 0; n--) {
        uint8_t amt = r[R_SWC_SPD + 2];
        int32_t cut = r[R_CUT_LO] | (r[R_CUT_HI] << 8);
        int32_t bound = r[R_SWC_SPD + 3] << 8;
        if (amt & 0x80) {
            cut += (amt & 0x7F);
            if (bound == 0) bound = 0xFFFF;
            if (cut > bound) cut = bound;
        } else {
            cut = cut * (255 - (amt & 0x7F)) >> 8;
            if (cut < bound) cut = bound;
        }
        r[R_CUT_LO] = cut & 0xFF; r[R_CUT_HI] = cut >> 8;
    }
    if (f1 & F1_TIMERSYNC) {
        uint16_t period = r[R_RESTIMER_LO] | (r[R_RESTIMER_HI] << 8);
        if (period && (ch->resetCount += SGU_BLOCK) >= period) {
            ch->resetCount %= period;
            for (int o = 0; o < SGU_OPERATORS; o++) ch->op[o].phase = 0;
        }
    }
}

// *******************************************************************************************
//
//                                  The per sample work
//
// *******************************************************************************************

static HOT int32_t Waveform(OPERATOR *op,int wave,int wpar,uint32_t phase,uint32_t oldPhase,int duty) {
    uint32_t idx = phase >> 22;                                                     // 0-1023
    int32_t s;
    if (wave <= 2) {
        int variant = 0;
        if (wpar & 8) idx &= ~((1u << ((wpar & 7) + 1)) - 1);                       // stepped
        else variant = wpar & 7;
        if (wave == 0) s = sineTable[idx];
        else if (wave == 1) s = idx < 512 ? -32767 + (int32_t)idx * 128 : 32767 - ((int32_t)idx - 512) * 128;
        else s = ((int32_t)idx << 6) - 32768;
        if (variant >= 1 && variant <= 4) {
            uint32_t split = duty ? (uint32_t)(duty < 0 ? -duty : duty) * 8 : 512;
            bool before = idx < split;
            if ((variant == 1 && before) || (variant == 2 && !before)) s = 0;
            if ((variant == 3 && before) || (variant == 4 && !before)) s = -s;
        }
        return s;
    }
    switch (wave) {
        case 3: {                                                                   // pulse
            uint32_t w = wpar ? (uint32_t)wpar * 64 : (duty ? (uint32_t)(duty < 0 ? -duty : duty) * 8 : 512);
            bool low = (duty < 0 && !wpar) ? (idx >= 1024 - w) : (idx < w);
            return low ? -32767 : 32767;
        }
        case 4:                                                                     // Noise and periodic noise : the
        case 5: {                                                                   // register shifts right 6 times a
            if (((phase >> 8) * 6 >> 24) != ((oldPhase >> 8) * 6 >> 24)) {         // period (at most once a sample),
                uint32_t l = op->lfsr;                                              // as the X65's SGU-1 : a 6 bit
                if (wave == 4) {                                                    // sequence then repeats at the
                    l = (l >> 1) | (((l ^ (l >> 2) ^ (l >> 3) ^ (l >> 5)) & 1) << 31);   // note's pitch. Noise : 32
                } else {                                                            // bits, taps 0 2 3 5 into bit 31.
                    uint32_t fb = (uint32_t)__builtin_popcount(l & periodicTaps[wpar & 3]) & 1;
                    l = (l >> 1) | (fb << 5);                                       // Periodic : taps by WPAR into
                    if ((l & 0x3F) == 0 || (l & 0x3F) == 0x3F) l = 0x2A;            // bit 5 ; stuck at all 0 / all 1 :
                }                                                                   // restarted at $2A.
                op->lfsr = l;
            }
            return (op->lfsr & 1) ? 32767 : -32767;                                 // Bit 0, full scale.
        }
    }
    return 0;                                                                       // 6 : reserved (7 is done by the caller)
}

//
//      One operator over the block, into out[] ; prev[] is the operator before's output (or
//      NULL), wrap[] its phase wraps (for SYNC) and this one's are left in myWrap (or NULL).
//
static HOT void RenderOperator(OPERATOR *op,int o,uint8_t *r,const int32_t *prev,const uint8_t *prevWrap,
                               uint8_t *myWrap,int32_t *out) {
    uint32_t phase = op->phase,inc = op->inc;
    int32_t g = op->gainFrom << 8;                                                  // Q23, ramped
    int32_t dg = ((op->gain - op->gainFrom) << 8) / SGU_BLOCK;
    int shift = op->modShift;
    const int16_t *table = op->table;
    bool fast = op->plainSine && !op->ring && !op->sync && !myWrap;
    if (fast && shift && o == 0) {                                                  // feedback
        int32_t last = op->out,before = op->lastOut;
        for (int i = 0; i < SGU_BLOCK; i++) {
            phase += inc;
            int32_t v = (table[(phase + ((uint32_t)((last + before) >> 1) << shift)) >> 22] * (g >> 8)) >> 15;
            g += dg;
            before = last;
            last = v;
            out[i] = v;
        }
    } else if (fast && (!shift || !prev)) {                                         // the common case : unmodulated
        for (int i = 0; i < SGU_BLOCK; i++) {
            phase += inc;
            out[i] = (table[phase >> 22] * (g >> 8)) >> 15;
            g += dg;
        }
    } else if (fast) {                                                              // modulated by the operator before
        for (int i = 0; i < SGU_BLOCK; i++) {
            phase += inc;
            out[i] = (table[(phase + ((uint32_t)prev[i] << shift)) >> 22] * (g >> 8)) >> 15;
            g += dg;
        }
    } else {                                                                        // everything else, a sample at a time
        int duty = (int8_t)r[R_DUTY];
        uint16_t pcmBase = (uint16_t)(r[R_PCMRST_LO] | (r[R_PCMRST_HI] << 8));
        int32_t last = op->out,before = op->lastOut;
        for (int i = 0; i < SGU_BLOCK; i++) {
            if (op->sync && prevWrap && prevWrap[i]) phase = 0;                    // hard sync
            uint32_t old = phase;
            phase += inc;
            if (myWrap) myWrap[i] = phase < old;
            uint32_t p = phase;
            if (shift) {
                if (o == 0) p += (uint32_t)(((last + before) >> 1) << shift);      // feedback
                else if (prev) p += (uint32_t)prev[i] << shift;                     // the operator before
            }
            int32_t v;
            if (op->plainSine) v = table[p >> 22];
            else if (op->wave == 7) v = (int8_t)pcm[(uint16_t)(pcmBase + (p >> 22))] << 8;
            else v = Waveform(op,op->wave,op->wpar,p,old,duty);
            if (op->ring && prev && prev[i] < 0) v = -v;                            // ring
            v = (v * (g >> 8)) >> 15;
            g += dg;
            before = last;
            last = v;
            out[i] = v;
        }
    }
    op->phase = phase;
    op->lastOut = SGU_BLOCK > 1 ? out[SGU_BLOCK - 2] : op->out;
    op->out = out[SGU_BLOCK - 1];
}

static HOT void RenderOperators(CHANNEL *ch,uint8_t *r,int32_t *mix) {
    int32_t buf[2][SGU_BLOCK];
    uint8_t wrap[2][SGU_BLOCK];
    const int32_t *prev = NULL;
    const uint8_t *prevWrap = NULL;
    memset(mix,0,sizeof(int32_t) * SGU_BLOCK);
    for (int o = 0; o < SGU_OPERATORS; o++) {
        OPERATOR *op = &ch->op[o];
        if (!op->needed) {                                                          // silent and feeds nothing
            op->out = op->lastOut = 0;
            prev = NULL; prevWrap = NULL;
            continue;
        }
        int32_t *out = buf[o & 1];
        uint8_t *myWrap = op->nextSync ? wrap[o & 1] : NULL;
        RenderOperator(op,o,r,prev,prevWrap,myWrap,out);
        if (op->outShift >= 0) {
            int sh = op->outShift;
            for (int i = 0; i < SGU_BLOCK; i++) mix[i] += out[i] >> sh;
        }
        prev = out; prevWrap = myWrap;
    }
    for (int i = 0; i < SGU_BLOCK; i++) mix[i] >>= 3;
}

static HOT void RenderChannel(int c,int32_t *left,int32_t *right) {
    CHANNEL *ch = &chan[c];
    uint8_t *r = regs[c];
    uint8_t f0 = r[R_FLAGS0];
    int32_t *src = ch->srcBlock[parity];
    if (f0 & F0_PCM) {                                                              // PCM playback
        memset(src,0,sizeof(int32_t) * SGU_BLOCK);
        if (ch->pcmPlaying) {
            uint32_t step = (uint32_t)(r[R_FREQ_LO] | (r[R_FREQ_HI] << 8)) * 2;    // 48000 x FREQ / 32768,
            if (step > 0x10000) step = 0x10000;                                     // no faster than 1:1
            uint32_t end = r[R_PCMEND_LO] | (r[R_PCMEND_HI] << 8);
            for (int i = 0; i < SGU_BLOCK && ch->pcmPlaying; i++) {
                src[i] = (int8_t)pcm[(ch->pcmPos >> 16) & 0xFFFF] << 5;             // as a full operator
                ch->pcmPos += step;
                if ((ch->pcmPos >> 16) >= end || (ch->pcmPos >> 16) > 0xFFFF) {
                    if (r[R_FLAGS1] & F1_PCMLOOP) ch->pcmPos = (uint32_t)(r[R_PCMRST_LO] | (r[R_PCMRST_HI] << 8)) << 16;
                    else ch->pcmPlaying = false;
                }
            }
            r[R_PCMPOS_LO] = (ch->pcmPos >> 16) & 0xFF;
            r[R_PCMPOS_HI] = (ch->pcmPos >> 24) & 0xFF;
        }
    } else {
        RenderOperators(ch,r,src);
    }
    if (f0 & F0_RINGMOD) {                                                          // by the next channel's last block
        const int32_t *by = chan[c == SGU_CHANNELS - 1 ? 0 : c + 1].srcBlock[parity ^ 1];
        for (int i = 0; i < SGU_BLOCK; i++) src[i] = (src[i] * by[i]) >> 15;
    }
    ch->src = src[SGU_BLOCK - 1];
    int32_t gl = ch->gainL,gr = ch->gainR;
    if (f0 & (F0_LOW | F0_HIGH | F0_BAND)) {                                        // Chamberlin state variable
        int32_t f = (int32_t)(((r[R_CUT_LO] | (r[R_CUT_HI] << 8)) * 50200) >> 15);  // Q15, 2 sin(pi fc/fs), fc about CUTOFF / 2.8 Hz
        if (f > 31130) f = 31130;                                                   // 0.95 : stays stable
        int32_t q = 39322 - r[R_RESON] * 170;                                       // Q15 damping, 1.2 .. 0.025
        if (q < 800) q = 800;
        int32_t low = ch->low,band = ch->band;
        bool wantLow = f0 & F0_LOW,wantHigh = f0 & F0_HIGH,wantBand = f0 & F0_BAND;
        for (int i = 0; i < SGU_BLOCK; i++) {
            low += (int32_t)(((int64_t)f * band) >> 15);
            int32_t high = src[i] - low - (int32_t)(((int64_t)q * band) >> 15);
            band += (int32_t)(((int64_t)f * high) >> 15);
            if (low > 0x3FFFFF) low = 0x3FFFFF;
            if (low < -0x3FFFFF) low = -0x3FFFFF;
            if (band > 0x3FFFFF) band = 0x3FFFFF;
            if (band < -0x3FFFFF) band = -0x3FFFFF;
            int32_t s = (wantLow ? low : 0) + (wantHigh ? high : 0) + (wantBand ? band : 0);
            left[i] += (s * gl) >> 14;
            right[i] += (s * gr) >> 14;
        }
        ch->low = low; ch->band = band;
    } else {
        for (int i = 0; i < SGU_BLOCK; i++) {
            left[i] += (src[i] * gl) >> 14;
            right[i] += (src[i] * gr) >> 14;
        }
    }
}

// *******************************************************************************************
//
//                                  A block, in parts
//
// *******************************************************************************************

/**
 * @brief      Start a block : the LFO.
 */
HOT void SGUBeginBlock(void) {
    uint32_t old = lfoPhase;
    lfoPhase += (uint32_t)SGU_BLOCK << 19;                                          // 5.86Hz (AM : half that)
    if ((lfoPhase ^ old) & 0x80000000u) lfoNoise = (int8_t)((sampleCount * 1103515245u + 12345u) >> 16);
    parity ^= 1;
}

/**
 * @brief      Channels first .. last-1 of this block, added into left[] and right[]
 *             (SGU_BLOCK each). Different ranges may be done on different cores at once.
 */
HOT void SGURenderBlock(int first,int last,int32_t *left,int32_t *right) {
    for (int c = first; c < last; c++) {
        Sweeps(c);
        if (!chan[c].idle) SlowUpdate(c);
        if (chan[c].idle) {
            chan[c].src = 0;
            memset(chan[c].srcBlock[parity],0,sizeof(int32_t) * SGU_BLOCK);
            continue;
        }
        RenderChannel(c,left,right);
    }
}

static inline int32_t DCDecay(int32_t y) {                                         // towards 0, so it reaches 0
    return y >= 0 ? (int32_t)(((int64_t)y * dcAlpha) >> 16) : -(int32_t)(((int64_t)-y * dcAlpha) >> 16);
}

/**
 * @brief      End a block : the channels' sums in, SGU_BLOCK stereo samples (left, right) out.
 */
HOT void SGUEndBlock(const int32_t *left,const int32_t *right,int16_t *out) {
    int32_t master = service[S_MASTERVOL];                                          // (the X65's emulator scales by
                                                                                    // it : 255 = twice, 0 = silent)
    for (int i = 0; i < SGU_BLOCK; i++) {
        dcOutL = left[i] - dcInL + DCDecay(dcOutL); dcInL = left[i];
        dcOutR = right[i] - dcInR + DCDecay(dcOutR); dcInR = right[i];
        int32_t l = (dcOutL * master) >> 7,r = (dcOutR * master) >> 7;            // MASTER_VOL : 128 = as made
        if (l > 32767 || l < -32768 || r > 32767 || r < -32768) service[S_STATUS] |= 1;
        out[i * 2] = (int16_t)(l > 32767 ? 32767 : (l < -32768 ? -32768 : l));
        out[i * 2 + 1] = (int16_t)(r > 32767 ? 32767 : (r < -32768 ? -32768 : r));
    }
    sampleCount += SGU_BLOCK;
}

/**
 * @brief      A whole block on this core.
 */
HOT void SGUGetBlock(int16_t *out) {
    int32_t left[SGU_BLOCK],right[SGU_BLOCK];
    memset(left,0,sizeof(left));
    memset(right,0,sizeof(right));
    SGUBeginBlock();
    SGURenderBlock(0,SGU_CHANNELS,left,right);
    SGUEndBlock(left,right,out);
}

/**
 * @brief      The next 48kHz stereo sample (a block is made when the last is used up).
 */
static int16_t sampleBuffer[SGU_BLOCK * 2];
static int sampleNext = SGU_BLOCK;

void SGUGetSample(int16_t *left,int16_t *right) {
    if (sampleNext == SGU_BLOCK) { SGUGetBlock(sampleBuffer); sampleNext = 0; }
    *left = sampleBuffer[sampleNext * 2];
    *right = sampleBuffer[sampleNext * 2 + 1];
    sampleNext++;
}

static void FlushSamples(void) {
    sampleNext = SGU_BLOCK;
}
