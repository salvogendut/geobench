/* Agon fullscreen PicoTerm front end. Shares the CPC VT and Telnet parsers. */
#include "gb.h"
#include "gbagon.h"
#include "agon_viewport.h"
#include "agon_uart.h"
#include "gbnet_agon.h"
#include <string.h>

#define COLS 80
#define ROWS 25
#define IAC 255
#define WILL 251
#define WONT 252
#define DO 253
#define DONT 254
#define SB 250
#define SE 240
#define ST_IDLE 0
#define ST_NET 1
#define ST_SERIAL 2
#define CONFIG_PATH "/GBENCH/TELNET.CFG"
#define CONFIG_TEMP "/GBENCH/TELNET.TMP"
#define CONFIG_BACKUP "/GBENCH/TELNET.BAK"

static unsigned char grid[COLS * ROWS], dirty[ROWS], rxbuf[128];
static unsigned char cur_row, cur_col, saved_row, saved_col;
static unsigned char ascii_mode, echo_pref, return_pref, del_bs, raw_tcp;
static unsigned char baud = 2, theme = 2, link_serial, state, local_echo;
static unsigned char serial_open;
static char target[48], ui_buf[81];
static const unsigned long speeds[] = {300UL,2400UL,9600UL,19200UL,38400UL,57600UL,115200UL,31250UL};
static const char *const speed_names[] = {"300","2400","9600","19200","38400","57600","115200","31250"};
static const char *const echo_names[] = {"auto","on","off"};
static const char *const return_names[] = {"auto","CR","CR+LF"};
static const char *const theme_names[] = {"white","green","amber","blue","paper"};
static const unsigned char theme_paper[] = {0,0,0,4,7};
static const unsigned char theme_ink[] = {15,10,11,15,0};
static const char *notice = "Ready";
static const char *wifi_route(void) { return gb_agon_net_backend()?"ESP-AT TCP":"PerryNet TCP"; }
static const char *wifi_adapter(void) { return gb_agon_net_backend()?"ESP8266":"PerryNet"; }

static void vdu(const unsigned char *bytes, unsigned int n) __naked
{
    (void)bytes; (void)n;
__asm
    ld b,d
    ld c,e
    .db 0x49
    rst 0x18
    ret
__endasm;
}

static void video_mode(unsigned char mode)
{
    /* A mode switch replaces the VDP display controller. Detach the
     * desktop sprite but keep its frames, then activate it on the new
     * controller before fullscreen restore shows it again. */
    static const unsigned char enter[] = {23,27,7,0,22,4,23,1,0,4};
    static const unsigned char leave[] = {22,0,23,1,0,4,23,0,0xc0,0,
                                          23,27,4,0,23,27,7,1};
    if (mode) vdu(enter,sizeof enter);
    else vdu(leave,sizeof leave);
}

static void text_row(unsigned char row, const char *s)
{
    unsigned char pos[] = {31,0,(unsigned char)(row+2)};
    vdu(pos,sizeof pos);
    vdu((const unsigned char *)s,COLS);
}

static unsigned int cell(unsigned char r, unsigned char c) { return (unsigned int)r * COLS + c; }
static void mark(unsigned char r) { if (r < ROWS) dirty[r] = 1; }
static void mark_all(void) { unsigned char r; for (r=0;r<ROWS;r++) dirty[r]=1; }
static void term_cls(void)
{
    memset(grid,' ',sizeof grid);
    cur_row=cur_col=0;
    mark_all();
}
static unsigned char t_send(const unsigned char *buf, unsigned int len);
static unsigned char transport_send_iac(const unsigned char *buf, unsigned int len)
{
    return t_send(buf,len);
}
#include "pico_vt.h"
#include "pico_telnet.h"

static void screen_clear(void)
{
    unsigned char cls=12;
    vdu(&cls,1);
}
static void apply_theme(void)
{
    unsigned char colours[] = {17,(unsigned char)(128+theme_paper[theme]),
                               17,theme_ink[theme]};
    vdu(colours,sizeof colours);
}
static void ui_line(unsigned char row, const char *label, const char *value)
{
    unsigned char n=0;
    memset(ui_buf,' ',COLS);
    while (*label && n<COLS) ui_buf[n++]=*label++;
    while (*value && n<COLS) ui_buf[n++]=*value++;
    ui_buf[COLS]=0;
    text_row(row,ui_buf);
}
static void ui_title(void)
{
    ui_line(0," PICOTERM 1.0                      Telnet and RS232 terminal for AGON","");
}
static void draw_main(void)
{
    screen_clear(); ui_title();
    ui_line(2," Board    AgonLight2","");
    ui_line(3," Network  ",link_serial?"Serial RS232":gb_agon_net_backend()?"ESP8266 Wi-Fi":"PerryNet Wi-Fi");
    ui_line(5," Route    ",link_serial?"MOD-RS232 UART1":wifi_route());
    ui_line(6,"  C  ",link_serial?"Open the RS232 terminal":"Connect to a host (Telnet or raw TCP)");
    ui_line(7,"  R  Rejoin Wi-Fi","");
    ui_line(8,"  S  Refresh status","");
    ui_line(9,"  O  Configuration and colours","");
    ui_line(10,"  Q  Quit to GEOBENCH","");
    ui_line(19,"  Last host: ",target);
    ui_line(22,"  ",notice);
    ui_line(24," In a session: TAB menu bar, ESC sends Escape, arrows navigate","");
}
static void draw_config(void)
{
    screen_clear(); ui_title();
    ui_line(2," Connection","");
    ui_line(3,"  M  Connect via       ",link_serial?"RS232":"Wi-Fi / TCP");
    ui_line(4,"  X  Telnet protocol   ",raw_tcp?"off (raw TCP)":"on");
    ui_line(5,"  A  Host / IP         ",target);
    ui_line(6,"  V  Network adapter   ",wifi_adapter());
    ui_line(7,"  J  Serial adapter    MOD-RS232","");
    ui_line(8,"  B  Speed (baud)      ",speed_names[baud]);
    ui_line(10," Terminal","");
    ui_line(11,"  E  Emulation         ",ascii_mode?"ASCII":"ANSI");
    ui_line(12,"  L  Local echo        ",echo_names[echo_pref]);
    ui_line(13,"  N  Return sends      ",return_names[return_pref]);
    ui_line(14,"  K  DEL sends         ",del_bs?"8":"127");
    ui_line(16," Colours","");
    ui_line(17,"  I  Theme             ",theme_names[theme]);
    ui_line(21,"  W  Save to TELNET.CFG       ESC  Back to the main menu","");
    ui_line(22,"  A letter steps forward, SHIFT and the letter steps back.","");
    ui_line(23,"  ",notice);
    ui_line(24," In a session: TAB menu bar, ESC sends Escape, arrows navigate","");
}
static unsigned char config_byte(unsigned char n)
{
    unsigned char handle=gb_sd_open(CONFIG_PATH);
    unsigned char out=0;
    if (handle) {
        gb_sd_select(handle);
        out=gb_sd_read(grid,n)==n;
        gb_sd_close(handle);
    }
    return out;
}
static void load_config(void)
{
    unsigned char i,sum=0;
    if (!config_byte(64) || memcmp(grid,"GTA1",4) || grid[4]!=1) return;
    for (i=0;i<63;i++) sum^=grid[i];
    if (sum!=grid[63] || grid[5]>1 || grid[6]>7 || grid[7]>2 || grid[8]>2 ||
        grid[9]>1 || grid[10]>1 || grid[11]>4 || grid[12]>1) return;
    for (i=0;i<48;i++) if (!grid[13+i]) break;
    if (i==48) return;
    link_serial=grid[5]; baud=grid[6]; echo_pref=grid[7]; return_pref=grid[8];
    del_bs=grid[9]; ascii_mode=grid[10]; theme=grid[11]; raw_tcp=grid[12];
    memcpy(target,grid+13,48);
}
static unsigned char save_config(void)
{
    unsigned char i,sum=0,handle,existing;
    memset(grid,0,64);
    memcpy(grid,"GTA1",4);
    grid[4]=1; grid[5]=link_serial; grid[6]=baud; grid[7]=echo_pref;
    grid[8]=return_pref; grid[9]=del_bs; grid[10]=ascii_mode;
    grid[11]=theme; grid[12]=raw_tcp;
    memcpy(grid+13,target,strlen(target));
    for (i=0;i<63;i++) sum^=grid[i];
    grid[63]=sum;
    handle=gb_sd_create(CONFIG_TEMP);
    if (!handle) return 0;
    gb_sd_select(handle);
    i=gb_sd_write(grid,64)==64;
    gb_sd_close(handle);
    if (!i) { gb_sd_delete(CONFIG_TEMP); return 0; }
    existing=gb_sd_stat(grid,CONFIG_PATH);
    if ((existing!=0 && existing!=4) ||
        !gb_sd_publish(CONFIG_TEMP,CONFIG_PATH,existing==0?CONFIG_BACKUP:0)) {
        gb_sd_delete(CONFIG_TEMP); return 0;
    }
    return 1;
}
static unsigned char edit_host(void)
{
    unsigned char k,n=(unsigned char)strlen(target);
    char previous[sizeof target];
    memcpy(previous,target,sizeof target);
    screen_clear(); ui_title();
    ui_line(10," Host / IP (optional :port)","");
    for (;;) {
        ui_line(12," > ",target);
        k=gb_agon_input();
        if (k==13) return *target != 0;
        if (k==27) { memcpy(target,previous,sizeof target); return 0; }
        if ((k==8 || k==127) && n) target[--n]=0;
        else if (k>=32 && k<=126 && n<sizeof target-1) { target[n++]=(char)k; target[n]=0; }
        else if (k==254 && n<sizeof target-1) { target[n++]=' '; target[n]=0; }
    }
}
static void config_loop(void)
{
    unsigned char k,back;
    notice="Ready"; draw_config();
    for (;;) {
        k=gb_agon_input(); back=k>='A' && k<='Z';
        if (k==27 || k==13) return;
        switch (k|32) {
        case 'm': link_serial^=1; break;
        case 'x': raw_tcp^=1; break;
        case 'a': (void)edit_host(); break;
        case 'b': baud=(baud+(back?7:1))&7; break;
        case 'e': ascii_mode^=1; a_state=VT_TEXT; break;
        case 'l': echo_pref=(echo_pref+(back?2:1))%3; break;
        case 'n': return_pref=(return_pref+(back?2:1))%3; break;
        case 'k': del_bs^=1; break;
        case 'i': theme=(theme+(back?4:1))%5; apply_theme(); break;
        case 'w': notice=save_config()?"Settings saved":"Not saved: check SD card"; break;
        default: continue;
        }
        draw_config();
    }
}

static unsigned char t_send(const unsigned char *buf, unsigned int len)
{
    if (state==ST_NET) return gb_net_send(buf,len);
    if (state!=ST_SERIAL) return 0;
    while (len--) if (!gb_agon_uart_write(*buf++)) return 0;
    return 1;
}
static void disconnect(void)
{
    if (state==ST_NET) gb_agon_net_shutdown();
    if (serial_open) { gb_agon_uart_close(); serial_open=0; }
    state=ST_IDLE;
}
static unsigned char connect_target(void)
{
    /* With -fomit-frame-pointer SDCC can reuse HL for the stack address
     * during port*10+digit. Keep the parsed endpoint out of the stack. */
    static char host[sizeof target];
    static unsigned char ip[4];
    static unsigned int port;
    char *p;
    port=23;
    strcpy(host,target);
    p=strchr(host,':');
    if (p) {
        *p++=0;
        port=0;
        while (*p>='0' && *p<='9') {
            unsigned char d=(unsigned char)(*p++-'0');
            if (port>6553U || (port==6553U && d>5)) { notice="Invalid port"; return 0; }
            port=(unsigned int)(port*10U+d);
        }
        if (*p || !port) { notice="Invalid port"; return 0; }
    }
    if (!*host) { notice="Enter a host"; return 0; }
    if (!gb_net_init(0)) {
        notice=gb_agon_net_error()==GB_AGON_NET_NO_WIFI ? "Wi-Fi offline: press R" :
               "Network adapter did not reply";
        goto failed;
    }
    ui_line(14," Resolving ",host);
    if (!gb_net_resolve(host,ip)) {
        notice=gb_agon_connect_error("DNS lookup failed"); goto failed;
    }
    if (!gb_net_open()) { notice="Socket open failed"; goto failed; }
    ui_line(14," Connecting to ",host);
    if (!gb_net_connect(ip,port)) {
        notice=gb_agon_connect_error("TCP connect failed"); goto failed;
    }
    state=ST_NET;
    return 1;
failed:
    gb_agon_net_shutdown();
    return 0;
}
static unsigned char connect_serial(void)
{
    gb_agon_net_shutdown();
    if (!gb_agon_uart_open(speeds[baud])) return 0;
    serial_open=1; state=ST_SERIAL;
    return 1;
}
static void term_render(void)
{
    static unsigned char prev_row=255,prev_col;
    unsigned char r,c,start;
    unsigned char pos[3]={31,0,0};
    unsigned char colours[4]={17,0,17,0};
    if (cur_row!=prev_row || cur_col!=prev_col) {
        mark(prev_row); mark(cur_row);
        prev_row=cur_row; prev_col=cur_col;
    }
    for (r=0;r<ROWS;r++) {
        if (!dirty[r]) continue;
        dirty[r]=0;
        for (c=0;c<COLS;c++) ui_buf[c]=(char)(grid[cell(r,c)]&127);
        ui_buf[COLS]=0;
        if (r==cur_row && cursor_on) ui_buf[cur_col]='_';
        text_row(r,ui_buf);
        pos[2]=r+2;
        for (c=0;c<COLS;c++) {
            if (!(grid[cell(r,c)]&128)) continue;
            start=c;
            do { c++; } while (c<COLS && (grid[cell(r,c)]&128));
            pos[1]=start;
            colours[1]=128+theme_ink[theme];
            colours[3]=theme_paper[theme];
            vdu(colours,sizeof colours);
            vdu(pos,sizeof pos);
            vdu((const unsigned char *)ui_buf+start,c-start);
            apply_theme();
            c--;
        }
    }
}
static void send_key(unsigned char k)
{
    unsigned char echo=echo_pref?echo_pref==1:local_echo;
    unsigned char b[3]={27,'[',0};
    if (k==GB_AGON_KEY_LEFT || k==21 || k==10 || k==11) {
        b[1]=app_keys?'O':'[';
        b[2]=k==11?'A':k==10?'B':k==21?'C':'D';
        t_send(b,3); return;
    }
    if (k==254) k=' ';
    if (k==13) {
        unsigned char cr[2]={13,10}, n=2;
        if (return_pref==1 || (!return_pref && state==ST_SERIAL)) {
            if (state==ST_NET && !raw_tcp) cr[1]=0;
            else n=1;
        }
        t_send(cr,n);
        if (echo) { term_write(13); term_write(10); }
    } else if (k==8 || k==127) {
        if (echo) bs_local();
        k=del_bs?8:127; t_send(&k,1);
    } else if (k<128 && k!=253 && k!='\t') {
        if (echo && k>=32) term_write(k);
        t_send(&k,1);
    }
}
static void session_bar(void)
{
    ui_line(24," TAB: D Hang up  E Echo  N Return  B DEL  M ANSI/ASCII  TAB/ESC Back","");
}
static void session(void)
{
    unsigned char k,commands=0;
    unsigned int n,i;
    vt_reset(); tn_reset(); local_echo=1;
    screen_clear(); term_render();
    for (;;) {
        k=gb_agon_input();
        if (k==9 || (commands && k==27)) {
            commands^=1;
            if (commands) session_bar(); else mark(24);
        } else if (commands && k && k!=253) {
            switch (k|32) {
            case 'd': return;
            case 'e': echo_pref=(echo_pref+1)%3; break;
            case 'n': return_pref=(return_pref+1)%3; break;
            case 'b': del_bs^=1; break;
            case 'm': ascii_mode^=1; a_state=VT_TEXT; break;
            }
            session_bar();
        } else if (k && k!=253 && k!=' ') send_key(k);
        if (state==ST_NET) {
            n=gb_net_recv(rxbuf,sizeof rxbuf);
            if (!n && gb_net_recv_status()!=GB_NET_RX_IDLE) return;
        } else {
            for (n=0;n<sizeof rxbuf;n++) {
                i=gb_agon_uart_read();
                if (i==0xffffU) break;
                rxbuf[n]=(unsigned char)i;
            }
        }
        for (i=0;i<n;i++) {
            if (state==ST_SERIAL || raw_tcp) term_write(rxbuf[i]);
            else telnet_byte(rxbuf[i]);
        }
        if (!commands) term_render();
    }
}
static void run_fullscreen(void)
{
    unsigned char k;
    if (!ag_vga) return;
    if (!gb_agon_fullscreen(GB_AGON_FS_TEXT)) return;
    video_mode(4);
    load_config(); apply_theme(); draw_main();
    for (;;) {
        k=gb_agon_input();
        switch (k|32) {
        case 'q': goto quit;
        case 'o': config_loop(); notice="Ready"; draw_main(); break;
        case 'r':
            if (gb_agon_net_backend()) {
                notice=gb_net_init(0) || gb_agon_net_rejoin() ?
                    "Wi-Fi connected" : "Wi-Fi not joined / no ESP-AT";
            } else {
                /* PerryNet acknowledges the request before joining the AP. */
                notice=(gb_net_init(0) || gb_agon_net_error()==GB_AGON_NET_NO_WIFI)
                    && gb_agon_net_rejoin() ? "Rejoining Wi-Fi: press S to check" :
                    "No PerryNet reply or no saved Wi-Fi";
            }
            gb_agon_net_shutdown(); draw_main(); break;
        case 's':
            if (gb_net_init(0)) notice="Wi-Fi connected";
            else if (gb_agon_net_error()==GB_AGON_NET_NO_AT)
                notice=gb_agon_net_backend()?"No ESP-AT reply":"No PerryNet reply";
            else notice="Wi-Fi offline";
            gb_agon_net_shutdown(); draw_main(); break;
        case 'c':
            if (!link_serial && !edit_host()) { draw_main(); break; }
            if (link_serial ? connect_serial() : connect_target()) {
                session(); disconnect(); notice="Disconnected";
            } else if (link_serial) notice="RS232 open failed";
            draw_main(); break;
        }
    }
quit:
    disconnect(); gb_agon_net_shutdown();
    video_mode(0);
    gb_agon_fullscreen(0);
    gb_wm_close();
}
static void app_proc(void)
{
    static unsigned char armed;
    switch (gb_msg.type) {
    case GB_MSG_DRAW:
        if (!ag_vga) {
            gb_fill(gb_wm_x(),gb_wm_y()+14,gb_wm_w(),gb_wm_h()-14,1);
            gb_textbw(gb_wm_x()+2,gb_wm_y()+22,"Telnet needs 640x480");
            gb_textbw(gb_wm_x()+2,gb_wm_y()+34,"Choose VGA in Settings");
        }
        break;
    case GB_MSG_FRAME:
        if (!armed) { armed=1; break; }
        run_fullscreen(); break;
    case GB_MSG_CLOSE: disconnect(); gb_agon_net_shutdown(); gb_wm_close(); break;
    }
}
static const gb_mwin_t app_window={8,18,64,132,0,0,app_proc,"Telnet",0};
void main(void) { gb_wm_managed(&app_window); }
