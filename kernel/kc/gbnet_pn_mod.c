/* CPC PicoTron/232/W PerryNet v1 backend for the single-socket GB_NET ABI.
 * The module may be reloaded for every call. Only one transaction's scratch
 * lives in its data area; the socket and lookahead survive other paged modules. */
#include <stdint.h>
#include <string.h>
#include "gbpicotron.h"

typedef uint8_t u8;
typedef uint16_t u16;

#define CELL(t,a) (*(volatile t *)(a))
#define route        CELL(u8,0x133F)
#define caller       CELL(u8,0x133E)
#define op           CELL(u8,0x1490)
#define result       CELL(u8,0x1491)
#define count        CELL(u16,0x1492)
#define ip           ((u8 *)0x1494)
#define port         CELL(u16,0x1498)
#define length       CELL(u16,0x149A)
/* PAGE_DATA, above the title renderer's guarded end and below all modules.
 * The floppy reader can overwrite the entire #1490 transfer block between
 * net calls, so it must not own the connection's persistent state. */
#define owner        CELL(u8,0x5FFB)
#define channel      CELL(u8,0x5FFC)
#define sequence     CELL(u8,0x5FFD)
#define held         CELL(u8,0x5FFE)
#define pending_byte CELL(u8,0x5FFF)
#define buf          ((u8 *)0x2200)
__sfr __banked __at (0xFBD0) pn_data;
__sfr __banked __at (0xFBD1) pn_status;
__sfr __banked __at (0xF500) ppi_b;
/* PicoTerm safe/fast PACE counts (55/10). Never use unpaced turbo. */
static void pace(void) __naked
{
    __asm
        ld a,(#0x133f)
        cp #4
        ld a,#10
        jr z,00001$
        ld a,#55
00001$: dec a
        jr nz,00001$
        ret
    __endasm;
}
#define control(b)    (pace(), pn_status = (b))
#define write_byte(b) (pace(), pn_data = (b))
#define available()   (pace(), pn_status == 255)
#define read_byte()   (pace(), pn_data)
#define vsync()       (ppi_b & 1)
#define WIFI_SAFE 2
#define DB9 3
#define WIFI_FAST 4

enum { HELLO=1, WGET=0x10, JOIN=0x12, WSTAT=0x14, DNS=0x20, OPEN=0x30, CLOSE, SEND, RECV=0x35,
       PING=0x70, ACK=0x80, EVENT, BAD_CHANNEL=4, IO_ERROR=8, NO_ACK=255 };
enum { RX_DATA=1, RX_IDLE, RX_CLOSED, RX_TIMEOUT, RX_ERROR };
enum { END=0xc0, ESC=0xdb, MAX_PAYLOAD=512 };
static u8 frame[6 + MAX_PAYLOAD + 2];
#define payload (frame + 6)
static u16 reply_len;

static u16 word(const u8 *p) { return p[0] | ((u16)p[1] << 8); }

/* Calibrate only with an idempotent echo, never by replaying TCP data. */
static u8 probe_fast(void);

static u16 crc16(const u8 *p, u16 n)
{
    u16 crc = 0xffff;
    while (n--) {
        u8 x = (u8)(crc >> 8) ^ *p++;
        x ^= x >> 4;
        crc = (crc << 8) ^ ((u16)x << 12) ^ ((u16)x << 5) ^ x;
    }
    return crc;
}

static void transmit(u8 cmd, u8 ch, const u8 *data, u16 n)
{
    u16 crc, i;
    if (!++sequence) ++sequence;  /* seq 0 is asynchronous */
    frame[0]=1; frame[1]=cmd; frame[2]=sequence; frame[3]=ch;
    frame[4]=(u8)n; frame[5]=(u8)(n >> 8);
    if (n) memcpy(payload, data, n);
    crc=crc16(frame, n+6);
    frame[n+6]=(u8)crc; frame[n+7]=(u8)(crc >> 8);
    write_byte(END);
    for (i=0; i<n+8; ++i) {
        u8 b=frame[i];
        if (b==END || b==ESC) { write_byte(ESC); b=(b==END)?0xdc:0xdd; }
        write_byte(b);
    }
    write_byte(END);
}

/* Bound the entire transaction, not just gaps between bytes. VSync is
 * readable without interrupts; the poll budget also bounds a missing VSYNC. */
static u8 request(u8 cmd, u8 ch, const u8 *data, u16 n)
{
    u8 slow=cmd==OPEN || cmd==DNS || cmd==JOIN;
    u16 used=0, ticks=slow?1080:90, spins=0;
    u8 prev=0, budgets=slow?64:6, escape=0, discard=1;
    transmit(cmd,ch,data,n);
    reply_len=0;
    for (;;) {
        u8 b=vsync();
        if (b && !prev && !--ticks) break;
        prev=b;
        if (!++spins && !--budgets) break;
        if (!available()) continue;
        b=read_byte();
        if (b==END) {
            if (!discard && !escape && used>=9 && frame[0]==1 &&
                word(frame+4)==used-8 && crc16(frame,used-2)==word(frame+used-2)) {
                if (frame[1]==ACK && frame[2]==sequence && frame[3]==ch) {
                    reply_len=used-9;
                    return payload[0];
                }
                if (frame[1]==EVENT && !frame[2] &&
                    ((frame[3]==channel && payload[0]==0x11) ||
                     (!frame[3] && payload[0]==3))) channel=0;
            }
            used=0; discard=escape=0;
        } else if (!discard) {
            if (escape) {
                escape=0;
                if (b==0xdc) b=END;
                else if (b==0xdd) b=ESC;
                else { discard=1; continue; }
            } else if (b==ESC) { escape=1; continue; }
            if (used==sizeof frame) discard=1;
            else frame[used++]=b;
        }
    }
    return NO_ACK;
}

static u8 wifi(u8 rejoin)
{
    u8 status;
    u8 retry=(route==WIFI_FAST || route==WIFI_SAFE) && !channel && !held;
    if (route==DB9) return PT_BUSY;
probe:
    if (route==1) {
        channel=held=owner=sequence=0;
        control(33);
        /* The firmware applies a route change asynchronously. Retry HELLO
         * once, without issuing another queue-clearing selection command. */
        if (request(HELLO,0,0,0)!=0 && request(HELLO,0,0,0)!=0) return 0;
        if (reply_len<10 || word(payload+3)<MAX_PAYLOAD ||
            (payload[7]&7)!=7) return PT_BAD_REPLY;
        route=WIFI_FAST;
        if (!probe_fast()) route=WIFI_SAFE;
    }
    if (route!=WIFI_SAFE && route!=WIFI_FAST) return PT_NO_BOARD;
    if ((channel || held) && (owner!=caller || rejoin)) return PT_BUSY;
    status=request(WSTAT,0,0,0);
    if (status==NO_ACK && !channel && !held) {
        route=1; /* adapter may have reset to DB9 since the previous session */
        if (retry) { retry=0; goto probe; }
    }
    if (status==NO_ACK) return PT_NO_BOARD;
    if (status || reply_len!=28) return PT_BAD_REPLY;
    if (payload[2]==1) {
        if (op!=1) memcpy(ip,payload+7,4); /* STATUS IPv4, for the Refresh panel */
        return PT_ONLINE;
    }
    if (!payload[1]) return PT_JOINING; /* existing association/DHCP in progress */
    if (rejoin) {
        /* NETTEST.BAS: only join with already loaded credentials. No SET,
         * flash write, disconnect or second route selection. */
        if (request(WGET,0,0,0) || reply_len<2 || payload[1]>32 ||
            reply_len!=payload[1]+2) return PT_BAD_REPLY;
        if (!payload[1]) return PT_NO_SSID;
        status=request(JOIN,0,0,0);
        if (status==NO_ACK) return PT_NO_BOARD;
        return status ? PT_AUTH_FAILED : PT_JOINING;
    }
    switch (payload[1]) {
    case 1: return PT_NO_AP;
    case 4: return PT_AUTH_FAILED;
    default: return PT_OFFLINE;
    }
}

static u8 probe_fast(void)
{
    u8 pattern[64], i, pass;
    for (i=0;i<sizeof pattern;i++) pattern[i]=i*37;
    pattern[1]=END; pattern[2]=ESC; pattern[3]=255;
    for (pass=0;pass<3;pass++)
        if (request(PING,0,pattern,sizeof pattern) || reply_len!=sizeof pattern ||
            memcmp(payload+1,pattern,sizeof pattern)) return 0;
    return 1;
}

static u8 open_serial(void)
{
    static const char *const speeds[]={"300","2400","9600","19200","38400","57600","115200","31250"};
    const char *tag="SPEED:", *p=tag;
    u16 polls=6000; /* safe pace, bounded even with absent board/floating bus */
    u8 b, stage=0;
    if (length>=8 || !route) return 0;
    if (route!=1 && (channel || held || route==DB9)) return PT_BUSY;
    route=1; channel=held=0;
    control(32);
    control(length==7?20:(u8)(10+length));
    while (--polls) {
        if (!available()) continue;
        b=read_byte();
        if (b==*p) {
            if (!*++p) {
                if (++stage==1) p=speeds[length];
                else if (stage==2) p="\r\n";
                else { owner=caller; route=DB9; return 1; }
            }
        } else if (!stage) p=tag+(b=='S');
        else return 0;
    }
    return 0;
}

static u8 connect_ip(void)
{
    u8 args[19], i, n=1, s;
    if (!port || channel) return 0;
    for (i=0; i<4; ++i) {
        u8 v=ip[i];
        if (i) args[n++]='.';
        if (v>=100) args[n++]='0'+v/100;
        if (v>=10) args[n++]='0'+v/10%10;
        args[n++]='0'+v%10;
    }
    args[0]=n-1; args[n++]=(u8)port; args[n++]=(u8)(port>>8); args[n++]=3;
    s=request(OPEN,0,args,n);
    if (!s && reply_len==7 && payload[1]) {
        owner=caller; channel=payload[1]; held=0; return 1;
    }
    /* A lost OPEN reply may have allocated a socket whose id we never got. */
    if (s==NO_ACK || !s) route=1;
    return 0;
}

static u8 send_buf(void)
{
    u16 i=0, n, accepted;
    u8 stalls=0, s;
    if (length>1024) return 0;
    while (i<length && channel) {
        n=length-i;
        if (n>MAX_PAYLOAD) n=MAX_PAYLOAD;
        s=request(SEND,channel,buf+i,n);
        if ((s && s!=IO_ERROR) || reply_len!=2) return 0;
        accepted=word(payload+1);
        if (accepted>n) return 0;
        if (accepted) { i+=accepted; stalls=0; }
        else if (++stalls==3) return 0;
    }
    return i==length;
}

static u8 pull(u16 max, u8 peek)
{
    u8 args[2], s;
    if (!max) return RX_IDLE;
    if (held) {
        if (!peek) { buf[0]=pending_byte; held=0; }
        count=1; return RX_DATA;
    }
    if (!channel) return RX_CLOSED;
    if (max>MAX_PAYLOAD-1) max=MAX_PAYLOAD-1;
    args[0]=(u8)max; args[1]=(u8)(max >> 8);
    s=request(RECV,channel,args,2);
    if (s==BAD_CHANNEL) { channel=0; return RX_CLOSED; }
    if (s==NO_ACK) {
        /* A lost pull ACK may contain consumed bytes. Never resume this
         * stream at an unknown offset. A fresh INIT reclaims its channel. */
        channel=0; route=1; return RX_TIMEOUT;
    }
    if (s || reply_len>max) return RX_ERROR;
    if (!reply_len) return channel?RX_IDLE:RX_CLOSED;
    if (peek) { pending_byte=payload[1]; held=1; }
    else memcpy(buf,payload+1,reply_len);
    count=reply_len; return RX_DATA;
}

void main(void)
{
    u16 n;
    if (!route) route=1;
    result=0; count=0;
    if (op==1) { result=(wifi(0)==PT_ONLINE); return; }
    if (op==PT_WIFI_STATUS || op==PT_WIFI_REJOIN) {
        result=wifi(op==PT_WIFI_REJOIN); return;
    }
    if (op==PT_SERIAL_OPEN) { result=open_serial(); return; }
    if (route==DB9 && caller==owner) {
        if (op==6) { route=1; result=1; }
        if (length>1024) return;
        if (op==4) {
            for (n=0;n<length;n++) write_byte(buf[n]);
            result=1;
        } else if (op==5) {
            for (n=0;n<length && available();n++) buf[n]=read_byte();
            count=n; result=n?RX_DATA:RX_IDLE;
        }
        return;
    }
    if ((route!=WIFI_SAFE && route!=WIFI_FAST) || ((channel || held) && caller!=owner)) {
        if (op==5) result=RX_CLOSED;
        return;
    }
    switch (op) {
    case 2: result=!channel; break; /* TCP_OPEN also connects, in op 3 */
    case 3: result=connect_ip(); break;
    case 4: if (channel) result=send_buf(); break;
    case 5: result=pull(length,0); break;
    case 6:
        if (channel && request(CLOSE,channel,0,0)==NO_ACK) route=1;
        channel=held=0; result=1; break;
    case 7: case 8:
        result=pull(1,1);
        result=(result==RX_DATA || result==RX_IDLE);
        break;
    case 9:
        for (n=0; n<=239 && buf[n]; ++n) {}
        if (n && n<=239 && !request(DNS,0,buf,n) && reply_len==4) {
            memcpy(ip,payload+1,4); result=1;
        }
        break;
    }
}
