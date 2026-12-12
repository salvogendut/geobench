#include <assert.h>
#include <stdio.h>
#include <string.h>

unsigned char gbnet_owner_ram[0x1500];
#include "gbnet_owner.h"

int main(void)
{
    OWNER_NPAGES = 3;
    OWNER_PAGES[0] = 0xc5;
    OWNER_PAGES[1] = 0xc6;
    OWNER_PAGES[2] = 0xc7;
    OWNER_BUSY[0] = OWNER_BUSY[1] = OWNER_BUSY[2] = 1;

    OWNER_CALLER = 0xc6;
    assert(owner_allows(GBNET_OWNER_NATIVE, 1));
    assert(owner_allows(GBNET_OWNER_NATIVE, 2));
    assert(!owner_allows(GBNET_OWNER_NATIVE, 3));
    owner_claim(GBNET_OWNER_NATIVE);
    assert(OWNER_BUSY[1] == 3);
    assert(owner_allows(GBNET_OWNER_NATIVE, 3));
    assert(owner_allows(GBNET_OWNER_NATIVE, 4));
    assert(owner_allows(GBNET_OWNER_NATIVE, 5));
    assert(owner_allows(GBNET_OWNER_NATIVE, 6));
    assert(owner_allows(GBNET_OWNER_NATIVE, 1));
    assert(!owner_allows(GBNET_OWNER_NATIVE, 2));

    OWNER_CALLER = 0xc7;
    assert(!owner_allows(GBNET_OWNER_NATIVE, 1));
    assert(!owner_allows(GBNET_OWNER_NATIVE, 2));
    assert(!owner_allows(GBNET_OWNER_NATIVE, 4));
    assert(!owner_allows(GBNET_OWNER_NATIVE, 6));
    assert(!owner_allows(GBNET_OWNER_NATIVE, 9));
    assert(owner_allows(GBNET_OWNER_PN, 2));
    owner_claim(GBNET_OWNER_PN);
    assert(OWNER_BUSY[2] == 5 && OWNER_BUSY[1] == 3);

    OWNER_CALLER = 0xc6;
    owner_release(GBNET_OWNER_NATIVE);
    assert(OWNER_BUSY[1] == 1 && OWNER_BUSY[2] == 5);
    OWNER_BUSY[2] = 0; /* wm_free_page on an abruptly closed PerryNet app */
    OWNER_BUSY[2] = 1; /* the next app receives the same bank */
    assert(!owner_slot(GBNET_OWNER_PN));
    OWNER_CALLER = 0xc7;
    assert(owner_allows(GBNET_OWNER_PN, 12));
    owner_claim(GBNET_OWNER_PN);
    assert(OWNER_BUSY[2] == 5);

    OWNER_BUSY[2] = 0;
    OWNER_CALLER = 0xc7;
    assert(!owner_allows(GBNET_OWNER_PN, 2)); /* cannot claim an unallocated page */
    puts("CPC network owner tests passed");
    return 0;
}
