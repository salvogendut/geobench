/* Agon-private display state, initialised by the MOS launcher (input.inc).
 * Guests keep byte Y coordinates; the active window owns its physical offset. */
#ifndef AGON_DISPLAY_H
#define AGON_DISPLAY_H
static __at(0x17eb) volatile unsigned char ag_vga;
static __at(0x17ec) volatile unsigned char ag_ybase;
static __at(0x17ed) volatile unsigned ag_mouse_y;
static __at(0x17e7) volatile unsigned char ag_hhi;
/* Low word of the MOS clock, refreshed before every frame. It adds 2 per
 * vertical blank, so it runs at 120 a second in the 60 Hz modes. */
static __at(0x17e8) volatile unsigned ag_now;
#define AG_HEIGHT16(lo) (((unsigned)ag_hhi << 8) | (lo))
#define AG_PHYS_Y(y) ((unsigned)(y) + ag_ybase)
/* Resident theme tables, shared by VDP vector, icon and glyph renderers. */
static __at(0x1ea0) unsigned char ag_inks[4];
static __at(0x1ea4) unsigned char ag_rgba[4];
#define AG_INKS ag_inks
#define AG_RGBA ag_rgba
#endif
