/* Test-only handoff: the child may change the mode and clear VDP buffers
 * (session_resume.c rebuilds them); no active network/workers.
 *
 * Files on the card, all in its root:
 *   LIVE.TMP  the checkpoint of 40000..7FFFF (session.c)
 *   LIVE.RUN  the resume record, written only once LIVE.TMP is verified and
 *             just before the child runs; deleted when the child returns and
 *             the desktop is back, or once a resume or discard has begun.
 * A program that resets the Agon never returns: MOS boots again, and
 * autoexec.txt's "suplive resume" offers the desktop the record points to. */
#include "session_mos.h"
#include <string.h>
extern uint8_t sup_desktop(void);
/* What GEOBENCH's own exit leaves (boot.asm's cleanup), so a child sees the
 * VDP as from MOS's prompt: no sprite showing a buffer the child may delete,
 * the mouse off, MOS's mode. The resume rebuilds all of it. */
static const uint8_t mos_vdp[]={
    23,27,17,                   /* reset sprites, keep bitmaps */
    23,0,0x89,3,0,0,            /* MOS's mouse cursor, */
    23,0,0x89,1,                /* mouse off */
    23,0,0xc0,1                 /* logical coordinates */
}, cursor_on[]={23,1,1};
static const char checkpoint[]="/LIVE.TMP", pending[]="/LIVE.RUN";
static const uint8_t record_magic[8]={'G','B','R','E','S','U','M','1'};
/* The record: magic, tag, the checkpoint header's CRC, the guest's short
 * stack pointer, its frames on MOS's long stack, then a CRC of it all. */
#define REC_TAG 8
#define REC_HEADER_CRC 24
#define REC_GUEST_SP 28
#define REC_SLICE_LEN 32
#define REC_SLICE 36
#define REC_CRC 124
#define REC_BYTES 128
/* VDU 22 and MOS's mode, set in sup_test: the entry only zeroes data. */
static uint8_t mos_mode[2];
/* Which build may resume a checkpoint: this supervisor and the desktop it
 * loads, as files. A resumed desktop returns into supervisor code by address
 * and loads modules from the card, so neither may change in between. */
static uint8_t tag[AG_SESSION_TAG_BYTES], tag_ok;
static uint8_t record[REC_BYTES], readback[REC_BYTES], chunk[512];
uint8_t sup_slice[64], sup_slice_len;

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
static void delete(const char *path)
{
    sup_buffer=(void *)path;
    sup_delete();               /* absent is fine */
}
/* Test markers; a real FAT card refuses to create a file that exists. */
static void marker(const char *path, const void *data, uint16_t size)
{
    delete(path);
    if (ag_session_open(path,1)) {
        ag_session_write(0,data,size);
        ag_session_close();
    }
}
static uint8_t failure(uint8_t stage, uint8_t resumable)
{
    marker("/LIVE.FAIL",&stage,1);
    return resumable;
}
/* CRC of a whole file, into tag+at. */
static uint8_t file_crc(const char *path, uint8_t at)
{
    uint32_t size, offset=0, crc=0;
    uint16_t n;
    uint8_t ok;
    if (!ag_session_open(path,0)) return 0;
    ok=ag_session_size(&size) && size!=0;
    while (ok && offset<size) {
        n=size-offset>sizeof chunk ? sizeof chunk : (uint16_t)(size-offset);
        ok=ag_session_read(offset,chunk,n);
        crc=ag_session_crc32(crc,chunk,n);
        offset+=n;
    }
    ag_session_close();
    put32(tag+at,crc);
    return ok;
}
static uint8_t build_tag(void)
{
    tag[0]='G'; tag[1]='B'; tag[2]='L'; tag[3]='V';
    tag[12]=2;                  /* record and slice format */
    return file_crc("/mos/SUPLIVE.BIN",4) && file_crc("/GEOBENCH.BIN",8);
}
static uint8_t checkpoint_crc(uint8_t *crc)
{
    uint8_t ok;
    if (!ag_session_open(checkpoint,0)) return 0;
    ok=ag_session_read(60,crc,4);
    ag_session_close();
    return ok;
}
/* The commit point: only a verified record can make a later boot resume. */
static uint8_t write_record(void)
{
    uint32_t size;
    uint8_t ok;
    memset(record,0,sizeof record);
    memcpy(record,record_magic,sizeof record_magic);
    memcpy(record+REC_TAG,tag,sizeof tag);
    if (!checkpoint_crc(record+REC_HEADER_CRC)) return 0;
    memcpy(record+REC_GUEST_SP,sup_guest_sp,3);
    record[REC_SLICE_LEN]=sup_slice_len;
    memcpy(record+REC_SLICE,sup_slice,sup_slice_len);
    put32(record+REC_CRC,ag_session_crc32(0,record,REC_CRC));
    if (!ag_session_open(pending,1)) return 0;
    ok=ag_session_write(0,record,sizeof record);
    ag_session_close();
    if (ok && ag_session_open(pending,0)) {
        ok=ag_session_size(&size) && size==sizeof record &&
           ag_session_read(0,readback,sizeof readback) &&
           !memcmp(record,readback,sizeof record);
        ag_session_close();
    } else ok=0;
    if (!ok) delete(pending);
    return ok;
}

uint8_t sup_suspend(void)
{
    uint8_t result, child_result;
    uint8_t byte;
    uint32_t address;
    /* A pre-launch failure leaves RAM intact, so it is safe to resume. */
    if (!tag_ok || !sup_slice_len || sup_slice_len>sizeof sup_slice) return failure(1,1);
    sup_vdu(mos_vdp,sizeof mos_vdp);
    sup_vdu(mos_mode,sizeof mos_mode);
    sup_vdu(cursor_on,sizeof cursor_on);
    sup_print("GEOBENCH: saving the desktop...\r\n");
    /* A record left from before belongs to an older checkpoint: drop both. */
    delete(pending);
    delete(checkpoint);
    if (!ag_session_open(checkpoint,1)) return failure(1,1);
    result=ag_session_save(tag);
    ag_session_close();
    if (result || !ag_session_open(checkpoint,0)) return failure(2,1);
    result=ag_session_check(tag);
    ag_session_close();
    if (result) return failure(3,1);
    if (!write_record()) return failure(7,1);
    child_result=sup_child();
    for (address=AG_SESSION_BASE; address<AG_SESSION_BASE+AG_SESSION_BYTES; address+=1024)
        if (!ag_session_memory_read(address,&byte,1) || byte!=0xa5) child_result=1;
    /* Even a child error can have changed RAM. Restore or abandon the guest.
     * An abandoned guest keeps its record: a later boot may still resume it. */
    if (!ag_session_open(checkpoint,0)) return failure(4,0);
    result=ag_session_restore(tag);
    ag_session_close();
    if (result) return failure(5,0);
    delete(pending);
    if (child_result) return failure(6,1);
    marker("/LIVE.OK","restored",8);
    return 1;
}

/* 0: a record that may be resumed, 1: none, 2: damaged or unpaired. */
static uint8_t read_record(void)
{
    uint32_t size;
    uint8_t ok, crc[4];
    if (!ag_session_open(pending,0)) return 1;
    ok=ag_session_size(&size) && size==sizeof record && ag_session_read(0,record,sizeof record);
    ag_session_close();
    if (!ok || memcmp(record,record_magic,sizeof record_magic) ||
        get32(record+REC_CRC)!=ag_session_crc32(0,record,REC_CRC) ||
        !record[REC_SLICE_LEN] || record[REC_SLICE_LEN]>sizeof sup_slice) return 2;
    if (!checkpoint_crc(crc) || memcmp(crc,record+REC_HEADER_CRC,4)) return 2;
    return 0;
}
static void discard(const char *why)
{
    sup_print(why);
    sup_print("The suspended desktop is discarded.\r\n");
    delete(pending);
    delete(checkpoint);
}
static void resume(void)
{
    uint8_t found=read_record(), key;
    if (found==1) return;       /* nothing suspended: an ordinary boot */
    sup_print("\r\nGEOBENCH: a desktop was suspended for a program that reset the Agon.\r\n");
    if (found) { discard("Its saved files are damaged or do not match.\r\n"); return; }
    if (!tag_ok || memcmp(record+REC_TAG,tag,sizeof tag)) {
        discard("It was saved by another GEOBENCH or supervisor build.\r\n");
        return;
    }
    sup_print("Resume it? (Y/N) ");
    do {
        key=sup_getkey();
        if (key==27) key='n';
        key|=0x20;
    } while (key!='y' && key!='n');
    if (key=='n') { discard("N\r\n"); return; }
    sup_print("Y\r\nRestoring the desktop...\r\n");
    /* No record past this point: whatever happens next, the following boot
     * cannot loop back into this checkpoint. */
    delete(pending);
    if (!ag_session_open(checkpoint,0)) { discard("Its checkpoint cannot be read.\r\n"); return; }
    found=ag_session_restore(tag);
    ag_session_close();
    if (found) { discard("Its checkpoint failed to restore.\r\n"); return; }
    memcpy(sup_guest_sp,record+REC_GUEST_SP,3);
    sup_slice_len=record[REC_SLICE_LEN];
    memcpy(sup_slice,record+REC_SLICE,sup_slice_len);
    marker("/LIVE.OK","resumed.",8);
    if (sup_resume_desktop()) sup_print("Supervisor: stopped; desktop was not resumed\r\n");
}
static uint8_t resume_requested(void)
{
    const char *p=sup_args, *word="resume";
    if (!p) return 0;
    while (*p==' ') ++p;
    while (*word) if ((*p++|0x20)!=*word++) return 0;
    return !*p || *p==' ' || *p=='\r';
}
void sup_test(void)
{
    uint8_t resuming=resume_requested();
    mos_mode[0]=22;
    mos_mode[1]=sup_screen_mode();
    tag_ok=build_tag();
    if (resuming) resume();
    else if (sup_desktop()) sup_print("Supervisor: stopped; desktop was not resumed\r\n");
}
