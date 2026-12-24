/* SD jobs run on window frame callbacks, never in the timer interrupt. Both
 * the FatFS iterator and the MOS handles belong to this guest instance. */
static unsigned char iterator[256], listing, reader, writer, any;
static struct {
    unsigned long size;
    unsigned char stamp[4], attr;
    char alias[13], name[256];
} info;
static unsigned long left,copy_size;
static char stage[PATH_MAX];
#define COPY_TEMP "GBSHCOPY.TMP"

static unsigned char sd_path(const char *arg,char *path)
{
    unsigned char drive;
    return arg && *arg && normalize_path(arg,&drive,path);
}

static void command_pwd(void)
{
    output_text("SD:"); output_line(cwd);
}

static void command_cd(const char *arg)
{
    if (!sd_path(arg ? arg : "/",path_a) ||
        (path_a[1] && (gb_sd_stat(&info,path_a) || !(info.attr & 16)))) {
        output_error("cd: not a directory",arg); return;
    }
    strcpy(cwd,path_a);
}

static void command_ls(const char *arg)
{
    if (!sd_path(arg ? arg : ".",path_a)) { output_error("ls: invalid path",arg); return; }
    if (path_a[1]) {
        if (gb_sd_stat(&info,path_a)) { output_error("ls: not found",arg); return; }
        if (!(info.attr & 16)) { output_line(strrchr(path_a,'/')+1); return; }
    }
    memset(iterator,0,sizeof iterator);
    if (gb_sd_diropen(iterator,path_a)) { output_error("ls: cannot list",path_a); return; }
    listing=1; any=0; io_job=IO_JOB_LS;
}

static void io_release(void)
{
    if (listing) { gb_sd_dirclose(iterator); listing=0; }
    if (reader) { gb_sd_close(reader); reader=0; }
    if (writer) { gb_sd_close(writer); writer=0; }
    if (*stage) {
        if (gb_sd_delete(stage)) output_error("temp file left",stage);
        *stage=0;
    }
    io_job=IO_JOB_NONE;
}

static void io_cancel(unsigned char announce)
{
    io_release();
    if (announce) { output_flush(0); output_line("cancelled"); }
}

static unsigned char open_source(const char *arg)
{
    if (!sd_path(arg,path_a) || gb_sd_stat(&info,path_a) || (info.attr & 16)) return 0;
    left=info.size;
    reader=gb_sd_open(path_a);
    return reader!=0;
}

static void command_cat(const char *arg)
{
    if (!arg) output_line("usage: cat FILE");
    else if (!open_source(arg)) output_error("cat: cannot open",arg);
    else io_job=IO_JOB_CAT;
}

static void command_cp(const char *src,const char *dst)
{
    if (!src || !dst) { output_line("usage: cp SOURCE DEST"); return; }
    if (!open_source(src)) { output_error("cp: cannot open",src); return; }
    if (!sd_path(dst,path_b)) goto bad_dest;
    if (!path_b[1] || (!gb_sd_stat(&info,path_b) && (info.attr & 16)))
        if (!path_append(path_b,strrchr(path_a,'/')+1)) goto bad_dest;
    if (gb_sd_stat(&info,path_b)!=4) goto bad_dest; /* FR_NO_FILE only */
    strcpy(path_c,path_b); path_pop(path_c);
    strcpy(path_a,path_c);
    if (!path_append(path_a,COPY_TEMP) || !strcmp(path_a,path_b) ||
        !(writer=gb_sd_create(path_a))) goto bad_dest;
    strcpy(stage,path_a);  /* only our successful CREATE_NEW may be removed */
    copy_size=left; io_job=IO_JOB_CP;
    return;
bad_dest:
    io_release(); output_error("cp: destination not free",dst);
}

static void command_rm(const char *arg)
{
    if (!arg) { output_line("usage: rm FILE"); return; }
    if (!sd_path(arg,path_a) || !path_a[1] || gb_sd_stat(&info,path_a) ||
        (info.attr & 16) || gb_sd_busy(path_a) ||
        !strcmp(strrchr(path_a,'/')+1,COPY_TEMP) || gb_sd_delete(path_a)) {
        output_error("rm: cannot remove",arg); return;
    }
    path_pop(path_a); gb_sd_changed(path_a);
    output_text("removed "); output_line(arg);
}

static void io_step(void)
{
    unsigned n,i;
    unsigned char k=gb_getkey();
    if (k==3 || k==27) { io_cancel(1); redraw_output(); return; }
    if (io_job==IO_JOB_LS) {
        for (i=0;i<LS_FRAME_ENTRIES;i++) {
            if (gb_sd_dirnext(iterator,&info)) { output_error("ls: read failed",path_a); break; }
            if (!info.name[0]) { if (!any) output_line("(empty)"); break; }
            if ((info.attr & 8) || !strcmp(info.name,".") || !strcmp(info.name,"..")) continue;
            output_text(info.alias[0] ? info.alias : info.name);
            if (info.attr & 16) output_char('/');
            output_flush(1); any=1;
        }
        if (i==LS_FRAME_ENTRIES) return;
    } else {
        n=io_job==IO_JOB_CAT ? CAT_FRAME_BYTES : IO_CHUNK;
        if (left<n) n=(unsigned)left;
        if (n) {
            gb_sd_select(reader);
            if (gb_sd_read(io_buffer,n)!=n) { output_error("read failed",arg_one); goto done; }
            if (io_job==IO_JOB_CP) {
                gb_sd_select(writer);
                if (gb_sd_write(io_buffer,n)!=n) { output_error("write failed",arg_two); goto done; }
            } else for (i=0;i<n;i++) output_char(io_buffer[i]);
            left-=n;
            if (left) return;
        }
        if (io_job==IO_JOB_CAT) output_flush(0);
        else {
            gb_sd_close(writer); writer=0;
            if (gb_sd_stat(&info,stage) || info.size!=copy_size || !gb_sd_publish(stage,path_b,0))
                output_error("cp: publish failed",arg_two);
            else {
                *stage=0; gb_sd_changed(path_c);
                output_text("copied "); output_text(arg_one); output_text(" to "); output_line(arg_two);
            }
        }
    }
done:
    io_release(); redraw_output();
}

/* NAME [ARGS] runs a MOS program, as at MOS's prompt: NAME.BIN in this folder,
 * else in /BIN (MOS's Run$Path without moslets, which only MOS can run); a
 * NAME with a '/' is a path. *COMMAND hands the line to MOS instead
 * (command_mos). The program's screen replaces GEOBENCH, so no
 * other app may be open; Files windows hold no document and close too
 * (kernel/agon/workspace.c). kernel/agon/launch.asm runs it in this folder,
 * waits for a key, then starts GEOBENCH again, which reopens the Shell here
 * (ag_reopen and ag_shell_dir in kernel/agon/files_entry.s). */
#include "../../kernel/agon/effects.h"
#define ag_shell_run ((unsigned char (*)(const char *))0x884b)
#define ag_shell_dir ((void (*)(char *))0x884e)
#define SHELL_APP "/GBENCH/SHELL.APP"
/* What ag_shell_run sends: launch.asm's ARGS, WORKDIR and REOPEN. */
#define RUN_ARGS io_buffer
#define RUN_DIR (io_buffer + 80)
#define RUN_APP (io_buffer + 128)

static unsigned char program_file(const char *name)
{
    return sd_path(name,path_a) && !gb_sd_stat(&info,path_a) && !(info.attr & 16);
}

/* Close GEOBENCH and let LAUNCH.MOD run path (in DESK_PATH, empty for a MOS
 * command) with args, in this folder. */
static void hand_over(const char *path, const char *args)
{
    if (FX.video_blockers != 1) { output_line("Close other apps first."); return; }
    strcpy(DESK_PATH + 1, path);
    memset(io_buffer, 0, 192);
    while (*args == ' ' || *args == '\t') args++;
    copy_text(RUN_ARGS, args, 79);
    strcpy(RUN_DIR, cwd);
    strcpy(RUN_APP, SHELL_APP);
    if (ag_shell_run(io_buffer)) { output_error("missing or invalid", "/GBENCH/LAUNCH.MOD"); return; }
    *DESK_PATH = 1;                 /* boot.asm runs it once GEOBENCH closes */
    close_requested = 1;
}

/* *COMMAND [ARGS]: MOS runs the line, as at its prompt. A moslet would load
 * over LAUNCH.MOD, so a name in /MOS is refused. */
static void command_mos(const char *line)
{
    unsigned char n = 0;
    while (*line == ' ' || *line == '\t') line++;
    if (!*line) { output_line("usage: *COMMAND [ARGS]"); return; }
    strcpy(path_c, "/MOS/");
    while (n < 8 && line[n] && line[n] != ' ' && line[n] != '.') { path_c[5 + n] = line[n]; n++; }
    strcpy(path_c + 5 + n, ".BIN");
    if (program_file(path_c)) { output_error("moslets run only from MOS", path_a); return; }
    hand_over("", line);
}

static void command_run(const char *args)
{
    unsigned char head[0x45], h, ok = 0;
    char *name;
    /* normalize_path parses into component: keep the word for messages */
    copy_text(arg_one, component, PATH_MAX - 1);
    copy_text(path_b, component, PATH_MAX - 6);
    name = strrchr(path_b, '/');
    name = name ? name + 1 : path_b;
    if (!strchr(name, '.')) strcat(name, ".BIN");
    if (name == path_b) {
        strcpy(path_c, "/BIN/"); strcat(path_c, path_b);
        if (!program_file(path_b) && !program_file(path_c)) {
            output_error("command not found", arg_one); return;
        }
    } else if (!program_file(path_b)) { output_error("not found", arg_one); return; }
    h = gb_sd_open(path_a);
    if (h) {
        gb_sd_select(h);
        ok = gb_sd_read(head, sizeof head) == sizeof head &&
             !memcmp(head + 0x40, "MOS", 3) && head[0x44] < 2;
        gb_sd_close(h);
    }
    if (!ok) { output_error("not a MOS program", path_a); return; }
    /* An ADL program that jumps to &B0000 or above is a moslet: it runs
       only where MOS loads it, which is where LAUNCH.MOD lives. */
    if (head[0x44] && head[0] == 0xc3 && head[3] >= 0x0b) {
        output_error("moslets run only from MOS", path_a); return;
    }
    hand_over(path_a, args);
}

/* Back from a program: the folder it ran in, if it is still there. */
static void restore_run_dir(void)
{
    ag_shell_dir(io_buffer);
    if (*io_buffer == '/' && text_len(io_buffer) < PATH_MAX) command_cd(io_buffer);
}
