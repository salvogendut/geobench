/* Test the actual adapter's bounds, ownership and complete-transfer rules. */
#include "session_mos.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint32_t file_size, position;
static unsigned reads, writes, seeks, copies, opens, closes;
static uint8_t open_error, seek_error, stat_error, short_io;

uint8_t sup_open(void) { ++opens; return open_error ? 0 : 7; }
uint8_t sup_close(void) { ++closes; return 3; /* Other MOS handles remain open. */ }
uint8_t sup_stat(void) { memcpy(sup_info,&file_size,4); return stat_error; }
uint8_t sup_seek(void) { ++seeks; position=sup_address; return seek_error; }
uint16_t sup_read(void) { ++reads; return sup_length-short_io; }
uint16_t sup_write(void) { ++writes; return sup_length-short_io; }
void sup_memory_read(void) { ++copies; }
void sup_memory_write(void) { ++copies; }

int main(void)
{
    uint8_t buf[8];
    uint32_t size;
    assert(!ag_session_size(&size));
    assert(!ag_session_read(0,buf,1));
    assert(!ag_session_write(0,buf,1));
    assert(!ag_session_close());
    open_error=1;
    assert(!ag_session_open("snapshot",1));
    open_error=0;
    assert(ag_session_open("snapshot",1));
    assert(ag_session_size(&size) && size==0);
    assert(!ag_session_open("other",1) && opens==2);
    assert(ag_session_write(0x10000,buf,8));
    assert(position==0x10000 && writes==1);
    assert(ag_session_size(&size) && size==0x10008);
    assert(ag_session_read(0x10000,buf,8));
    assert(!ag_session_read(0x10001,buf,8));
    assert(reads==1);
    short_io=1;
    assert(!ag_session_write(0x20000,buf,8));
    assert(ag_session_size(&size) && size==0x10008);
    assert(!ag_session_read(0x10000,buf,8));
    short_io=0;
    seek_error=1;
    assert(!ag_session_read(0,buf,1));
    assert(!ag_session_write(0,buf,1));
    assert(reads==2 && writes==2);
    seek_error=0;
    assert(!ag_session_write(AG_SESSION_FILE_BYTES,buf,1));
    assert(!ag_session_write(UINT32_MAX,buf,1));
    assert(!ag_session_read(UINT32_MAX,buf,1));
    assert(ag_session_close() && closes==1);
    /* A close result is NOT an error code. Reopen gets the durable size. */
    file_size=3;
    assert(ag_session_open("snapshot",0));
    assert(ag_session_size(&size) && size==3);
    assert(!ag_session_write(0,buf,1));
    assert(!ag_session_read(0,buf,4));
    assert(ag_session_read(0,buf,3));
    assert(ag_session_close());
    stat_error=1;
    assert(!ag_session_open("missing",0));
    assert(!ag_session_size(&size));

    assert(!ag_session_memory_read(0x3ffff,buf,1));
    assert(!ag_session_memory_read(0x80000,buf,1));
    assert(!ag_session_memory_read(0x7ffff,buf,2));
    assert(!ag_session_memory_write(UINT32_MAX,buf,8));
    assert(!ag_session_memory_write(0x40000,buf,0));
    assert(!copies);
    assert(ag_session_memory_read(0x40000,buf,8));
    assert(sup_address==0x40000 && sup_buffer==buf && sup_length==8);
    assert(ag_session_memory_write(0x7ffff,buf,1));
    assert(sup_address==0x7ffff && copies==2);
    puts("PASS: supervisor MOS adapter bounds and I/O failures");
    return 0;
}
