/* CPC PicoTerm front end. COPY temporarily covers the last terminal row. */
#define WM_FULLSCREEN (*(volatile unsigned char *)0x130a)
static const char *const speeds[]={"300","2400","9600","19200","38400","57600","115200","31250"};
static const char *const echoes[]={"auto","on","off"};
static const char *const returns[]={"auto","CR","CR+LF"};
static const char *const themes[]={"white","green","amber","CPC blue","paper","custom"};
static const unsigned char presets[]={0,26,0, 0,18,0, 0,15,0, 1,24,1, 26,0,13};
static unsigned char link_serial;
static unsigned char theme=2, paper=0, pen=15, border;
static char color_no[4];
static unsigned char wifi_state, wifi_ip[4];
static const char *config_note;

/* A private, versioned record. gb_fs_load may copy a full 512-byte sector,
 * so use the 2 KB terminal grid, which is idle on the configuration page. */
#define TEL_CFG_LEN 67
#define TEL_CFG_HOST 18
static void select_config_file(void)
{
    unsigned char i;
    gb_set_drive((gb_drives() & GB_DRV_C)?GB_DRIVE_C:GB_DRIVE_A);
    for (i=0;i<4;i++) gb_back();
    gb_set_name("TELNET  CFG");
}
static unsigned char save_config(void)
{
    unsigned char *b=grid, i, sum=0;
    memcpy(b,"GTC1",4);
    b[4]=1; b[5]=echo_pref; b[6]=return_pref; b[7]=del_bs;
    b[8]=ascii_mode; b[9]=baud; b[10]=theme; b[11]=pen;
    b[12]=paper; b[13]=border; b[14]=link_serial;
    b[15]=pico_serial; b[16]=pico_net; b[17]=raw_tcp;
    memset(b+TEL_CFG_HOST,0,sizeof target);
    memcpy(b+TEL_CFG_HOST,target,strlen(target));
    for (i=0;i<TEL_CFG_LEN-1;i++) sum^=b[i];
    b[TEL_CFG_LEN-1]=sum;
    select_config_file();
    return gb_fs_save((char *)b,TEL_CFG_LEN);
}
static void load_config(void)
{
    unsigned char *b=grid, i, sum=0, host_end=0;
    unsigned int n;
    select_config_file();
    n=gb_fs_load((char *)b,sizeof grid);
    if (n!=TEL_CFG_LEN || memcmp(b,"GTC1",4) || b[4]!=1) return;
    for (i=0;i<TEL_CFG_LEN-1;i++) sum^=b[i];
    if (sum!=b[TEL_CFG_LEN-1] || b[5]>2 || b[6]>2 || b[7]>1 ||
        b[8]>1 || b[9]>7 || b[10]>5 || b[11]>26 || b[12]>26 ||
        b[13]>26 || b[11]==b[12] || b[14]>1 || b[15]>1 ||
        b[16]>1 || b[17]>1) return;
    for (i=0;i<sizeof target;i++) {
        if (!b[TEL_CFG_HOST+i]) { host_end=1; break; }
        if (b[TEL_CFG_HOST+i]<32 || b[TEL_CFG_HOST+i]>126) return;
    }
    if (!host_end) return;
    echo_pref=b[5]; return_pref=b[6]; del_bs=b[7]; ascii_mode=b[8];
    baud=b[9]; theme=b[10]; pen=b[11]; paper=b[12]; border=b[13];
    link_serial=b[14]; pico_serial=b[15]; pico_net=b[16]; raw_tcp=b[17];
    memcpy(target,b+TEL_CFG_HOST,sizeof target);
}

static const char *color_name(unsigned char n)
{
    unsigned char *p=(unsigned char *)color_no;
    p=decimal(p,n); *p=0;
    return color_no;
}

static void apply_colours(void)
{
    set_ink(0,paper); set_ink(1,pen);
    pal_ink=border; border_set_call();
}
static void set_theme(void)
{
    unsigned char n=theme*3;
    paper=presets[n]; pen=presets[n+1]; border=presets[n+2];
    apply_colours();
}

static void probe_wifi(void)
{
    select_backend(1);
    wifi_state=wifi_op(PT_WIFI_STATUS);
    if (wifi_state==PT_ONLINE) memcpy(wifi_ip,(const void *)0x1494,4);
}
static void show_wifi(void)
{
    if (wifi_state==PT_ONLINE) {
        unsigned char addr[16], *p=addr, i;
        for (i=0;i<4;i++) { if(i) *p++='.'; p=decimal(p,wifi_ip[i]); }
        *p=0;
        ui_line(3," Wi-Fi    connected  IP ",(const char *)addr);
    } else if (wifi_state==PT_NO_SSID) ui_line(3," Wi-Fi    no SSID set on board","");
    else if (wifi_state==PT_JOINING) ui_line(3," Wi-Fi    joining","");
    else if (wifi_state==PT_NO_BOARD) ui_line(3," Wi-Fi    no PicoTron reply","");
    else ui_line(3," Wi-Fi    offline","");
}

static void main_menu(const char *status)
{
    m2_clear();
    ui_line(0," PICOTERM 1.0                    Telnet and RS232 terminal for PICOTRON/232/W","");
    ui_line(2," Board    ",pico_net?"PicoTron/232/W":"Native network adapter");
    if (pico_net) show_wifi();
    else ui_line(3," Network  Net4CPC / M4","");
    if (pico_net) ui_line(4," Bus      ",*(volatile unsigned char *)0x133F==4?"fast":"safe");
    ui_line(5," Route    ",link_serial?(pico_serial?"PicoTron DB9 RS232":"USIFAC II RS232"):
                           (pico_net?"PicoTron Wi-Fi":"Native TCP"));
    ui_line(6,"  C  ",link_serial?"Open the RS232 terminal":"Connect to a host (Telnet or raw TCP)");
    ui_line(7,"  R  Rejoin Wi-Fi","");
    ui_line(8,"  S  Refresh status","");
    ui_line(9,"  O  Configuration and colours","");
    ui_line(10,"  Q  Quit to GEOBENCH","");
    ui_line(19,"  Last host: ",target);
    ui_line(22,"  ",status);
    ui_line(24," In a session: COPY menu bar, ESC sends Escape, SHIFT+cursor PgUp/PgDn/Home/End","");
}

static void config_page(void)
{
    m2_clear();
    ui_line(0," PICOTERM 1.0                    Telnet and RS232 terminal for PICOTRON/232/W","");
    ui_line(2," Connection","");
    ui_line(3,"  M  Connect via       ",link_serial?"RS232":"Wi-Fi / TCP");
    ui_line(4,"  X  Telnet protocol   ",raw_tcp?"off (raw TCP)":"on");
    ui_line(5,"  A  Host / IP         ",target);
    ui_line(6,"  V  Network adapter   ",pico_net?"PicoTron Wi-Fi":"Native (Net4CPC / M4)");
    ui_line(7,"  J  Serial adapter    ",pico_serial?"PicoTron DB9":"USIFAC II");
    ui_line(8,"  B  Speed (baud)      ",speeds[baud]);
    ui_line(10," Terminal","");
    ui_line(11,"  E  Emulation         ",ascii_mode?"ASCII":"ANSI");
    ui_line(12,"  L  Local echo        ",echoes[echo_pref]);
    ui_line(13,"  N  Return sends      ",returns[return_pref]);
    ui_line(14,"  K  DEL sends         ",del_bs?"8":"127");
    ui_line(16," Colours","");
    ui_line(17,"  I  Theme             ",themes[theme]);
    ui_line(18,"  F  Text ink          ",color_name(pen));
    ui_line(19,"  G  Background ink    ",color_name(paper));
    ui_line(20,"  H  Border ink        ",color_name(border));
    ui_line(21,"  W  Save to TELNET.CFG       ESC  Back to the main menu","");
    ui_line(22,"  A letter steps forward, SHIFT and the letter steps back.","");
    if (config_note) ui_line(23,"  ",config_note);
    ui_line(24," In a session: COPY menu bar, ESC sends Escape, SHIFT+cursor PgUp/PgDn/Home/End","");
}

static void toggle_emulation(void)
{
    ascii_mode^=1; a_state=VT_TEXT;
    inverse=vt_gl=vt_dec[0]=vt_dec[1]=0;
}

static unsigned char config_key(unsigned char k)
{
    unsigned char backwards=(k>='A' && k<='Z');
    switch (k|32) {
    case 'm': link_serial^=1; break;
    case 'v': pico_net^=1; break;
    case 'j': pico_serial^=1; break;
    case 'x': raw_tcp^=1; break;
    case 'a': dlg_open("Host / IP"); edit_target(); break;
    case 'b': baud=(baud+(backwards?7:1))&7; break;
    case 'e': toggle_emulation(); break;
    case 'l': echo_pref=(echo_pref+(backwards?2:1))%3; break;
    case 'n': return_pref=(return_pref+(backwards?2:1))%3; break;
    case 'k': del_bs^=1; break;
    case 'i': theme=(theme+(backwards?4:1))%5; set_theme(); break;
    case 'f':
        pen=(pen+(backwards?26:1))%27;
        if (pen==paper) pen=(pen+(backwards?26:1))%27;
        theme=5; apply_colours(); break;
    case 'g':
        paper=(paper+(backwards?26:1))%27;
        if (paper==pen) paper=(paper+(backwards?26:1))%27;
        theme=5; apply_colours(); break;
    case 'h': border=(border+(backwards?26:1))%27; theme=5; apply_colours(); break;
    case 'w': config_note=save_config()?"Settings saved":"Not saved: check boot disk"; break;
    default: return 0;
    }
    return 1;
}

static void config_loop(void)
{
    unsigned char k;
    config_page();
    for (;;) {
        k=wait_key();
        if (k==27 || k==0xfc || k==13) return;
        if (config_key(k)) config_page();
    }
}

static void session_bar(void)
{
    ui_line(24," COPY: D Hang up  E Echo  N Return  B DEL  M ANSI/ASCII  COPY/ESC Back","");
}

/* Preserve the full 80x25 grid while the command bar covers its last row. */
static void session(void)
{
    unsigned char k,commands=0;
    bar_active=0;
    m2_clear(); mark_all(); render();
    for (;;) {
        k=fs_key();
        if (k==0xe0 || k==0x1d || (commands && (k==27 || k==0xfc))) {
            commands^=1;
            bar_active=commands;
            if (commands) session_bar();
            else { draw_cpc_row(grid+24*80,(unsigned char *)(0xc000u+24u*80u)); dirty[24]=0; }
        } else if (commands && k) {
            switch (k|32) {
            case 'd': bar_active=0; return;
            case 'e': echo_pref=(echo_pref+1)%3; break;
            case 'n': return_pref=(return_pref+1)%3; break;
            case 'b': del_bs^=1; break;
            case 'm': toggle_emulation(); break;
            }
            session_bar();
        } else if (k) { send_key(k); active=ACTIVE_HOLD; }
        if (active || ++poll_ctr>=POLL_EVERY) {
            poll_ctr=0;
            if (active) --active;
            if (pump_recv_burst()) active=ACTIVE_HOLD;
            if (state!=ST_RUN) { bar_active=0; return; }
        }
        render();
    }
}

static void fullscreen_frame(void)
{
    static unsigned char armed;
    const char *status="Ready";
    unsigned char k, old_clr;
    if (!armed) { armed=1; return; }
    old_clr=fs_clr(0xe2);
    gb_curhide();
    {
        unsigned char i;
        for (i=0;i<5;i++) saved_inks[i]=KCFG_INKS[i];
    }
    GB_VIDEO_MODE_HINT=GB_VIDEO_MODE_VALID|2;
    scr_set_mode(2);
    load_config();
    apply_colours();
    if (pico_net) probe_wifi();
    main_menu(status);
    for (;;) {
        k=wait_key();
        switch (k|32) {
        case 'o': config_loop(); main_menu(status); break;
        case 's': probe_wifi(); main_menu(status); break;
        case 'r':
            select_backend(1);
            wifi_ready();
            probe_wifi();
            main_menu(status);
            break;
        case 'c':
            if (link_serial) action_connect_serial();
            else action_connect();
            if (state==ST_RUN) {
                session(); close_session(); status="Disconnected";
            }
            if (pico_net) probe_wifi();
            main_menu(status);
            break;
        case 'q': goto quit;
        }
    }
quit:
    fs_clr(old_clr);
    {
        unsigned char i;
        for (i=0;i<4;i++) set_ink(i,saved_inks[i]);
        pal_ink=saved_inks[4]; border_set_call();
    }
    GB_VIDEO_MODE_HINT=GB_VIDEO_MODE_VALID|1;
    scr_set_mode(1);
    GB_VIDEO_MODE_HINT=WM_FULLSCREEN=0;
    gb_wm_close();
}

static void no_paint(void) {}
static const gb_win_t fullscreen_window={0,0,GB_COLS,GB_LINES,fullscreen_frame,no_paint,0,0};

void main(void)
{
    pico_net=PICO_DEFAULT!=0;
    state=ST_IDLE;
    WM_FULLSCREEN=1;
    gb_wm_add(&fullscreen_window);
}
