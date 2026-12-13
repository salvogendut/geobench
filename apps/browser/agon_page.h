#ifndef GB_BROWSER_AGON_PAGE_H
#define GB_BROWSER_AGON_PAGE_H

#include "agon_ram.h"

#define BROWSER_AGON_LINE_SIZE 49U
#define BROWSER_AGON_CACHE_LINES 208U
#define BROWSER_AGON_RESOURCE_OFF 0x27D0U
#define BROWSER_AGON_IMAGE_OFF 0x30F2U
#define BROWSER_AGON_ARG_OFF 0x3F00U
#define BROWSER_AGON_FILE_OFF 0x4000U
#define BROWSER_AGON_FILE_MAX 252U
#define BROWSER_AGON_FILE_SIZE_OFF 0x40FCU
#define BROWSER_AGON_SOURCE_MAX 0x3D00U /* last 512 bytes hold network module state */
#define BROWSER_AGON_META_OFF 0x7F00U

#define BROWSER_AGON_FLAG_FULL 1U
#define BROWSER_AGON_FLAG_IO_ERROR 2U
#define BROWSER_AGON_FLAG_FORM 4U
#define BROWSER_AGON_FLAG_FILE_SOURCE 8U

typedef struct {
    unsigned short source_len;
    unsigned short resource_tail;
    unsigned char hist_count;
    unsigned char flags;
    char title[32];
    char form_action[48];
    char form_name[24];
    char form_value[48];
    char form_url[96];
} BrowserAgonMeta;

/* Render source already stored at SOURCE_OFF into row and resource records.
 * Returns zero on an invalid source length or private-RAM transfer failure. */
unsigned char browser_agon_page_render(void);

/* Build a GET URL from the form fields in metadata after the UI edits value. */
unsigned char browser_agon_page_form_url(void);

#endif
