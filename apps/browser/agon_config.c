#include "agon_config.h"
#include "agon_io.h"
#include "gbagon.h"
#include <string.h>

#define CFG_PATH "/GEOBENCH.CFG"
#define CFG_STAGE "/GBENCH/GBPROXY.TMP"
#define CFG_BACKUP "/GBENCH/GBPROXY.BAK"
#define CFG_MAX 512U
#define PROXY_MAX 95U

static unsigned char cfg[CFG_MAX], check[64];
#define info browser_agon_io_info

static unsigned char read_cfg(unsigned int *len, unsigned char *exists)
{
    unsigned char h, rc = gb_sd_stat(info, CFG_PATH);
    if (rc == 4) { *len = *exists = 0; return 1; }
    if (rc || (info[8] & 16U) || info[2] || info[3]) return 0;
    *len = (unsigned int)info[0] | ((unsigned int)info[1] << 8);
    if (*len > CFG_MAX || !(h = gb_sd_open(CFG_PATH))) return 0;
    gb_sd_select(h);
    rc = (unsigned char)(gb_sd_read(cfg, *len) == *len);
    gb_sd_close(h);
    *exists = 1;
    return rc;
}

static unsigned int proxy_line(unsigned int len)
{
    unsigned int pos = 0;
    while (pos + 6U <= len) {
        if ((!pos || cfg[pos - 1] == '\r' || cfg[pos - 1] == '\n') &&
            !memcmp(cfg + pos, "PROXY=", 6)) return pos;
        while (pos < len && cfg[pos] != '\r' && cfg[pos] != '\n') pos++;
        while (pos < len && (cfg[pos] == '\r' || cfg[pos] == '\n')) pos++;
    }
    return CFG_MAX + 1U;
}

unsigned char browser_agon_proxy_load(char *out)
{
    unsigned int len, pos;
    unsigned char exists, n = 0;
    out[0] = 0;
    if (!read_cfg(&len, &exists)) return 0;
    pos = proxy_line(len);
    if (pos > len) return 1;
    pos += 6;
    while (pos < len && cfg[pos] != '\r' && cfg[pos] != '\n' && n < PROXY_MAX)
        out[n++] = (char)cfg[pos++];
    out[n] = 0;
    return 1;
}

unsigned char browser_agon_proxy_save(const char *value)
{
    unsigned int len, pos, end, vl, n, off;
    unsigned char h, exists, ok;
    vl = (unsigned int)strlen(value);
    if (vl > PROXY_MAX || !read_cfg(&len, &exists)) return 0;
    pos = proxy_line(len);
    if (pos <= len) {
        pos += 6;
        end = pos;
        while (end < len && cfg[end] != '\r' && cfg[end] != '\n') end++;
        if (len - (end - pos) + vl > CFG_MAX) return 0;
        memmove(cfg + pos + vl, cfg + end, len - end);
        memcpy(cfg + pos, value, vl);
        len = (unsigned int)(len - (end - pos) + vl);
    } else {
        n = len && cfg[len - 1] != '\r' && cfg[len - 1] != '\n' ? 2U : 0U;
        if (len + n + 6U + vl + 2U > CFG_MAX) return 0;
        if (n) { cfg[len++] = '\r'; cfg[len++] = '\n'; }
        memcpy(cfg + len, "PROXY=", 6); len += 6;
        memcpy(cfg + len, value, vl); len += vl;
        cfg[len++] = '\r'; cfg[len++] = '\n';
    }
    h = gb_sd_create(CFG_STAGE);
    if (!h) return 0;
    gb_sd_select(h);
    ok = (unsigned char)(gb_sd_write(cfg, len) == len);
    gb_sd_close(h);
    if (ok && !gb_sd_stat(info, CFG_STAGE) &&
        info[0] == (unsigned char)len && info[1] == (unsigned char)(len >> 8) &&
        !info[2] && !info[3] && (h = gb_sd_open(CFG_STAGE))) {
        for (off = 0; off < len; off += n) {
            n = len - off;
            if (n > sizeof check) n = sizeof check;
            gb_sd_select(h);
            if (gb_sd_read(check, n) != n || memcmp(check, cfg + off, n)) break;
        }
        gb_sd_close(h);
        ok = (unsigned char)(off == len);
    } else ok = 0;
    if (ok) ok = gb_sd_publish(CFG_STAGE, CFG_PATH,
                               exists ? CFG_BACKUP : 0);
    if (!ok) { gb_sd_delete(CFG_STAGE); return 0; }
    gb_sd_changed("/");
    return 1;
}
