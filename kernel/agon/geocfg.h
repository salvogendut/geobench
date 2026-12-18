/* GEOBENCH.CFG at the card root, as on CPC, MSX2 and PCW: KEY=value lines.
 * Settings owns the keys below and keeps every other line, such as the
 * Browser's PROXY=. A missing key, or a value Settings doesn't offer, keeps
 * its default. Included by effects.c; hand-written, as SDCC's version of the
 * same loops doesn't fit the page.
 *
 * The first 13 keys are lists: their values are choice(i,...), TITLEBAR..FONT
 * included. PENS is four numbers and the rest one each, checked against
 * ranges[]. The saver options use the CPC/MSX2/PCW keys and ranges
 * (gbsaver.h); XMATRIX_COLOR is a palette number, as on MSX2. */
static const char keys[]="TITLEBAR\0GADGETS\0BACKDROP\0WALLPAPER\0ICONS\0CURSOR\0PAPER\0FONT\0"
    "SAVER\0SAVERTIME\0CLOCKSECS\0RESOLUTION\0NETWORK\0PENS\0STARFLD_STARS\0STARFLD_SPEED\0"
    "MOUNTAIN_PEAKS\0MOUNTAIN_SPEED\0MOUNTAIN_HOLD\0XMATRIX_GLYPHS\0XMATRIX_SPEED\0XMATRIX_COLOR\0";
#define NKEYS 22
static const u8 ranges[]={0,15,0,15,0,15,0,15,16,96,1,8,4,30,1,3,30,240,0,1,1,3,1,15};
static const char cfg_file[]="/GEOBENCH.CFG";
/* The most save_cfg adds: a CR LF ending the kept text, then each key, '=',
 * value, CR and LF. The longest values: eight names of 8, SAVER 8, SAVERTIME
 * 3, CLOCKSECS 5, RESOLUTION 7, NETWORK 8, PENS 11 and eight numbers of 3. */
#define CFG_OWN (2+sizeof(keys)-1+2*NKEYS+8*8+8+3+5+7+8+11+8*3)
/* The values in key order, in tile, which only the backdrop borrows:
 * 0-7 TITLEBAR..FONT, 8 saver, 9 timeout, 10 Show seconds, 11 640x480,
 * 12 network, 13-16 pens, 17-24 the saver options. cfg_get and cfg_put copy
 * them from and to FX.edit at 1e37: these offsets must hold. */
#define cv tile
typedef char cfg_layout[(offsetof(FxState,edit)==23 && offsetof(FxState,network_edit)==86 &&
    offsetof(Appearance,motif)==3 && offsetof(Appearance,pens)==11 &&
    sizeof(Appearance)==23 && sizeof(tile)>=25)?1:-1];
static void cfg_get(void) __naked {
__asm
    ld hl,#0x1e3a                    ; edit.motif..font
    ld de,#_tile
    ld bc,#8
    ldir
    ld hl,#0x1e37                    ; saver, timeout
    ldi
    ldi
    ld a,(hl)                        ; flags: Show seconds, 640x480
    and #1
    ld (de),a
    inc de
    ld a,(hl)
    srl a
    ld (de),a
    inc de
    ld a,(0x1e76)                   ; network_edit
    ld (de),a
    inc de
    ld hl,#0x1e42                    ; pens and saver options
    ld bc,#12
    ldir
    ret
__endasm;
}
static void cfg_put(void) __naked {
__asm
    ld hl,#_tile
    ld de,#0x1e3a
    ld bc,#8
    ldir
    ld de,#0x1e37
    ldi
    ldi
    ld a,(hl)
    inc hl
    ld c,(hl)
    inc hl
    sla c
    or c
    ld (de),a
    ld a,(hl)
    inc hl
    ld (0x1e76),a
    ld de,#0x1e42
    ld bc,#12
    ldir
    ret
__endasm;
}
/* HL = a line, kept. Returns A = its key, or NKEYS; DE = the value. */
static void cfg_key(void) __naked {
__asm
    ld de,#_keys
    ld c,#0
cfgk_next:
    ld a,(de)
    or a
    jr z,cfgk_none
    push hl
cfgk_cmp:
    ld a,(de)
    inc de
    or a
    jr z,cfgk_end
    cp (hl)
    inc hl
    jr z,cfgk_cmp
cfgk_skip:
    ld a,(de)
    inc de
    or a
    jr nz,cfgk_skip
cfgk_miss:
    pop hl
    inc c
    jr cfgk_next
cfgk_end:
    ld a,(hl)
    cp #0x3d                         ; '='
    jr nz,cfgk_miss
    inc hl
    ex de,hl
    pop hl
cfgk_none:
    ld a,c
    ret
__endasm;
}
/* HL = a line ending in NUL: set the value it names in cv. */
static void cfg_line(void) __naked {
__asm
    call _cfg_key
    cp #13
    jr nc,cfgl_num
    ld c,a                           ; a list: lookup(field, value)
    push bc
    call _lookup
    pop bc
    inc a
    ret z                            ; not one of its choices
    dec a
    ld b,#0
    ld hl,#_tile
    add hl,bc
    ld (hl),a
    ret
cfgl_num:
    cp #22                           ; NKEYS
    ret nc
    ld b,#4                          ; PENS: four numbers
    cp #13
    jr z,cfgl_first
    add a,#3
    ld b,#1
cfgl_first:
    ld c,a                           ; C = its first value, B = how many
cfgl_value:
    ld a,(de)
    sub #0x30
    cp #10
    ret nc                           ; not a number
    ld hl,#0
cfgl_digit:
    ld a,(de)
    sub #0x30
    cp #10
    jr nc,cfgl_check
    inc de
    inc h
    dec h
    jr nz,cfgl_digit                 ; already over 255
    push de
    ld e,l
    ld d,h
    add hl,hl
    add hl,hl
    add hl,de
    add hl,hl
    ld e,a
    add hl,de
    pop de
    jr cfgl_digit
cfgl_check:
    push de
    push bc
    ld a,h
    or a
    jr nz,cfgl_next
    ld b,l                           ; B = the number
    ld a,c
    add a,a
    ld e,a
    ld d,h
    ld hl,#_ranges-26
    add hl,de
    ld a,b
    cp (hl)
    jr c,cfgl_next                   ; under the minimum
    inc hl
    ld a,(hl)
    cp b
    jr c,cfgl_next                   ; over the maximum
    ld e,c
    ld hl,#_tile
    add hl,de
    ld (hl),b
cfgl_next:
    pop bc
    pop de
    ld a,(de)
    cp #0x2c                         ; ','
    jr nz,cfgl_more
    inc de
cfgl_more:
    inc c
    djnz cfgl_value
    ret
__endasm;
}
/* Every line of the NUL-terminated text in buf. */
static void cfg_parse(void) __naked {
__asm
    ld hl,#_buf
cfgp_line:
    ld a,(hl)
    or a
    ret z
    ld d,h
    ld e,l
cfgp_eol:
    ld a,(hl)
    or a
    jr z,cfgp_got
    cp #13
    jr z,cfgp_got
    cp #10
    jr z,cfgp_got
    inc hl
    jr cfgp_eol
cfgp_got:
    ld (hl),#0
    push af
    push hl
    ex de,hl
    call _cfg_line
    pop hl
    pop af
    or a
    ret z
    inc hl
    jr cfgp_line
__endasm;
}
/* Drop the lines with an owned key from the text in buf; return its end. */
static char *cfg_keep(void) __naked {
__asm
    ld hl,#_buf
    ld d,h
    ld e,l
cfgs_line:
    ld a,(hl)
    or a
    ret z
    push de
    call _cfg_key
    pop de
    sub #22                          ; NKEYS: 0 when not owned, kept
    ld c,a
cfgs_copy:
    ld a,(hl)
    or a
    ret z
    inc hl
    inc c
    dec c
    jr nz,cfgs_drop
    ld (de),a
    inc de
cfgs_drop:
    cp #10
    jr nz,cfgs_copy
    jr cfgs_line
__endasm;
}
/* HL = the end of the kept text: end its last line, add the owned keys and
 * return the end of the text. */
static char *cfg_write(char *end) __naked { (void)end;
__asm
    ex de,hl
    ld hl,#_buf
    or a
    sbc hl,de
    jr z,cfgw_keys
    dec de
    ld a,(de)
    inc de
    cp #10
    call nz,cfgw_crlf
cfgw_keys:
    ld hl,#_keys
    ld c,#0
cfgw_key:
    ld a,(hl)
    or a
    ret z
    call cfgw_copy
    ld a,#0x3d                       ; '='
    ld (de),a
    inc de
    push hl
    push bc
    ld a,c
    cp #13
    jr nc,cfgw_num
    ld b,#0                          ; a list: choice(field, cv[field])
    ld hl,#_tile
    add hl,bc
    ld l,(hl)
    push de
    call _choice
    pop hl
    ex de,hl
    call cfgw_copy
    jr cfgw_eol
cfgw_num:
    ld b,#4                          ; Z still says PENS
    jr z,cfgw_first
    add a,#3
    ld b,#1
cfgw_first:
    ld c,a
cfgw_value:
    push bc
    ld b,#0
    ld hl,#_tile
    add hl,bc
    ld a,(hl)
    push de
    call _num
    pop hl
    ex de,hl
    call cfgw_copy
    pop bc
    inc c
    dec b
    jr z,cfgw_eol
    ld a,#0x2c                       ; ','
    ld (de),a
    inc de
    jr cfgw_value
cfgw_eol:
    call cfgw_crlf
    pop bc
    pop hl
    inc c
    jr cfgw_key
cfgw_copy:                           ; the string at HL to DE; HL past its NUL
    ld a,(hl)
    inc hl
    or a
    ret z
    ld (de),a
    inc de
    jr cfgw_copy
cfgw_crlf:
    ld a,#13
    ld (de),a
    inc de
    ld a,#10
    ld (de),a
    inc de
    ret
__endasm;
}
static void read_cfg(void) {
    u8 initial=B.basic.flags;
    buf[load(cfg_file,sizeof(buf)-1)]=0;
    A=defaults; A.basic.flags=initial; FX.network_edit=0;
    cfg_get(); cfg_parse(); cfg_put();
    B=A; FX.network_saved=FX.network_edit;
}
/* Refuse to save rather than drop a line: a file that may not have fit, or
 * kept lines that leave no room for the owned keys. */
static u8 save_cfg(void) {
    unsigned n=load(cfg_file,sizeof(buf)-1);
    char *end;
    if(n==sizeof(buf)-1) return 0;
    buf[n]=0;
    end=cfg_keep();
    if(end>(char *)buf+sizeof(buf)-CFG_OWN) return 0;
    cfg_get();
    n=cfg_write(end)-(char *)buf;
    handle=create(cfg_file);
    if(!handle) return 0;
    { unsigned sent=write_file(buf,n); close_file(); return sent==n; }
}
