// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      x65_cgia.c
//      Purpose :   The CGIA : four planes (display list backgrounds or sprites) over the
//                  backdrop, a line at a time, 384 colour indices. Written from the X65
//                  Book (chapters 4 and 11, Appendix A) ; documents/development/sources.md has the choices
//                  made where it is silent (some measured from the X65's emulator).
//      Date :      21st December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include <string.h>
#include "common_module.h"
#include "x65_module.h"

static uint8_t regs[128];                                                           // $FF00-$FF7F

//
//      Legacy : the CGIA before November 2025 (Shadow of the Beast, PetsciiRobots), taken up
//      when a display list draws a MODE4 / MODE5 row (only that CGIA has them). The backdrop
//      is $34 ; one bank for the backgrounds ($01) and one for the sprites ($02) ; plane
//      flags' pixel bits are bits 5-6 (multicolour only from MODE4 / MODE5) ; sprites : flags
//      width 0-2, multicolour 3, double 4, mirror x 5, mirror y 6, colours 1-3 at bytes 8-10,
//      x from the screen's left edge.
//
static bool legacy;
static bool isOld = false;                                                          // From the start (the menu)
void CGIASetOld(int on) { isOld = on != 0; }
int CGIAGetOld(void) { return isOld; }

#define MODE            regs[0x00]
#define INT_RASTER      (regs[0x18] | (regs[0x19] << 8))
#define INT_ENABLE      regs[0x1A]
#define INT_STATUS      regs[0x1B]
#define PLANES          regs[0x30]
#define ORDER           regs[0x31]
#define BACK_COLOR      (legacy ? regs[0x34] : regs[0x32])
#define BANK(p)         (legacy ? regs[(PLANES & (0x10 << (p))) ? 0x02 : 0x01] : regs[0x34 + (p)])
#define PREG(p)         (regs + 0x40 + 16 * (p))

#define INT_VBI         (0x80)
#define INT_DLI         (0x40)
#define INT_RSI         (0x20)

#define PF_TRANSPARENT  (0x01)                                                      // Plane flags (register 0)
#define PF_BORDER_TRANS (0x08)
#define PF_DOUBLE       (0x10)
#define PF_MULTI        (0x20)

//
//      A background plane, as its display list runs.
//
typedef struct {
    uint16_t ms,cs,bs,cg;                                                           // Memory, colour, background, character scans
    uint8_t instruction;                                                            // The row's : 0 nothing (blank lines)
    int rowLine,rowLines;                                                           // Line in the row, lines in it
    bool waitVBL;                                                                   // A JMP waits for the vertical blank
    int32_t u,v;                                                                    // Affine : the line's start
} PLANE;

//
//      A sprite slot : its descriptor, as loaded.
//
typedef struct {
    int16_t x,y;
    uint16_t lines;
    uint8_t flags;
    uint8_t colour[4];
    uint16_t data,next;
} SPRITE;

static PLANE plane[4];
static SPRITE sprite[4][8];
static uint8_t pending;                                                             // INT_STATUS bits not yet seen by the CPU

/**
 * @brief      The 24 orders of the planes (ORDER), as the X65 Book lists them : the first
 *             at the back.
 */
static const char *orders[24] = {
    "1234","1243","1423","4123","4132","1432","1342","1324","3124","3142","3412","4312",
    "4321","3421","3241","3214","2314","2341","2431","4231","4213","2413","2143","2134"
};

void CGIAReset(void) {
    memset(regs,0,sizeof(regs));
    memset(plane,0,sizeof(plane));
    memset(sprite,0,sizeof(sprite));
    pending = 0;
    legacy = isOld;
}

//
//      Reading a plane's bank.
//
static inline uint8_t M(int p,uint16_t a) { return mchMemory[(BANK(p) << 16) | a]; }

/**
 * @brief      Raise an interrupt source : the NMI follows if it is enabled.
 */
static void _Raise(uint8_t bit) {
    INT_STATUS |= bit;
    if (INT_ENABLE & bit) pending |= bit;
}

bool CGIAInterruptPending(void) {
    bool r = pending != 0;
    pending = 0;
    return r;
}

uint8_t CGIARead(int reg) {
    int line = MCHGetLine() < MCH_ROWS ? MCHGetLine() : 0;                                 // The blank reads 0 (measured).
    if (reg == 0x10) return line & 0xFF;
    if (reg == 0x11) return line >> 8;
    return regs[reg];
}

void CGIAWrite(int reg,uint8_t data) {
    if (reg == 0x1B) { INT_STATUS &= ~data;return; }                                // Acknowledge
    if (reg == 0x10 || reg == 0x11) return;
    regs[reg] = data;
}

/**
 * @brief      A sprite's descriptor (16 bytes at a), in today's form : an old CGIA's flags
 *             are moved to today's bits (width, double 3, bits per pixel - 1 4-5, mirror x 6,
 *             mirror y 7) and its colours 1-3 (bytes 8-10) to colour[1..3].
 */
static void _LoadSprite(int p,SPRITE *sp,uint16_t a) {
    sp->x = (int16_t)(M(p,a) | (M(p,a+1) << 8));
    sp->y = (int16_t)(M(p,a+2) | (M(p,a+3) << 8));
    sp->lines = M(p,a+4) | (M(p,a+5) << 8);
    sp->flags = M(p,a+6);
    for (int c = 0;c < 4;c++) sp->colour[c] = M(p,a+8+c);
    if (legacy) {
        uint8_t f = sp->flags;
        sp->flags = (f & 7) | ((f & 0x10) ? 0x08 : 0) | ((f & 0x08) ? 0x10 : 0) | ((f & 0x20) ? 0x40 : 0) | ((f & 0x40) ? 0x80 : 0);
        for (int c = 3;c > 0;c--) sp->colour[c] = sp->colour[c - 1];
    }
    sp->data = M(p,a+12) | (M(p,a+13) << 8);
    sp->next = M(p,a+14) | (M(p,a+15) << 8);
}

/**
 * @brief      A frame begins : the sprites' descriptors are read, the planes' lists go on.
 */
void CGIAStartFrame(void) {
    for (int p = 0;p < 4;p++) {
        uint16_t table = regs[0x38 + 2*p] | (regs[0x39 + 2*p] << 8);
        for (int s = 0;s < 8;s++) {
            SPRITE *sp = &sprite[p][s];
            _LoadSprite(p,sp,table + 16 * s);
        }
        plane[p].rowLine = plane[p].rowLines = 0;
    }
}

/**
 * @brief      The vertical blank : waiting display lists go on, the VBI.
 */
void CGIAVerticalBlank(void) {
    for (int p = 0;p < 4;p++) {
        if (!plane[p].waitVBL && !(PLANES & (0x10 << p))) {                        // A list that filled the screen :
            uint16_t dl = regs[0x38 + 2*p] | (regs[0x39 + 2*p] << 8);               // its closing jump (waiting for
            if ((M(p,dl) & 0x8F) == 0x82) {                                         // the blank) is taken now, not at
                uint16_t to = M(p,(uint16_t)(dl + 1)) | (M(p,(uint16_t)(dl + 2)) << 8);   // the top of the next
                regs[0x38 + 2*p] = to & 0xFF;regs[0x39 + 2*p] = to >> 8;            // frame (which it would blank).
            }
        }
        plane[p].waitVBL = false;
    }
    _Raise(INT_VBI);
}

/**
 * @brief      Run a plane's display list to its next row (or blank lines).
 */
static void _DisplayList(int p) {
    PLANE *pl = &plane[p];
    uint8_t *pr = PREG(p);
    uint16_t dl = regs[0x38 + 2*p] | (regs[0x39 + 2*p] << 8);
    pl->instruction = 0;pl->rowLines = 1;
    for (int guard = 0;guard < 64 && !pl->waitVBL;guard++) {
        uint8_t op = M(p,dl++);
        if (op & 0x08) {                                                            // A mode row
            if ((op & 0x0E) == 0x0C) legacy = true;                                 // MODE4 / MODE5 : the old CGIA
            pl->instruction = op;
            pl->rowLines = pr[2] + 1;
            if ((op & 0x07) == 7 && pl->rowLine == 0) {                             // Affine : start where u, v say
                pl->u = (int16_t)(pr[4] | (pr[5] << 8)) << 8;
                pl->v = (int16_t)(pr[6] | (pr[7] << 8)) << 8;
            }
            break;
        }
        switch (op & 0x07) {
            case 0:                                                                 // Blank lines : 1-16 (all four
                pl->instruction = 0;                                                // top bits ; $F0 is 16 lines,
                pl->rowLines = (op >> 4) + 1;                                       // no DLI, as the X65's emulator)
                goto done;
            case 2: {                                                               // Jump (waiting for the blank)
                uint16_t to = M(p,dl) | (M(p,(uint16_t)(dl+1)) << 8);
                dl = to;
                if (op & 0x80) { pl->waitVBL = true;goto done; }
                break;
            }
            case 3:                                                                 // Load scan pointers
                for (int b = 4;b < 8;b++) {
                    if (op & (1 << b)) {
                        uint16_t v = M(p,dl) | (M(p,(uint16_t)(dl+1)) << 8);dl += 2;
                        if (b == 4) pl->ms = v;
                        if (b == 5) pl->cs = v;
                        if (b == 6) pl->bs = v;
                        if (b == 7) pl->cg = v;
                    }
                }
                break;
            case 4:                                                                 // A plane register
                pr[op >> 4] = M(p,dl++);
                break;
            case 5: {                                                               // A pair of them
                int r = ((op >> 4) & 7) * 2;
                pr[r] = M(p,dl++);pr[r+1] = M(p,dl++);
                break;
            }
        }
    }
done:
    regs[0x38 + 2*p] = dl & 0xFF;regs[0x39 + 2*p] = dl >> 8;
}

//
//      Pixels out : put (index) at x, a plane's line being drawn into out[].
//
static uint8_t *out;
static bool isShown;                                                                // Or it only follows the lists

//
//      MODE6's colours aren't in the palette, so they are kept beside the line, which has DEEP where they show. A plane in front of it
//      only has to draw over that. (So one that uses colour $EA there is seen through.)
//
#define DEEP            (0xEA)
static MCHLINE *lineTo;
static int deepFrom,deepTo;
#define SCROLL_MAX      (64)                                                        // Fine scroll's reach, pixels
static uint8_t scrollLine[SCROLL_MAX + MCH_WIDTH + SCROLL_MAX + 64];                // (+ a cell or two past)
static inline void PUT(int x,uint8_t c) { if ((unsigned)x < MCH_WIDTH) out[x] = c; }

/**
 * @brief      The colour of a bitmap / text pixel value, as the depth steals bits.
 */
static inline int _Colour(uint8_t *pr,int v,int halfBright) {
    int c = pr[8 + (v & 7)];
    return halfBright ? c ^ 4 : c;
}

/**
 * @brief      Draw pixels : one (value v, 0 shows nothing if transparent), a cell of 8
 *             one bit pixels, a cell of 4 two bit pixels ; each pw (1 or 2) wide.
 */
static inline void _Pixel(uint8_t *o,uint8_t c,int v,int pw,bool transparent) {
    if (v == 0 && transparent) return;
    o[0] = c;
    if (pw == 2) o[1] = c;
}

static inline void _Cell1(uint8_t *o,uint8_t bits,uint8_t c0,uint8_t c1,int pw,bool transparent) {
    if (pw == 1) {
        if (!transparent) {
            o[0] = (bits & 0x80) ? c1 : c0;o[1] = (bits & 0x40) ? c1 : c0;
            o[2] = (bits & 0x20) ? c1 : c0;o[3] = (bits & 0x10) ? c1 : c0;
            o[4] = (bits & 0x08) ? c1 : c0;o[5] = (bits & 0x04) ? c1 : c0;
            o[6] = (bits & 0x02) ? c1 : c0;o[7] = (bits & 0x01) ? c1 : c0;
        } else {
            for (int b = 0;bits != 0;b++,bits <<= 1) if (bits & 0x80) o[b] = c1;
        }
        return;
    }
    for (int b = 0;b < 8;b++) {
        int v = (bits >> (7 - b)) & 1;
        if (v || !transparent) o[b*2] = o[b*2+1] = v ? c1 : c0;
    }
}

static inline void _Cell2(uint8_t *o,uint8_t bits,const uint8_t *cols,int pw,bool transparent) {
    for (int b = 0;b < 4;b++) {
        int v = (bits >> (6 - 2 * b)) & 3;
        if (v == 0 && transparent) continue;
        o[b * pw] = cols[v];
        if (pw == 2) o[b * pw + 1] = cols[v];
    }
}

/**
 * @brief      A background plane's line.
 */
static void KEEPINRAM(_BackgroundLine)(int p) {
    PLANE *pl = &plane[p];
    uint8_t *pr = PREG(p);
    if (pl->rowLine == 0) _DisplayList(p);
    uint8_t op = pl->instruction;
    int mode = op & 0x0F;
    uint8_t flags = pr[0] | (op & (PF_DOUBLE | PF_MULTI));
    int bpp = ((pr[0] >> 6) & 3) + 1;
    if (legacy) {                                                                   // The old CGIA : pixel bits 5-6,
        flags = pr[0] & ~(PF_MULTI | 0xC0);                                         // multicolour from the mode :
        bpp = ((pr[0] >> 5) & 3) + 1;                                               // MODE4 is MODE2 multicolour,
        if (mode == 0x0C) { mode = 0x0A;flags |= PF_MULTI; }                        // MODE5 is MODE3 multicolour.
        if (mode == 0x0D) { mode = 0x0B;flags |= PF_MULTI; }
    }
    bool transparent = (pr[0] & PF_TRANSPARENT) != 0;
    int border = pr[1] * 8;
    int left = border,right = MCH_WIDTH - border;
    bool multi = (flags & PF_MULTI) != 0;
    int cellWidth = (multi ? 4 : 8) * ((flags & PF_DOUBLE) ? 2 : 1);                // Multicolour : 4 pixels a cell
    int columns = (right - left) / cellWidth;
    int line = pl->rowLine;
    int stride = pr[3];

    uint8_t *mem = mchMemory + (BANK(p) << 16);                                        // The plane's bank
    #define MB(a) mem[(uint16_t)(a)]
    int offset = (mode >= 0x08 && mode <= 0x0B) ? (int8_t)pr[5] : 0;               // Coarse scroll : cells (reg 5)
    int scroll = (mode >= 0x08 && mode <= 0x0B) ? (int8_t)pr[4] : 0;               // Fine scroll (signed : $F9
    if (scroll < -SCROLL_MAX) scroll = -SCROLL_MAX;                                 // moves it 7 pixels left)
    if (scroll > SCROLL_MAX) scroll = SCROLL_MAX;
    int extra = 0;                                                                  // Cells drawn past the right
    uint8_t *lineOut = out;
    if (scroll != 0) {                                                              // Drawn into a wider scratch
        extra = (-scroll + cellWidth - 1) / cellWidth + 1;                          // line, shifted, then the window
        if (extra < 1) extra = 1;                                                   // between the borders is copied
        if (isShown) memcpy(scrollLine + SCROLL_MAX,out,MCH_WIDTH);                              // back (so what is underneath
        out = scrollLine + SCROLL_MAX;                                              // still shows through).
    }
    uint8_t *o = out + left + scroll;
    if (isShown && mode >= 8 && right > left) {
        int pw = (flags & PF_DOUBLE) ? 2 : 1;                                       // Pixel width
        int extraPixels = extra * cellWidth / pw;
        switch (mode) {
            case 0x08: {                                                            // MODE0 : text, palette
                for (int c = 0;c < columns + extra;c++,o += cellWidth) {
                    uint8_t code = MB(pl->ms + offset + c);
                    int pair = 0,glyph = code,hb = 0;
                    if (!multi) {
                        if (bpp == 2) { pair = code >> 7;glyph = code & 0x7F; }
                        if (bpp == 3) { pair = code >> 6;glyph = code & 0x3F; }
                        if (bpp == 4) { hb = code >> 7;pair = (code >> 5) & 3;glyph = code & 0x1F; }
                    } else {
                        if (bpp == 3) { pair = code >> 7;glyph = code & 0x7F; }
                        if (bpp == 4) { hb = code >> 7;pair = (code >> 6) & 1;glyph = code & 0x3F; }
                    }
                    uint8_t bits = MB(pl->cg + glyph * pl->rowLines + line);              // Glyphs as tall as the row
                    uint8_t x = hb ? 4 : 0;
                    if (!multi) {
                        _Cell1(o,bits,pr[8 + ((pair * 2) & 7)] ^ x,pr[8 + ((pair * 2 + 1) & 7)] ^ x,pw,transparent);
                    } else {
                        uint8_t cols[4];
                        for (int v = 0;v < 4;v++) cols[v] = pr[8 + ((pair * 4 + v) & 7)] ^ x;
                        _Cell2(o,bits,cols,pw,transparent);
                    }
                }
                break;
            }
            case 0x09: {                                                            // MODE1 : bitmap, palette
                uint8_t tab[16];
                for (int v = 0;v < 16;v++) tab[v] = bpp == 4 ? (pr[8 + (v & 7)] ^ ((v & 8) ? 4 : 0)) : pr[8 + (v & 7)];
                int pixels = (right - left) / pw + extraPixels;
                uint16_t a = pl->ms;
                if (bpp == 3) {                                                     // 4 pixels in 3 bytes
                    for (int i = 0;i < pixels;i += 4,a += 3) {
                        uint32_t w = (MB(a) << 16) | (MB(a + 1) << 8) | MB(a + 2);
                        for (int k = 0;k < 4 && i + k < pixels;k++) _Pixel(o + (i + k) * pw,tab[(w >> (18 - 6 * k)) & 7],(w >> (18 - 6 * k)) & 7,pw,transparent);
                    }
                } else if (bpp == 4 && pw == 1 && !transparent) {                   // The common case : 2 a byte
                    for (int i = 0;i < pixels;i += 2,a++) {
                        uint8_t b = MB(a);
                        o[i] = tab[b >> 4];o[i + 1] = tab[b & 15];
                    }
                } else {
                    int perByte = 8 / bpp,mask = (1 << bpp) - 1;
                    for (int i = 0;i < pixels;a++) {
                        uint8_t b = MB(a);
                        for (int k = 0;k < perByte && i < pixels;k++,i++) {
                            int v = (b >> (8 - bpp * (k + 1))) & mask;
                            _Pixel(o + i * pw,tab[v],v,pw,transparent);
                        }
                    }
                }
                break;
            }
            case 0x0A:                                                              // MODE2 : attribute text
            case 0x0B: {                                                            // MODE3 : attribute bitmap
                for (int c = 0;c < columns + extra;c++,o += cellWidth) {
                    uint8_t bits;
                    int cc = c + offset;
                    if (mode == 0x0A) bits = MB(pl->cg + MB(pl->ms + cc) * pl->rowLines + line);
                    else bits = MB(pl->ms + cc * pl->rowLines + line);
                    uint8_t fg = MB(pl->cs + cc),bg = MB(pl->bs + cc);
                    if (!multi) {
                        _Cell1(o,bits,bg,fg,pw,transparent);
                    } else {
                        uint8_t cols[4] = { pr[8],bg,fg,pr[9] };
                        _Cell2(o,bits,cols,pw,transparent);
                    }
                }
                break;
            }
            case 0x0E: {                                                            // MODE6 : HAM, 4 commands in 3 bytes
                const int pixels = (right - left) / pw;
                uint32_t keep[64],add[64];                                          // What each command keeps of the last, and adds
                for (int i = 0;i < 8;i++) {
                    const uint32_t colour = x65Palette[pr[8 + i]];
                    keep[i] = 0;add[i] = colour;                                    // One of the eight colours
                    keep[8 + i] = 0x7F7F7F;add[8 + i] = (colour >> 1) & 0x7F7F7F;   // Half of it, and half of the last
                }
                for (int i = 0x10;i < 0x40;i++) {                                   // Change red, green or blue, by a signed 4 bit
                    keep[i] = 0xFFFFFF;                                             // number of eights. (See sources.md)
                    add[i] = (uint32_t)(((((i & 0x0F) ^ 8) - 8) * 8) & 0xFF) << (24 - (i >> 4) * 8);
                }
                uint32_t rgb = add[0];
                uint32_t *deep = lineTo->deep + left;
                lineTo->isDeep = true;deepFrom = left;deepTo = left + pixels * pw;
                memset(o,DEEP,pixels * pw);
                uint16_t a = pl->ms;
                #define HAM(cmd) { const uint32_t _c = (cmd); \
                    if ((_c & 0x38) == 8) rgb >>= 1; \
                    rgb &= keep[_c]; \
                    rgb = ((rgb & 0x7F7F7F) + (add[_c] & 0x7F7F7F)) ^ ((rgb ^ add[_c]) & 0x808080); \
                    *deep++ = rgb;if (pw == 2) *deep++ = rgb; }                     // (Three sums at once : none carries into the next.)
                for (int i = 0;i < pixels;i += 4,a += 3) {
                    const uint32_t w = (MB(a) << 16) | (MB(a + 1) << 8) | MB(a + 2);
                    HAM(w >> 18) HAM((w >> 12) & 0x3F) HAM((w >> 6) & 0x3F) HAM(w & 0x3F)
                }
                break;
            }
            case 0x0F: {                                                            // MODE7 : affine, texture of bytes
                int tw = 1 << ((pr[3] & 7) + 1),th = 1 << (((pr[3] >> 4) & 7) + 1);
                int32_t du = (int16_t)(pr[8] | (pr[9] << 8)),dv = (int16_t)(pr[10] | (pr[11] << 8));
                int32_t u = pl->u,v = pl->v;                                        // 16.16. The registers are 8.8.
                for (int x = 0;x < right - left;x++) {
                    uint8_t c = MB(pl->ms + ((v >> 16) & (th - 1)) * tw + ((u >> 16) & (tw - 1)));
                    if (!(c == 0 && transparent)) o[x] = c;
                    u += du << 8;v += dv << 8;
                }
                break;
            }
            default:                                                                // MODE4 : reserved. The
                memset(out,0xEA,MCH_WIDTH);                                         // X65's emulator shows $EA.
                break;
        }
    }
    #undef MB
    if (out != lineOut) {                                                           // Scrolled : the window back
        if (isShown && right > left) memcpy(lineOut + left,out + left,right - left);
        out = lineOut;
    }
    if (mode >= 8 && right > left) {                                                // These go on after each line, not each row.
        const int pixels = (right - left) / ((flags & PF_DOUBLE) ? 2 : 1) + ((mode == 0x09) ? extra * cellWidth / ((flags & PF_DOUBLE) ? 2 : 1) : 0);
        if (mode == 0x09) pl->ms += stride ? stride : (bpp == 3) ? (pixels / 4) * 3 : (pixels * bpp) / 8;
        if (mode == 0x0E) pl->ms += stride ? stride : (pixels / 4) * 3;
        if (mode == 0x0F) {
            pl->u += (int16_t)(pr[12] | (pr[13] << 8)) << 8;
            pl->v += (int16_t)(pr[14] | (pr[15] << 8)) << 8;
        }
    }
    if (++pl->rowLine >= pl->rowLines) {                                            // The end of the row
        pl->rowLine = 0;
        if (op & 0x80) _Raise(INT_DLI);
        int step = stride ? stride : columns;
        if (mode == 0x08 || mode == 0x0A) pl->ms += step;
        if (mode == 0x0B) pl->ms += step * pl->rowLines;                             // A cell : a byte a line
        if (mode == 0x0A || mode == 0x0B) { pl->cs += step;pl->bs += step; }
    }
}

/**
 * @brief      A sprite plane's line : sprites 7 to 0, so the lower numbers are on top.
 */
static void KEEPINRAM(_SpriteLine)(int p,int y) {
    uint8_t *pr = PREG(p);
    int border = pr[1] * 8;
    bool clip = pr[3] > pr[2];
    for (int s = 7;s >= 0;s--) {
        SPRITE *sp = &sprite[p][s];
        if (y >= sp->y + sp->lines && sp->next != 0) {                              // Done : the next descriptor
            uint16_t a = sp->next;
            _LoadSprite(p,sp,a);
            if (sp->next == a) sp->next = 0;
        }
        if (!isShown || (pr[0] & (1 << s)) == 0) continue;
        if (y < sp->y || y >= sp->y + sp->lines) continue;
        int row = y - sp->y;
        if (sp->flags & 0x80) row = sp->lines - 1 - row;
        if (legacy) {                                                               // The old CGIA : clipped by the
            if (row < pr[2] || (pr[3] != 0 && row > pr[3])) continue;               // sprite's own line
        } else if (clip && (y < pr[2] || y >= pr[3])) continue;
        int columns = (sp->flags & 7) + 1,bpp = ((sp->flags >> 4) & 3) + 1;
        int pw = (sp->flags & 0x08) ? 2 : 1;
        int bytesLine = legacy ? columns : columns * bpp;                           // The old CGIA : a byte a column,
        uint16_t a = sp->data + row * bytesLine;                                    // 4 pixels a byte multicolour
        int pixels = bytesLine * 8 / bpp;
        for (int i = 0;i < pixels;i++) {
            const int bit = i * bpp;                                                // (3 bit ones go from a byte into the next.)
            const int v = (((M(p,a + (bit >> 3)) << 8) | M(p,a + (bit >> 3) + 1)) >> (16 - bpp - (bit & 7))) & ((1 << bpp) - 1);
            if (v == 0) continue;
            uint8_t c = v < 4 ? sp->colour[v] : v < 12 ? pr[8 + v - 4] : sp->colour[v - 12] ^ 4;
            int xi = (sp->flags & 0x40) ? pixels - 1 - i : i;
            for (int k = 0;k < pw;k++) PUT((legacy ? 0 : border) + sp->x + xi * pw + k,c);
        }
    }
}

/**
 * @brief      Draw a line : the backdrop, then the enabled planes, back to front.
 */
void KEEPINRAM(CGIALine)(int y,MCHLINE *to,bool draw) {
    isShown = draw;
    if (draw) memset(to->pixels,BACK_COLOR,MCH_WIDTH);
    lineTo = to;out = to->pixels;
    const char *order = orders[ORDER % 24];
    for (int i = 0;i < 4;i++) {
        int p = order[i] - '1';
        if ((PLANES & (1 << p)) == 0) continue;
        if (PLANES & (0x10 << p)) _SpriteLine(p,y); else _BackgroundLine(p);
    }
    if (to->isDeep) {                                                               // What is beside it, and in front of it
        #define PLAIN(x) to->deep[x] = x65Palette[to->pixels[x]]
        for (int x = 0;x < deepFrom;x++) PLAIN(x);
        for (int x = deepTo;x < MCH_WIDTH;x++) PLAIN(x);
        for (int x = deepFrom;x < deepTo;x += 4) {
            if (*(const uint32_t *)(to->pixels + x) == DEEP * 0x01010101u) continue;
            for (int k = x;k < x + 4;k++) if (to->pixels[k] != DEEP) PLAIN(k);
        }
    }
    if (y == INT_RASTER) _Raise(INT_RSI);
}
