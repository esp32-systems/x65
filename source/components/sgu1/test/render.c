// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      render.c
//      Purpose :   Renders the X65 Book's example patches (chapter 12, Appendix G), and a
//                  short tune using all nine channels, to WAV files to listen to.
//      Date :      21st December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sgu1_module.h"

static int16_t *audio = NULL;
static int samples = 0,capacity = 0;

static void Reg(int offset,int v) { SGUWrite((uint8_t)offset,(uint8_t)v); }
static void Select(int ch) { Reg(0x3F,ch); }
static void Freq(int f) { Reg(0x20,f & 0xFF); Reg(0x21,(f >> 8) & 0xFF); }
static int NoteFreq(int midi) { return (int)lrint(440.0 * pow(2.0,(midi - 69) / 12.0) * 16777216.0 / 1e6); }

static void Play(double seconds) {
    int n = (int)(seconds * SGU_RATE);
    if (samples + n > capacity) {
        capacity = (samples + n) * 2;
        audio = realloc(audio,capacity * 2 * sizeof(int16_t));
    }
    for (int i = 0; i < n; i++) {
        SGUGetSample(&audio[(samples + i) * 2],&audio[(samples + i) * 2 + 1]);
    }
    samples += n;
}

static void Save(const char *dir,const char *name) {
    char path[512];
    snprintf(path,sizeof(path),"%s/%s.wav",dir,name);
    FILE *f = fopen(path,"wb");
    if (f == NULL) { perror(path); exit(1); }
    uint32_t data = samples * 4,rate = SGU_RATE,byteRate = SGU_RATE * 4,size = 36 + data;
    uint16_t pcmFormat = 1,channels = 2,align = 4,bits = 16;
    uint32_t fmtSize = 16;
    fwrite("RIFF",1,4,f); fwrite(&size,4,1,f); fwrite("WAVEfmt ",1,8,f);
    fwrite(&fmtSize,4,1,f); fwrite(&pcmFormat,2,1,f); fwrite(&channels,2,1,f);
    fwrite(&rate,4,1,f); fwrite(&byteRate,4,1,f); fwrite(&align,2,1,f); fwrite(&bits,2,1,f);
    fwrite("data",1,4,f); fwrite(&data,4,1,f);
    fwrite(audio,4,samples,f);
    fclose(f);
    int peak = 0;
    for (int i = 0; i < samples * 2; i++) if (abs(audio[i]) > peak) peak = abs(audio[i]);
    printf("%-28s %5.1fs  peak %5d\n",path,(double)samples / SGU_RATE,peak);
    samples = 0;
}

//
//      Chapter 12's two operator patch : op 0 modulates op 1 (MOD 7), op 1 is heard (OUT 7).
//
static void TwoOpPatch(int ch,int ar,int dr,int sl,int sr,int rr,int modTL) {
    Select(ch);
    int r2 = ((ar & 15) << 4) | (dr & 15),r7 = ((ar & 16) ? 0x10 : 0) | ((dr & 16) ? 0x08 : 0);
    Reg(0x00,0x01); Reg(0x01,modTL); Reg(0x02,r2); Reg(0x03,(sl << 4) | (rr & 15)); Reg(0x04,sr); Reg(0x05,0); Reg(0x06,0); Reg(0x07,r7);
    Reg(0x08,0x01); Reg(0x09,0); Reg(0x0A,r2); Reg(0x0B,(sl << 4) | (rr & 15)); Reg(0x0C,sr); Reg(0x0D,0); Reg(0x0E,0x0E); Reg(0x0F,0xE0 | r7);
    Reg(0x17,0); Reg(0x1F,0);
    Reg(0x22,0x40); Reg(0x23,0);
}

static void NoteOn(int ch,int midi) { Select(ch); Freq(NoteFreq(midi)); Reg(0x24,(SGURead(0x24) & 0xFC) | 0x03); }
static void NoteOff(int ch) { Select(ch); Reg(0x24,SGURead(0x24) & 0xFC); }

int main(int argc,char *argv[]) {
    const char *dir = argc > 1 ? argv[1] : ".";
    //
    //      1 : the two operator A4 patch exactly as chapter 12 gives it, then legato to B4.
    //
    SGUReset();
    Select(0);
    Reg(0x00,0x01); Reg(0x01,0x18); Reg(0x02,0xE1); Reg(0x03,0x07); Reg(0x04,0); Reg(0x05,0); Reg(0x06,0); Reg(0x07,0);
    Reg(0x08,0x01); Reg(0x09,0); Reg(0x0A,0xF1); Reg(0x0B,0x07); Reg(0x0C,0); Reg(0x0D,0); Reg(0x0E,0x0E); Reg(0x0F,0xE0);
    Freq(7382); Reg(0x22,0x40); Reg(0x23,0); Reg(0x24,0x03);
    Play(1.0);
    Freq(8286);                                                                     // legato : FLAGS0 unchanged
    Play(1.0);
    Reg(0x24,0x00);
    Play(1.0);
    Save(dir,"1_two_op_a4");
    //
    //      2 : chapter 12's filter : CUTOFF 4000, RESON 120, low pass, on a saw.
    //
    SGUReset();
    Select(0);
    Reg(0x00,0x01); Reg(0x02,0xF0); Reg(0x03,0x07); Reg(0x07,0xF2);                 // saw, AR 31, OUT 7
    Reg(0x17,0); Reg(0x1F,0); Reg(0x0F,0);
    Freq(NoteFreq(45)); Reg(0x22,0x40);
    Reg(0x24,0x03); Play(1.0); Reg(0x24,0x00); Play(0.3);
    Reg(0x26,4000 & 0xFF); Reg(0x27,4000 >> 8); Reg(0x29,120);
    Reg(0x24,0x23); Play(1.0); Reg(0x24,0x20); Play(0.5);
    Save(dir,"2_filter");
    //
    //      3 : chapter 12's cutoff sweep : SPEED 200, AMT %10001000 (up, 8), BOUND $E0.
    //
    SGUReset();
    Select(0);
    Reg(0x00,0x01); Reg(0x02,0xF0); Reg(0x03,0x07); Reg(0x07,0xF2);
    Reg(0x17,0); Reg(0x1F,0); Reg(0x0F,0);
    Freq(NoteFreq(40)); Reg(0x22,0x40);
    Reg(0x26,0x00); Reg(0x27,0x08); Reg(0x29,160);
    Reg(0x38,200); Reg(0x39,0); Reg(0x3A,0x88); Reg(0x3B,0xE0);
    Reg(0x25,0x40);
    Reg(0x24,0x23); Play(3.0); Reg(0x24,0x20); Play(0.5);
    Save(dir,"3_cutoff_sweep");
    //
    //      4 : chapter 12's starting envelopes, each on a short phrase.
    //
    static const int env[4][5] = {                                                  // AR DR SL SR RR
        { 31,14,0,0,15 },                                                           // percussion
        { 10,4,12,2,8 },                                                            // pad
        { 31,4,0,0,7 },                                                             // pluck
        { 31,2,0,4,10 } };                                                          // bell
    static const int phrase[] = { 60,64,67,72,67,64 };
    SGUReset();
    for (int e = 0; e < 4; e++) {
        TwoOpPatch(0,env[e][0],env[e][1],env[e][2],env[e][3],env[e][4],e == 3 ? 8 : 24);
        if (e == 3) { Reg(0x00,0x07); }                                             // bell : modulator x7
        for (int n = 0; n < 6; n++) {
            NoteOn(0,phrase[n]);
            Play(e == 1 ? 0.5 : 0.25);
            NoteOff(0);
            Play(0.05);
        }
        Play(0.8);
    }
    Save(dir,"4_envelopes");
    //
    //      5 : all nine channels : bass, three chord voices, lead with vibrato, two noise drums,
    //      a filtered pad and a bell counter melody.
    //
    SGUReset();
    TwoOpPatch(0,31,6,4,2,8,20);                                                    // bass
    Select(0); Reg(0x08,0x00);                                                      // carrier x0.5
    for (int c = 1; c <= 3; c++) {                                                  // chords
        TwoOpPatch(c,24,3,6,1,6,36); Select(c); Reg(0x22,0x20); Reg(0x23,(c - 2) * 50);
    }
    TwoOpPatch(4,28,2,2,1,7,28);                                                    // lead, vibrato
    Select(4); Reg(0x08,0x41); Reg(0x0E,0x4E); Reg(0x22,0x30);
    for (int c = 5; c <= 6; c++) {                                                  // drums : noise / periodic noise
        Select(c);
        Reg(0x00,0x01); Reg(0x02,0xFE); Reg(0x03,0x0F); Reg(0x07,0xF0 | (c == 5 ? 4 : 5));
        Reg(0x0F,0); Reg(0x17,0); Reg(0x1F,0);
        Reg(0x22,c == 5 ? 0x28 : 0x20); Reg(0x23,c == 5 ? 30 : -30);
    }
    TwoOpPatch(7,10,4,10,2,8,40);                                                   // pad, filtered
    Select(7); Reg(0x0F,0xE1); Reg(0x26,0x00); Reg(0x27,0x30); Reg(0x29,100); Reg(0x24,0x20); Reg(0x22,0x20);
    TwoOpPatch(8,31,2,0,4,10,8);                                                    // bell
    Select(8); Reg(0x00,0x07); Reg(0x22,0x18); Reg(0x23,40);
    static const int chords[4][3] = { { 60,64,67 },{ 57,60,64 },{ 53,57,60 },{ 55,59,62 } };
    static const int bass[4] = { 36,33,29,31 };
    static const int lead[16] = { 72,74,76,79, 76,74,72,69, 69,72,74,72, 71,74,79,77 };
    for (int bar = 0; bar < 8; bar++) {
        int b = bar & 3;
        for (int c = 0; c < 3; c++) NoteOn(1 + c,chords[b][c]);
        NoteOn(7,chords[b][0] - 12);
        for (int beat = 0; beat < 8; beat++) {
            if (beat % 2 == 0) NoteOn(0,bass[b] + (beat == 4 ? 12 : 0));
            if (beat % 2 == 0) NoteOn(4,lead[(bar * 4 + beat / 2) & 15]);
            if (beat == 0 || beat == 4) NoteOn(5,40);                               // "kick" : low noise
            if (beat == 2 || beat == 6) NoteOn(6,70);
            if (bar >= 4 && beat == 3) NoteOn(8,lead[(bar * 4 + 2) & 15] + 12);
            Play(0.15);
            if (beat % 2 == 1) NoteOff(0);
            NoteOff(5); NoteOff(6);
            Play(0.05);
        }
        for (int c = 1; c <= 3; c++) NoteOff(c);
        NoteOff(7);
    }
    NoteOff(4); NoteOff(8);
    Play(1.5);
    Save(dir,"5_tune");
    //
    //      6 : PCM : a drum sound made here, uploaded through the service port, played looped
    //      at two rates.
    //
    SGUReset();
    Select(0xFF);
    Reg(0x1E,0); Reg(0x1C,0); Reg(0x1D,0);
    int length = 12000;
    for (int i = 0; i < length; i++) {
        double t = (double)i / SGU_RATE;
        double v = sin(2 * M_PI * (60 + 120 * exp(-t * 30)) * t) * exp(-t * 12) * 110;
        Reg(0x1F,(uint8_t)(int8_t)lrint(v));
    }
    Select(0);
    Reg(0x2A,0); Reg(0x2B,0); Reg(0x2C,length & 0xFF); Reg(0x2D,length >> 8); Reg(0x2E,0); Reg(0x2F,0);
    Reg(0x22,0x7F); Reg(0x25,0x04);
    Freq(32768); Reg(0x24,0x0B); Play(1.0);
    Freq(49152); Reg(0x2A,0); Reg(0x2B,0); Reg(0x24,0x0B); Play(1.0);
    Reg(0x24,0x08); Play(0.3);
    Save(dir,"6_pcm");
    return 0;
}
