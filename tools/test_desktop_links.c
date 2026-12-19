/* Exercise the shared desktop against a boot disk and a second drive with
   /WORK/SUB.DIR/NOTE.TXT. Each reboot discards all the desktop's RAM. */
#include <assert.h>
#include <stdio.h>
static char gb_copybuf[512];
#include "gblinks.h"

#define GB_MSX2 1
#define GB_COLS 128
#define XMAX (GB_COLS - 10)
#define YMIN 9
#define YMAX 168
#define FIRST_LINK 5
#define N (FIRST_LINK + LINK_COUNT)
static unsigned char ic_present[N], ic_x[N], ic_y[N], ic_slot[N], positioned;
static const char *ic_lbl[N];
static char disk[512], gb_dragname[11];
static unsigned char drive, x, y, depth, alerts, app, doc, absent, readonly;
static unsigned size;
static char entries[][12] = {"WORK       ", "SUB     DIR", "NOTE    TXT"};

static unsigned char gb_get_drive(void) { return drive; }
static void gb_set_drive(unsigned char d) { drive = d; }
#define gb_mx() x
#define gb_my() y
#define boot_drive() 0
#define drive_present(d) ((d)<2)
#define gb_set_name(s) assert(!memcmp(s, "GBLINKS DAT", 11))
#define gb_alert(s,t) (++alerts)
#define repaint_stack() ((void)0)
#define same11(a,b) (!memcmp(a,b,11))
#define copy11(a,b) memcpy(a,b,11)
#define gb_dirn() NULL
#define gb_isdir() (drive && depth < 2)
#define gb_chdir() (++depth)
#define gb_back() do { if (depth) --depth; } while (0)
static char *gb_entname(void) { return drive ? entries[depth] : "CALC    APP"; }
static char *gb_dir1(void) { return absent ? NULL : gb_entname(); }
static void gb_wm_open(const char *s) { assert(!drive && same11(s,"CALC    APP")); ++app; }
static void gb_wm_launch_as(const char *s)
{
    assert(drive == 1 && depth == 2 && same11(s, "NOTEPAD APP"));
    ++doc;
}
static unsigned gb_fs_load(char *p, unsigned n)
{
    assert(!drive && !depth && n == 512);
    memcpy(p, disk, size);
    return size;
}
static int gb_fs_save(const char *p, unsigned n)
{
    assert(!drive && !depth && n % 128 == 0 && n + 128 <= 512);
    if (readonly) return 0;
    memcpy(disk, p, size = n);
    return 1;
}

#define GB_LINKS_TEST
#include "../apps/desktop/shortcuts.h"

static void reboot(void)
{
    memset(links, 0, sizeof links);
    memset(ic_present, 0, sizeof ic_present);
    memset(ic_x, 0, sizeof ic_x);
    memset(ic_y, 0, sizeof ic_y);
    positioned = 0;
    load_links();
}

static void pin(unsigned char d, const char *path, const char *name)
{
    char dir[40] = {0};
    drive = d;
    strcpy(dir, path);
    memset(gb_copybuf, 0xc9, sizeof gb_copybuf);
    link_source(d, d ? 7 : 9, dir);
    copy11(gb_dragname, name);
    pin_link();
    assert(drive == d);
}

static unsigned char find(const char *name)
{
    unsigned char i, found = N;
    for (i = FIRST_LINK; i < N; ++i)
        if (ic_present[i] && !strcmp(ic_lbl[i],name)) {
            assert(found == N); /* re-pinning must not duplicate the file */
            found = i;
        }
    return found;
}

int main(void)
{
    unsigned char i;
    assert(!draw_link_icon(0));
    assert(16 + sizeof links < LAYOUT_SIZE);
    reboot();
    x = 10; y = 50;
    pin(0, "", "CALC    APP");
    pin(1, "/WORK/SUB.DIR", "NOTE    TXT");
    x = 42; y = 160;
    pin(1, "/WORK/SUB.DIR", "NOTE    TXT");
    ic_x[3] = XMAX; ic_y[3] = YMAX;
    ic_x[4] = 60; ic_y[4] = 88;
    positioned = 24;
    save_links();
    reboot();
    assert(positioned == 24 && ic_x[3] == XMAX && ic_y[3] == YMAX);
    assert(ic_x[4] == 60 && ic_y[4] == 88);
    i = find("NOTE");
    assert(i < N && ic_x[i] == 42 && ic_y[i] == 160 && ic_slot[i] == 7);
    open_link(&links[i-FIRST_LINK]);
    assert(doc == 1 && !alerts);
    place_link(&links[i-FIRST_LINK], 60, 42);
    save_links();
    reboot();
    assert(ic_x[i] == 60 && ic_y[i] == 42);
    absent = 1;
    open_link(&links[i-FIRST_LINK]);
    assert(alerts == 1 && !drive && doc == 1);
    absent = 0;
    links[i-FIRST_LINK].name[0] = 0;
    save_links();
    reboot();
    assert(find("NOTE") == N);
    i = find("CALC");
    assert(i < N);
    open_link(&links[i-FIRST_LINK]);
    assert(app == 1);
    readonly = 1;
    pin(1, "", "READONLYTXT");
    reboot();
    assert(alerts == 2 && find("READONLY") == N && find("CALC") == i);
    disk[4] ^= 1;
    reboot();
    assert(!positioned && find("CALC") == N);
    disk[4] ^= 1;
    --size;
    reboot();
    assert(!positioned && find("CALC") == N);
    ++size;
    readonly = 0;
    reboot();
    pin(0, "", "UNKNOWN BIN");
    assert(find("UNKNOWN") == N);
    for (i = 1; i < LINK_COUNT; ++i) {
        char name[] = "NOTE0   TXT";
        name[4] += i;
        x = i * 15;
        pin(0, "", name);
    }
    pin(0, "", "EXTRA   TXT");
    reboot();
    assert(alerts == 3 && find("EXTRA") == N && find("CALC") < N);
    for (i = FIRST_LINK; i < N; ++i) assert(ic_present[i]);
    x = 127;
    pin(0, "", "CALC    APP"); /* a full desktop can still move a shortcut */
    reboot();
    i = find("CALC");
    assert(alerts == 3 && i < N && ic_x[i] == GB_COLS - LINK_W);
    /* Labels drop the type unless another shortcut has the same name and a
       different type: then both show it, until one of them goes. */
    i = find("NOTE1");
    assert(i < N);
    links[i-FIRST_LINK].name[0] = 0;
    save_links();
    reboot();
    pin(0, "", "CALC    TXT");
    reboot();
    assert(find("CALC") == N && find("CALC.APP") < N && find("CALC.TXT") < N);
    assert(find("NOTE2") < N && find("NOTE2.TXT") == N);
    i = find("CALC.TXT");
    links[i-FIRST_LINK].name[0] = 0;
    save_links();
    reboot();
    assert(find("CALC") < N && find("CALC.APP") == N && find("CALC.TXT") == N);
    puts("Desktop shortcuts: persistence, launch, removal, invalid layouts and labels OK");
    return 0;
}
