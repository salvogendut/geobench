#include "agon_display.h"
#include "geometry.h"
static __at(0x17e6) volatile u8 size_slot;
static __at(0x1e80) AgBox normal[3];
u8 ag_maximize(AgBox *r)
{
    unsigned right=ag_vga?159:79,bottom=ag_vga?471:231;
    AgBox *prev;
    if(size_slot>=3) return 0;
    prev=&normal[size_slot];
    if(!r->x && r->y==8 && r->w==right && r->h==bottom-8 && prev->w) *r=*prev;
    else { *prev=*r; r->x=0; r->y=8; r->w=right; r->h=bottom-8; }
    return 4;
}
/* A guest window starts with no restore box. Otherwise a window that opens
 * at the maximized size (a fitted Viewer, #512) would restore the size of
 * the slot's previous, closed window. */
void ag_maximize_reset(void)
{
    if(size_slot<3) normal[size_slot].w=0;
}
