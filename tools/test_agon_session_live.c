#include "session_mos.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
extern uint8_t sup_suspend(void);
static unsigned fault, opens, child, restores, ok, failed, samples, vdu;
static uint8_t marker;
uint8_t ag_session_open(const char *path,uint8_t create)
{
    (void)create;
    marker=0;
    if (!strcmp(path,"/LIVE.TMP")) {
        ++opens;
        return !((fault==1 && opens==1) || (fault==3 && opens==2) || (fault==6 && opens==3));
    }
    marker=!strcmp(path,"/LIVE.OK") ? 1 : 2;
    return 1;
}
uint8_t ag_session_close(void) { return 1; }
uint8_t ag_session_write(uint32_t offset,const void *data,uint16_t size)
{
    (void)offset;
    if (marker==1) { assert(size==8 && !memcmp(data,"restored",8)); ++ok; }
    else { assert(marker==2 && size==1); failed=*(const uint8_t *)data; }
    return 1;
}
uint8_t ag_session_save(const uint8_t tag[16]) { (void)tag; return fault==2 ? AG_SESSION_IO : 0; }
uint8_t ag_session_check(const uint8_t tag[16]) { (void)tag; return fault==4 ? AG_SESSION_CORRUPT : 0; }
uint8_t ag_session_restore(const uint8_t tag[16])
{
    (void)tag; ++restores;
    return fault==7 ? AG_SESSION_IO : 0;
}
uint8_t ag_session_memory_read(uint32_t address,void *data,uint16_t size)
{
    assert(address>=AG_SESSION_BASE && address<AG_SESSION_BASE+AG_SESSION_BYTES && size==1);
    ++samples;
    *(uint8_t *)data=fault==8 ? 0 : 0xa5;
    return 1;
}
uint8_t sup_child(void) { assert(vdu==3); ++child; return fault==5; }
uint8_t sup_desktop(void) { return 0; }
void sup_print(const char *text) { (void)text; }
void sup_vdu(const void *bytes,uint16_t count)
{
    (void)bytes;
    assert(count && !child);           /* MOS's VDP state only for a child */
    ++vdu;
}
uint8_t sup_screen_mode(void) { return 0; }
int main(void)
{
    for (fault=0;fault<=8;++fault) {
        opens=child=restores=ok=failed=samples=vdu=0;
        assert(sup_suspend()==(fault!=6 && fault!=7));
        assert(child==(fault==0 || fault>=5));
        assert(vdu==(child ? 3u : 0u));
        assert(restores==(child && fault!=6));
        assert(samples==(child ? 256 : 0));
        assert(ok==(fault==0));
        assert((failed!=0)==(fault!=0));
    }
    puts("PASS: live handoff never launches after save failure or resumes after restore failure;"
         " the VDP is reset to MOS's state only for a child");
    return 0;
}
