/* Execute the card binaries on 1984's Z80 against the PicoTron firmware.
 * Only the CPC bus, radio/lwIP callbacks and flash are simulated. */
#include "z80.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void test_boot(void), test_mode(int), test_link(int), test_connect(void);
void test_feed(const u8 *, unsigned), test_poll(unsigned), test_tcp_fin(void);
unsigned test_read(u8 *, unsigned);
int test_tcp_rx(const u8 *, unsigned);

static u8 mem[65536], wire[1100], latch;
static unsigned nw, have, selects, absent, sent[40], nsent, cycles;
static u8 inject[16];
static unsigned injected, take;
static unsigned testing_settings, proc, network_y, network_x, choice, saves, popups;
static char disk_cfg[513];
static const char *displayed;
int g_debug_enabled, cpc_frame_count; /* 1984's optional interrupt tracer */
static u8 rd(void *ctx, u16 a) { (void)ctx; return mem[a]; }
static void wr(void *ctx,u16 a,u8 v) { (void)ctx; mem[a]=v; }

static u8 in(void *ctx,u16 a)
{
    (void)ctx;
    if (a==0xf500) return (cycles%80000)<4000; /* 4 MHz / 50 Hz */
    assert(a==0xfbd1 || a==0xfbd0);
    if (absent) return 255; /* floating bus, not a presence test */
    if (a==0xfbd1) {
        test_poll(0);
        if (!have && take<injected) { latch=inject[take++]; have=1; }
        else if (!have) have=test_read(&latch,1);
        return have?255:1;
    }
    assert(have); have=0; return latch;
}

static void out(void *ctx,u16 a,u8 v)
{
    (void)ctx;
    if ((a>>8)==0x7f) return; /* kernel pages DATA in before the system file load */
    if (a==0xfbd1) {
        assert(v==33);
        ++selects; nw=have=0;
        if (!absent) test_mode(1);
        return;
    }
    assert(a==0xfbd0);
    if (absent) return;
    test_feed(&v,1);
    if (v!=0xc0) { assert(nw<sizeof wire); wire[nw++]=v; return; }
    if (nw) {
        assert(nw>=8);
        /* Discharge the lwIP connect callback after the request reaches it. */
        if (wire[1]==0x30) {
            assert(wire[6]==10 && !memcmp(wire+7,"192.0.2.10",10));
            assert(wire[17]==mem[0x1498] && wire[18]==mem[0x1499] && wire[19]==3);
            test_connect();
        }
        if (wire[1]==0x20) {
            assert(!memcmp(wire+6,"bbs.test",8));
            /* Matching seq/channel but invalid CRC. It must not hide the
             * genuine firmware DNS answer that follows it. */
            const u8 bad[]={0xc0,1,0x80,wire[2],0,1,0,7,0,0,0xc0};
            memcpy(inject,bad,sizeof bad); injected=sizeof bad; take=0;
        }
        if (wire[1]==0x32) {
            assert(nsent<sizeof sent/sizeof *sent);
            sent[nsent++]=wire[4]+256u*wire[5]; /* test lengths need no SLIP escaping */
        }
    }
    nw=0;
}

/* Only kernel services are substituted here. The shipped Settings app draws
 * the selector, hit-tests the click, builds the popup and rewrites the config. */
static void settings_service(Z80 *cpu)
{
    const char *s=(const char *)mem+cpu->hl;
    switch (cpu->pc) {
    case 0x80b1: /* register managed window */
        memcpy(mem+0x1448,s,4); proc=mem[cpu->hl+6]+256u*mem[cpu->hl+7]; break;
    case 0x803f: /* load config */
        cpu->bc=strlen(disk_cfg); assert(cpu->bc<=cpu->de);
        memcpy(mem+cpu->hl,disk_cfg,cpu->bc); break;
    case 0x8042: /* save config */
        assert(cpu->de<=512);
        memcpy(disk_cfg,s,cpu->de); disk_cfg[cpu->de]=0;
        ++saves; cpu->f |= Z80_FLAG_C; break;
    case 0x8045: cpu->a=0; break; /* empty keyboard buffer */
    case 0x807e: cpu->a=4; break; /* card present */
    case 0x800c: /* text output */
        if (!strcmp(s,"Network")) network_y=cpu->c;
        if (network_y && cpu->c==network_y && !strcmp(s,"Native")) {
            network_x=cpu->b; displayed="Native";
        }
        if (network_y && cpu->c==network_y && !strcmp(s,"PerryNet")) {
            network_x=cpu->b; displayed="PerryNet";
        }
        break;
    case 0x80ae: /* GB_UI popup */
        assert(mem[0x1700]==1 && mem[0x1703]==2);
        assert(!memcmp(mem+0x1718,"Native\0PerryNet",16));
        ++popups; cpu->c=choice; break;
    case 0x80bd: assert(!"Settings must not switch a live socket"); break;
    }
    cpu->pc=mem[cpu->sp]+256u*mem[cpu->sp+1]; cpu->sp+=2;
}

static void execute(u16 entry, const char *module)
{
    Z80 cpu;
    Z80Bus bus={.mem_read=rd,.mem_write=wr,.io_read=in,.io_write=out};
    z80_init(&cpu);
    cpu.sp=0xa000; cpu.pc=entry;
    mem[cpu.sp]=mem[cpu.sp+1]=0;
    cycles=0;
    while (cpu.pc) {
        if (testing_settings && cpu.pc>=0x8000 && cpu.pc<0x8200) {
            settings_service(&cpu); continue;
        }
        cycles+=z80_step(&cpu,&bus);
        assert(cycles<100000000);
        if (module && !memcmp(mem+0x14ec,module,11)) return;
    }
    assert(!module);
}

static void load(const char *file, unsigned start, unsigned cap)
{
    FILE *f=fopen(file,"rb");
    assert(f && fread(mem+start,1,cap,f)>0 && fgetc(f)==EOF);
    fclose(f);
}
static void put16(unsigned at, unsigned n) { mem[at]=n; mem[at+1]=n>>8; }
static unsigned get16(unsigned at) { return mem[at]+256u*mem[at+1]; }
static const char *driver;
static u8 call(u8 cmd)
{
    /* No reliance on previous .MOD BSS, or the floppy extent scratch. */
    memset(mem+0x6000,0xa5,0x2000); load(driver,0x6000,0x2000);
    memset(mem+0x149c,0x5a,4);
    mem[0x1490]=cmd; execute(0x6000,NULL); return mem[0x1491];
}
static void config(const char *s, unsigned expected)
{
    unsigned n=strlen(s);
    memcpy(mem+0x1000,s,n); put16(0x1200,n);
    execute(0x4000,NULL); assert(mem[0x133d]==expected);
}
static void select_module(const char *kernel, const char *native)
{
    unsigned mode;
    load(kernel,0x8000-128,0x3000); /* skip the card kernel's AMSDOS header */
    for (mode=0;mode<=2;mode++) {
        mem[0x133d]=mode; mem[0x134f]=0xc6; mem[0x133e]=0;
        memset(mem+0x14ec,0,11);
        execute(0x80bd,mode?"GBNETPN MOD":native); /* actual GB_NET jump table */
        assert(mem[0x133e]==0xc6);
    }
}
static void draw_settings(const char *expected)
{
    network_x=network_y=0; displayed=NULL;
    execute(0x4000,NULL); /* (re)open and read the disk */
    assert(proc);
    mem[0x1302]=3; execute(proc,NULL); /* GB_MSG_DRAW */
    if (expected) assert(network_x && displayed && !strcmp(displayed,expected));
    else assert(!network_y);
}
static void pick_network(u8 which)
{
    unsigned prev=popups;
    mem[0x1306]=network_x; mem[0x1307]=network_y; choice=which;
    mem[0x1302]=4; execute(proc,NULL); /* GB_MSG_CLICK */
    assert(popups==prev+1 && mem[0x133d]==2); /* boot route stays live */
}
static void test_settings(const char *app)
{
    const char *legacy="FONT=CLASSIC\r\nPROXY=local";
    load(app,0x4000,0x4000); testing_settings=1; mem[0x133d]=2; mem[0x1336]=0;
    strcpy(disk_cfg,legacy); draw_settings("Native");
    pick_network(255); assert(!saves && !strcmp(disk_cfg,legacy));
    pick_network(1); assert(saves==1 && !strcmp(displayed,"PerryNet"));
    assert(!strcmp(disk_cfg,"FONT=CLASSIC\r\nPROXY=local\r\nNETWORK=PERRYNET\r\n"));
    draw_settings("PerryNet");
    strcpy(disk_cfg,"NETWORK=PERRYNET\r\nNETWORK=other\r\nPROXY=local\r\n");
    draw_settings("Native"); pick_network(1); pick_network(0);
    assert(!strcmp(disk_cfg,"NETWORK=PERRYNET\r\nNETWORK=NATIVE\r\nPROXY=local\r\n"));
    draw_settings("Native");
    mem[0x1336]=1; draw_settings(NULL); /* no card-only option when booted from floppy */
    testing_settings=0;
}
int main(int argc,char **argv)
{
    unsigned i, n, got;
    u8 data[1024];
    assert(argc==6);
    select_module(argv[3],"GBNET   MOD");
    select_module(argv[4],"GBNETM4 MOD");
    test_settings(argv[5]);
    driver=argv[2]; load(argv[1],0x4000,0x1800);
    config("#NETWORK=PERRYNET\r\nXNETWORK=PERRYNET\n",0);
    config("NETWORK=PERRYNETx\n",0);
    config("NETWORK=PERRYNET\nNETWORK=NATIVE\n",0);
    config("ICONS=DEFAULT\r\nNETWORK=PERRYNET",1);
    test_boot(); mem[0x133e]=0xc6;
    absent=1; assert(!call(1)); absent=0; /* no board: bounded failure */
    assert(!call(1)); /* present, not yet associated */
    test_link(1); assert(call(1));
    n=selects;
    strcpy((char *)mem+0x2200,"bbs.test");
    assert(call(9) && !memcmp(mem+0x1494,"\300\0\2\12",4));
    put16(0x1498,2323); assert(call(2) && call(3));
    mem[0x133e]=0xc7; assert(!call(1) && !call(6)); /* cannot close Telnet from Browser */
    mem[0x133e]=0xc6; assert(call(1) && call(8) && !get16(0x1492));
    assert(n==selects);
    for (i=0;i<sizeof data;i++) data[i]=(u8)i;
    memcpy(mem+0x2200,data,sizeof data);
    put16(0x149a,1024); assert(call(4) && nsent==2 && sent[0]==512 && sent[1]==512);
    /* Leave 24 bytes of the harness's 2 KiB TCP send buffer. On the next
     * 32-byte write the firmware returns IO_ERROR with 24 bytes accepted. */
    put16(0x149a,1000); assert(call(4));
    put16(0x149a,32); assert(!call(4) && sent[4]==32 && sent[5]==8 && sent[7]==8);
    put16(0x149a,1024); assert(call(5)==2 && !get16(0x1492)); /* idle */
    assert(test_tcp_rx(data,sizeof data)==0);
    test_tcp_fin(); /* FIN must not truncate bytes buffered before it. */
    assert(call(7) && get16(0x1492)==1 && call(8));
    got=0;
    do {
        assert(call(5)==1); n=get16(0x1492);
        assert(n && n<=511 && got+n<=sizeof data);
        assert(!memcmp(mem+0x2200,data+got,n)); got+=n;
    } while (got<sizeof data);
    assert(call(5)==3 && !get16(0x1492));
    assert(call(6));
    mem[0x133e]=0xc7; put16(0x1498,80);
    assert(call(1) && call(2) && call(3));
    strcpy((char *)mem+0x2200,"GET / HTTP/1.0\r\n\r\n");
    put16(0x149a,strlen((char *)mem+0x2200)); assert(call(4));
    assert(call(6));
    puts("PerryNet: CPC config and Z80 module passed against PicoTron firmware");
    return 0;
}
