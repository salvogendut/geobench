#ifndef AGON_BAR_H
#define AGON_BAR_H

enum { BAR_SYSTEM, BAR_GUEST, BAR_CLOCK, BAR_NONE };
extern unsigned char ag_bar_owner;
/* Notepad or Shell has the keyboard: a click in its text took it, and Esc,
 * a click elsewhere or any change of focus gives it back (#534). */
extern unsigned char ag_typing;
void ag_bar(void);
void ag_focus(unsigned char owner);

#endif
