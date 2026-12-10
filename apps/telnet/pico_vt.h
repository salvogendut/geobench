/* CPC adaptation of PicoTerm's term.s: the GEOBENCH grid, rather than the
 * CRTC start address, owns the text so window repaints can reproduce it. */
#include <string.h>
enum { VT_TEXT, VT_ESC, VT_CSI, VT_STRING, VT_DESIGNATE, VT_SKIP };
static unsigned char a_state, wrap_pending, autowrap, app_keys, cursor_on;
static unsigned char margin_top, margin_bot, inverse, saved_inverse;
static unsigned char vt_args[8], vt_arg, vt_private, vt_bank, vt_gl, vt_dec[2];
static unsigned char t_send(const unsigned char *, unsigned int);

static void vt_reset(void)
{
    a_state=wrap_pending=app_keys=inverse=saved_inverse=vt_gl=vt_dec[0]=vt_dec[1]=0;
    saved_row=saved_col=margin_top=0; margin_bot=ROWS-1;
    autowrap=cursor_on=1;
    term_cls();
}

static void lines(unsigned char first, unsigned char last, unsigned char n, unsigned char down)
{
    unsigned char height=last-first+1, *p=grid+cell(first,0), r;
    unsigned int shift, keep;
    if (n>height) n=height;
    shift=(unsigned int)n*COLS; keep=(unsigned int)(height-n)*COLS;
    if (down) memmove(p+shift,p,keep); else memmove(p,p+shift,keep);
    memset(down?p:p+keep,' ',shift);
    for (r=first;r<=last;++r) mark(r);
}

static void index_line(unsigned char reverse)
{
    wrap_pending=0;
    if (cur_row==(reverse?margin_top:margin_bot)) lines(margin_top,margin_bot,1,reverse);
    else if (reverse) { if (cur_row) --cur_row; }
    else if (cur_row+1<ROWS) ++cur_row;
}

static unsigned char limit(unsigned int n,unsigned char max) { return n<max?(unsigned char)n:max; }
static unsigned char *decimal(unsigned char *p,unsigned char n)
{
    if (n>=100) { *p++='0'+n/100; n%=100; *p++='0'+n/10; }
    else if (n>=10) *p++='0'+n/10;
    *p++='0'+n%10; return p;
}
static void vt_csi(unsigned char c)
{
    unsigned char v=vt_args[0], n=v?v:1, *p=grid+cell(cur_row,cur_col);
    unsigned char i, remain=COLS-cur_col, reply[10], *end;
    unsigned int pos=cell(cur_row,cur_col), size=cell(ROWS,0);
    if (vt_private) {
        if (vt_private!='?' || (c!='h' && c!='l')) return;
        for (i=0;i<=vt_arg;++i) switch(vt_args[i]) {
        case 1: app_keys=c=='h'; break;
        case 7: autowrap=c=='h'; wrap_pending=0; break;
        case 25: cursor_on=c=='h'; mark(cur_row); break;
        }
        return;
    }
    if (c!='m' && c!='n' && c!='c') wrap_pending=0;
    switch(c) {
    case 'F': cur_col=0; /* fall through */
    case 'A': cur_row=cur_row>n?cur_row-n:0; break;
    case 'E': cur_col=0; /* fall through */
    case 'B': cur_row=limit(cur_row+n,ROWS-1); break;
    case 'C': cur_col=limit(cur_col+n,COLS-1); break;
    case 'D': cur_col=cur_col>n?cur_col-n:0; break;
    case 'G': cur_col=limit(n-1,COLS-1); break;
    case 'd': cur_row=limit(n-1,ROWS-1); break;
    case 'H': case 'f':
        cur_row=limit(n-1,ROWS-1);
        cur_col=limit(vt_args[1]?vt_args[1]-1:0,COLS-1); break;
    case 'J':
        if (!v) memset(p,' ',size-pos);
        else if(v==1) memset(grid,' ',pos+1);
        else if(v==2) memset(grid,' ',size);
        mark_all(); break;
    case 'K':
        if (!v) memset(p,' ',remain);
        else if (v==1 || v==2) memset(p-cur_col,' ',v==1?cur_col+1:COLS);
        mark(cur_row); break;
    case 'X': case '@': case 'P':
        n=limit(n,remain);
        if (c=='@') memmove(p+n,p,remain-n);
        if (c=='P') { memmove(p,p+n,remain-n); p+=remain-n; }
        memset(p,' ',n); mark(cur_row); break;
    case 'L': case 'M':
        if (cur_row>=margin_top && cur_row<=margin_bot) {
            lines(cur_row,margin_bot,n,c=='L'); cur_col=0;
        } break;
    case 'S': case 'T': lines(margin_top,margin_bot,n,c=='T'); break;
    case 'r':
        i=limit(vt_args[1]?vt_args[1]-1:ROWS-1,ROWS-1);
        if (n-1<i) { margin_top=n-1; margin_bot=i; cur_row=cur_col=0; }
        break;
    case 'm':
        for (i=0;i<=vt_arg;i++) {
            if (vt_args[i]==7) inverse=128;
            if (vt_args[i]==0 || vt_args[i]==27) inverse=0;
        } break;
    case 's': saved_row=cur_row; saved_col=cur_col; break;
    case 'u': cur_row=saved_row; cur_col=saved_col; break;
    case 'n':
        if (v==5) t_send((const unsigned char *)"\033[0n",4);
        if (v==6) {
            reply[0]=27; reply[1]='['; end=decimal(reply+2,cur_row+1);
            *end++=';'; end=decimal(end,cur_col+1); *end++='R';
            t_send(reply,end-reply);
        } break;
    case 'c': if (!v) t_send((const unsigned char *)"\033[?1;0c",7); break;
    }
}

static void term_write(unsigned char c)
{
    if (c==27) { if (!ascii_mode) a_state=VT_ESC; return; }
    if (c==24 || c==26) { a_state=VT_TEXT; return; }
    if (a_state==VT_STRING) { if (c==7) a_state=VT_TEXT; return; }
    if (c<32) {
        switch(c) {
        case 8: if(cur_col) --cur_col; wrap_pending=0; break;
        case 9: cur_col=limit((cur_col|7)+1,COLS-1); wrap_pending=0; break;
        case 10: case 11: index_line(0); break;
        case 12: term_cls(); wrap_pending=0; break;
        case 13: cur_col=wrap_pending=0; break;
        case 14: case 15: vt_gl=c==14; break;
        } return;
    }
    if ((a_state==VT_ESC && c=='[') || (!ascii_mode && c==0x9b)) {
        a_state=VT_CSI; vt_private=vt_arg=0; memset(vt_args,0,sizeof vt_args); return;
    }
    if (a_state==VT_CSI) {
        if (c>='0' && c<='9') vt_args[vt_arg]=limit(vt_args[vt_arg]*10+c-'0',255);
        else if(c==';') { if(vt_arg<7) ++vt_arg; }
        else if(c<0x40) vt_private=c;
        else { a_state=VT_TEXT; vt_csi(c); }
        return;
    }
    if (a_state!=VT_TEXT) {
        if(a_state==VT_DESIGNATE) vt_dec[vt_bank]=c=='0';
        else if(a_state==VT_ESC) {
            switch(c) {
            case '(': case ')': vt_bank=c==')'; a_state=VT_DESIGNATE; return;
            case '#': case '%': case '*': case '+': a_state=VT_SKIP; return;
            case ']': case 'P': case '^': case '_': case 'X': a_state=VT_STRING; return;
            case '7': saved_inverse=inverse; saved_col=cur_col; saved_row=cur_row; break;
            case '8': inverse=saved_inverse; cur_col=saved_col; cur_row=saved_row; wrap_pending=0; break;
            case 'E': cur_col=0; /* fall through */
            case 'D': index_line(0); break;
            case 'M': index_line(1); break;
            case 'c': vt_reset(); break;
            }
        }
        a_state=VT_TEXT; return;
    }
    if(c>=127) return;
    if(vt_dec[vt_gl] && c>='j' && c<='x') c=c=='q'?'-':(c=='x'?'|':'+');
    if(wrap_pending) { cur_col=0; index_line(0); }
    grid[cell(cur_row,cur_col)]=c|inverse; mark(cur_row);
    if(cur_col+1<COLS) ++cur_col; else wrap_pending=autowrap;
}
static void bs_local(void) { term_write(8); term_write(' '); term_write(8); }
