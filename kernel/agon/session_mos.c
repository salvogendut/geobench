#include "session_mos.h"
#include <string.h>

uint32_t sup_address;
void *sup_buffer;
uint16_t sup_length;
uint8_t sup_handle, sup_mode;
static uint32_t extent;
/* FILINFO includes the long filename; only its first four bytes are consumed. */
uint8_t sup_info[512];

uint8_t ag_session_open(const char *path, uint8_t create)
{
    if (sup_handle) return 0;
    sup_buffer=(void *)path;
    if (create) extent=0;
    else {
        /* Stat a closed file: FatFS may not publish size until close/sync. */
        if (sup_stat()) return 0;
        memcpy(&extent,sup_info,4);
    }
    sup_mode=create ? 7 : 1; /* READ|WRITE|CREATE_NEW, or READ */
    sup_handle=sup_open();
    return sup_handle!=0;
}
uint8_t ag_session_close(void)
{
    if (!sup_handle) return 0;
    /* MOS fclose returns remaining handle count, not a FatFS error code.
     * The caller must reopen and verify before treating a save as durable. */
    sup_close();
    sup_handle=0;
    return 1;
}
uint8_t ag_session_size(uint32_t *size)
{
    if (!sup_handle) return 0;
    *size=extent;
    return 1;
}
static uint8_t position(uint32_t offset, void *data, uint16_t size)
{
    if (!sup_handle || offset>AG_SESSION_FILE_BYTES ||
        size>AG_SESSION_FILE_BYTES-offset) return 0;
    sup_address=offset; sup_buffer=data; sup_length=size;
    return sup_seek()==0;
}
uint8_t ag_session_read(uint32_t offset, void *data, uint16_t size)
{
    if (offset>extent || size>extent-offset || !position(offset,data,size)) return 0;
    return sup_read()==size;
}
uint8_t ag_session_write(uint32_t offset, const void *data, uint16_t size)
{
    if (sup_mode!=7 || !position(offset,(void *)data,size) || sup_write()!=size) return 0;
    if (offset+size>extent) extent=offset+size;
    return 1;
}
static uint8_t memory(uint32_t address, void *data, uint16_t size)
{
    if (!size || address<AG_SESSION_BASE || address>=AG_SESSION_BASE+AG_SESSION_BYTES ||
        size>AG_SESSION_BASE+AG_SESSION_BYTES-address) return 0;
    sup_address=address; sup_buffer=data; sup_length=size;
    return 1;
}
uint8_t ag_session_memory_read(uint32_t address, void *data, uint16_t size)
{
    if (!memory(address,data,size)) return 0;
    sup_memory_read();
    return 1;
}
uint8_t ag_session_memory_write(uint32_t address, const void *data, uint16_t size)
{
    if (!memory(address,(void *)data,size)) return 0;
    sup_memory_write();
    return 1;
}
