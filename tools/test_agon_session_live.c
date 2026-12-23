/* Host test of the live supervisor's lifecycle (tools/agon_session_live.c):
 * checkpoint, resume record, child, restore, and the "resume" boot after a
 * child that reset the Agon. The card is a small in-memory FAT stand-in
 * whose CREATE_NEW refuses an existing file, as FatFS does. */
#include "session_mos.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
extern uint8_t sup_suspend(void);
extern void sup_test(void);

#define FILES 10
struct file { char name[24]; uint8_t data[600]; uint32_t size; uint8_t used; };
static struct file card[FILES], at_child[FILES];
static struct file *open_file;
static uint8_t open_create;
static unsigned fault, tmp_opens, child, restores, ok, failed, samples, vdu;
static unsigned desktops, resumed, prints, keys_read, saves;
static const char *keys;
static uint8_t suspend_result, in_desktop;
static uint8_t saved_sp[3], saved_slice[64], saved_len;

void *sup_buffer;
const char *sup_args;
uint8_t sup_guest_sp[3];

static struct file *named(struct file *set, const char *name)
{
    unsigned i;
    for (i=0;i<FILES;++i)
        if (set[i].used && !strcmp(set[i].name,name)) return &set[i];
    return 0;
}
static struct file *find(const char *name) { return named(card,name); }
static struct file *make(const char *name)
{
    unsigned i;
    for (i=0;i<FILES;++i)
        if (!card[i].used) {
            memset(&card[i],0,sizeof card[i]);
            card[i].used=1;
            strcpy(card[i].name,name);
            return &card[i];
        }
    assert(!"card full");
    return 0;
}
static void put_file(const char *name, uint8_t fill, uint32_t size)
{
    struct file *f=find(name);
    if (!f) f=make(name);
    memset(f->data,fill,size);
    f->size=size;
}

uint8_t ag_session_open(const char *path,uint8_t create)
{
    struct file *f=find(path);
    if (open_file) return 0;
    if (!strcmp(path,"/LIVE.TMP")) {
        ++tmp_opens;
        /* 1 create, 2 verify, 3 its CRC for the record, 4 restore */
        if ((fault==1 && tmp_opens==1) || (fault==3 && tmp_opens==2) ||
            (fault==6 && tmp_opens==4)) return 0;
    }
    if (create) {
        if (f) return 0;        /* CREATE_NEW */
        f=make(path);
    } else if (!f) return 0;
    open_file=f;
    open_create=create;
    return 1;
}
uint8_t ag_session_close(void)
{
    if (!open_file) return 0;
    open_file=0;
    return 1;
}
uint8_t ag_session_size(uint32_t *size)
{
    if (!open_file) return 0;
    *size=open_file->size;
    return 1;
}
uint8_t ag_session_read(uint32_t offset,void *data,uint16_t size)
{
    if (!open_file || offset>open_file->size || size>open_file->size-offset) return 0;
    memcpy(data,open_file->data+offset,size);
    return 1;
}
uint8_t ag_session_write(uint32_t offset,const void *data,uint16_t size)
{
    if (!open_file || !open_create || offset+size>sizeof open_file->data) return 0;
    if (fault==9 && !strcmp(open_file->name,"/LIVE.RUN")) return 0;
    memcpy(open_file->data+offset,data,size);
    if (offset+size>open_file->size) open_file->size=offset+size;
    if (!strcmp(open_file->name,"/LIVE.OK")) ++ok;
    if (!strcmp(open_file->name,"/LIVE.FAIL")) failed=*(const uint8_t *)data;
    return 1;
}
/* A checkpoint here is its 64-byte header; bytes 60..63 differ per save. */
uint8_t ag_session_save(const uint8_t tag[16])
{
    uint8_t header[64]={0};
    assert(open_file && !strcmp(open_file->name,"/LIVE.TMP") && open_file->size==0);
    memcpy(header+24,tag,16);
    header[60]=(uint8_t)++saves;
    ag_session_write(0,header,sizeof header);
    return fault==2 ? AG_SESSION_IO : 0;
}
static uint8_t tag_matches(const uint8_t tag[16])
{
    return open_file && open_file->size==64 && !memcmp(open_file->data+24,tag,16);
}
uint8_t ag_session_check(const uint8_t tag[16])
{
    assert(tag_matches(tag));
    return fault==4 ? AG_SESSION_CORRUPT : 0;
}
uint8_t ag_session_restore(const uint8_t tag[16])
{
    ++restores;
    /* A resume boot drops the record before RAM changes: no boot loop. */
    assert(!find("/LIVE.RUN") || in_desktop);
    if (!tag_matches(tag)) return AG_SESSION_BUILD;
    return fault==7 ? AG_SESSION_IO : 0;
}
uint8_t ag_session_memory_read(uint32_t address,void *data,uint16_t size)
{
    assert(address>=AG_SESSION_BASE && address<AG_SESSION_BASE+AG_SESSION_BYTES && size==1);
    ++samples;
    *(uint8_t *)data=fault==8 ? 0 : 0xa5;
    return 1;
}
uint32_t ag_session_crc32(uint32_t crc,const uint8_t *p,uint16_t n)
{
    uint8_t i;
    crc=~crc;
    while (n--) {
        crc^=*p++;
        for (i=0;i<8;++i) crc=(crc>>1)^((crc&1) ? 0xedb88320u : 0);
    }
    return ~crc;
}
uint8_t sup_delete(void)
{
    struct file *f=find((const char *)sup_buffer);
    assert(!open_file);
    if (!f) return 4;
    f->used=0;
    return 0;
}
uint8_t sup_getkey(void) { ++keys_read; assert(keys && *keys); return (uint8_t)*keys++; }
uint8_t sup_child(void)
{
    struct file *run=find("/LIVE.RUN");
    assert(vdu==3);
    /* The commit point comes first: a reset from here on can be resumed. */
    assert(run && run->size==128 && find("/LIVE.TMP"));
    memcpy(at_child,card,sizeof card);
    ++child;
    return fault==5;
}
uint8_t sup_desktop(void)
{
    ++desktops;
    /* Ctrl-Y: yield_adl kept the guest's frames before calling in. */
    memcpy(sup_guest_sp,saved_sp,3);
    sup_slice_len=saved_len;
    memcpy(sup_slice,saved_slice,saved_len<=64 ? saved_len : 64);
    in_desktop=1;
    suspend_result=sup_suspend();
    in_desktop=0;
    return 0;
}
uint8_t sup_resume_desktop(void)
{
    ++resumed;
    assert(!find("/LIVE.RUN"));
    assert(!memcmp(sup_guest_sp,saved_sp,3) && sup_slice_len==saved_len &&
           !memcmp(sup_slice,saved_slice,saved_len));
    return 0;
}
void sup_print(const char *text) { (void)text; ++prints; }
void sup_vdu(const void *bytes,uint16_t count)
{
    (void)bytes;
    assert(count && !child);           /* MOS's VDP state only for a child */
    ++vdu;
}
uint8_t sup_screen_mode(void) { return 0; }

static void fresh_card(void)
{
    memset(card,0,sizeof card);
    put_file("/mos/SUPLIVE.BIN",0x51,300);
    put_file("/GEOBENCH.BIN",0x6e,500);
}
static void counters(void)
{
    tmp_opens=child=restores=ok=failed=samples=vdu=desktops=resumed=prints=keys_read=0;
}
/* Ctrl-Y from a desktop started by plain "suplive". */
static void suspend_once(void)
{
    open_file=0;
    sup_args="";
    counters();
    sup_test();
    assert(desktops==1);
}
/* MOS boots again after the child reset the Agon: the card as it was. */
static void boot_resume(const char *args, const char *typed)
{
    memcpy(card,at_child,sizeof card);
    open_file=0;
    counters();
    sup_args=args;
    keys=typed;
    fault=0;
    sup_test();
}

int main(void)
{
    unsigned i;
    saved_sp[0]=0x40; saved_sp[1]=0xfe; saved_sp[2]=4;
    saved_len=19;
    for (i=0;i<saved_len;++i) saved_slice[i]=(uint8_t)(0x90+i);

    for (fault=0;fault<=9;++fault) {
        fresh_card();
        put_file("/LIVE.TMP",0x11,64);  /* stale ones must not block a save */
        put_file("/LIVE.RUN",0x22,128);
        put_file("/LIVE.OK",0x33,8);
        suspend_once();
        assert(suspend_result==(fault!=6 && fault!=7));
        assert(child==(fault==0 || (fault>=5 && fault<=8)));
        assert(vdu==3);
        assert(restores==(child && fault!=6));
        assert(samples==(child ? 256 : 0));
        assert(ok==(fault==0));
        assert((failed!=0)==(fault!=0));
        /* The record outlives only a desktop that did not come back. */
        assert(!!find("/LIVE.RUN")==(fault==6 || fault==7));
    }
    fresh_card();
    fault=0; saved_len=65;              /* too many frames to keep */
    suspend_once();
    assert(suspend_result && !child && !vdu && failed==1 && !find("/LIVE.RUN"));
    saved_len=19;
    memset(card,0,sizeof card);         /* no files to identify the build */
    suspend_once();
    assert(suspend_result && !child && failed==1);
    puts("PASS: live handoff commits a verified record before the child, never launches after "
         "save failure, resumes only after a restore; the VDP is reset only for a child");

    /* A reset child: suspend, then boot with "resume" from the card it left. */
    fresh_card(); fault=0;
    suspend_once();
    assert(child==1);
    boot_resume("resume","xY");
    assert(keys_read==2 && restores==1 && resumed==1 && ok==1 && !desktops);
    assert(!find("/LIVE.RUN"));
    boot_resume("  RESUME","n");
    assert(!restores && !resumed && !find("/LIVE.RUN") && !find("/LIVE.TMP"));
    boot_resume("resume","\x1b");
    assert(!restores && !resumed && !find("/LIVE.RUN") && !find("/LIVE.TMP"));
    boot_resume("",0);
    assert(desktops==1 && !resumed);    /* plain suplive starts a desktop */
    boot_resume("resumex",0);
    assert(desktops==1 && !resumed);
    fresh_card();
    memcpy(at_child,card,sizeof card);  /* nothing suspended: a quiet boot */
    boot_resume("resume","");
    assert(!prints && !keys_read && !restores && !desktops && !resumed);
    puts("PASS: resume boot offers a suspended desktop, restores it after Y, discards it after "
         "N or Esc, and is silent without one");

    fresh_card(); fault=0;
    suspend_once();
    named(at_child,"/GEOBENCH.BIN")->data[0]^=1;  /* replaced after the reset */
    boot_resume("resume","y");
    assert(prints && !keys_read && !restores && !resumed && !find("/LIVE.RUN"));
    fresh_card();
    suspend_once();
    named(at_child,"/LIVE.RUN")->data[40]^=1;
    boot_resume("resume","y");
    assert(!keys_read && !restores && !resumed && !find("/LIVE.RUN") && !find("/LIVE.TMP"));
    fresh_card();
    suspend_once();
    named(at_child,"/LIVE.TMP")->data[60]^=1;     /* a checkpoint the record is not for */
    boot_resume("resume","y");
    assert(!keys_read && !restores && !resumed && !find("/LIVE.RUN"));
    fresh_card();
    suspend_once();
    memcpy(card,at_child,sizeof card); open_file=0; counters();
    sup_args="resume"; keys="y"; fault=7;
    sup_test();
    assert(restores==1 && !resumed && !find("/LIVE.RUN") && !find("/LIVE.TMP"));
    puts("PASS: resume refuses another build, a damaged record or unpaired checkpoint, and "
         "leaves no record behind a failed restore");
    return 0;
}
