/* Run the assembled kernel on 1984's Z80 and CH376 against a disposable QA
 * image. Arguments: GBKERN.RAW, RASM -s -sl symbols, image, SETTINGS.APP. */
#include "z80.h"
#include "ch376.h"
#include "leds.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int g_debug_enabled, cpc_frame_count;
void leds_ping(LedId id) { (void)id; }

static u8 ram[65536], file[16384];
static CH376 chip;
static unsigned opens, payload;
static u8 cmd, length_byte;
static FILE *symbols;

static unsigned sym(const char *name)
{
    char line[256], label[128];
    unsigned value;
    rewind(symbols);
    while (fgets(line,sizeof(line),symbols))
        if (sscanf(line,"%127s #%x",label,&value)==2 && !strcmp(label,name))
            return value;
    fprintf(stderr,"Missing RASM label: %s\n",name);
    exit(1);
}
static void word(unsigned addr, unsigned v) { ram[addr]=v; ram[addr+1]=v>>8; }
static unsigned getword(unsigned addr) { return ram[addr]+256u*ram[addr+1]; }
static u8 rd(void *ctx,u16 addr) { (void)ctx; return ram[addr]; }
static void wr(void *ctx,u16 addr,u8 v) { (void)ctx; ram[addr]=v; }
static u8 input(void *ctx,u16 port)
{
    (void)ctx; assert(port==0xfe80 || port==0xfe81);
    if (port==0xfe80 && cmd==0x27) {
        if (length_byte) length_byte=0;
        else ++payload;
    }
    return ch376_read(&chip,port&1);
}
static void output(void *ctx,u16 port,u8 v)
{
    (void)ctx; assert(port==0xfe80 || port==0xfe81);
    if (port==0xfe81) {
        cmd=v; length_byte=1;
        if (v==0x32) ++opens;
    }
    ch376_write(&chip,port&1,v);
}
static Z80 run(const char *label, unsigned flags)
{
    Z80 cpu;
    Z80Bus bus={.mem_read=rd,.mem_write=wr,.io_read=input,.io_write=output};
    z80_init(&cpu);
    cpu.sp=0xbe00; word(cpu.sp,0);
    cpu.pc=sym(label); cpu.d=flags;
    for (unsigned steps=0; cpu.pc; steps++) {
        assert(steps<2000000);
        z80_step(&cpu,&bus);
    }
    return cpu;
}
static int load(unsigned flags, unsigned offset, unsigned cap)
{
    ram[0x144f]=flags; word(0x144c,offset); ram[0x144e]=offset>>16;
    word(0x14f7,0x4000); word(0x14f9,cap);
    memset(ram+0x4000,0x9a,cap+1);
    Z80 cpu=run("FSALB_LOAD_FILE",0);
    assert(ram[0x4000+cap]==0x9a);
    return !!(cpu.f & Z80_FLAG_C);
}
static unsigned read_file(unsigned flags, unsigned offset, unsigned cap, int success)
{
    opens=0;
    assert(load(flags,offset,cap)==success);
    if (!success) return 0;
    assert(opens==1); /* no FLOPPYSV reload or second whole-app read */
    unsigned n=getword(0x14e8);
    assert(n<=cap && !getword(0x14ea));
    if (n) assert(!memcmp(ram+0x4000,file+offset,n));
    return n;
}
int main(int argc,char **argv)
{
    assert(argc==5);
    FILE *f=fopen(argv[1],"rb");
    assert(f && fread(ram+0x8000,1,0x4000,f)>0 && feof(f)); fclose(f);
    symbols=fopen(argv[2],"r"); assert(symbols);
    f=fopen(argv[4],"rb"); assert(f);
    unsigned size=fread(file,1,sizeof(file),f);
    assert(size>1024 && size<sizeof(file)); fclose(f);
    ch376_init(&chip); ch376_open(&chip,argv[3]); assert(chip.mounted);
    ram[0x144f]=ram[0x1705]=0xff; run("FS_INIT",0);
    unsigned boot_flags=ram[0x144f] | ram[0x1705];
    run("FS_SYSDIR_ENTER",0);
    memcpy(ram+0x14ec,"SETTINGSAPP",11);
    /* Compare the two paths gb_app_probe takes: a prefix, or, if refused,
       reopening the whole app to extract that prefix. */
    opens=payload=0;
    if (!load(0x80,0,1024)) assert(load(0,0,size));
    assert(!memcmp(ram+0x4000,file,1024));

    ram[0x1705]='T'; /* fourth character of an Albireo storage filename */
    word(0x1300,0x7000); ram[0x7000]=0xc9; /* registered handler: RET */
    ram[0x14a2]=10; ram[0x14a3]=3;
    int click=!(run("MENU_DISPATCH",1).d & 1) && ram[0x1302]==1 && ram[0x1303]==10;
    fprintf(stderr,"Icon probe: %u file opens, %u payload bytes; System click %s.\n",
            opens,payload,click?"delivered":"ignored");
    assert(click && opens==1 && payload==1024 && !boot_flags);
    ram[sym("WM_UI_MODAL")]=1; ram[0x1705]=0; ram[0x1302]=0;
    assert((run("MENU_DISPATCH",1).d & 1) && !ram[0x1302]);
    ram[sym("WM_UI_MODAL")]=0;
    ram[0x1705]=1; /* legacy app-owned modal form */
    assert((run("MENU_DISPATCH",1).d & 1) && !ram[0x1302]);
    ram[0x1705]=0;

    assert(read_file(0x80,0,1024,1)==1024);
    assert(read_file(1,317,77,1)==77 && !(ram[0x144f]&1));
    assert(read_file(1,size-17,512,1)==17);
    assert(read_file(1,size,512,1)==0);
    assert(read_file(0,0,size,1)==size);
    read_file(0,0,1024,0); /* a bounded prefix must not change full-load semantics */
    run("FS_SYSDIR_LEAVE",0);
    memcpy(ram+0x14ec,"MISSING APP",11);
    read_file(1,0,512,0); assert(!(ram[0x144f]&1));
    ch376_close(&chip); fclose(symbols);
    printf("System click, modal guard and Albireo reads passed (%u-byte app, 1024-byte probe).\n",size);
    return 0;
}
