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
#endif
