/* Real checkpoint core, with bounded physical RAM and file adapters. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "session.h"

static uint8_t ram[AG_SESSION_BYTES], expected[AG_SESSION_BYTES];
static uint8_t disk[AG_SESSION_FILE_BYTES+1], good[AG_SESSION_FILE_BYTES];
static const uint8_t tag[16]="test-build-0001";
static uint32_t length;
static int fail_read=-1, fail_write=-1, fail_memory_read=-1, fail_memory_write=-1;
static int reads, writes, memory_reads, memory_writes, fail_size;
static int damage_write=-1, damage_read=-1;

uint8_t ag_session_size(uint32_t *size)
{
    if (fail_size) return 0;
    *size=length; return 1;
}
uint8_t ag_session_read(uint32_t offset, void *data, uint16_t size)
{
    int call=reads++;
    assert(offset<=sizeof disk && size<=sizeof disk-offset);
    if (call==fail_read || offset>length || size>length-offset) return 0;
    memcpy(data,disk+offset,size);
    if (call==damage_read) ((uint8_t *)data)[size/2]^=1;
    return 1;
}
uint8_t ag_session_write(uint32_t offset, const void *data, uint16_t size)
{
    int call=writes++;
    assert(offset<=sizeof disk && size<=sizeof disk-offset);
    if (call==fail_write) return 0;
    memcpy(disk+offset,data,size);
    if (call==damage_write) disk[offset+size/2]^=1;
    if (offset+size>length) length=offset+size;
    return 1;
}
uint8_t ag_session_memory_read(uint32_t address, void *data, uint16_t size)
{
    assert(address>=AG_SESSION_BASE && address<=AG_SESSION_BASE+sizeof ram);
    assert(size<=AG_SESSION_BASE+sizeof ram-address);
    if (memory_reads++==fail_memory_read) return 0;
    memcpy(data,ram+address-AG_SESSION_BASE,size); return 1;
}
uint8_t ag_session_memory_write(uint32_t address, const void *data, uint16_t size)
{
    assert(address>=AG_SESSION_BASE && address<=AG_SESSION_BASE+sizeof ram);
    assert(size<=AG_SESSION_BASE+sizeof ram-address);
    if (memory_writes++==fail_memory_write) return 0;
    memcpy(ram+address-AG_SESSION_BASE,data,size); return 1;
}
static void reset(void)
{
    reads=writes=memory_reads=memory_writes=fail_size=0;
    fail_read=fail_write=fail_memory_read=fail_memory_write=damage_write=damage_read=-1;
    length=sizeof good; memcpy(disk,good,sizeof good);
}
static void rejected(void)
{
    assert(ag_session_restore(tag)!=AG_SESSION_OK);
    assert(memory_writes==0);
}
int main(void)
{
    uint32_t i;
    uint8_t other[16], temp[AG_SESSION_BLOCK+4];
    int checked_reads;
    const uint32_t broken[]={0,8,9,12,16,20,24,40,60,64,1088,
                            AG_SESSION_FOOTER-1,AG_SESSION_FOOTER,AG_SESSION_FILE_BYTES-1};
    const int failures[]={0,1,2,255,512,513};
    for (i=0;i<sizeof ram;++i) expected[i]=ram[i]=(uint8_t)(i ^ (i>>8) ^ (i>>16));
    assert(ag_session_save(tag)==AG_SESSION_OK);
    assert(length==sizeof good);
    memcpy(good,disk,sizeof good);
    memset(ram,0xa5,sizeof ram); /* native child overwrites all desktop/guest RAM */
    reset(); assert(ag_session_restore(tag)==AG_SESSION_OK);
    assert(memory_writes==AG_SESSION_BLOCKS && !memcmp(ram,expected,sizeof ram));
    puts("session: all 256 KiB restored byte-for-byte after a simulated child overwrite");

    reset(); assert(ag_session_save(tag)==AG_SESSION_NOT_EMPTY);
    assert(writes==0 && !memcmp(disk,good,sizeof good));
    memcpy(other,tag,sizeof other); other[0]^=1;
    reset(); assert(ag_session_restore(other)==AG_SESSION_BUILD); assert(!memory_writes);
    for (i=0;i<sizeof broken/sizeof broken[0];++i) {
        reset(); disk[broken[i]]^=1; rejected();
    }
    reset(); memcpy(temp,disk+64,sizeof temp);
    memcpy(disk+64,disk+64+sizeof temp,sizeof temp);
    memcpy(disk+64+sizeof temp,temp,sizeof temp); rejected();
    for (i=0;i<AG_SESSION_BLOCKS;++i) {
        reset(); length=AG_SESSION_HEADER+i*(AG_SESSION_BLOCK+4UL); rejected();
        reset(); disk[AG_SESSION_HEADER+i*(AG_SESSION_BLOCK+4UL)+37]^=1; rejected();
    }
    reset(); --length; rejected();
    reset(); ++length; rejected();
    reset(); fail_size=1; rejected();
    puts("session: wrong build, malformed headers, truncation, corruption and swapped blocks refused before RAM writes");

    reset(); assert(ag_session_check(tag)==AG_SESSION_OK); checked_reads=reads;
    for (i=0;i<sizeof failures/sizeof failures[0];++i) {
        reset(); length=0; fail_write=failures[i];
        assert(ag_session_save(tag)==AG_SESSION_IO);
        fail_write=-1; rejected();
        reset(); fail_read=failures[i]; rejected();
    }
    reset(); length=0; fail_memory_read=127;
    assert(ag_session_save(tag)==AG_SESSION_IO); fail_memory_read=-1; rejected();
    reset(); length=0; damage_write=257;
    assert(ag_session_save(tag)==AG_SESSION_CORRUPT);
    reset(); fail_read=checked_reads; rejected();
    reset(); damage_read=checked_reads; rejected();
    reset(); fail_read=checked_reads+2;
    assert(ag_session_restore(tag)==AG_SESSION_IO && memory_writes==1);
    reset(); fail_memory_write=1;
    assert(ag_session_restore(tag)==AG_SESSION_IO && memory_writes==2);
    puts("session: short/failed I/O, readback damage and restore-pass failures never report success");
    reset(); length=0; memset(ram,0,sizeof ram);
    assert(ag_session_save(tag)==AG_SESSION_OK);
    /* Independent CRC-32 fixture: zlib.crc32(bytes(1024)) == 0xefb5af2e.
     * The first record binds that CRC to offset 64 with XOR. */
    assert(disk[1088]==0x6e && disk[1089]==0xaf && disk[1090]==0xb5 && disk[1091]==0xef);
    return 0;
}
