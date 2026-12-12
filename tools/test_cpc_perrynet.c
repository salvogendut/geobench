/* Execute the card binaries on 1984's Z80 against the PicoTron firmware.
 * Only the CPC bus, radio/lwIP callbacks and flash are simulated. */
#include "z80.h"
#include "perrynet.h"
#include "protocol.h"
#include "gbpicotron.h"
#include "../apps/telnet/charset4.h"
#include "../apps/telnet/charset.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void test_boot(void), test_mode(int), test_link(int), test_connect(void);
void test_feed(const u8 *, unsigned), test_poll(unsigned), test_tcp_fin(void);
unsigned test_read(u8 *, unsigned);
unsigned test_join_count(void);
void test_join_outcome(int), test_link_state(int);
int test_tcp_rx(const u8 *, unsigned);

static u8 mem[65536], wire[1100], latch;
static unsigned nw, have, selects, absent, sent[40], nsent, cycles;
static unsigned long long total_cycles, driver_cycles, parser_cycles, render_cycles;
static unsigned profile_base, parser_a, parser_b, parser_c, parser_d, parser_e, parser_f;
static unsigned render_a, render_b, render_c, render_d;
static unsigned last_bus;
static protocol uart;
static unsigned db9, refuse_fast, fast_probes, changes, closes, socket_closes;
static unsigned cache_test, loads, fail_load, guest_calls, native_ops;
static u8 clr_translation=16;
static u8 session_tx[128];
static u8 terminal_inks[5];
static u8 bench_page[24*81+14];
static unsigned long long bench_start, bench_driver_start, bench_parser_start, bench_render_start;
static unsigned bench_credit;
static u8 frame_page[6+12*42+7];
static u8 iac_stream[307];
static unsigned iac_credit;
static unsigned long long iac_start;
unsigned test_credit(void);
static u8 telnet_cfg[512];
static unsigned telnet_cfg_len, telnet_cfg_bad;
static unsigned capture, tx_size, screen_mode;
static void check_cell(unsigned row,unsigned col,u8 ch,int reverse)
{
    unsigned fs=screen_mode==2, base=0xc000+(fs?0:241)+row*80+col;
    for(unsigned i=0;i<8;i++) {
        u8 g=fs?fs_charset[(ch-32)*8+i]:fs4_charset[(ch-32)*8+i];
        if(!fs) g=(g<<4)|(~g&15);
        if(mem[base+0x800*i]!=(u8)(g^(reverse?255:0))) {
            fprintf(stderr,"screen: expected '%c' at row %u col %u (scan %u): ",ch,row,col,i);
            for(unsigned x=0;x<80;x++) {
                unsigned c=32,j;
                for(;c<128;c++) {
                    for(j=0;j<8;j++)
                        if(mem[0xc000+row*80+x+0x800*j]!=(fs_charset[(c-32)*8+j]^(reverse?255:0))) break;
                    if(j==8) break;
                }
                fputc(c<128?(int)c:'?',stderr);
            }
            fputc('\n',stderr); abort();
        }
    }
}
static int cell_matches(unsigned row,unsigned col,u8 ch)
{
    unsigned base=0xc000+row*80+col;
    for(unsigned i=0;i<8;i++)
        if(mem[base+0x800*i]!=fs_charset[(ch-32)*8+i]) return 0;
    return 1;
}
static void check_pace(void)
{
    if (last_bus) assert(cycles-last_bus>=(mem[0x133f]==4?160u:800u));
    last_bus=cycles;
}
static u8 inject[16];
static unsigned injected, take;
static unsigned testing_settings, proc, network_y, network_x, choice, saves, popups;
static char disk_cfg[513];
static const char *displayed;
static unsigned terminal, ticks, wifi_join_polls, join_after;
static unsigned testing_nettest, nt_ticks, nt_init_calls, nt_rejoin_calls, nt_status_calls, nt_dns_calls;
static unsigned nt_fail_first, nt_status_mode;
static u8 nt_rejoin_result;
static char nt_last_fail[64];
static u8 terminal_key(void);
static u8 app_page[0x4000], driver_page[0x4000];
static u8 call(u8 cmd);

static unsigned symbol_offset(const char *file, const char *target, int local)
{
    FILE *f=fopen(file,"r");
    char line[256], name[128], flags[16];
    unsigned area, addr;
    assert(f);
    while(fgets(line,sizeof line,f)) {
        int found=local ? sscanf(line," %u %127s %x %15s",&area,name,&addr,flags)==4 && area==(unsigned)(local-1)
                        : sscanf(line," %x %127s",&addr,name)==2;
        if(found && !strcmp(name,target)) { fclose(f); return addr; }
    }
    fclose(f);
    fprintf(stderr,"missing %s in %s\n",target,file);
    abort();
}

static void profile_init(const char *map, const char *sym)
{
    profile_base=symbol_offset(map,"_main",0)-symbol_offset(sym,"_main",1);
#define P(name) (profile_base+symbol_offset(sym,"_" name,1))
    parser_a=P("vt_reset"); parser_b=P("draw_cpc_row");
    parser_c=P("tn_option"); parser_d=P("split_target");
    parser_e=P("pump_recv"); parser_f=P("send_key");
    render_a=P("draw_cpc_row"); render_b=P("scr_set_mode");
    render_c=P("m2_clear"); render_d=P("ser_in_data");
#undef P
    assert(parser_a<parser_b && parser_c<parser_d && parser_e<parser_f &&
           render_a<render_b && render_c<render_d);
}

static void report_bench(const char *name, unsigned bytes)
{
    unsigned long long total=total_cycles-bench_start;
    unsigned long long driver=driver_cycles-bench_driver_start;
    unsigned long long parser=parser_cycles-bench_parser_start;
    unsigned long long render=render_cycles-bench_render_start;
    assert(driver+parser+render<=total);
    printf("Telnet %s: %u bytes, %.1f ms, %.0f bytes/s; cycles total %llu, driver %llu, parser %llu, renderer %llu, other %llu\n",
           name,bytes,total/4000.0,bytes*4000000.0/total,
           total,driver,parser,render,total-driver-parser-render);
}
int g_debug_enabled, cpc_frame_count; /* 1984's optional interrupt tracer */
static u8 rd(void *ctx, u16 a) { (void)ctx; return mem[a]; }
static void wr(void *ctx,u16 a,u8 v) { (void)ctx; mem[a]=v; }

static u8 in(void *ctx,u16 a)
{
    (void)ctx;
    if (a==0xf500) return (cycles%80000)<4000; /* 4 MHz / 50 Hz */
    if (a==0xfbd8 && terminal) return 255; /* legacy serial absent */
    assert(a==0xfbd1 || a==0xfbd0);
    check_pace();
    if (absent) return 255; /* floating bus, not a presence test */
    if (db9) {
        u8 v=protocol_read(&uart,a==0xfbd1);
        protocol_read_commit(&uart,a==0xfbd1); return v;
    }
    if (a==0xfbd1) {
        test_poll(0);
        if (!have && take<injected) { latch=inject[take++]; have=1; }
        else if (!have) have=test_read(&latch,1);
        return have?255:1;
    }
    if (!have) {
        test_poll(0);
        if (take<injected) { latch=inject[take++]; have=1; }
        else have=test_read(&latch,1);
    }
    if (!have) return 0; /* empty data port in a fast burst */
    have=0; return latch;
}

static void out(void *ctx,u16 a,u8 v)
{
    (void)ctx;
    if ((a>>8)==0x7f) return; /* kernel pages DATA in before the system file load */
    check_pace();
    if (a==0xfbd1) {
        if (v!=33) {
            if (v==32) { db9=1; test_mode(0); }
            assert(db9); protocol_write(&uart,true,v);
            if(uart.pending_baud)
                protocol_baud_applied(&uart,uart.pending_baud,uart.pending_baud);
            return;
        }
        db9=0;
        ++selects; nw=have=0;
        if (!absent) test_mode(1);
        return;
    }
    assert(a==0xfbd0);
    if (absent) return;
    if (db9) { protocol_write(&uart,false,v); return; }
    test_feed(&v,1);
    if (v!=0xc0) { assert(nw<sizeof wire); wire[nw++]=v; return; }
    if (nw) {
        assert(nw>=8);
        if (wire[1]==0x70) {
            ++fast_probes;
            if(refuse_fast) while(test_read(&latch,1)) {}
        }
        /* Discharge the lwIP connect callback after the request reaches it. */
        if (wire[1]==0x30) {
            assert(wire[6]==10 && !memcmp(wire+7,"192.0.2.10",10));
            assert(wire[17]==mem[0x1498] && wire[18]==mem[0x1499] && wire[19]==3);
            test_connect();
        }
        if (wire[1]==0x31) socket_closes++;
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
            if(capture) {
                unsigned i=6;
                for(unsigned j=0;j<wire[4];++j) {
                    u8 b=wire[i++];
                    if(b==0xdb) b=wire[i++]==0xdc?0xc0:0xdb;
                    assert(tx_size<sizeof session_tx); session_tx[tx_size++]=b;
                }
            }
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

/* Run the packaged Telnet UI and network code. Fake only the WM, keyboard
 * and clock services; GB_NET swaps the app page for the real driver page. */
static void terminal_service(Z80 *cpu)
{
    switch(cpu->pc) {
    case 0x805d: assert(!memcmp(mem+cpu->hl,"\0\0\120\310",4));
        proc=mem[cpu->hl+4]+256u*mem[cpu->hl+5]; break;
    case 0x8063:
        assert(screen_mode==1 && !mem[0x130a] && !mem[0x14ff]);
        for(unsigned j=0;j<5;j++) assert(terminal_inks[j]==mem[0x122c+j]);
        ++closes; break;
    case 0x80ae: case 0x801e: case 0x800c: assert(!"Mode 1 UI in fullscreen"); break;
    case 0x807e: cpu->a=4; break; /* Disk C present */
    case 0x8081: assert(cpu->a==0); break; /* boot drive is Disk C */
    case 0x8072: break;
    case 0x8051: assert(!memcmp(mem+cpu->hl,"TELNET  CFG",11)); break;
    case 0x803f:
        assert(cpu->de>=512);
        memcpy(mem+cpu->hl,telnet_cfg,512);
        cpu->b=telnet_cfg_len>>8; cpu->c=telnet_cfg_len;
        break;
    case 0x8042:
        assert(cpu->de==67 && !memcmp(mem+cpu->hl,"GTC1",4));
        memcpy(telnet_cfg,mem+cpu->hl,67);
        telnet_cfg_len=67;
        cpu->f|=Z80_FLAG_C;
        break;
    case 0xbd0d: cpu->hl=(u16)(65500+(ticks+=100)); break; /* wraps during join */
    case 0xbc0e: ++changes; screen_mode=cpu->a; break;
    case 0xbc32: assert(cpu->a<4 && cpu->b==cpu->c); terminal_inks[cpu->a]=cpu->b; break;
    case 0xbc38: assert(cpu->b==cpu->c); terminal_inks[4]=cpu->b; break;
    case 0xbb2a: assert(cpu->a==16); cpu->a=clr_translation; break;
    case 0xbb27: assert(cpu->a==16); clr_translation=cpu->b; break;
    case 0xbb09: cpu->a=terminal_key();
        if(cpu->a) cpu->f|=Z80_FLAG_C; else cpu->f&=~Z80_FLAG_C;
        break;
    case 0x80bd: {
        u8 cmd=mem[0x1490], s;
        const unsigned pico=(cmd>>7)^mem[0x133d];
        cmd&=127; mem[0x1490]=cmd;
        if(!pico) {
            assert(cmd>=1 && cmd<=9);
            native_ops|=1u<<cmd;
            cpu->c=mem[0x1491]=cmd==5?2:1;
            mem[0x1492]=mem[0x1493]=0; break;
        }
        if (cmd==PT_WIFI_STATUS && ++wifi_join_polls==join_after) test_link(1);
        memcpy(app_page,mem+0x4000,sizeof app_page);
        memcpy(mem+0x4000,driver_page,sizeof driver_page);
        terminal=0; s=call(cmd); terminal=1;
        memcpy(driver_page,mem+0x4000,sizeof driver_page);
        memcpy(mem+0x4000,app_page,sizeof app_page);
        cpu->c=s; break;
    }
    }
    cpu->pc=mem[cpu->sp]+256u*mem[cpu->sp+1]; cpu->sp+=2;
}

static void nettest_service(Z80 *cpu)
{
    switch(cpu->pc) {
    case 0x80b1:
        memcpy(mem+0x1448,mem+cpu->hl,4);
        proc=mem[cpu->hl+6]+256u*mem[cpu->hl+7];
        break;
    case 0x80bd: {
        u8 op=mem[0x1490], result=1;
        if(op==1) result=(++nt_init_calls==1 && nt_fail_first)?0:1;
        else if(op==PT_WIFI_REJOIN) { ++nt_rejoin_calls; result=nt_rejoin_result; }
        else if(op==PT_WIFI_STATUS) {
            ++nt_status_calls;
            result=nt_status_mode==1?PT_JOINING:
                   nt_status_mode==2?PT_NO_AP:
                   nt_status_calls<3?PT_JOINING:PT_ONLINE;
        }
        else if(op==9) { ++nt_dns_calls; memcpy(mem+0x1494,"\300\0\2\12",4); }
        mem[0x1491]=cpu->c=result;
        break;
    }
    case 0x800c:
        if(!strncmp((char *)mem+cpu->hl,"FAIL:",5))
            snprintf(nt_last_fail,sizeof nt_last_fail,"%s",mem+cpu->hl);
        break;
    case 0xbd0d: cpu->hl=(u16)(65500+(nt_ticks+=100)); break;
    default: break; /* visual services do not affect the diagnostic's state */
    }
    cpu->pc=mem[cpu->sp]+256u*mem[cpu->sp+1]; cpu->sp+=2;
}

static void execute(u16 entry, const char *module)
{
    Z80 cpu;
    Z80Bus bus={.mem_read=rd,.mem_write=wr,.io_read=in,.io_write=out};
    z80_init(&cpu);
    if(entry==0x80ae) cpu.a=0; /* GB_UI, not the named Browser overlay */
    cpu.sp=terminal?0xb000:0xb800; cpu.pc=entry;
    mem[cpu.sp]=mem[cpu.sp+1]=0;
    cycles=last_bus=0;
    while (cpu.pc) {
        /* Substitute only the disk call and overlay body. The kernel still
         * chooses the filename, maps/restores the bank and manages its tag. */
        if(cache_test && mem[cpu.pc]==0xcd && cpu.hl==0x6000 &&
           mem[0x14f8]==0x60 && mem[0x14fa]==0x20 && mem[cpu.pc-3]==0x22) {
            if(!module || memcmp(mem+0x14ec,module,11)) {
                fprintf(stderr,"load %u: expected %s, got %.11s\n",loads+1,module?module:"no read",mem+0x14ec);
                abort();
            }
            ++loads; mem[0x6000]=fail_load?0:module[2]; /* observable overwrite */
            cpu.pc+=3; cpu.f=fail_load?0:Z80_FLAG_C; continue;
        }
        if(cache_test && cpu.pc==0x6000) {
            ++guest_calls;
            assert(mem[0x6000]);
            mem[0x1491]=mem[0x6000]; /* N=network, U=UI */
            cpu.pc=mem[cpu.sp]+256u*mem[cpu.sp+1]; cpu.sp+=2; continue;
        }
        if (terminal && ((cpu.pc>=0x8000 && cpu.pc<0x8200) || cpu.pc==0xbd0d ||
                         cpu.pc==0xbc0e || cpu.pc==0xbc32 || cpu.pc==0xbc38 ||
                         cpu.pc==0xbb09 || cpu.pc==0xbb27 || cpu.pc==0xbb2a)) {
            terminal_service(&cpu); continue;
        }
        if (testing_nettest && ((cpu.pc>=0x8000 && cpu.pc<0x8200) || cpu.pc==0xbd0d)) {
            nettest_service(&cpu); continue;
        }
        if (testing_settings && cpu.pc>=0x8000 && cpu.pc<0x8200) {
            settings_service(&cpu); continue;
        }
        { u16 pc=cpu.pc;
          unsigned step=z80_step(&cpu,&bus); cycles+=step; total_cycles+=step;
          if(entry==0x6000) driver_cycles+=step;
          else if(terminal) {
              if((pc>=parser_a && pc<parser_b) || (pc>=parser_c && pc<parser_d) ||
                 (pc>=parser_e && pc<parser_f))
                  parser_cycles+=step;
              else if((pc>=render_a && pc<render_b) || (pc>=render_c && pc<render_d))
                  render_cycles+=step;
          } }
        assert(cycles<100000000);
    }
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
    load(kernel,0x8000-128,0x3000); /* skip AMSDOS header */
    cache_test=1; loads=guest_calls=0;
    mem[0x133d]=0; put16(0x14f7,0x4123); put16(0x14f9,512);
    for(unsigned i=0;i<64;i++) {
        mem[0x134f]=(i&1)?0xc7:0xc6; mem[0x133e]=0;
        execute(0x80bd,i?NULL:native);
        assert(mem[0x1491]=='N' && mem[0x133e]==mem[0x134f]);
        assert(get16(0x14f7)==0x4123 && get16(0x14f9)==512);
    }
    assert(loads==1 && guest_calls==64);
    execute(0x80ae,"GBUI    MOD"); assert(mem[0x1491]=='U');
    execute(0x80bd,native); assert(loads==3);
    mem[0x133d]=1; fail_load=1; execute(0x80bd,"GBNETPN MOD");
    assert(!mem[0x1491] && guest_calls==66);
    fail_load=0; execute(0x80bd,"GBNETPN MOD");
    execute(0x80bd,NULL);
    mem[0x133d]=0; execute(0x80bd,native);
    assert(loads==6 && guest_calls==69);
    mem[0x1490]=0x85; execute(0x80bd,"GBNETPN MOD");
    assert(mem[0x1490]==5 && !mem[0x133d]);
    mem[0x133d]=1; mem[0x1490]=0x84; execute(0x80bd,native);
    assert(mem[0x1490]==4 && mem[0x133d]==1);
    cache_test=0;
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
    assert(popups==prev+1 && mem[0x133d]==1); /* selector must not rewrite the live default */
}
static void test_settings(const char *app)
{
    const char *legacy="FONT=CLASSIC\r\nPROXY=local";
    load(app,0x4000,0x4000); testing_settings=1; mem[0x133d]=1; mem[0x1336]=0;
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
static void check_text(unsigned row,unsigned col,const char *s)
{
    while(*s) check_cell(row,col++,*s++,row==0 || row==24);
}

/* Script firmware key reads, not app callbacks. Each marker checks what the
 * user sees or injects peer traffic before the next keystroke. */
enum { HOME=256, NO_REPAINT, THEME, SAVED, NO_SSID, SET_SSID, WAIT_TIMEOUT, JOIN_OK, IP, BANNER, TEXT,
       BENCH_START, BENCH_END, FRAME_START, FRAME_END, IAC_STREAM, IAC_CHECK,
       TX, BAR, FIN, DISCONNECTED, RAW, RAW_TEXT, DB9_RX, DB9_TEXT, DB9_TX,
       LEGACY_ABSENT, END };
static const unsigned keys[]={
    HOME,' ',0xf0,NO_REPAINT,'o','I',THEME,'w',SAVED,27,HOME,'r',NO_SSID,' ',SET_SSID,'r',0xfc,HOME,'r',WAIT_TIMEOUT,' ',HOME,
    JOIN_OK,'r',IP,' ',HOME,'c',0xfc,HOME,
    'c','b','b','s','.','t','e','s','t',':','2','3','2','3',13,
    BANNER,0,TEXT,BENCH_START,BENCH_END,FRAME_START,FRAME_END,'o','d','q',0xf2,0xe0,BAR,'e','n','b','m',0xfc,127,13,0xf4,0xf7,0xe2,16,TX,IAC_STREAM,IAC_CHECK,
    0xe0,'d',DISCONNECTED,'o','x',27,'c',13,RAW,0,RAW_TEXT,FIN,0,DISCONNECTED,
    'o','m',27,'c',DB9_RX,0,DB9_TEXT,'v',DB9_TX,0xe0,'d',DISCONNECTED,
    'o','j',27,'c',LEGACY_ABSENT,' ',HOME,'o','m','v',27,'c',13,'v',0xe0,'d',DISCONNECTED,'q',END
};
static const unsigned native_keys[]={HOME,'o','m',27,'c',DB9_RX,0,DB9_TEXT,'v',DB9_TX,0xe0,'d',DISCONNECTED,'q',END};
static const unsigned invalid_keys[]={HOME,'q',END};
static const unsigned *script;
static unsigned key_pos,boot_default;
static u8 terminal_key(void)
{
    for (;;) {
        unsigned k=script[key_pos++];
        assert(screen_mode==2 && changes==1 && clr_translation==0xe2 && mem[0x130a]);
        assert(mem[0x133d]==boot_default);
        switch(k) {
        case HOME:
        case DISCONNECTED:
            check_text(0,0," PICOTERM 1.0");
            check_text(24,0," In a session: COPY menu bar");
            if(key_pos==1 && boot_default) check_text(4,1,"Bus      fast");
            if(key_pos==1) assert(terminal_inks[1]==(telnet_cfg_len && !telnet_cfg_bad?18:15));
            if(k==DISCONNECTED) check_text(22,2,"Disconnected");
            if(key_pos==1) mem[0xc000+23*80+40]=0x5a;
            break;
        case NO_REPAINT: assert(mem[0xc000+23*80+40]==0x5a); break;
        case THEME:
            check_text(17,2,"I  Theme             green");
            assert(terminal_inks[0]==0 && terminal_inks[1]==18 && terminal_inks[4]==0);
            break;
        case SAVED:
            check_text(23,2,"Settings saved");
            assert(telnet_cfg_len==67 && !memcmp(telnet_cfg,"GTC1",4));
            break;
        case NO_SSID: check_text(4,1,"No SSID set on board"); break;
        case SET_SSID: strcpy(pn_config.ssid,"test-ap"); break;
        case WAIT_TIMEOUT:
            for(unsigned i=0;i<8;i++)
                if(mem[0xc000+24*80+1+0x800*i]!=(u8)~fs_charset[('P'-32)*8+i]) {
                    --key_pos; return 0;
                }
            assert(wifi_join_polls>=30);
            check_text(0,21,"Wi-Fi join timed out"); break;
        case JOIN_OK: wifi_join_polls=0; join_after=2; break;
        case IP:
            if(wifi_join_polls<2) { --key_pos; return 0; }
            check_text(3,1,"Wi-Fi    connected  IP "); assert(wifi_join_polls>=2); break;
        case BANNER: {
            const u8 msg[]="\xff\xfb\1\xff\xfd\x1f\xff\xfd\x1fHi\xff\xfd\x18"
                "\033[3;4H\033[7mZ\033[?1h\033[25;1H!";
            tx_size=0; capture=1; assert(test_tcp_rx(msg,sizeof msg-1)==0); break;
        }
        case TEXT:
            check_cell(0,0,'H',0); check_cell(2,3,'Z',1); check_cell(24,0,'!',1); break;
        case BENCH_START:
            memcpy(bench_page,"\033[2J\033[H",7);
            for(unsigned r=0;r<24;r++) {
                memset(bench_page+7+r*81,'A'+r%26,79);
                bench_page[7+r*81+79]='\r'; bench_page[7+r*81+80]='\n';
            }
            memcpy(bench_page+7+24*81,"\033[1;1H@",7);
            bench_start=total_cycles; bench_driver_start=driver_cycles;
            bench_parser_start=parser_cycles; bench_render_start=render_cycles;
            bench_credit=test_credit();
            assert(test_tcp_rx(bench_page,sizeof bench_page)==0);
            break;
        case BENCH_END:
            if(total_cycles-bench_start>100000000u) {
                fprintf(stderr,"screen-fill stalled after %llu cycles\n",total_cycles-bench_start);
                abort();
            }
            if(test_credit()-bench_credit<sizeof bench_page) { --key_pos; return 0; }
            for(unsigned scan=0;scan<8;scan++)
                if(mem[0xc000+scan*0x800]!=(u8)~fs_charset[('@'-32)*8+scan]) {
                    --key_pos; return 0;
                }
            check_cell(12,40,'M',1);
            check_cell(23,78,'X',1);
            assert(total_cycles-bench_start<10000000u);
            report_bench("screen-fill",sizeof bench_page);
            break;
        case FRAME_START:
            memcpy(frame_page,"\033[H\033[J",6);
            for(unsigned r=0;r<12;r++) {
                memset(frame_page+6+r*42,'A'+r,40);
                frame_page[6+r*42+40]='\r'; frame_page[6+r*42+41]='\n';
            }
            memcpy(frame_page+6+12*42,"\033[1;1H!",7);
            bench_start=total_cycles; bench_driver_start=driver_cycles;
            bench_parser_start=parser_cycles; bench_render_start=render_cycles;
            bench_credit=test_credit();
            assert(test_tcp_rx(frame_page,sizeof frame_page)==0);
            break;
        case FRAME_END:
            if(total_cycles-bench_start>100000000u) {
                fprintf(stderr,"animation frame stalled\n"); abort();
            }
            if(test_credit()-bench_credit<sizeof frame_page) { --key_pos; return 0; }
            for(unsigned scan=0;scan<8;scan++)
                if(mem[0xc000+scan*0x800]!=(u8)~fs_charset[('!'-32)*8+scan]) {
                    --key_pos; return 0;
                }
            check_cell(10,39,'K',1);
            check_cell(23,78,' ',0);
            assert(total_cycles-bench_start<3000000u);
            report_bench("animation frame",sizeof frame_page);
            break;
        case BAR: check_text(24,0," COPY: D Hang up"); break;
        case TX: {
            const u8 expected[]={255,253,1,255,251,31,255,250,31,0,80,0,25,255,240,
                255,251,24,'o','d','q',27,'O','D',8,13,0,27,'[','5','~',27,'[','F',27,'[','3','~',16};
            assert(tx_size==sizeof expected && !memcmp(session_tx,expected,tx_size)); break;
        }
        case IAC_STREAM:
            tx_size=0;
            memcpy(iac_stream,"\033[2J\033[H",7);
            memset(iac_stream+7,'a',300);
            iac_stream[126]=255; iac_stream[127]=251; iac_stream[128]=42;
            iac_stream[254]=255; iac_stream[255]=253; iac_stream[256]=43;
            iac_credit=test_credit();
            iac_start=total_cycles;
            assert(test_tcp_rx(iac_stream,sizeof iac_stream)==0);
            break;
        case IAC_CHECK: {
            const u8 expected[]={255,254,42,255,252,43};
            if(total_cycles-iac_start>=10000000u) {
                fprintf(stderr,"IAC stream: sent=%u credit=%u row3=%d\n",
                        tx_size,test_credit()-iac_credit,
                        cell_matches(3,53,'a'));
                abort();
            }
            if(tx_size<sizeof expected || test_credit()-iac_credit<sizeof iac_stream ||
               !cell_matches(3,53,'a')) {
                --key_pos; return 0;
            }
            assert(tx_size==sizeof expected && !memcmp(session_tx,expected,sizeof expected));
            check_cell(3,53,'a',0);
            break;
        }
        case RAW: tx_size=0; assert(test_tcp_rx((const u8 *)"raw\xff\xfb\1",6)==0); break;
        case RAW_TEXT: assert(!tx_size); check_cell(0,0,'r',0); break;
        case FIN: test_tcp_fin(); break;
        case DB9_RX:
            assert(db9 && uart.baud==9600 && !queue_count(&uart.rx));
            protocol_receive(&uart,'Z'); protocol_receive(&uart,255); break;
        case DB9_TEXT: check_cell(0,0,'Z',0); break;
        case DB9_TX: { u8 v; assert(queue_get(&uart.tx,&v) && v=='v' && !queue_count(&uart.tx)); break; }
        case LEGACY_ABSENT: check_text(4,1,"No USIFAC II board detected"); break;
        default: assert(k<=255); return k;
        }
    }
}
static void test_telnet(const char *app)
{
    for(unsigned i=0;i<3;i++) {
        if(i==2) { telnet_cfg[66]^=0xff; telnet_cfg_bad=1; }
        boot_default=i==0; script=i==0?keys:(i==1?native_keys:invalid_keys);
        changes=closes=key_pos=0;
        test_boot(); mem[0x133d]=boot_default; mem[0x133f]=0; mem[0x133e]=0xc6;
        terminal=1; proc=0; load(app,0x4000,0x4000); execute(0x4000,NULL); assert(proc);
        execute(proc,NULL); execute(proc,NULL);
        assert(script[key_pos]==END && closes==1 && changes==2 && clr_translation==16);
    }
    assert((native_ops & 0x7e)==0x7e);
    terminal=capture=0;
}
static void start_nettest(const char *app, u8 backend, unsigned fail_first)
{
    testing_nettest=1; nt_fail_first=fail_first;
    nt_ticks=nt_init_calls=nt_rejoin_calls=nt_status_calls=nt_dns_calls=0;
    nt_last_fail[0]=0;
    mem[0x133d]=backend;
    proc=0; load(app,0x4000,0x4000); execute(0x4000,NULL); assert(proc);
    mem[0x1302]=5;
}
static void nettest_draw(void)
{
    mem[0x1302]=3; execute(proc,NULL);
}
static void test_nettest(const char *app)
{
    nt_rejoin_result=PT_JOINING; nt_status_mode=0;
    start_nettest(app,1,1);
    mem[0x1302]=5; execute(proc,NULL);
    assert(nt_init_calls==1 && nt_rejoin_calls==1 && !nt_dns_calls);
    for(unsigned i=0;i<16 && !nt_dns_calls;i++) execute(proc,NULL);
    assert(nt_status_calls==3 && nt_init_calls==2 && nt_dns_calls==1);

    start_nettest(app,0,0);
    mem[0x1302]=5; execute(proc,NULL);
    assert(nt_init_calls==1 && !nt_rejoin_calls && !nt_status_calls);

    nt_rejoin_result=PT_NO_SSID;
    start_nettest(app,1,1);
    execute(proc,NULL); nettest_draw();
    assert(!strcmp(nt_last_fail,"FAIL: no saved Wi-Fi"));

    nt_rejoin_result=PT_JOINING; nt_status_mode=2;
    start_nettest(app,1,1);
    execute(proc,NULL);
    for(unsigned i=0;i<4;i++) execute(proc,NULL);
    nettest_draw();
    assert(!strcmp(nt_last_fail,"FAIL: Wi-Fi AP not found"));

    nt_status_mode=1;
    start_nettest(app,1,1);
    execute(proc,NULL);
    for(unsigned i=0;i<110;i++) execute(proc,NULL);
    nettest_draw();
    assert(!strcmp(nt_last_fail,"FAIL: Wi-Fi join timeout"));
    testing_nettest=0;
}
static unsigned browser_tick, browser_state, browser_status;
static void start_browser(const char *app, u8 backend, unsigned fail_first)
{
    testing_nettest=1; nt_fail_first=fail_first;
    nt_ticks=nt_init_calls=nt_rejoin_calls=nt_status_calls=nt_dns_calls=0;
    mem[0x133d]=backend;
    mem[0x3909]=mem[0x3abc]=0; /* no source-cache or image request */
    memset(mem+0x7e00,0,0x200);
    load(app,0x4000,0x4000);
    mem[browser_state]=1; /* ST_INIT, entered by the normal navigation path */
}
static const char *browser_status_line(void)
{
    unsigned at=get16(browser_status);
    assert(at>=0x4000 && at<0x8000);
    return (char *)mem+at;
}
static void test_browser(const char *app, const char *map, const char *sym)
{
    unsigned base=symbol_offset(map,"_main",0)-symbol_offset(sym,"_main",1);
    browser_tick=base+symbol_offset(sym,"_network_tick",1);
    browser_state=0x7e00+symbol_offset(sym,"_state",2);
    browser_status=0x7e00+symbol_offset(sym,"_status_text",2);

    nt_rejoin_result=PT_JOINING; nt_status_mode=0;
    start_browser(app,1,1);
    execute(browser_tick,NULL);
    assert(nt_init_calls==1 && nt_rejoin_calls==1 && mem[browser_state]==7);
    assert(!strcmp(browser_status_line(),"Joining Wi-Fi..."));
    for(unsigned i=0;i<16 && mem[browser_state]!=2;i++) execute(browser_tick,NULL);
    assert(mem[browser_state]==2 && nt_init_calls==2 && nt_status_calls==3);

    nt_rejoin_result=PT_ONLINE;
    start_browser(app,1,1);
    execute(browser_tick,NULL);
    assert(mem[browser_state]==1 && nt_rejoin_calls==1 && !nt_status_calls);
    execute(browser_tick,NULL);
    assert(mem[browser_state]==2 && nt_init_calls==2);

    start_browser(app,0,0);
    execute(browser_tick,NULL);
    assert(mem[browser_state]==2 && nt_init_calls==1 && !nt_rejoin_calls);

    nt_rejoin_result=PT_NO_SSID;
    start_browser(app,1,1);
    execute(browser_tick,NULL);
    assert(mem[browser_state]==0 && !strcmp(browser_status_line(),"No saved Wi-Fi"));

    nt_rejoin_result=PT_JOINING; nt_status_mode=2;
    start_browser(app,1,1);
    for(unsigned i=0;i<5;i++) execute(browser_tick,NULL);
    assert(mem[browser_state]==0 && !strcmp(browser_status_line(),"Wi-Fi AP not found"));

    nt_status_mode=1;
    start_browser(app,1,1);
    for(unsigned i=0;i<111;i++) execute(browser_tick,NULL);
    assert(mem[browser_state]==0 && !strcmp(browser_status_line(),"Wi-Fi join timeout"));
    testing_nettest=0;
}
int main(int argc,char **argv)
{
    unsigned i, n, got, safe_cycles;
    u8 data[1024];
    assert(argc==13);
    profile_init(argv[7],argv[8]);
    select_module(argv[3],"GBNET   MOD");
    select_module(argv[4],"GBNETM4 MOD");
    test_settings(argv[5]);
    driver=argv[2]; load(argv[1],0x4000,0x1800);
    config("#NETWORK=PERRYNET\r\nXNETWORK=PERRYNET\n",0);
    config("NETWORK=PERRYNETx\n",0);
    config("NETWORK=PERRYNET\nNETWORK=NATIVE\n",0);
    config("ICONS=DEFAULT\r\nNETWORK=PERRYNET",1);
    mem[0x1437]=3;
    mem[0x1438]=0xc5; mem[0x1439]=0xc6; mem[0x143a]=0xc7;
    mem[0x1440]=mem[0x1441]=mem[0x1442]=1;
    protocol_init(&uart); test_boot(); mem[0x133e]=0xc6;
    absent=1; assert(!call(1)); absent=0; /* no board: bounded failure */
    refuse_fast=1; assert(!call(1)); /* present, not yet associated */
    assert(fast_probes==1 && mem[0x133f]==2);
    refuse_fast=0; mem[0x133f]=1; assert(!call(1));
    assert(fast_probes==4 && mem[0x133f]==4);
    assert(call(PT_WIFI_STATUS)==PT_OFFLINE);
    assert(call(PT_WIFI_REJOIN)==PT_NO_SSID && test_join_count()==0);
    strcpy(pn_config.ssid,"test-ap");
    test_join_outcome(-1);
    assert(call(PT_WIFI_REJOIN)==PT_AUTH_FAILED && test_join_count()==1);
    test_join_outcome(1);
    assert(call(PT_WIFI_REJOIN)==PT_JOINING && test_join_count()==2);
    assert(call(PT_WIFI_REJOIN)==PT_JOINING && test_join_count()==2);
    assert(call(PT_WIFI_STATUS)==PT_JOINING);
    test_link_state(-2); assert(call(PT_WIFI_STATUS)==PT_NO_AP);
    test_link(1); assert(call(PT_WIFI_REJOIN)==PT_ONLINE && test_join_count()==2);
    assert(call(1));
    test_mode(0); assert(call(PT_WIFI_STATUS)==PT_ONLINE); /* external route reset */
    n=selects;
    strcpy((char *)mem+0x2200,"bbs.test");
    assert(call(9) && !memcmp(mem+0x1494,"\300\0\2\12",4));
    put16(0x1498,2323); assert(call(2) && call(3));
    mem[0x133e]=0xc7; assert(!call(1) && !call(6)); /* cannot close Telnet from Browser */
    put16(0x149a,1); assert(call(5)==5 && !get16(0x1492));
    put16(0x149a,2); assert(call(PT_SERIAL_OPEN)==PT_BUSY && !db9);
    assert(call(PT_WIFI_REJOIN)==PT_BUSY && test_join_count()==2);
    mem[0x133e]=0xc6; assert(call(1) && call(8) && !get16(0x1492));
    assert(n==selects);
    for (i=0;i<sizeof data;i++) data[i]=(u8)i;
    put16(0x149a,256);
    for(unsigned mode=2;mode<=4;mode+=2) {
        mem[0x133f]=mode;
        assert(test_tcp_rx(data,256)==0 && call(5)==1 && get16(0x1492)==256);
        assert(!memcmp(mem+0x2200,data,256));
        if(mode==2) safe_cycles=cycles;
        else {
            assert(cycles<safe_cycles);
            printf("256-byte firmware RX: %u safe / %u fast Z80 cycles (driver only)\n",safe_cycles,cycles);
        }
    }
    put16(0x149a,511);
    assert(test_tcp_rx(data,511)==0 && call(5)==1 && get16(0x1492)==511);
    assert(!memcmp(mem+0x2200,data,511));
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
    mem[0x1442]=0; /* Browser exits without closing; next owner must reclaim it. */
    mem[0x1442]=1;
    mem[0x133e]=0xc6;
    n=socket_closes;
    assert(call(1) && socket_closes>n && mem[0x1442]==1);
    assert(call(2) && call(3) && mem[0x1441]==5);
    assert(call(6) && mem[0x1441]==1);
    mem[0x133e]=0xc6; put16(0x1498,23);
    assert(call(1) && call(2) && call(3));
    absent=1; put16(0x149a,128);
    assert(call(5)==4 && !get16(0x1492));
    assert(cycles<400000); /* lost PicoTron reply cannot stall a desktop frame indefinitely */
    absent=0; assert(call(6));
    test_telnet(argv[6]);
    test_nettest(argv[9]);
    test_browser(argv[10],argv[11],argv[12]);
    puts("PerryNet: CPC config, module and Telnet session passed against PicoTron firmware");
    return 0;
}
