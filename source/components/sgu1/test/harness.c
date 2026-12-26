// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      harness.c
//      Purpose :   Host checks of the SGU-1 emulation, against what the X65 Book says.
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

static int failures = 0,checks = 0;

#define CHECK(cond,...) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d : ",__FILE__,__LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void Select(int ch) { SGUWrite(0x3F,(uint8_t)ch); }
static void Reg(int offset,int v) { SGUWrite((uint8_t)offset,(uint8_t)v); }
static void Freq(int f) { Reg(0x20,f & 0xFF); Reg(0x21,f >> 8); }

//
//      One sine carrier on channel ch : AR 31, SL 0 (stays at full), RR given, OUT 7.
//
static void SineVoice(int ch,int freq,int mul,int rr) {
    Select(ch);
    Reg(0x00,mul); Reg(0x01,0); Reg(0x02,0xF0); Reg(0x03,rr); Reg(0x04,0); Reg(0x05,0); Reg(0x06,0);
    Reg(0x07,0xE0 | 0x10);                                                          // OUT 7, AR msb (AR 31), sine
    for (int o = 1; o < 4; o++) Reg(o * 8 + 7,0);                                   // other operators off
    Freq(freq);
    Reg(0x22,0x40); Reg(0x23,0);
}

static void Fresh(void) { SGUReset();Select(0xFF);Reg(0x20,128);Select(0); }                // With its main volume as it is made, not 0

static void Render(int n,int16_t *left,int16_t *right) {
    for (int i = 0; i < n; i++) {
        int16_t l,r;
        SGUGetSample(&l,&r);
        if (left) left[i] = l;
        if (right) right[i] = r;
    }
}

static double Frequency(const int16_t *s,int n) {                                  // rising zero crossings
    int first = -1,last = -1,count = 0;
    for (int i = 1; i < n; i++) {
        if (s[i - 1] < 0 && s[i] >= 0) {
            if (first < 0) first = i; else count++;
            last = i;
        }
    }
    return count > 0 ? (double)count * SGU_RATE / (last - first) : 0;
}

static int Peak(const int16_t *s,int n) {
    int p = 0;
    for (int i = 0; i < n; i++) if (abs(s[i]) > p) p = abs(s[i]);
    return p;
}

static double RMS(const int16_t *s,int n) {
    double t = 0;
    for (int i = 0; i < n; i++) t += (double)s[i] * s[i];
    return sqrt(t / n);
}

static int16_t buffer[SGU_RATE * 2],buffer2[SGU_RATE * 2];

int main(void) {
    //
    //      Service bank.
    //
    Fresh();
    Select(0xFF);
    CHECK(SGURead(0) == 'S' && SGURead(1) == 'G' && SGURead(2) == 'U' && SGURead(3) == '1',"magic");
    CHECK(SGURead(4) == 1 && SGURead(5) == 0,"version 1.0");
    CHECK(SGURead(0x3F) == 0xFF,"select reads back");
    //
    //      Silence after reset.
    //
    Fresh();
    Render(4800,buffer,NULL);
    CHECK(Peak(buffer,4800) == 0,"silent after reset");
    //
    //      Pitch : FREQ 7382 is A4 (440Hz) ; MUL 2 doubles it ; B4 = 8286.
    //
    Fresh();
    SineVoice(0,7382,1,15);
    Reg(0x24,0x03);                                                                 // GATE + TRIG : note on
    Render(SGU_RATE,buffer,NULL);
    double f = Frequency(buffer + 4800,SGU_RATE - 4800);
    CHECK(fabs(f - 440.0) < 1.0,"A4 = 440Hz, got %.2f",f);
    CHECK(Peak(buffer + 4800,4800) > 1500,"A4 is loud enough (%d)",Peak(buffer + 4800,4800));
    Select(0);
    CHECK((SGURead(0x24) & 0x02) == 0,"TRIG clears itself");
    Reg(0x00,2);
    Render(SGU_RATE,buffer,NULL);
    f = Frequency(buffer + 4800,SGU_RATE - 4800);
    CHECK(fabs(f - 880.0) < 2.0,"MUL 2 = 880Hz, got %.2f",f);
    Reg(0x00,0);
    Render(SGU_RATE,buffer,NULL);
    f = Frequency(buffer + 4800,SGU_RATE - 4800);
    CHECK(fabs(f - 220.0) < 1.0,"MUL 0 = 220Hz, got %.2f",f);
    Reg(0x00,1); Freq(8286);
    Render(SGU_RATE,buffer,NULL);
    f = Frequency(buffer + 4800,SGU_RATE - 4800);
    CHECK(fabs(f - 493.9) < 1.0,"B4 = 493.9Hz, got %.2f",f);
    //
    //      Fixed frequency : MUL 15, DT 3 = 255 << 3 = 2040 -> 121.6Hz, whatever FREQ is.
    //
    Reg(0x00,15); Reg(0x04,3 << 5); Reg(0x05,0x10);
    Render(SGU_RATE,buffer,NULL);
    f = Frequency(buffer + 4800,SGU_RATE - 4800);
    CHECK(fabs(f - 2040 * 1e6 / 16777216.0) < 1.0,"fixed frequency 121.6Hz, got %.2f",f);
    Reg(0x04,0); Reg(0x05,0); Reg(0x00,1); Freq(7382);
    //
    //      Detune : DT 3 a little sharp, DT 7 a little flat.
    //
    Reg(0x04,3 << 5);
    Render(SGU_RATE,buffer,NULL);
    double up = Frequency(buffer + 4800,SGU_RATE - 4800);
    Reg(0x04,7 << 5);
    Render(SGU_RATE,buffer,NULL);
    double down = Frequency(buffer + 4800,SGU_RATE - 4800);
    CHECK(up > 440.2 && up < 443.0 && down < 439.8 && down > 437.0,"detune %.2f / %.2f",up,down);
    Reg(0x04,0);
    //
    //      Note off : RR 15 is silent quickly ; the channel then goes idle (exactly 0).
    //
    Reg(0x24,0x00);
    Render(SGU_RATE / 2,buffer,NULL);
    CHECK(Peak(buffer + SGU_RATE / 4,SGU_RATE / 4) == 0,"released to silence (%d)",Peak(buffer + SGU_RATE / 4,SGU_RATE / 4));
    //
    //      Note cut : TRIG without GATE silences at once.
    //
    Reg(0x24,0x03);
    Render(4800,NULL,NULL);
    Reg(0x03,0);                                                                    // RR 0 : would never release
    Reg(0x24,0x02);
    Render(480,NULL,NULL);
    Render(4800,buffer,NULL);
    CHECK(Peak(buffer,4800) == 0,"note cut is silent");
    //
    //      Envelope : slow attack rises, diagnostic reads see it.
    //
    Fresh();
    SineVoice(0,7382,1,15);
    Reg(0x02,0x40); Reg(0x07,0xF0);                                                 // AR 20
    Reg(0x25,0x80);                                                                 // DIAG
    Reg(0x24,0x03);
    Render(96,buffer,NULL);                                                         // 2ms in
    CHECK((SGURead(0x01) & 3) == 0,"diagnostic : attacking");
    CHECK(SGURead(0x00) < 255 && SGURead(0x00) > 0,"diagnostic : attenuation falling (%d)",SGURead(0x00));
    Render(4800,buffer,NULL);
    int early = Peak(buffer,96);
    int later = Peak(buffer + 3840,960);
    CHECK(early < later,"attack rises (%d then %d)",early,later);
    Reg(0x25,0x00);
    CHECK(SGURead(0x00) == 1,"diagnostic off : register reads back");
    //
    //      TL : 24 steps (18dB) quieter is about an eighth.
    //
    Fresh();
    SineVoice(0,7382,1,15);
    Reg(0x24,0x03);
    Render(9600,buffer,NULL);
    double loud = RMS(buffer + 4800,4800);
    Reg(0x01,24);
    Render(9600,buffer,NULL);
    double quiet = RMS(buffer + 4800,4800);
    CHECK(fabs(20 * log10(loud / quiet) - 18.0) < 1.0,"TL 24 = 18dB, got %.2f",20 * log10(loud / quiet));
    //
    //      VOL : 0 silent, negative inverts. PAN : -128 left only.
    //
    Reg(0x01,0);
    Reg(0x22,0);
    Render(4800,buffer,NULL);
    CHECK(Peak(buffer + 2400,2400) == 0,"VOL 0 is silent");
    Reg(0x22,0x40); Reg(0x23,0x80);
    Render(9600,buffer,buffer2);
    CHECK(Peak(buffer + 4800,4800) > 1000 && Peak(buffer2 + 4800,4800) < 20,"PAN -128 is left only");
    Reg(0x23,0);
    //
    //      FM : a modulator makes harmonics (more energy above the fundamental).
    //
    Fresh();
    SineVoice(0,7382,1,15);
    Reg(0x24,0x03);
    Render(9600,buffer,NULL);
    int plainCrossings = 0;
    for (int i = 4801; i < 9600; i++) if ((buffer[i - 1] < 0) != (buffer[i] < 0)) plainCrossings++;
    Reg(0x00,1); Reg(0x07,0x10);                                                    // op 0 : modulator, not heard
    Reg(0x08,1); Reg(0x0A,0xF0); Reg(0x0B,0x0F); Reg(0x0E,0x0E); Reg(0x0F,0xF0);   // op 1 : carrier, MOD 7
    Reg(0x24,0x03);
    Render(9600,buffer,NULL);
    int fmCrossings = 0;
    for (int i = 4801; i < 9600; i++) if ((buffer[i - 1] < 0) != (buffer[i] < 0)) fmCrossings++;
    CHECK(fmCrossings > plainCrossings * 2,"FM adds harmonics (%d / %d crossings)",fmCrossings,plainCrossings);
    //
    //      Filter : low pass at a low cutoff quietens a high note.
    //
    Fresh();
    SineVoice(0,7382 * 8,1,15);                                                     // 3520Hz
    Reg(0x24,0x03);
    Render(9600,buffer,NULL);
    double open = RMS(buffer + 4800,4800);
    Reg(0x26,4000 & 0xFF); Reg(0x27,4000 >> 8); Reg(0x29,0);                        // CUTOFF 4000
    Reg(0x24,0x21);                                                                 // low pass + GATE
    Render(9600,buffer,NULL);
    double filtered = RMS(buffer + 4800,4800);
    CHECK(filtered < open / 4,"low pass cuts 3.5kHz (%.0f -> %.0f)",open,filtered);
    Reg(0x24,0x41);                                                                 // high pass
    Render(9600,buffer,NULL);
    double highPass = RMS(buffer + 4800,4800);
    CHECK(highPass > open / 2,"high pass keeps 3.5kHz (%.0f -> %.0f)",open,highPass);
    //
    //      Sweeps : frequency up raises FREQ to BOUND << 8 ; volume down to BOUND.
    //
    Fresh();
    SineVoice(0,0x1000,1,15);
    Reg(0x30,10); Reg(0x31,0); Reg(0x32,0x88); Reg(0x33,0x30);                      // every 10, up 8/128, to $3000
    Reg(0x34,10); Reg(0x35,0); Reg(0x36,0x02); Reg(0x37,0x10);                      // every 10, down 2, to $10
    Reg(0x25,0x30);
    Reg(0x24,0x03);
    Render(4800,NULL,NULL);
    int fNow = SGURead(0x20) | (SGURead(0x21) << 8);
    CHECK(fNow == 0x3000,"frequency sweep stops at its bound ($%04X)",fNow);
    CHECK(SGURead(0x22) == 0x10,"volume sweep stops at its bound ($%02X)",SGURead(0x22));
    //
    //      PCM : uploaded through the service port, played at the native rate, stops at END.
    //
    Fresh();
    Select(0xFF);
    Reg(0x1E,0); Reg(0x1C,0); Reg(0x1D,0);
    for (int i = 0; i < 4800; i++) Reg(0x1F,(i / 24) & 1 ? 0x60 : 0xA0);            // 1kHz square, +-96
    CHECK(SGUGetPCMMemory()[24] == 0x60,"PCM upload");
    Select(1);
    Freq(32768);                                                                    // native rate
    Reg(0x2A,0); Reg(0x2B,0); Reg(0x2C,4800 & 0xFF); Reg(0x2D,4800 >> 8);
    Reg(0x22,0x7F);
    Reg(0x24,0x0B);                                                                 // PCM + TRIG + GATE
    Render(9600,buffer,NULL);
    f = Frequency(buffer + 480,3840);
    CHECK(fabs(f - 1000.0) < 20.0,"PCM plays at its rate (%.1fHz)",f);
    CHECK(Peak(buffer + 7200,2400) < 50,"PCM stops at END (%d)",Peak(buffer + 7200,2400));
    Reg(0x25,0x04); Reg(0x2E,0); Reg(0x2F,0);                                       // loop from 0
    Reg(0x2A,0); Reg(0x2B,0);
    Reg(0x24,0x0B);
    Render(14400,buffer,NULL);
    CHECK(Peak(buffer + 12000,2400) > 1000,"PCM loops (%d)",Peak(buffer + 12000,2400));
    //
    //      Clipping : every channel loud sets STATUS bit 0 ; reading clears it.
    //
    Fresh();
    for (int c = 0; c < SGU_CHANNELS; c++) { SineVoice(c,7382,1,15); Reg(0x22,0x7F); Reg(0x24,0x03); }
    Render(4800,NULL,NULL);
    Select(0xFF);
    CHECK((SGURead(0x10) & 1) == 1,"clip flag set");
    CHECK((SGURead(0x10) & 1) == 0,"clip flag cleared by reading");
    //
    //      CHIP_RESET $A1 : voices silent.
    //
    Reg(0x18,0xA1);
    Render(4800,buffer,NULL);
    CHECK(Peak(buffer + 2400,2400) < 50,"CHIP_RESET voices");
    //
    //      Two part render gives the same as the one call.
    //
    Fresh();
    for (int c = 0; c < SGU_CHANNELS; c++) { SineVoice(c,3000 + c * 700,1 + c % 3,15); Reg(0x24,0x03); }
    Render(4800,buffer,NULL);
    Fresh();
    for (int c = 0; c < SGU_CHANNELS; c++) { SineVoice(c,3000 + c * 700,1 + c % 3,15); Reg(0x24,0x03); }
    bool same = true;
    for (int i = 0; i < 4800; i += SGU_BLOCK) {                                     // 4800 is 200 blocks
        int32_t a[SGU_BLOCK] = { 0 },b[SGU_BLOCK] = { 0 },c[SGU_BLOCK] = { 0 },d[SGU_BLOCK] = { 0 };
        int32_t l[SGU_BLOCK],r[SGU_BLOCK];
        int16_t out[SGU_BLOCK * 2];
        SGUBeginBlock();
        SGURenderBlock(0,5,a,b);
        SGURenderBlock(5,SGU_CHANNELS,c,d);
        for (int j = 0; j < SGU_BLOCK; j++) { l[j] = a[j] + c[j]; r[j] = b[j] + d[j]; }
        SGUEndBlock(l,r,out);
        for (int j = 0; j < SGU_BLOCK; j++) if (out[j * 2] != buffer[i + j]) same = false;
    }
    CHECK(same,"split render matches");

    printf("%d checks, %d failed\n",checks,failures);
    return failures ? 1 : 0;
}
