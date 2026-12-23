#ifndef AGON_SESSION_MOS_H
#define AGON_SESSION_MOS_H
#include "session.h"

/* Fixed B0000-resident adapter. One owned file, no guest callbacks. */
uint8_t ag_session_open(const char *path, uint8_t create);
uint8_t ag_session_close(void);

/* Private assembly mailbox: physical addresses are never truncated to pointers. */
extern uint32_t sup_address;
extern void *sup_buffer;
extern uint16_t sup_length;
extern uint8_t sup_handle, sup_mode;
extern uint8_t sup_info[512];
uint8_t sup_open(void);
uint8_t sup_close(void);
uint8_t sup_stat(void);
uint8_t sup_seek(void);
uint16_t sup_read(void);
uint16_t sup_write(void);
void sup_memory_read(void);
void sup_memory_write(void);
void sup_print(const char *text);
void sup_vdu(const void *bytes, uint16_t count);
uint8_t sup_screen_mode(void);
uint8_t sup_child(void);
/* Reset recovery (session_entry.s). */
uint8_t sup_delete(void);       /* MOS error code; the name is at sup_buffer */
uint8_t sup_getkey(void);
extern const char *sup_args;    /* MOS's command tail */
extern uint8_t sup_guest_sp[3];
extern uint8_t sup_slice[64], sup_slice_len;
uint8_t sup_resume_desktop(void);
#endif
