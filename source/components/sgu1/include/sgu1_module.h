// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      sgu1_module.h
//      Purpose :   SGU-1 : the X65's sound chip. Nine channels of four operator FM, with
//                  a filter, sweeps and PCM a channel, 48kHz stereo. Written from the X65
//                  Book (Appendix G, Appendix A, chapters 5 and 12) and the SGU-1 README's
//                  register table, to sound like the real chip rather than to match it
//                  bit for bit. documents/sgu1.md has the choices made where they are silent.
//      Date :      21st December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once
#include <stdint.h>
#include <stdbool.h>

#ifndef APIX
#define APIX
#endif

#define SGU_CHANNELS        (9)
#define SGU_OPERATORS       (4)
#define SGU_RATE            (48000)                                                 // Samples a second
#define SGU_PCM_SIZE        (0x10000)                                               // PCM memory, signed 8 bit

//
//      The CPU sees a 64 byte window ($FEC0-$FEFF on the X65) : offsets $00-$3E are the
//      channel chosen by offset $3F (CHANNEL_SELECT : $00-$08, or $FF for the service bank).
//
#define SGU_WINDOW          (64)
#define SGU_SELECT          (0x3F)
#define SGU_SERVICE         (0xFF)

APIX void SGUReset(void);                                                           // Power on.
APIX void SGUWrite(uint8_t offset,uint8_t data);                                    // A CPU write to the window (0-63).
APIX uint8_t SGURead(uint8_t offset);                                               // A CPU read of the window (0-63).
APIX void SGUGetSample(int16_t *left,int16_t *right);                               // The next 48kHz stereo sample.
//
//      Sound is made in blocks of SGU_BLOCK samples (half a millisecond) : SGUGetBlock makes
//      one, as interleaved left / right pairs. Or in parts, so the channels can be shared
//      between cores : SGUBeginBlock once, SGURenderBlock for ranges of channels (any core,
//      in parallel, each into its own zeroed left[] / right[]), then SGUEndBlock with their
//      sums. A register write takes effect at the next block.
//
#define SGU_BLOCK           (24)
APIX void SGUGetBlock(int16_t *out);                                                // SGU_BLOCK stereo samples.
void SGUBeginBlock(void);
void SGURenderBlock(int first,int last,int32_t *left,int32_t *right);              // Channels first..last-1, added in.
void SGUEndBlock(const int32_t *left,const int32_t *right,int16_t *out);
uint8_t *SGUGetPCMMemory(void);                                                     // The 64KB of PCM memory.
uint8_t SGUGetRegister(int channel,int offset);                                     // As written (or as changed by sweeps).
