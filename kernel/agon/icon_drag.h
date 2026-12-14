/* Shared by Files and the desktop. Input polling must not dispatch another
   event while DESKFX occupies the guest page. */
#ifndef WIN_GESTURE
#define WIN_GESTURE ((u8 (*)(AgBox *,const u8 *,u8))0x0915)
#define POLL_HELD   ((u8 (*)(void))0x0009)
#define POINTER_PX  (**(volatile unsigned **)0x0018)
#endif
static u8 icon_drag(void)
{
    unsigned x=POINTER_PX,y=ag_mouse_y;
    for(;;) {
        u8 held=POLL_HELD() & GB_FIRE;
        /* Don't confuse a column boundary with a four-pixel movement.
           Movement and release can arrive together in the final poll. */
        if((unsigned)(POINTER_PX-x+3)>=7 || (unsigned)(ag_mouse_y-y+3)>=7) {
            if(held) {
                AgBox r;
                r.x=gb_mx()?gb_mx()-1:0; r.w=8;
                r.y=ag_mouse_y>2?ag_mouse_y-2:0; r.h=32;
                WIN_GESTURE(&r,0,0);
            }
            return 1;
        }
        if(!held) return 0;
    }
}
