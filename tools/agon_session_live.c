/* Test-only handoff: the child may change the mode and clear VDP buffers
 * (session_resume.c rebuilds them); no active network/workers. */
#include "session_mos.h"
extern uint8_t sup_desktop(void);
static const uint8_t tag[16]={'L','I','V','E','-','T','E','S','T','-','O','N','L','Y',0,1};
static uint8_t failure(uint8_t stage, uint8_t resumable)
{
    if (ag_session_open("/LIVE.FAIL",1)) {
        ag_session_write(0,&stage,1);
        ag_session_close();
    }
    return resumable;
}

uint8_t sup_suspend(void)
{
    uint8_t result, child_result;
    uint8_t byte;
    uint32_t address;
    /* A pre-launch failure leaves RAM intact, so it is safe to resume. */
    if (!ag_session_open("/LIVE.TMP",1)) return failure(1,1);
    result=ag_session_save(tag);
    ag_session_close();
    if (result || !ag_session_open("/LIVE.TMP",0)) return failure(2,1);
    result=ag_session_check(tag);
    ag_session_close();
    if (result) return failure(3,1);
    child_result=sup_child();
    for (address=AG_SESSION_BASE; address<AG_SESSION_BASE+AG_SESSION_BYTES; address+=1024)
        if (!ag_session_memory_read(address,&byte,1) || byte!=0xa5) child_result=1;
    /* Even a child error can have changed RAM. Restore or abandon the guest. */
    if (!ag_session_open("/LIVE.TMP",0)) return failure(4,0);
    result=ag_session_restore(tag);
    ag_session_close();
    if (result) return failure(5,0);
    if (child_result) return failure(6,1);
    if (ag_session_open("/LIVE.OK",1)) {
        ag_session_write(0,"restored",8);
        ag_session_close();
    }
    return 1;
}
void sup_test(void)
{
    if (sup_desktop()) sup_print("Supervisor: stopped; desktop was not resumed\r\n");
}
