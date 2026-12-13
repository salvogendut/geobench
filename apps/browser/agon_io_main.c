#include "agon_config.h"
#include "agon_io.h"
#include "agon_url.h"

int main(void)
{
    unsigned char op = *(volatile unsigned char *)0x1700;
    unsigned char ok = 0;
    if (op == 5) ok = browser_agon_proxy_load((char *)0x1708);
    else if (op == 6) ok = browser_agon_proxy_save((const char *)0x1708);
    else if (op == 7) {
        *(volatile unsigned char *)0x1701 =
            browser_agon_io_begin_spool(*(volatile unsigned int *)0x1702);
        ok = *(volatile unsigned char *)0x1701 != 0;
    } else if (op == 8) {
        ok = browser_agon_io_finish_spool(*(volatile unsigned char *)0x1701,
                                           *(volatile unsigned long *)0x1708);
    } else if (op == 9) ok = browser_agon_io_save();
    else if (op == 10) ok = browser_agon_io_local();
    else if (op == 11) {
        unsigned int len;
        ok = browser_agon_io_image_file(&len);
        if (ok) *(volatile unsigned int *)0x1701 = len;
    }
    else if (op == 12) ok = browser_agon_url_prepare();
    else if (op == 13) ok = browser_agon_url_resolve();
    else if (op == 14) ok = browser_agon_url_proxy_valid((const char *)0x1708);
    *(volatile unsigned char *)0x1704 = ok;
    return 0;
}
