/* Destructive RAM diagnostic: standalone MOSlet, never a GEOBENCH app. */
#include "session_mos.h"
#include <string.h>

static uint8_t buf[AG_SESSION_BLOCK];
static const uint8_t tag[16]={'S','U','P','T','E','S','T','-','F','O','R','M','A','T','-','1'};

static uint8_t pattern(uint32_t address)
{
    return (uint8_t)(address ^ (address>>8) ^ (address>>16));
}
static uint8_t verify(uint8_t restored)
{
    uint32_t address;
    uint16_t i;
    for (address=AG_SESSION_BASE; address<AG_SESSION_BASE+AG_SESSION_BYTES; address+=sizeof buf) {
        if (!ag_session_memory_read(address,buf,sizeof buf)) return 0;
        for (i=0;i<sizeof buf;++i)
            if (buf[i]!=(restored ? pattern(address+i) : 0xa5)) return 0;
    }
    return 1;
}
static void report(const char *text)
{
    uint16_t n=strlen(text);
    sup_print(text);
    if (ag_session_open("/SUPTEST.LOG",1)) {
        ag_session_write(0,text,n);
        ag_session_close();
    }
}
void sup_test(void)
{
    uint32_t address;
    uint16_t i;
    uint8_t result;
    sup_print("Supervisor diagnostic: filling 40000..7ffff\r\n");
    for (address=AG_SESSION_BASE; address<AG_SESSION_BASE+AG_SESSION_BYTES; address+=sizeof buf) {
        for (i=0;i<sizeof buf;++i) buf[i]=pattern(address+i);
        if (!ag_session_memory_write(address,buf,sizeof buf)) {
            report("FAIL: memory write\r\n"); return;
        }
    }
    if (!verify(1)) { report("FAIL: initial RAM pattern\r\n"); return; }
    if (!ag_session_open("/SUPTEST.TMP",1)) {
        report("FAIL: create (use a fresh test card)\r\n"); return;
    }
    sup_print("Saving checkpoint\r\n");
    result=ag_session_save(tag);
    if (!ag_session_close() || result) {
        report("FAIL: save/readback\r\n"); return;
    }
    sup_print("Reopening checkpoint\r\n");
    if (!ag_session_open("/SUPTEST.TMP",0)) {
        report("FAIL: reopen\r\n"); return;
    }
    result=ag_session_check(tag);
    if (!ag_session_close() || result) {
        report("FAIL: durable checkpoint\r\n"); return;
    }
    sup_print("Running destructive child\r\n");
    result=sup_child();
    if (result) { report("FAIL: child load/run\r\n"); return; }
    if (!verify(0)) { report("FAIL: child did not overwrite RAM\r\n"); return; }
    sup_print("Restoring checkpoint\r\n");
    if (!ag_session_open("/SUPTEST.TMP",0)) {
        report("FAIL: restore open\r\n"); return;
    }
    result=ag_session_restore(tag);
    if (!ag_session_close() || result || !verify(1)) {
        report("FAIL: restore/compare\r\n"); return;
    }
    report("PASS: child overwrote 256 KiB; every byte restored\r\n");
}
