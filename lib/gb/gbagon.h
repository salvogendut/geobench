#ifndef GB_AGON_SERVICES_H
#define GB_AGON_SERVICES_H
/* Agon MOS guest extensions, SDCC Z80 calling convention. A worker must
 * reserve the top 512 bytes of its guest page and use only pure computation.
 * Returning ends the job. Start returns zero if the timer is unavailable.
 * The optional byte in guest RAM is sampled for the diagnostic counter. */
#define gb_agon_worker_start ((unsigned char (*)(void (*)(void), volatile unsigned char *))0xa045)
#define gb_agon_worker_cancel ((void (*)(void))0xa048)
/* Choose a destination and export a complete GBPC without changing the
 * document's save target. Cancel/failure returns zero. */
#define gb_agon_export_pic ((unsigned char (*)(const void *,unsigned))0xa04b)
typedef unsigned char (*gb_agon_validator)(const void *,unsigned);
#define gb_agon_validate_next ((void (*)(gb_agon_validator))0xa04e)
#define gb_agon_form_panel ((void (*)(const void *))0xa054)
#define gb_agon_dismiss ((void (*)(void))0xa057)
#define gb_agon_input ((unsigned char (*)(void))0x0003)
/* Absolute MOS paths, no shared cwd. Call only from root callbacks. For a
 * read/write select the guest's handle immediately before the transfer. */
#define gb_sd_stat ((unsigned char (*)(void *,const char *))0xa060)
#define gb_sd_diropen ((unsigned char (*)(void *,const char *))0xa063)
#define gb_sd_dirnext ((unsigned char (*)(void *,void *))0xa066)
#define gb_sd_dirclose ((unsigned char (*)(void *))0xa069)
#define gb_sd_open ((unsigned char (*)(const char *))0xa06c)
#define gb_sd_create ((unsigned char (*)(const char *))0xa06f)
#define gb_sd_close ((unsigned char (*)(unsigned char))0xa072)
#define gb_sd_read ((unsigned (*)(void *,unsigned))0xa075)
#define gb_sd_write ((unsigned (*)(const void *,unsigned))0xa078)
#define gb_sd_select ((void (*)(unsigned char))0xa07b)
#define gb_sd_delete ((unsigned char (*)(const char *))0xa07e)
#define gb_sd_publish ((unsigned char (*)(const char *,const char *,const char *))0xa081)
#define gb_sd_changed ((void (*)(const char *))0xa084)
#define gb_sd_busy ((unsigned char (*)(const char *))0xa087)
/* Private user RAM: 32 KiB per guest slot, slot s at offset s*0x8000 from
 * segment MB+2 (MOS user RAM ends at &0AFFFF). It belongs to the guest in
 * that slot for its lifetime and is undefined at launch; reach it with
 * LIL block copies. MB+3:8000..ffff is reserved for network driver images. */
#define AG_GUEST_RAM_SEGMENT 2        /* private RAM starts at segment MB+2 */
/* Documents opened by an app that performs its own I/O (class 11). The
 * window's current document path is writable: update it after a load or
 * save commits. gb_agon_doc_path(0) is the file chosen by File > Open, or
 * the current document; (1) is the Save target after Save As's folder and
 * name prompts, or the current document. Either consumes the pick; NULL
 * means no usable path. SDCC needs typedefs for pointer-returning casts. */
/* The card's free space, as the desktop last read it after changing the
 * card. A Files window gets key 252 when its folder changed, and 251 when
 * another Files copy or delete changed only this; known is 0 when MOS
 * cannot report free space. */
typedef struct { unsigned char known; unsigned kib; } gb_agon_free_t;
#define gb_agon_free (*(volatile const gb_agon_free_t *)0x1d40)
typedef char *(*gb_agon_path_fn)(void);
typedef char *(*gb_agon_doc_path_fn)(unsigned char save);
#define gb_agon_path ((gb_agon_path_fn)0xa036)
#define gb_agon_doc_path ((gb_agon_doc_path_fn)0xa08a)
/* Borderless fullscreen for the focused guest, from a root callback. On (1)
 * saves the whole screen, top bar and footer included, hides the pointer and
 * gives physical coordinates (no window offset). Until off (0), the guest
 * runs its own loop on gb_agon_input: every key and click comes back to it,
 * with 253 on idle ticks, and no menu, window switch, saver or bar clock
 * touches the screen. Keys are queued as typed, arrows included (Left
 * GB_AGON_KEY_LEFT, Right 21, Down 10, Up 11; Backspace stays 8), and they
 * don't move the hidden pointer; a click is still sampled. With
 * GB_AGON_FS_PICTURE, Space is a click (' '). With GB_AGON_FS_TEXT, Space
 * types 254 as in a focused editor, and a click or Shift+Space is ' '. Off
 * restores the screen exactly as it was. On returns zero, leaving the window
 * as it is, if the VDP cannot save the screen. */
#define gb_agon_fullscreen ((unsigned char (*)(unsigned char))0xa090)
#define GB_AGON_FS_PICTURE 1
#define GB_AGON_FS_TEXT    2
#define GB_AGON_KEY_LEFT   0x88

/* Agon-only paged Browser helper at the otherwise-unused GB_NET entry.
 * Call from a root callback with A=operation and HL=absolute .MOD path;
 * result is A. The helper must be catalogue class 9, use #1700/#1704 for
 * operation/result, and leave the current guest's backing slot alone. */
#define GB_AGON_BROWSER_MODULE_ENTRY 0x80bd

/* A 16-colour (codec 7) APP icon on Agon (docs/APP_ICON_FORMAT.md). Pens 0..3
 * are the desktop pens (ag_inks/ag_rgba); pens 4..15 name the MSX Screen-7
 * extended colours (CPC inks 18,2,24,8,20,15,16,11,21,5,13,22), shown as the
 * nearest of the desktop's 16 VDP palette colours by RGB distance. Exact
 * palette colours keep Files, ICONED's canvas and its preview identical.
 * Orange and lime both become olive; pink, grey and mint become silver.
 * tools/test_agon_pen16.py recomputes both lists (palette indices, RGBA2222). */
#define GB_AGON_PEN16_INK  10, 12, 11, 13, 14, 3, 7, 6, 3, 5, 7, 7
#define GB_AGON_PEN16_RGBA 0xcc, 0xf0, 0xcf, 0xf3, 0xfc, 0xca, 0xea, 0xe8, 0xca, 0xe2, 0xea, 0xea
#endif
