// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      c816_disassemble.c
//      Purpose :   65C816 disassembler, in lower case with its numbers in upper case
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include <stdio.h>
#include "cpu65816.h"

enum { IMP,ACC,IMM8,IMMM,IMMX,DP,DPX,DPY,DPI,DPXI,DPIY,DPIL,DPILY,SR,SRIY,ABS,ABSX,ABSY,IND,INDL,IAX,LONG,LONGX,REL,RELL,MOVE };

static const struct { const char *text;uint8_t length; } modes[] = {
    { "",1 },                        // IMP
    { " a",1 },                      // ACC
    { " #$%02X",2 },                 // IMM8
    { " #$%02X",2 },                 // IMMM
    { " #$%02X",2 },                 // IMMX
    { " $%02X",2 },                  // DP
    { " $%02X,x",2 },                // DPX
    { " $%02X,y",2 },                // DPY
    { " ($%02X)",2 },                // DPI
    { " ($%02X,x)",2 },              // DPXI
    { " ($%02X),y",2 },              // DPIY
    { " [$%02X]",2 },                // DPIL
    { " [$%02X],y",2 },              // DPILY
    { " $%02X,s",2 },                // SR
    { " ($%02X,s),y",2 },            // SRIY
    { " $%04X",3 },                  // ABS
    { " $%04X,x",3 },                // ABSX
    { " $%04X,y",3 },                // ABSY
    { " ($%04X)",3 },                // IND
    { " [$%04X]",3 },                // INDL
    { " ($%04X,x)",3 },              // IAX
    { " $%06X",4 },                  // LONG
    { " $%06X,x",4 },                // LONGX
    { " $%04X",2 },                  // REL
    { " $%04X",3 },                  // RELL
    { "",3 },                        // MOVE
};

static const struct { const char name[4];uint8_t mode; } ops[256] = {
    {"brk",IMM8},{"ora",DPXI},{"cop",IMM8},{"ora",SR},{"tsb",DP},{"ora",DP},{"asl",DP},{"ora",DPIL},
    {"php",IMP},{"ora",IMMM},{"asl",ACC},{"phd",IMP},{"tsb",ABS},{"ora",ABS},{"asl",ABS},{"ora",LONG},
    {"bpl",REL},{"ora",DPIY},{"ora",DPI},{"ora",SRIY},{"trb",DP},{"ora",DPX},{"asl",DPX},{"ora",DPILY},
    {"clc",IMP},{"ora",ABSY},{"inc",ACC},{"tcs",IMP},{"trb",ABS},{"ora",ABSX},{"asl",ABSX},{"ora",LONGX},
    {"jsr",ABS},{"and",DPXI},{"jsl",LONG},{"and",SR},{"bit",DP},{"and",DP},{"rol",DP},{"and",DPIL},
    {"plp",IMP},{"and",IMMM},{"rol",ACC},{"pld",IMP},{"bit",ABS},{"and",ABS},{"rol",ABS},{"and",LONG},
    {"bmi",REL},{"and",DPIY},{"and",DPI},{"and",SRIY},{"bit",DPX},{"and",DPX},{"rol",DPX},{"and",DPILY},
    {"sec",IMP},{"and",ABSY},{"dec",ACC},{"tsc",IMP},{"bit",ABSX},{"and",ABSX},{"rol",ABSX},{"and",LONGX},
    {"rti",IMP},{"eor",DPXI},{"wdm",IMM8},{"eor",SR},{"mvp",MOVE},{"eor",DP},{"lsr",DP},{"eor",DPIL},
    {"pha",IMP},{"eor",IMMM},{"lsr",ACC},{"phk",IMP},{"jmp",ABS},{"eor",ABS},{"lsr",ABS},{"eor",LONG},
    {"bvc",REL},{"eor",DPIY},{"eor",DPI},{"eor",SRIY},{"mvn",MOVE},{"eor",DPX},{"lsr",DPX},{"eor",DPILY},
    {"cli",IMP},{"eor",ABSY},{"phy",IMP},{"tcd",IMP},{"jml",LONG},{"eor",ABSX},{"lsr",ABSX},{"eor",LONGX},
    {"rts",IMP},{"adc",DPXI},{"per",RELL},{"adc",SR},{"stz",DP},{"adc",DP},{"ror",DP},{"adc",DPIL},
    {"pla",IMP},{"adc",IMMM},{"ror",ACC},{"rtl",IMP},{"jmp",IND},{"adc",ABS},{"ror",ABS},{"adc",LONG},
    {"bvs",REL},{"adc",DPIY},{"adc",DPI},{"adc",SRIY},{"stz",DPX},{"adc",DPX},{"ror",DPX},{"adc",DPILY},
    {"sei",IMP},{"adc",ABSY},{"ply",IMP},{"tdc",IMP},{"jmp",IAX},{"adc",ABSX},{"ror",ABSX},{"adc",LONGX},
    {"bra",REL},{"sta",DPXI},{"brl",RELL},{"sta",SR},{"sty",DP},{"sta",DP},{"stx",DP},{"sta",DPIL},
    {"dey",IMP},{"bit",IMMM},{"txa",IMP},{"phb",IMP},{"sty",ABS},{"sta",ABS},{"stx",ABS},{"sta",LONG},
    {"bcc",REL},{"sta",DPIY},{"sta",DPI},{"sta",SRIY},{"sty",DPX},{"sta",DPX},{"stx",DPY},{"sta",DPILY},
    {"tya",IMP},{"sta",ABSY},{"txs",IMP},{"txy",IMP},{"stz",ABS},{"sta",ABSX},{"stz",ABSX},{"sta",LONGX},
    {"ldy",IMMX},{"lda",DPXI},{"ldx",IMMX},{"lda",SR},{"ldy",DP},{"lda",DP},{"ldx",DP},{"lda",DPIL},
    {"tay",IMP},{"lda",IMMM},{"tax",IMP},{"plb",IMP},{"ldy",ABS},{"lda",ABS},{"ldx",ABS},{"lda",LONG},
    {"bcs",REL},{"lda",DPIY},{"lda",DPI},{"lda",SRIY},{"ldy",DPX},{"lda",DPX},{"ldx",DPY},{"lda",DPILY},
    {"clv",IMP},{"lda",ABSY},{"tsx",IMP},{"tyx",IMP},{"ldy",ABSX},{"lda",ABSX},{"ldx",ABSY},{"lda",LONGX},
    {"cpy",IMMX},{"cmp",DPXI},{"rep",IMM8},{"cmp",SR},{"cpy",DP},{"cmp",DP},{"dec",DP},{"cmp",DPIL},
    {"iny",IMP},{"cmp",IMMM},{"dex",IMP},{"wai",IMP},{"cpy",ABS},{"cmp",ABS},{"dec",ABS},{"cmp",LONG},
    {"bne",REL},{"cmp",DPIY},{"cmp",DPI},{"cmp",SRIY},{"pei",DPI},{"cmp",DPX},{"dec",DPX},{"cmp",DPILY},
    {"cld",IMP},{"cmp",ABSY},{"phx",IMP},{"stp",IMP},{"jml",INDL},{"cmp",ABSX},{"dec",ABSX},{"cmp",LONGX},
    {"cpx",IMMX},{"sbc",DPXI},{"sep",IMM8},{"sbc",SR},{"cpx",DP},{"sbc",DP},{"inc",DP},{"sbc",DPIL},
    {"inx",IMP},{"sbc",IMMM},{"nop",IMP},{"xba",IMP},{"cpx",ABS},{"sbc",ABS},{"inc",ABS},{"sbc",LONG},
    {"beq",REL},{"sbc",DPIY},{"sbc",DPI},{"sbc",SRIY},{"pea",ABS},{"sbc",DPX},{"inc",DPX},{"sbc",DPILY},
    {"sed",IMP},{"sbc",ABSY},{"plx",IMP},{"xce",IMP},{"jsr",IAX},{"sbc",ABSX},{"inc",ABSX},{"sbc",LONGX},
};

/**
 * @brief      Disassemble one instruction.
 *
 * @param[in]  address  Where it is
 * @param      flags    The status register then, for the sizes of immediate values : REP and SEP change it for the next
 * @param[in]  read     Reads memory (without side effects)
 * @param      buffer   The text (at least 20 characters)
 *
 * @return     Its length in bytes.
 */
int C816Disassemble(uint32_t address,int *flags,uint8_t (*read)(uint32_t),char *buffer) {
    #define BYTE(n) read((address & 0xFF0000) | ((address + (n)) & 0xFFFF))
    const uint8_t op = BYTE(0);
    const int mode = ops[op].mode;
    int length = modes[mode].length;
    const char *text = modes[mode].text;
    uint32_t value = 0;
    if ((mode == IMMM && !(*flags & C816_P_M)) || (mode == IMMX && !(*flags & C816_P_X))) { length = 3;text = " #$%04X"; }
    for (int i = 1;i < length;i++) value |= BYTE(i) << (i * 8 - 8);
    if (mode == REL) value = (address + 2 + (int8_t)value) & 0xFFFF;
    if (mode == RELL) value = (address + 3 + value) & 0xFFFF;
    if (op == 0xC2) *flags &= ~value;
    if (op == 0xE2) *flags |= value;
    const int n = snprintf(buffer,20,"%s",ops[op].name);
    if (mode == MOVE) snprintf(buffer + n,20 - n," $%02X,$%02X",(unsigned)(value >> 8),(unsigned)(value & 0xFF)); // From, to
    else snprintf(buffer + n,20 - n,text,(unsigned)value);
    return length;
}
