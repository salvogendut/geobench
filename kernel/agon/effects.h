#ifndef AGON_EFFECTS_H
#define AGON_EFFECTS_H
#include "prefs.h"
/* Shared by the resident dispatcher and the page-switched Settings renderer. */
typedef unsigned char fxbyte;
typedef struct {
    Prefs basic;
    fxbyte motif, gadgets, backdrop, wall, icons, cursor, paper, font;
    fxbyte pens[4], stars, velocity, peaks, speed, hold, kana, rain, colour;
} Appearance;
typedef struct {
    Appearance saved, edit;
    fxbyte tab, repaint, saver_running, error, current, previewing;
    char path[32];
    fxbyte video_blockers; /* open guests other than Files */
    fxbyte network_saved, network_edit; /* 0=PerryNet, 1=ESP-AT */
    fxbyte network_cached; /* bits 0..5: per-slot state; 6/7: PN/AT images */
    fxbyte network_owner, network_active; /* owner 255 when UART is free */
} FxState;
#define FX (*(FxState *)0x1e20)
#define ART_BYTES (8+4)
typedef char saver_flag_layout[(2*sizeof(Appearance)+2==0x30)?1:-1];
enum { FX_LOAD=1, FX_SAVE, FX_SETTINGS, FX_CLICK, FX_CHROME, FX_BACKGROUND,
       FX_SAVER_PATH, FX_ASSETS, FX_CLEAN, FX_SWAP_ART,
       FX_TIME_OPEN, FX_TIME, FX_TIME_CLICK, FX_TIME_SAVE,
       FX_ICONS, FX_PRESS, FX_DROP_TARGET, FX_PIN, FX_DRAG,
       FX_MENU, FX_RAM, FX_RAM_SHOW, FX_TIDY, FX_ABOUT, FX_BUSY };
#define DESK_PATH ((char *)0x3a20)
/* The System menu, as on CPC, MSX2 and PCW. FX_MENU writes its shortcut
 * letters, then the labels, into DESK_PATH: drops and saves use that buffer,
 * and neither can run while the menu is modal. FX_BUSY leaves the message
 * for a refused Exit there. */
#define SYS_KEYS DESK_PATH
#define SYS_LABELS (DESK_PATH+7)
#define SYS_ITEMS 7
#define DESK_RAW ((char *)0xf001)
#define DESK_CLOCK 12
#define DESK_CHANGED 13
#define effects ((fxbyte (*)(fxbyte))0x000f)
#define NSAVERS 20
#endif
