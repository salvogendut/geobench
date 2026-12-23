#include "session.h"
#include <string.h>

/* Static workspace belongs to the supervisor, never to the saved guest. */
static uint8_t block[AG_SESSION_BLOCK], header[AG_SESSION_HEADER];
static const uint8_t magic[8] = {'G','B','S','N','A','P','1',0};
static const uint8_t done[8] = {'G','B','D','O','N','E','1',0};

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 |
           (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
static void put32(uint8_t *p, uint32_t v)
{
    uint8_t i;
    for (i=0; i<4; ++i) { p[i]=(uint8_t)v; v>>=8; }
}
/* CRC-32/ISO-HDLC, for accidental SD/file damage, not authentication. */
uint32_t ag_session_crc32(uint32_t crc, const uint8_t *p, uint16_t n)
{
    uint8_t i;
    crc=~crc;
    while (n--) {
        crc^=*p++;
        for (i=0; i<8; ++i)
            crc=(crc>>1) ^ ((crc&1) ? UINT32_C(0xedb88320) : 0);
    }
    return ~crc;
}
#define checksum(p,n) ag_session_crc32(0,p,n)
static uint8_t read_block(uint32_t offset)
{
    uint8_t crc[4];
    if (!ag_session_read(offset,block,sizeof block) ||
        !ag_session_read(offset+sizeof block,crc,sizeof crc)) return AG_SESSION_IO;
    /* Bind each block to its file offset, so intact records cannot be swapped. */
    return get32(crc)==(checksum(block,sizeof block)^offset) ? AG_SESSION_OK : AG_SESSION_CORRUPT;
}
uint8_t ag_session_check(const uint8_t tag[AG_SESSION_TAG_BYTES])
{
    uint32_t size, offset;
    uint8_t tail[12], result, i;
    if (!ag_session_size(&size)) return AG_SESSION_IO;
    if (size!=AG_SESSION_FILE_BYTES) return AG_SESSION_FORMAT;
    if (!ag_session_read(0,header,sizeof header)) return AG_SESSION_IO;
    if (memcmp(header,magic,sizeof magic) || header[8]!=1 ||
        header[9] || header[10] || header[11] ||
        get32(header+12)!=AG_SESSION_BASE || get32(header+16)!=AG_SESSION_BYTES ||
        get32(header+20)!=AG_SESSION_BLOCK) return AG_SESSION_FORMAT;
    for (i=40; i<60; ++i) if (header[i]) return AG_SESSION_FORMAT;
    if (get32(header+60)!=checksum(header,60)) return AG_SESSION_CORRUPT;
    if (memcmp(header+24,tag,AG_SESSION_TAG_BYTES)) return AG_SESSION_BUILD;
    if (!ag_session_read(AG_SESSION_FOOTER,tail,sizeof tail)) return AG_SESSION_IO;
    if (memcmp(tail,done,sizeof done) || memcmp(tail+8,header+60,4))
        return AG_SESSION_FORMAT;
    for (offset=AG_SESSION_HEADER; offset<AG_SESSION_FOOTER; offset+=AG_SESSION_BLOCK+4UL) {
        result=read_block(offset);
        if (result) return result;
    }
    return AG_SESSION_OK;
}
uint8_t ag_session_save(const uint8_t tag[AG_SESSION_TAG_BYTES])
{
    uint32_t size, address=AG_SESSION_BASE, offset=AG_SESSION_HEADER;
    uint8_t crc[4], tail[12];
    if (!ag_session_size(&size)) return AG_SESSION_IO;
    if (size) return AG_SESSION_NOT_EMPTY;
    memset(header,0,sizeof header);
    memcpy(header,magic,sizeof magic); header[8]=1;
    put32(header+12,AG_SESSION_BASE); put32(header+16,AG_SESSION_BYTES);
    put32(header+20,AG_SESSION_BLOCK); memcpy(header+24,tag,AG_SESSION_TAG_BYTES);
    put32(header+60,checksum(header,60));
    memcpy(tail,done,sizeof done); memcpy(tail+8,header+60,4);
    if (!ag_session_write(0,header,sizeof header)) return AG_SESSION_IO;
    while (address<AG_SESSION_BASE+AG_SESSION_BYTES) {
        if (!ag_session_memory_read(address,block,sizeof block)) return AG_SESSION_IO;
        put32(crc,checksum(block,sizeof block)^offset);
        if (!ag_session_write(offset,block,sizeof block) ||
            !ag_session_write(offset+sizeof block,crc,sizeof crc)) return AG_SESSION_IO;
        address+=sizeof block; offset+=sizeof block+4UL;
    }
    /* No completion record exists until every memory block has been written. */
    if (!ag_session_write(offset,tail,sizeof tail)) return AG_SESSION_IO;
    return ag_session_check(tag);
}
uint8_t ag_session_restore(const uint8_t tag[AG_SESSION_TAG_BYTES])
{
    uint32_t offset=AG_SESSION_HEADER, address=AG_SESSION_BASE;
    uint8_t result=ag_session_check(tag);
    if (result) return result;
    while (address<AG_SESSION_BASE+AG_SESSION_BYTES) {
        result=read_block(offset);
        if (result) return result;
        if (!ag_session_memory_write(address,block,sizeof block)) return AG_SESSION_IO;
        address+=sizeof block; offset+=sizeof block+4UL;
    }
    return AG_SESSION_OK;
}
