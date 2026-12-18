#ifndef AGON_PREFS_H
#define AGON_PREFS_H
/* Screensaver, idle timeout and flags: Show seconds and 640x480. */
typedef struct { unsigned char saver, timeout, flags; } Prefs;
enum { SECONDS=1, VGA=2 };
#endif
