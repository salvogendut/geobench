/* Desktop shortcuts. Only names and coordinates cross the disk boundary, never
   pointers, directory clusters, handles or executable dispatch addresses. */
#ifndef GB_LINKS_H
#define GB_LINKS_H

#include <string.h>

#define LINK_COUNT 6
typedef struct {
    unsigned char x, y, drive, slot;
    char name[11];                   /* space-padded 8.3, first byte zero = unused */
    char dir[40];                    /* Files breadcrumb, "" for the root */
} gb_link;

/* Files -> desktop, valid only during the synchronous gb_drag_start callback.
   The copy buffer is free until a drop target starts its transfer. */
#define GB_DRAG_LINK ((gb_link *)gb_copybuf)

#ifndef GB_AGON
/* The copy buffer is shared scratch, not zero-initialised. Hand the desktop
   the complete fixed-size breadcrumb, including its trailing sentinel. */
static inline void link_source(unsigned char drive, unsigned char slot, const char dir[40])
{
    GB_DRAG_LINK->drive = drive;
    GB_DRAG_LINK->slot = slot;
    memcpy(GB_DRAG_LINK->dir, dir, sizeof GB_DRAG_LINK->dir);
}
#endif

/* Share the association table with Files. Empty handler runs the file itself;
   NULL means there is no way to open the file. The Agon has no BASIC; its
   desktop and kernel keep the same list (kernel/agon/shortcuts.h, files.c). */
static const char *link_handler(const char *raw)
{
    static const char types[] = "APPSAVISTSPRTXTCFGPICHTMBAS";
    static const char *const apps[] = {
        "", "", "ICONED  APP", "ICONED  APP", "NOTEPAD APP", "NOTEPAD APP",
        "VIEWER  APP", "BROWSER APP"
#ifndef GB_AGON
        , "BASIC   APP"
#endif
    };
    unsigned char i;
    for (i = 0; i < sizeof(apps)/sizeof(apps[0]); ++i)
        if (!memcmp(raw + 8, types + i*3, 3)) return apps[i];
    return 0;
}

#endif
