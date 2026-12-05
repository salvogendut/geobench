#ifndef AGON_BAR_H
#define AGON_BAR_H

enum { BAR_SYSTEM, BAR_GUEST, BAR_CLOCK, BAR_NONE };
extern unsigned char ag_bar_owner;
void ag_bar(void);
void ag_focus(unsigned char owner);

#endif
