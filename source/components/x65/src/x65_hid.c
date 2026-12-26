// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      x65_hid.c
//      Purpose :   The keyboard, mouse and gamepads, as its USB firmware reports them
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      What is written to FFB0 chooses one : 0 the keyboard, 1 the mouse, 2 a gamepad, in its low four bits. The high ones are half of the
//      keyboard, or which mouse or gamepad, where 0 is all of them at once.
//

#include <string.h>
#include "keyboard_module.h"
#include "hid_module.h"
#include "usb_keycodes.h"
#include "x65_module.h"

typedef struct { uint32_t buttons;int8_t sticks[4];uint8_t triggers[2];bool isIn; } PAD;

static const struct { uint8_t code;uint32_t button; } keys[] = {
    { KEY_UP,PAD_UP },{ KEY_DOWN,PAD_DOWN },{ KEY_LEFT,PAD_LEFT },{ KEY_RIGHT,PAD_RIGHT },
    { KEY_Z,PAD_A },{ KEY_X,PAD_B },{ KEY_A,PAD_X },{ KEY_S,PAD_Y },{ KEY_ENTER,PAD_START },{ KEY_TAB,PAD_SELECT }
};
static const struct { uint16_t from;uint32_t to; } buttons[] = {
    { HIDPAD_A,PAD_A },{ HIDPAD_B,PAD_B },{ HIDPAD_X,PAD_X },{ HIDPAD_Y,PAD_Y },{ HIDPAD_LB,PAD_L1 },{ HIDPAD_RB,PAD_R1 },
    { HIDPAD_VIEW,PAD_SELECT },{ HIDPAD_MENU,PAD_START },{ HIDPAD_GUIDE,PAD_HOME },{ HIDPAD_LS,PAD_L3 },{ HIDPAD_RS,PAD_R3 }
};

static int layout = 0;
static uint32_t held[PADS];
static PAD pads[PADS + 1];                                                          // The first is all of them.

void PADHold(int n,uint32_t b) { held[n % PADS] = b; }
void PADSetKeys(int n) { layout = n; }
int PADGetKeys(void) { return layout; }
const char *PADKeysName(int n) { return n ? "Only keys" : "A gamepad too"; }

void PADUpdate(void) {
    memset(pads,0,sizeof(pads));
    for (int i = 0;i < PADS;i++) {
        PAD *p = &pads[i + 1];
        const HIDGAMEPAD *g = HIDReadGamepad(i);
        if (g != NULL && g->connected) {
            p->isIn = true;
            p->buttons = ((g->dy < 0) ? PAD_UP : 0) | ((g->dy > 0) ? PAD_DOWN : 0) | ((g->dx < 0) ? PAD_LEFT : 0) | ((g->dx > 0) ? PAD_RIGHT : 0) |
                         ((g->lt > 64) ? PAD_L2 : 0) | ((g->rt > 64) ? PAD_R2 : 0);
            for (int b = 0;b < (int)(sizeof(buttons) / sizeof(buttons[0]));b++) if (g->buttons & buttons[b].from) p->buttons |= buttons[b].to;
            p->sticks[0] = g->lx;p->sticks[1] = g->ly;p->sticks[2] = g->rx;p->sticks[3] = g->ry;
            p->triggers[0] = g->lt;p->triggers[1] = g->rt;
        }
        if (i == 0 && layout == 0) for (int k = 0;k < (int)(sizeof(keys) / sizeof(keys[0]));k++) if (KBDIsUSBKeyDown(keys[k].code)) p->buttons |= keys[k].button;
        p->buttons |= held[i];
        if (p->buttons != 0 || (i == 0 && layout == 0)) p->isIn = true;
        pads[0].isIn |= p->isIn;pads[0].buttons |= p->buttons;
        for (int s = 0;s < 4;s++) pads[0].sticks[s] |= p->sticks[s];
        for (int t = 0;t < 2;t++) pads[0].triggers[t] |= p->triggers[t];
    }
}

static uint8_t _Keyboard(int half,int offset) {
    const int first = ((half & 1) * 16 + offset) * 8;
    uint8_t b = 0;
    for (int k = 0;k < 8;k++) if (first + k >= 4 && KBDIsUSBKeyDown(first + k)) b |= 1 << k;
    if (first == 0) {                                                               // Its first bits aren't keys : none are down,
        bool any = false;                                                           // and then the lights, which are off
        for (int k = 4;k < 256 && !any;k++) any = KBDIsUSBKeyDown(k);
        if (!any) b |= 1;
    }
    return b;
}

static uint8_t _Mouse(int offset) {
    int32_t x = 0,y = 0,wheel = 0,down = 0,atX = 0,atY = 0;
    int px,py;
    const bool isIn = HIDGetMouseMovement(&x,&y);
    HIDGetMouseStatus(&atX,&atY,&down);
    wheel = HIDGetMouseWheel();
    if (HIDGetPointer(&px,&py)) { atX = px;atY = py; }
    switch (offset) {
        case 0: return down;
        case 1: return x >> 1;
        case 2: return y >> 1;
        case 3: return wheel;
        case 5: return isIn ? 0x10 : 0;
        case 6: case 7: return 0xFF;
        case 8: return x;
        case 9: return x >> 8;
        case 10: return y;
        case 11: return y >> 8;
        case 4: return 0;
    }
    return 0;                                                                       // It isn't at a place, but only moves.
}

uint8_t PADRead(int select,int offset) {
    const int which = select >> 4;
    switch (select & 0x0F) {
        case 0: return _Keyboard(which,offset);
        case 1: return (which <= 1) ? _Mouse(offset) : 0;
        case 2: break;
        default: return 0;
    }
    if (offset >= 10) return 0xFF;
    if (which > PADS) return 0;
    const PAD *p = &pads[which];
    #define DIRECTIONS(x,y) ((((y) < -48) ? 1 : 0) | (((y) > 48) ? 2 : 0) | (((x) < -48) ? 4 : 0) | (((x) > 48) ? 8 : 0))
    switch (offset) {
        case 0: return (p->isIn ? 0x80 : 0) | (p->buttons & 0x0F);
        case 1: return DIRECTIONS(p->sticks[0],p->sticks[1]) | (DIRECTIONS(p->sticks[2],p->sticks[3]) << 4);
        case 2: return p->buttons >> 8;
        case 3: return p->buttons >> 16;
        case 8: case 9: return p->triggers[offset - 8];
    }
    return p->sticks[offset - 4];
}
