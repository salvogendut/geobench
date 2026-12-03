/* The workspace's open guests, shared with the drag-and-drop handler. The
 * active guest's rectangle lives in `live`; guests[slot].rect is stale. */
#ifndef AGON_WORKSPACE_H
#define AGON_WORKSPACE_H
typedef struct { u8 x,y,w,h; } Rect;
enum { MAX_GUESTS=3, NONE=255 };
typedef struct {
    Rect rect;
    const gb_mwin_t *desc;
    u8 kind, base, hhi;
    char path[256], raw[11];
} Guest;
extern Guest guests[MAX_GUESTS];
extern u8 order[MAX_GUESTS], count;     /* order[count-1] is on top */
#endif
