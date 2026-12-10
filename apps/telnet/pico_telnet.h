/* PicoTerm telnet.s state machine, adapted to the GEOBENCH socket and grid.
 * The parser persists across receive calls. Only option transitions get an
 * affirmative reply, so duplicate negotiations do not start a reply loop. */
static unsigned char tn_state, tn_cmd, tn_local, tn_remote, tn_opt, tn_sub, tn_len;
static unsigned char raw_tcp;
static void tn_reset(void) { tn_state=tn_local=tn_remote=0; }
static void send_naws(void)
{
    unsigned char b[]={255,250,31,0,0,0,0,255,240};
    if (!(tn_local&8) || raw_tcp) return;
    b[4]=COLS; b[6]=ROWS; transport_send_iac(b,sizeof b);
}
static void tn_option(unsigned char opt)
{
    unsigned char remote=tn_cmd==WILL || tn_cmd==WONT;
    unsigned char enable=tn_cmd==WILL || tn_cmd==DO;
    unsigned char *bits=remote?&tn_remote:&tn_local;
    unsigned char mask=opt==0?1:opt==3?4:remote?(opt==1?2:0):
                       opt==24?2:opt==31?8:0;
    unsigned char b[3];
    if (!mask) { if (!enable) return; enable=0; }
    else {
        if (((*bits&mask)!=0)==enable) return;
        *bits^=mask;
        if (remote && opt==1) local_echo=!enable;
    }
    b[0]=IAC; b[1]=remote?(enable?DO:DONT):(enable?WILL:WONT); b[2]=opt;
    transport_send_iac(b,3);
    if (!remote && enable && opt==31) send_naws();
}
static void telnet_byte(unsigned char c)
{
    static const unsigned char ansi[]={255,250,24,0,'A','N','S','I',255,240};
    static const unsigned char dumb[]={255,250,24,0,'D','U','M','B',255,240};
    switch(tn_state) {
    case 0: if(c==IAC) tn_state=1; else term_write(c); break;
    case 1:
        tn_state=0;
        if(c==IAC) term_write(c);
        else if(c==SB) tn_state=3;
        else if(c>=WILL) { tn_cmd=c; tn_state=2; }
        break;
    case 2: tn_state=0; tn_option(c); break;
    case 3: tn_opt=c; tn_len=0; tn_state=4; break;
    case 4: if(c==IAC) tn_state=5; else if(!tn_len) { tn_sub=c; tn_len=1; } break;
    case 5:
        tn_state=0;
        if(c==SE && tn_opt==24 && tn_len && tn_sub==1 && (tn_local&2))
            transport_send_iac(ascii_mode?dumb:ansi,sizeof ansi);
        else if(c==IAC) { if(!tn_len) tn_sub=c; tn_len=1; tn_state=4; }
        break;
    }
}
