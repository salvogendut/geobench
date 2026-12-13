#include "gb.h"
#include "gbnet_agon.h"

#define LINES 13
#define WIDTH 31
#define TITLE_H 14

static char lines[LINES][WIDTH];
static unsigned char pending, drawn;
static gb_agon_probe_t probe;

static void show(unsigned char row, const char *s)
{
    unsigned char n = 0;
    unsigned char x, y;
    if (row >= LINES) return;
    while (s[n] && n < WIDTH - 1) {
        lines[row][n] = s[n];
        n++;
    }
    lines[row][n] = 0;
    if (drawn) {
        x = gb_wm_x();
        y = gb_wm_y();
        y = (unsigned char)(y + TITLE_H + 2 + row * 8);
        gb_fill((unsigned char)(x + 2), y, (unsigned char)(gb_wm_w() - 4), 8, 0);
        gb_text((unsigned char)(x + 2), y, lines[row]);
    }
}

static void clear_lines(void)
{
    unsigned char row;
    for (row = 0; row < LINES; row++) show(row, "");
}

static char hex_digit(unsigned char n)
{
    n &= 15;
    return (char)(n < 10 ? '0' + n : 'A' + n - 10);
}

static void show_sample(unsigned char row, unsigned char offset)
{
    char s[WIDTH];
    unsigned char i, n = 0;
    for (i = offset; i < offset + 8 && i < probe.gmr_bytes; i++) {
        s[n++] = hex_digit(probe.gmr_sample[i] >> 4);
        s[n++] = hex_digit(probe.gmr_sample[i]);
        s[n++] = ' ';
    }
    s[n] = 0;
    show(row, s);
}

static void retry(void)
{
    clear_lines();
    show(0, "Read-only ESP8266 probe");
    show(1, "Probing UART1...");
    pending = 1;
}

static void run_probe(void)
{
    pending = 0;
    if (!gb_agon_net_probe(&probe)) {
        show(1, "No AT reply");
        show(2, "Tried 115200, 9600,");
        show(3, "57600 and 38400 baud");
        show(5, "Check power, UEXT connection");
        show(6, "or non-AT firmware");
        show(11, "Click window to retry");
        return;
    }
    if (probe.baud == 115200UL) show(1, "AT OK at 115200 baud");
    else if (probe.baud == 9600UL) show(1, "AT OK at 9600 baud");
    else if (probe.baud == 57600UL) show(1, "AT OK at 57600 baud");
    else show(1, "AT OK at 38400 baud");
    show(2, "AT+GMR:");
    if (probe.version[0][0]) {
        show(3, probe.version[0]);
        show(4, probe.version[1]);
        show(5, probe.version[2]);
        show(6, probe.version[3]);
    } else {
        char status[] = "GMR TX OK RX 00";
        show(3, "No version reply");
        if (!probe.gmr_sent) show(4, "GMR TX failed");
        else {
            status[13] = hex_digit(probe.gmr_bytes >> 4);
            status[14] = hex_digit(probe.gmr_bytes);
            show(4, status);
        }
        show_sample(5, 0);
        show_sample(6, 8);
    }
    show(7, "UART current:");
    show(8, probe.uart[0] ? probe.uart : "Query unsupported");
    show(9, probe.passive == 2 ? "Passive RX: enabled" :
            probe.passive == 1 ? "Passive RX: supported" :
            probe.passive == 3 ? "Passive RX: unsupported" :
            "Passive RX: unknown");
    show(11, "Click window to retry");
}

static void draw(void)
{
    unsigned char row;
    unsigned char x = gb_wm_x(), y = gb_wm_y();
    gb_fill((unsigned char)(x + 1), (unsigned char)(y + TITLE_H),
            (unsigned char)(gb_wm_w() - 2),
            (unsigned char)(gb_wm_h() - TITLE_H - 1), 0);
    drawn = 1;
    for (row = 0; row < LINES; row++) show(row, lines[row]);
}

static void proc(void)
{
    switch (gb_msg.type) {
    case GB_MSG_DRAW: draw(); break;
    case GB_MSG_FRAME: if (pending) run_probe(); break;
    case GB_MSG_CLICK: if (!pending) retry(); break;
    case GB_MSG_CLOSE: gb_wm_close(); break;
    }
}

static const gb_mwin_t window = {
    8, 18, 64, 132, 0, 0, proc, "ESP Probe", 0
};

void main(void)
{
    drawn = 0;
    retry();
    gb_wm_managed(&window);
    gb_restore_parent();
}
