.PHONY: all cpc cpc-preemptive cpc-cooperative msx msx-preemptive msx-cooperative msx-preemptive-diagnostic msx-floppies pcw pcw-preemptive pcw-cooperative pcw-preemptive-diagnostic app formref sndtest taskdemo titlebar-editor check test
.NOTPARALLEL:

all: cpc msx pcw agon

# AgonLight2 MOS distribution. The optional VGA launcher uses the same card.
AGON_CARD := QA/AGON/CARD
AGON_RUN_CARD := build/agon-sd
RASM ?= rasm
.PHONY: agon run-agon test-agon
AGON_CALC := QA/CPC/CARD/GBENCH/CALC.APP
AGON_FM := $(AGON_CARD)/GBENCH/FILEMGR.APP
AGON_IST := $(AGON_CARD)/GBENCH/DEFAULT.IST
AGON_PREVIEW := $(AGON_CARD)/GBENCH/PICVIEW.APP
AGON_NOTE := $(AGON_CARD)/GBENCH/NOTEPAD.APP
AGON_XAOS := $(AGON_CARD)/GBENCH/XAOS.APP
AGON_VIEWER := $(AGON_CARD)/GBENCH/VIEWER.APP
AGON_FORM := $(AGON_CARD)/GBENCH/FORMREF.APP
AGON_GAME := $(AGON_CARD)/GBENCH/MAHJONG.APP
AGON_QUILT := $(AGON_CARD)/GBENCH/QUILT.APP
AGON_SHELL := $(AGON_CARD)/GBENCH/SHELL.APP
AGON_ICONED := $(AGON_CARD)/GBENCH/ICONED.APP
AGON_SOUND := $(AGON_CARD)/GBENCH/SNDTEST.APP
AGON_NETTEST := $(AGON_CARD)/GBENCH/NETTEST.APP
AGON_ATPROBE := $(AGON_CARD)/GBENCH/ATPROBE.APP
AGON_TELNET := $(AGON_CARD)/GBENCH/TELNET.APP
AGON_BROWSER := $(AGON_CARD)/GBENCH/BROWSER.APP
AGON_NET_PN := $(AGON_CARD)/GBENCH/GBNETPN.MOD
AGON_NET_AT := $(AGON_CARD)/GBENCH/GBNETAT.MOD
AGON_CAT := $(AGON_CARD)/GBENCH/AGON.CAT
AGON_LAUNCH := $(AGON_CARD)/GBENCH/LAUNCH.MOD
AGON_PICS := $(patsubst assets/pictures/%,$(AGON_CARD)/PICS/%,$(wildcard assets/pictures/*.PIC))
.PHONY: test-agon-session
test-agon-session: build/agon/test_session build/agon/test_session_mos build/agon/test_session_live
	build/agon/test_session
	build/agon/test_session_mos
	build/agon/test_session_live

build/agon/test_session: tools/test_agon_session.c kernel/agon/session.c kernel/agon/session.h
	mkdir -p $(@D)
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror -Ikernel/agon tools/test_agon_session.c kernel/agon/session.c -o $@

build/agon/test_session_mos: tools/test_agon_session_mos.c kernel/agon/session_mos.c kernel/agon/session_mos.h kernel/agon/session.h
	mkdir -p $(@D)
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror -Ikernel/agon tools/test_agon_session_mos.c kernel/agon/session_mos.c -o $@

build/agon/test_session_live: tools/test_agon_session_live.c tools/agon_session_live.c kernel/agon/session_mos.h kernel/agon/session.h
	mkdir -p $(@D)
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror -Ikernel/agon tools/test_agon_session_live.c tools/agon_session_live.c -o $@

# Destructive RAM diagnostic, deliberately excluded from the shipping card.
.PHONY: agon-session-diag test-agon-session-mos
agon-session-diag: build/agon/session/SUPTEST.BIN build/agon/session/CLOBBER.BIN build/agon/session/GUARD.BIN

build/agon/session/SUPTEST.BIN: kernel/agon/session.c kernel/agon/session.h kernel/agon/session_mos.c kernel/agon/session_mos.h kernel/agon/session_entry.s tools/agon_session_diag.c tools/agon_sections.py Makefile
	mkdir -p $(@D)
	sdasz80 -o $(@D)/entry.rel kernel/agon/session_entry.s
	sdcc -mz80 --std-c99 --opt-code-size -Ikernel/agon -c kernel/agon/session.c -o $(@D)/session.rel
	sdcc -mz80 --std-c99 --opt-code-size -Ikernel/agon -c kernel/agon/session_mos.c -o $(@D)/mos.rel
	sdcc -mz80 --std-c99 --opt-code-size -Ikernel/agon -c tools/agon_session_diag.c -o $(@D)/diag.rel
	sdcc -mz80 --no-std-crt0 --code-loc 0 --data-loc 0x6000 $(addprefix $(@D)/,entry.rel session.rel mos.rel diag.rel) -o $(@D)/supervisor.ihx
	python3 -c 'import re; s=open("$(@D)/supervisor.map").read(); assert all(0x6000<=int(a,16) and int(a,16)+int(n,16)<=0x7c00 for a,n in re.findall(r"^_(?:DATA|INITIALIZED|BSS)\s+(\w+)\s+(\w+)",s,re.M)), "Supervisor data overlaps stack"; assert not re.search(r"^_INITIALIZER\s+\w+\s+0*[1-9a-fA-F]",s,re.M), "Supervisor needs initialized-data startup"'
	makebin -s 65536 -p $(@D)/supervisor.ihx $(@D)/supervisor.flat
	python3 tools/agon_sections.py $(@D)/supervisor CODE:0:0x6000:SUPTEST
	mv $(@D)/SUPTEST.bin $@

build/agon/session/CLOBBER.BIN: tools/agon_session_clobber.asm
	mkdir -p $(@D)
	$(RASM) $< -ob $@

build/agon/session/GUARD.BIN: tools/agon_session_misload.asm
	mkdir -p $(@D)
	$(RASM) $< -ob $@

test-agon-session-mos: agon-session-diag
	xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_session_mos.py build/agon/session $(AGON_TEST_HOST)

.PHONY: agon-session-live test-agon-session-live
# The live card's child: SCREEN erases the framebuffer only; VDP also changes
# the screen mode and clears every VDP buffer, bitmap and sprite.
AGON_SESSION_CHILD ?= SCREEN
agon-session-live: agon agon-session-diag build/agon/session/SUPLIVE.BIN build/agon/session/GEOBENCH.BIN build/agon/session/SCREEN.BIN build/agon/session/VDP.BIN build/agon/session/RESET.BIN
	mkdir -p build/agon-session-card/mos
	cp -R $(AGON_CARD)/. build/agon-session-card/
	cp build/agon/session/GEOBENCH.BIN build/agon-session-card/
	printf 'suplive resume\r\n' > build/agon-session-card/autoexec.txt
	cp build/agon/session/$(AGON_SESSION_CHILD).BIN build/agon-session-card/CLOBBER.BIN
	cp build/agon/session/SUPLIVE.BIN build/agon-session-card/mos/

build/agon/session/SUPLIVE.BIN: build/agon/session/SUPTEST.BIN kernel/agon/session_live_entry.s kernel/agon/session_entry.s kernel/agon/session_mos.h kernel/agon/session.h tools/agon_session_live.c
	sdasz80 -o $(@D)/live_entry.rel kernel/agon/session_live_entry.s
	sdcc -mz80 --std-c99 --opt-code-size -Ikernel/agon -c tools/agon_session_live.c -o $(@D)/live.rel
	sdcc -mz80 --no-std-crt0 --code-loc 0 --data-loc 0x6000 $(addprefix $(@D)/,live_entry.rel session.rel mos.rel live.rel) -o $(@D)/live.ihx
	makebin -s 65536 -p $(@D)/live.ihx $(@D)/live.flat
	python3 tools/agon_sections.py $(@D)/live CODE:0:0x6000:SUPLIVE
	python3 -c 'import re; s=open("$(@D)/live.map").read(); assert all(0x6000<=int(a,16) and int(a,16)+int(n,16)<=0x7c00 for a,n in re.findall(r"^_(?:DATA|INITIALIZED|BSS)\s+(\w+)\s+(\w+)",s,re.M)), "Supervisor data overlaps stack"; assert not re.search(r"^_INITIALIZER\s+\w+\s+0*[1-9a-fA-F]",s,re.M), "Supervisor needs initialized-data startup"'
	mv $(@D)/SUPLIVE.bin $@

build/agon/session/SCREEN.BIN: tools/agon_session_clobber.asm
	mkdir -p $(@D)
	$(RASM) $< -DCLOBBER_SCREEN=1 -ob $@

build/agon/session/VDP.BIN: tools/agon_session_clobber.asm
	mkdir -p $(@D)
	$(RASM) $< -DCLOBBER_VDP=1 -ob $@

build/agon/session/RESET.BIN: tools/agon_session_clobber.asm
	mkdir -p $(@D)
	$(RASM) $< -DCLOBBER_VDP=1 -DCLOBBER_RESET=1 -ob $@

# The resume (session_resume.c) lives in DROP and reuses workspace.c's
# helpers, which only this build exports.
build/agon/session/system.bin build/agon/session/drop.bin &: build/agon/system.bin kernel/agon/session_workspace_entry.s kernel/agon/system_entry.s kernel/agon/system.c kernel/agon/workspace.c kernel/agon/session_resume.c
	mkdir -p $(@D)
	sdasz80 -o $(@D)/workspace_entry.rel kernel/agon/session_workspace_entry.s
	sdcc -mz80 --opt-code-size --max-allocs-per-node 100000 -DGB_AGON -DAGON_SESSION_TEST -Ilib/gb -c kernel/agon/system.c -o $(@D)/sys.rel
	sdcc -mz80 --opt-code-size --max-allocs-per-node 100000 -DGB_AGON -DAGON_SESSION_TEST -Ilib/gb -c kernel/agon/workspace.c -o $(@D)/workspace.rel
	sdcc -mz80 --opt-code-size --max-allocs-per-node 100000 -DGB_AGON -DAGON_SESSION_TEST -Ilib/gb --codeseg DROP -c kernel/agon/session_resume.c -o $(@D)/resume.rel
	sdcc -mz80 --no-std-crt0 --code-loc 0xa000 --data-loc 0xe700 -Wl-b_DROP=0xf700 $(@D)/workspace_entry.rel $(@D)/sys.rel $(@D)/workspace.rel $(@D)/resume.rel $(addprefix build/agon/,saver_screen.rel document.rel storage.rel fileops.rel guest.rel clock.rel maximize.rel syswin.rel syslib.rel drop.rel) -o $(@D)/system.ihx
	makebin -s 65536 -p $(@D)/system.ihx $(@D)/system.flat
	python3 tools/agon_sections.py $(@D)/system CODE:0xa000:0xe700:system DROP:0xf700:0xfb00:drop

build/agon/session/GEOBENCH.BIN: $(AGON_CARD)/GEOBENCH.BIN build/agon/session/system.bin build/agon/session/drop.bin
	$(RASM) kernel/agon/boot.asm -DAGON_SESSION_TEST=1 -ob $@

test-agon-session-live: agon-session-live
	AGON_SESSION_LIVE=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py build/agon-session-card $(AGON_TEST_HOST)

agon: $(AGON_CARD)/GEOBENCH.BIN $(AGON_PICS) $(AGON_CAT) $(AGON_IST) $(AGON_CARD)/GBENCH/WELCOME.TXT $(AGON_LAUNCH)

# Files runs MOS programs (.BIN) through this ADL launcher at &B0000.
$(AGON_LAUNCH): kernel/agon/launch.asm
	mkdir -p $(@D)
	$(RASM) $< -ob $@

$(AGON_CARD)/GBENCH/WELCOME.TXT: assets/WELCOME.TXT
	mkdir -p $(@D)
	cp $< $@

include kernel/agon/effects.mk
AGON_GUESTS := 0:$(AGON_CARD)/GBENCH/CALC.APP 1:$(AGON_FM) 2:$(AGON_PREVIEW) 3:$(AGON_NOTE) 5:$(AGON_XAOS) 6:$(AGON_VIEWER) 7:$(AGON_FORM) 7:$(AGON_GAME) 7:$(AGON_QUILT) 7:$(AGON_SOUND) 7:$(AGON_NETTEST) 7:$(AGON_ATPROBE) 7:$(AGON_TELNET) 7:$(AGON_BROWSER) 9:$(AGON_CARD)/GBENCH/GBWEB.MOD 9:$(AGON_CARD)/GBENCH/GBWIO.MOD 9:$(AGON_NET_PN) 9:$(AGON_NET_AT) 10:$(AGON_SHELL) 11:$(AGON_ICONED) $(AGON_EFFECT_GUESTS)
$(AGON_FM) $(AGON_NOTE): lib/gb/gbagon.h
$(AGON_CAT): tools/agon_catalog.py $(foreach guest,$(AGON_GUESTS),$(word 2,$(subst :, ,$(guest))))
	python3 $< $@ $(AGON_GUESTS)

$(AGON_FORM) $(AGON_GAME): Makefile tools/build_capp.sh lib/gb/gb.h lib/gb/gblib.s lib/gb/gbwin.c lib/gb/gbagon.h
$(AGON_FORM): apps/formref/main.c apps/formref/icon.asm apps/formref/icon16.asm $(wildcard lib/gb/gbform*.c lib/gb/gbwidgets*.c) lib/gb/gbactions.c lib/gb/gbstepper.c lib/gb/gbselect.c
	APP_ICON=apps/formref/icon.asm APP_ICON16=apps/formref/icon16.asm APPDEFS=-DGB_AGON DATA_LOC=0x6800 WIDGETS=1 STEPPER=1 SELECTOR=1 ACTIONS=1 FORM=1 FORM_SELECT=1 bash tools/build_capp.sh apps/formref build/agon/FORMREF.APP
	mkdir -p $(@D)
	cp build/agon/FORMREF.APP $@

$(AGON_GAME): apps/mahjong/main.c apps/mahjong/agon_tiles.h apps/mahjong/kana.h apps/mahjong/icon.asm lib/gb/agon_display.h
	APP_ICON=apps/mahjong/icon.asm APPDEFS=-DGB_AGON DATA_LOC=0x7900 DIALOGS=1 GBWIN=0 bash tools/build_capp.sh apps/mahjong build/agon/MAHJONG.APP
	mkdir -p $(@D)
	cp build/agon/MAHJONG.APP $@

# The game of the QUILT saver. A cut-down gblib makes room for its board.
$(AGON_QUILT): apps/quiltapp/main.c apps/quiltapp/agon.h apps/quilt/quilt.h apps/quiltapp/icon.asm apps/quiltapp/gblib_agon.symbols tools/gblib_subset.py Makefile tools/build_capp.sh lib/gb/gb.h lib/gb/gblib.s lib/gb/gbsound.c lib/gb/gbagon.h lib/gb/agon_display.h lib/gb/crt0.s
	python3 tools/gblib_subset.py lib/gb/gblib.s build/agon/GBLIBQUILT.s apps/quiltapp/gblib_agon.symbols
	APP_ICON=apps/quiltapp/icon.asm GBLIB_SRC=build/agon/GBLIBQUILT.s APPDEFS=-DGB_AGON APP_CFLAGS='--opt-code-size --max-allocs-per-node 20000' DATA_LOC=0x6960 GBWIN=0 SOUND=1 bash tools/build_capp.sh apps/quiltapp build/agon/QUILT.APP
	mkdir -p $(@D)
	cp build/agon/QUILT.APP $@

# Class 7 delivers frames while focused; the VDP backend is linked into this app.
$(AGON_SOUND): apps/sndtest/main.c lib/gb/gbsound.c lib/gb/agon_display.h Makefile tools/build_capp.sh tools/build_cache.sh tools/check_app_layout.py lib/gb/gb.h lib/gb/gbagon.h lib/gb/gbwidgets.c lib/gb/gbwin.c lib/gb/gblib.s lib/gb/crt0.s
	APPDEFS=-DGB_AGON DATA_LOC=0x6200 BUTTON=1 SOUND=1 bash tools/build_capp.sh apps/sndtest build/agon/SNDTEST.APP
	mkdir -p $(@D)
	cp build/agon/SNDTEST.APP $@

$(AGON_NETTEST): apps/nettest/main.c lib/gb/gbnet_agon_stub.c lib/gb/gbnet_agon.h Makefile tools/build_capp.sh
	APPDEFS='-DGB_AGON -DGB_AGON_RUNTIME' DATA_LOC=0x7300 NET=1 GBWIN=1 GBWIN_DRAG_ONLY=1 bash tools/build_capp.sh apps/nettest build/agon/NETTEST.APP
	mkdir -p $(@D)
	cp build/agon/NETTEST.APP $@

$(AGON_ATPROBE): apps/atprobe/main.c lib/gb/gbnet_agon.c lib/gb/agon_uart.c lib/gb/agon_uart.h lib/gb/gbnet_agon.h Makefile tools/build_capp.sh tools/build_cache.sh tools/check_app_layout.py lib/gb/gb.h lib/gb/gbagon.h lib/gb/gblib.s lib/gb/crt0.s
	APPDEFS='-DGB_AGON -DGB_AGON_PROBE' DATA_LOC=0x7300 NET=1 GBWIN=0 bash tools/build_capp.sh apps/atprobe build/agon/ATPROBE.APP
	mkdir -p $(@D)
	cp build/agon/ATPROBE.APP $@

$(AGON_TELNET): apps/telnet/agon_main.c apps/telnet/pico_vt.h apps/telnet/pico_telnet.h apps/telnet/icon.asm lib/gb/gbnet_agon_stub.c lib/gb/agon_uart.c lib/gb/gbnet_agon.h Makefile tools/build_capp.sh
	APP_ICON=apps/telnet/icon.asm APP_MAIN=apps/telnet/agon_main.c APPDEFS='-DGB_AGON -DGB_AGON_RUNTIME' APP_CFLAGS='--opt-code-size --max-allocs-per-node 100000' HELPER_CFLAGS='--opt-code-size --max-allocs-per-node 100000' DATA_LOC=0x7600 NET=1 AGON_UART=1 GBWIN=0 bash tools/build_capp.sh apps/telnet build/agon/TELNET.APP
	mkdir -p $(@D)
	cp build/agon/TELNET.APP $@

$(AGON_NET_PN): apps/netmod/main.c apps/browser/agon_ram.c lib/gb/gbnet_agon_pn.c lib/gb/agon_uart.c tools/build_capp.sh tools/check_agon_net_state.py
	APP_MAIN=apps/netmod/main.c APP_EXTRA_SRCS=apps/browser/agon_ram.c APPDEFS='-DGB_AGON -DGB_AGON_PN' APP_CFLAGS='--opt-code-size --max-allocs-per-node 100000' HELPER_CFLAGS='--opt-code-size --max-allocs-per-node 100000' DATA_LOC=0x7000 NET=1 GBWIN=0 bash tools/build_capp.sh apps/netmod build/agon/GBNETPN.MOD
	python3 tools/check_agon_net_state.py build/agon-obj/netmod-pn/app.map
	mkdir -p $(@D)
	cp build/agon/GBNETPN.MOD $@

$(AGON_NET_AT): apps/netmod/main.c apps/browser/agon_ram.c lib/gb/gbnet_agon.c lib/gb/agon_uart.c tools/build_capp.sh tools/check_agon_net_state.py
	APP_MAIN=apps/netmod/main.c APP_EXTRA_SRCS=apps/browser/agon_ram.c APPDEFS='-DGB_AGON' APP_CFLAGS='--opt-code-size --max-allocs-per-node 100000' HELPER_CFLAGS='--opt-code-size --max-allocs-per-node 100000' DATA_LOC=0x7000 NET=1 GBWIN=0 bash tools/build_capp.sh apps/netmod build/agon/GBNETAT.MOD
	python3 tools/check_agon_net_state.py build/agon-obj/netmod/app.map
	mkdir -p $(@D)
	cp build/agon/GBNETAT.MOD $@

build/agon/GBNETT.MOD: tools/agon_net_test/main.c apps/netmod/main.c apps/browser/agon_ram.c tools/agon_browser_test/net.c tools/build_capp.sh
	APP_MAIN=tools/agon_net_test/main.c APP_EXTRA_SRCS='apps/browser/agon_ram.c tools/agon_browser_test/net.c' APPDEFS='-DGB_AGON -DGB_AGON_PN' APP_CFLAGS='--opt-code-size --max-allocs-per-node 100000' DATA_LOC=0x7000 NET=0 GBWIN=0 bash tools/build_capp.sh tools/agon_net_test $@

build/agon/GBNETTA.MOD: tools/agon_net_test/main.c apps/netmod/main.c apps/browser/agon_ram.c tools/agon_browser_test/net.c tools/build_capp.sh
	APP_MAIN=tools/agon_net_test/main.c APP_EXTRA_SRCS='apps/browser/agon_ram.c tools/agon_browser_test/net.c' APPDEFS='-DGB_AGON' APP_CFLAGS='--opt-code-size --max-allocs-per-node 100000' DATA_LOC=0x7000 NET=0 GBWIN=0 bash tools/build_capp.sh tools/agon_net_test $@

$(AGON_SHELL): apps/shell/main.c apps/shell/agon_io.h apps/shell/icon.asm Makefile tools/build_capp.sh tools/build_cache.sh tools/check_app_layout.py lib/gb/gb.h lib/gb/gbagon.h lib/gb/gbscroll.c lib/gb/agon_viewport.h lib/gb/agon_display.h lib/gb/crt0.s lib/gb/gblib.s
	APP_ICON=apps/shell/icon.asm APPDEFS='-DGB_AGON -DGB_PREEMPTIVE' APP_CFLAGS=--opt-code-size DATA_LOC=0x6500 GBWIN=0 SCROLL=1 bash tools/build_capp.sh apps/shell build/agon/SHELL.APP
	mkdir -p $(@D)
	cp build/agon/SHELL.APP $@

# Class 11: documents live in this slot's private RAM (apps/iconed/agon_doc.h).
$(AGON_ICONED): apps/iconed/main.c apps/iconed/agon_doc.h apps/iconed/icon.asm lib/gb/gbap.h Makefile tools/build_capp.sh tools/build_cache.sh tools/check_app_layout.py lib/gb/gb.h lib/gb/gbagon.h lib/gb/agon_display.h lib/gb/gbdoc.c lib/gb/gbui_stub.c lib/gb/gbwidgets.c lib/gb/gblib.s lib/gb/crt0.s
	APP_ICON=apps/iconed/icon.asm APPDEFS='-DGB_AGON -DGBDOC_OWNED_IO' APP_CFLAGS='--max-allocs-per-node 100000' DATA_LOC=0x7200 GBWIN=0 DOC=1 BUTTON=1 bash tools/build_capp.sh apps/iconed build/agon/ICONED.APP
	mkdir -p $(@D)
	cp build/agon/ICONED.APP $@

$(AGON_NOTE): apps/notepad/main.c apps/notepad/icon.asm Makefile tools/build_capp.sh tools/build_cache.sh lib/gb/gb.h lib/gb/gbdoc.c lib/gb/gbui_stub.c lib/gb/gblib.s lib/gb/gbwin.c
	APPDEFS=-DGB_AGON APP_ICON=apps/notepad/icon.asm DOC=1 APP_CFLAGS='--opt-code-size --max-allocs-per-node 100000' DATA_LOC=0x6e00 bash tools/build_capp.sh apps/notepad build/agon/NOTEPAD.RAW
	cp build/agon/NOTEPAD.RAW $@

$(AGON_CARD)/GEOBENCH.BIN: kernel/agon/boot.asm kernel/agon/video.asm kernel/agon/input.asm kernel/agon/input.inc kernel/lowram.inc lib/gbapp.inc build/agon/runtime.bin build/agon/files.bin build/agon/window.bin build/agon/gesture.bin build/agon/system.bin build/agon/drop.bin build/agon/worker.bin build/agon/ist.inc
	mkdir -p $(@D)
	$(RASM) $< -ob $@

# Keep VGA emulator settings separate from the default emulator card.
AGON_VGA_SD := build/agon-vga-sd
AGON_VGA_BIN := QA/AGON/VGA/GBVGA.BIN
.PHONY: agon-vga run-agon-vga test-agon-vga test-agon-resolution
agon-vga: agon $(AGON_VGA_BIN)
	mkdir -p $(AGON_VGA_SD)
	cp -R $(AGON_CARD)/. $(AGON_VGA_SD)/
	cp $(AGON_VGA_BIN) $(AGON_VGA_SD)/

$(AGON_VGA_BIN): kernel/agon/boot.asm $(AGON_CARD)/GEOBENCH.BIN
	mkdir -p $(@D)
	$(RASM) $< -DAGON_VGA=1 -ob $@

run-agon-vga: agon-vga
	flatpak run --filesystem="$(abspath $(AGON_VGA_SD)):rw" io.github.tomm.fab_agon_emulator --sdcard "$(abspath $(AGON_VGA_SD))"

test-agon-vga: agon-vga
	AGON_VGA_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_VGA_SD) $(AGON_TEST_HOST)

# Fab draws each VDP primitive at once; the board queues them for the next
# frame. The pointer test needs the board's ordering to see #511.
FAB_SRC ?= $(HOME)/Dev/fab-agon-emulator
AGON_DEFER_VDP := build/fabvdp/vdp_defer.so
$(AGON_DEFER_VDP): tools/fab_deferred_vdp.patch tools/fab_rtc.patch tools/fab_vdp_init.patch tools/build_fab_deferred_vdp.sh
	sh tools/build_fab_deferred_vdp.sh $(FAB_SRC) $@
AGON_NORTC_VDP := build/fabvdp/vdp_nortc.so
$(AGON_NORTC_VDP): tools/fab_deferred_vdp.patch tools/fab_rtc.patch tools/fab_vdp_init.patch tools/build_fab_deferred_vdp.sh
	sh tools/build_fab_deferred_vdp.sh $(FAB_SRC) $@ -DFAB_NO_RTC
AGON_RTCRO_VDP := build/fabvdp/vdp_rtcro.so
$(AGON_RTCRO_VDP): tools/fab_deferred_vdp.patch tools/fab_rtc.patch tools/fab_vdp_init.patch tools/build_fab_deferred_vdp.sh
	sh tools/build_fab_deferred_vdp.sh $(FAB_SRC) $@ -DFAB_RTC_READONLY
# Fab's own drawing order, with only fab_vdp_init.patch's fix (and the RTC
# patch): for running other programs, such as a game from the live session
# (AGON_VDP=$(abspath $(AGON_FIXED_VDP))). Stock 1.2.6 can hang them.
AGON_FIXED_VDP := build/fabvdp/vdp_fixed.so
$(AGON_FIXED_VDP): tools/fab_deferred_vdp.patch tools/fab_rtc.patch tools/fab_vdp_init.patch tools/build_fab_deferred_vdp.sh
	sh tools/build_fab_deferred_vdp.sh $(FAB_SRC) $@ -UFAB_DEFER
.PHONY: test-agon-viewer
test-agon-viewer: agon
	AGON_VIEWER_FIT_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)
	AGON_VIEWER_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)
.PHONY: test-agon-shortcuts test-agon-dnd
test-agon-shortcuts: agon
	AGON_SHORTCUTS_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)

test-agon-dnd: agon build/agon/test_drop build/agon/test_workspace
	build/agon/test_drop
	build/agon/test_workspace
	AGON_FREE_ONLY=drag16 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)
	AGON_FREE_ONLY=drag32 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)
	AGON_FREE_ONLY=fat16 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)
	AGON_FREE_ONLY=fat32 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)
	AGON_DND_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)
# Notepad: three-window focus, safe saves, a cancelled Save As, and keys
# typed straight after a dialog.
.PHONY: test-agon-notepad
test-agon-notepad: agon build/agon/test_notepad
	build/agon/test_notepad
	AGON_DOCUMENT_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)
	AGON_NOTEPAD_FS_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)
# Every per-feature Fab target in turn. The default test-agon covers the
# whole boot path; run both before merging.
.PHONY: test-agon-features
test-agon-features: test-agon-notepad test-agon-clock test-agon-dnd test-agon-shortcuts test-agon-viewer test-agon-sound test-agon-pointer test-agon-resolution test-agon-vga test-agon-shell test-agon-iconed test-agon-appicon test-agon-sysmenu test-agon-native test-agon-effects test-agon-guests test-agon-taskdiag test-agon-browser-page test-agon-browser-image test-agon-browser-io test-agon-browser-module test-agon-browser-core test-agon-browser-cards test-agon-network-runtime test-agon-network-runtime-at test-agon-network-settings test-agon-telnet
.PHONY: test-agon-clock
test-agon-clock: agon $(AGON_DEFER_VDP) $(AGON_NORTC_VDP) $(AGON_RTCRO_VDP)
	AGON_CLOCK_ONLY=1 AGON_VDP=$(abspath $(AGON_DEFER_VDP)) xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)
	AGON_CLOCK_ONLY=nortc AGON_VDP=$(abspath $(AGON_NORTC_VDP)) xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)
	AGON_CLOCK_ONLY=readonly AGON_VDP=$(abspath $(AGON_RTCRO_VDP)) xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)
	AGON_CLOCK_ONLY=midnight AGON_VDP=$(abspath $(AGON_DEFER_VDP)) xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)
.PHONY: test-agon-sound
test-agon-sound: agon build/agon/test_sndtest
	build/agon/test_sndtest
	AGON_SOUND_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)

.PHONY: test-agon-net
test-agon-net: build/agon/test_net build/agon/test_net_compact build/agon/test_net_pn
	build/agon/test_net
	build/agon/test_net_compact
	build/agon/test_net_pn

.PHONY: test-agon-browser-ram
test-agon-browser-ram: build/agon/test_browser_ram
	build/agon/test_browser_ram

build/agon/test_browser_ram: tools/test_agon_browser_ram.c apps/browser/agon_ram.c apps/browser/agon_ram.h
	mkdir -p $(@D)
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror -DBROWSER_AGON_RAM_HOST $< apps/browser/agon_ram.c -o $@

.PHONY: test-agon-browser-page
test-agon-browser-page: build/agon/test_browser_page
	build/agon/test_browser_page

.PHONY: test-agon-browser-image
test-agon-browser-image: build/agon/test_browser_image
	build/agon/test_browser_image

build/agon/test_browser_image: tools/test_agon_browser_image.c apps/browser/agon_image.c apps/browser/agon_image.h apps/browser/agon_ram.c apps/browser/agon_ram.h apps/browser/agon_page.h
	mkdir -p $(@D)
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror -DBROWSER_AGON_RAM_HOST -DBROWSER_AGON_PAGE_HOST -Ilib/gb $< apps/browser/agon_image.c apps/browser/agon_ram.c -o $@

.PHONY: test-agon-browser-io
test-agon-browser-io: build/agon/test_browser_io
	build/agon/test_browser_io

build/agon/test_browser_io: tools/test_agon_browser_io.c apps/browser/agon_io.c apps/browser/agon_io.h apps/browser/agon_config.c apps/browser/agon_config.h apps/browser/agon_ram.c apps/browser/agon_ram.h apps/browser/agon_page.h
	mkdir -p $(@D)
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror -DBROWSER_AGON_RAM_HOST -Ilib/gb $< apps/browser/agon_ram.c -o $@

build/agon/test_browser_page: tools/test_agon_browser_page.c apps/browser/agon_page.c apps/browser/agon_page.h apps/browser/agon_image.c apps/browser/agon_image.h apps/browser/agon_ram.c apps/browser/agon_ram.h lib/gb/gbhtml.h lib/gb/gbform.h lib/gb/gbbrowser.h
	mkdir -p $(@D)
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror -DBROWSER_AGON_RAM_HOST -DBROWSER_AGON_PAGE_HOST -Ilib/gb $< apps/browser/agon_page.c apps/browser/agon_image.c apps/browser/agon_ram.c -o $@

build/agon/test_browser_core: tools/test_agon_browser_core.c apps/browser/agon_main.c apps/browser/agon_page.c apps/browser/agon_page.h apps/browser/agon_image.c apps/browser/agon_image.h apps/browser/agon_url.c apps/browser/agon_url.h apps/browser/agon_ram.c apps/browser/agon_ram.h lib/gb/gbhttp.h lib/gb/gburl.h
	mkdir -p $(@D)
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror -Wno-unused-function -Wno-main -DGB_AGON -DBROWSER_AGON_RAM_HOST -DBROWSER_AGON_PAGE_HOST -Ilib/gb $< apps/browser/agon_page.c apps/browser/agon_image.c apps/browser/agon_url.c apps/browser/agon_ram.c -o $@

build/agon/test_browser_core_pn: tools/test_agon_browser_core.c apps/browser/agon_main.c apps/browser/agon_page.c apps/browser/agon_page.h apps/browser/agon_image.c apps/browser/agon_image.h apps/browser/agon_url.c apps/browser/agon_url.h apps/browser/agon_ram.c apps/browser/agon_ram.h lib/gb/gbhttp.h lib/gb/gburl.h
	mkdir -p $(@D)
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror -Wno-unused-function -Wno-main -DGB_AGON -DGB_AGON_PN -DBROWSER_AGON_RAM_HOST -DBROWSER_AGON_PAGE_HOST -Ilib/gb $< apps/browser/agon_page.c apps/browser/agon_image.c apps/browser/agon_url.c apps/browser/agon_ram.c -o $@

$(AGON_BROWSER): apps/browser/agon_main.c apps/browser/agon_page.h apps/browser/agon_ram.c apps/browser/agon_ram.h apps/browser/icon.asm lib/gb/gbhttp.h lib/gb/gburl.h lib/gb/gbnet_agon_stub.c lib/gb/gbui_stub.c tools/build_capp.sh
	APP_ICON=apps/browser/icon.asm APP_MAIN=apps/browser/agon_main.c APP_EXTRA_SRCS=apps/browser/agon_ram.c APPDEFS='-DGB_AGON -DGB_AGON_RUNTIME' APP_CFLAGS='--opt-code-size --max-allocs-per-node 100000' HELPER_CFLAGS='--opt-code-size --max-allocs-per-node 100000' DATA_LOC=0x7700 NET=1 PICKER=1 GBWIN=0 \
		bash tools/build_capp.sh apps/browser build/agon/BROWSER.APP
	mkdir -p $(@D)
	cp build/agon/BROWSER.APP $@

$(AGON_CARD)/GBENCH/GBWEB.MOD: build/agon/GBWEB.MOD
	cp $< $@

$(AGON_CARD)/GBENCH/GBWIO.MOD: build/agon/GBWIO.MOD
	cp $< $@

build/agon/BRTEST.APP: apps/browser/agon_main.c apps/browser/agon_page.h apps/browser/agon_ram.c apps/browser/agon_ram.h apps/browser/icon.asm tools/agon_browser_test/net.c lib/gb/gbui_stub.c tools/build_capp.sh
	APP_ICON=apps/browser/icon.asm APP_MAIN=apps/browser/agon_main.c APP_EXTRA_SRCS='apps/browser/agon_ram.c tools/agon_browser_test/net.c' APPDEFS='-DGB_AGON -DGB_AGON_COMPACT' APP_CFLAGS='--opt-code-size --max-allocs-per-node 100000' DATA_LOC=0x7700 NET=0 PICKER=1 GBWIN=0 \
		bash tools/build_capp.sh apps/browser $@

build/agon/GBWEB.MOD: apps/browser/agon_page.c apps/browser/agon_page.h apps/browser/agon_image.c apps/browser/agon_image.h apps/browser/agon_ram.c apps/browser/agon_ram.h lib/gb/gbhtml.h lib/gb/gbform.h lib/gb/gbbrowser.h tools/build_capp.sh
	APPDEFS=-DGB_AGON APP_MAIN=apps/browser/agon_page.c APP_EXTRA_SRCS='apps/browser/agon_ram.c apps/browser/agon_image.c' APP_CFLAGS='--opt-code-size --max-allocs-per-node 100000' DATA_LOC=0x7700 GBWIN=0 \
		bash tools/build_capp.sh apps/browser $@

build/agon/GBWIO.MOD: apps/browser/agon_io_main.c apps/browser/agon_io.c apps/browser/agon_io.h apps/browser/agon_config.c apps/browser/agon_config.h apps/browser/agon_url.c apps/browser/agon_url.h apps/browser/agon_page.h apps/browser/agon_ram.c apps/browser/agon_ram.h lib/gb/gburl.h tools/build_capp.sh
	APPDEFS=-DGB_AGON APP_MAIN=apps/browser/agon_io_main.c APP_EXTRA_SRCS='apps/browser/agon_ram.c apps/browser/agon_io.c apps/browser/agon_config.c apps/browser/agon_url.c' APP_CFLAGS='--opt-code-size --max-allocs-per-node 100000' DATA_LOC=0x7600 GBWIN=0 \
		bash tools/build_capp.sh apps/browser $@

build/agon/MODTEST.APP: tools/agon_module_test/guest/main.c apps/browser/agon_ram.c apps/browser/agon_ram.h apps/browser/agon_page.h lib/gb/gbbrowser.h tools/build_capp.sh
	APPDEFS=-DGB_AGON APP_EXTRA_SRCS=apps/browser/agon_ram.c DATA_LOC=0x7000 GBWIN=0 \
		bash tools/build_capp.sh tools/agon_module_test/guest $@

build/agon/GBWEBT.MOD: tools/agon_module_test/helper/main.c apps/browser/agon_ram.c apps/browser/agon_ram.h tools/build_capp.sh
	APPDEFS=-DGB_AGON APP_EXTRA_SRCS=apps/browser/agon_ram.c DATA_LOC=0x7000 GBWIN=0 \
		bash tools/build_capp.sh tools/agon_module_test/helper $@

AGON_MODULE_CARD := build/agon-module-test-card
$(AGON_MODULE_CARD)/.ready: $(AGON_CAT) $(AGON_CARD)/GEOBENCH.BIN build/agon/MODTEST.APP build/agon/GBWEBT.MOD build/agon/GBWEB.MOD
	mkdir -p $(AGON_MODULE_CARD)/GBENCH
	cp -a $(AGON_CARD)/. $(AGON_MODULE_CARD)/
	cp build/agon/MODTEST.APP build/agon/GBWEBT.MOD build/agon/GBWEB.MOD $(AGON_MODULE_CARD)/GBENCH/
	python3 tools/agon_catalog.py $(AGON_MODULE_CARD)/GBENCH/AGON.CAT $(filter-out 9:$(AGON_CARD)/GBENCH/GBWEB.MOD,$(AGON_GUESTS)) \
		7:$(AGON_MODULE_CARD)/GBENCH/MODTEST.APP 9:$(AGON_MODULE_CARD)/GBENCH/GBWEBT.MOD \
		9:$(AGON_MODULE_CARD)/GBENCH/GBWEB.MOD
	touch $@

.PHONY: test-agon-browser-module
test-agon-browser-module: $(AGON_MODULE_CARD)/.ready
	AGON_MODULE_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_MODULE_CARD) $(AGON_TEST_HOST)

AGON_BROWSER_CARD := build/agon-browser-step1-card
$(AGON_BROWSER_CARD)/.ready: $(AGON_CAT) $(AGON_CARD)/GEOBENCH.BIN build/agon/BRTEST.APP build/agon/GBWEB.MOD build/agon/GBWIO.MOD
	mkdir -p $(AGON_BROWSER_CARD)/GBENCH
	cp -a $(AGON_CARD)/. $(AGON_BROWSER_CARD)/
	rm -f $(AGON_BROWSER_CARD)/GBENCH/BROWSER.APP
	cp build/agon/BRTEST.APP build/agon/GBWEB.MOD build/agon/GBWIO.MOD $(AGON_BROWSER_CARD)/GBENCH/
	python3 tools/agon_catalog.py $(AGON_BROWSER_CARD)/GBENCH/AGON.CAT $(filter-out 7:$(AGON_BROWSER) 9:$(AGON_CARD)/GBENCH/GBWEB.MOD 9:$(AGON_CARD)/GBENCH/GBWIO.MOD,$(AGON_GUESTS)) \
		7:$(AGON_BROWSER_CARD)/GBENCH/BRTEST.APP 9:$(AGON_BROWSER_CARD)/GBENCH/GBWEB.MOD \
		9:$(AGON_BROWSER_CARD)/GBENCH/GBWIO.MOD
	touch $@

AGON_BROWSER_CARD_COMBINED := build/agon-browser-card

.PHONY: agon-browser-card
agon-browser-card: $(AGON_BROWSER_CARD_COMBINED)/.ready

$(AGON_BROWSER_CARD_COMBINED)/.ready: $(AGON_CAT) $(AGON_CARD)/GEOBENCH.BIN $(AGON_VGA_BIN)
	mkdir -p $(AGON_BROWSER_CARD_COMBINED)/GBENCH
	cp -a $(AGON_CARD)/. $(AGON_BROWSER_CARD_COMBINED)/
	cp $(AGON_VGA_BIN) $(AGON_BROWSER_CARD_COMBINED)/GBVGA.BIN
	rm -f $(AGON_BROWSER_CARD_COMBINED)/GBENCH/BROWSPN.APP $(AGON_BROWSER_CARD_COMBINED)/GBENCH/NETTSTPN.APP $(AGON_BROWSER_CARD_COMBINED)/GBENCH/TELNETPN.APP
	touch $@

.PHONY: test-agon-browser-cards
test-agon-browser-cards: agon-browser-card
	AGON_BROWSER_LOCAL_ONLY=1 AGON_BROWSER_REAL=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_BROWSER_CARD_COMBINED) $(AGON_TEST_HOST)
	AGON_BROWSER_LOCAL_ONLY=1 AGON_BROWSER_REAL=1 AGON_BROWSER_VGA=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_BROWSER_CARD_COMBINED) $(AGON_TEST_HOST)

AGON_NETWORK_TEST_CARD := build/agon-network-test-card
$(AGON_NETWORK_TEST_CARD)/.ready: $(AGON_CAT) $(AGON_VGA_BIN) build/agon/GBNETT.MOD
	mkdir -p $(AGON_NETWORK_TEST_CARD)/GBENCH
	cp -a $(AGON_CARD)/. $(AGON_NETWORK_TEST_CARD)/
	cp $(AGON_VGA_BIN) $(AGON_NETWORK_TEST_CARD)/GBVGA.BIN
	cp build/agon/GBNETT.MOD $(AGON_NETWORK_TEST_CARD)/GBENCH/GBNETPN.MOD
	python3 tools/agon_catalog.py $(AGON_NETWORK_TEST_CARD)/GBENCH/AGON.CAT $(subst $(AGON_CARD),$(AGON_NETWORK_TEST_CARD),$(AGON_GUESTS))
	touch $@

AGON_NETWORK_AT_TEST_CARD := build/agon-network-at-test-card
$(AGON_NETWORK_AT_TEST_CARD)/.ready: $(AGON_CAT) $(AGON_VGA_BIN) build/agon/GBNETTA.MOD tools/agon_network_fixture.py tools/agon_config.py
	mkdir -p $(AGON_NETWORK_AT_TEST_CARD)/GBENCH
	cp -a $(AGON_CARD)/. $(AGON_NETWORK_AT_TEST_CARD)/
	cp $(AGON_VGA_BIN) $(AGON_NETWORK_AT_TEST_CARD)/GBVGA.BIN
	cp build/agon/GBNETTA.MOD $(AGON_NETWORK_AT_TEST_CARD)/GBENCH/GBNETAT.MOD
	python3 tools/agon_network_fixture.py $(AGON_NETWORK_AT_TEST_CARD)/GEOBENCH.CFG
	python3 tools/agon_catalog.py $(AGON_NETWORK_AT_TEST_CARD)/GBENCH/AGON.CAT $(subst $(AGON_CARD),$(AGON_NETWORK_AT_TEST_CARD),$(AGON_GUESTS))
	touch $@

.PHONY: test-agon-network-runtime
test-agon-network-runtime: $(AGON_NETWORK_TEST_CARD)/.ready
	AGON_BROWSER_CORE_ONLY=1 AGON_BROWSER_REAL=1 AGON_BROWSER_NETWORK_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_NETWORK_TEST_CARD) $(AGON_TEST_HOST)
	AGON_BROWSER_CORE_ONLY=1 AGON_BROWSER_REAL=1 AGON_BROWSER_NETWORK_ONLY=1 AGON_BROWSER_VGA=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_NETWORK_TEST_CARD) $(AGON_TEST_HOST)
	AGON_BROWSER_SPOOL_ONLY=1 AGON_BROWSER_REAL=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_NETWORK_TEST_CARD) $(AGON_TEST_HOST)
	AGON_BROWSER_PROXY_ONLY=1 AGON_BROWSER_REAL=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_NETWORK_TEST_CARD) $(AGON_TEST_HOST)

.PHONY: test-agon-network-runtime-at
test-agon-network-runtime-at: $(AGON_NETWORK_AT_TEST_CARD)/.ready
	AGON_BROWSER_CORE_ONLY=1 AGON_BROWSER_REAL=1 AGON_BROWSER_NETWORK_ONLY=1 AGON_BROWSER_AT_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_NETWORK_AT_TEST_CARD) $(AGON_TEST_HOST)

.PHONY: test-agon-network-settings
test-agon-network-settings: agon
	AGON_NETWORK_SETTINGS_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)

.PHONY: test-agon-browser-core
test-agon-browser-core: build/agon/test_browser_core build/agon/test_browser_core_pn $(AGON_BROWSER) $(AGON_VGA_BIN) $(AGON_BROWSER_CARD)/.ready
	build/agon/test_browser_core
	build/agon/test_browser_core_pn
	AGON_BROWSER_CORE_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_BROWSER_CARD) $(AGON_TEST_HOST)
	AGON_BROWSER_LOCAL_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_BROWSER_CARD) $(AGON_TEST_HOST)
	AGON_BROWSER_SPOOL_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_BROWSER_CARD) $(AGON_TEST_HOST)
	AGON_BROWSER_PROXY_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_BROWSER_CARD) $(AGON_TEST_HOST)
	AGON_BROWSER_CORE_ONLY=1 AGON_BROWSER_VGA=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_BROWSER_CARD) $(AGON_TEST_HOST)
	AGON_BROWSER_LOCAL_ONLY=1 AGON_BROWSER_VGA=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_BROWSER_CARD) $(AGON_TEST_HOST)
	AGON_BROWSER_SPOOL_ONLY=1 AGON_BROWSER_VGA=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_BROWSER_CARD) $(AGON_TEST_HOST)
	AGON_BROWSER_PROXY_ONLY=1 AGON_BROWSER_VGA=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_BROWSER_CARD) $(AGON_TEST_HOST)

.PHONY: test-agon-telnet
test-agon-telnet: agon-vga
	AGON_TELNET_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_VGA_SD) $(AGON_TEST_HOST)

build/agon/test_net: tools/test_agon_net.c lib/gb/gbnet_agon.c lib/gb/gbnet_agon.h lib/gb/agon_uart.h lib/gb/gb.h
	mkdir -p $(@D)
	$(CC) -std=c99 -Wall -Wextra -Werror -DGB_AGON -DGB_AGON_PROBE -Ilib/gb tools/test_agon_net.c lib/gb/gbnet_agon.c -o $@

build/agon/test_net_compact: tools/test_agon_net.c lib/gb/gbnet_agon.c lib/gb/gbnet_agon.h lib/gb/agon_uart.h lib/gb/gb.h
	mkdir -p $(@D)
	$(CC) -std=c99 -Wall -Wextra -Werror -DGB_AGON -DGB_AGON_PROBE -DGB_AGON_COMPACT -Ilib/gb tools/test_agon_net.c lib/gb/gbnet_agon.c -o $@

build/agon/test_net_pn: tools/test_agon_net_pn.c lib/gb/gbnet_agon_pn.c lib/gb/gbnet_agon.h lib/gb/agon_uart.h lib/gb/gb.h
	mkdir -p $(@D)
	$(CC) -std=c99 -Wall -Wextra -Werror -DGB_AGON -DGB_AGON_PN -Ilib/gb tools/test_agon_net_pn.c lib/gb/gbnet_agon_pn.c -o $@
.PHONY: test-agon-pointer
test-agon-pointer: agon $(AGON_DEFER_VDP)
	AGON_POINTER_ONLY=1 AGON_VDP=$(abspath $(AGON_DEFER_VDP)) xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)

test-agon-resolution: agon
	AGON_RESOLUTION_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)

.PHONY: test-agon-guests
.PHONY: test-agon-shell
test-agon-shell: agon-vga
	AGON_SHELL_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_VGA_SD) $(AGON_TEST_HOST)
.PHONY: test-agon-iconed
test-agon-iconed: agon-vga
	AGON_ICONED_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_VGA_SD) $(AGON_TEST_HOST)
.PHONY: test-agon-native
# AGON_FIRMWARE=console8 runs it on Fab's MOS 2.x. AGON_NATIVE_GAME=path runs
# only a reset-on-exit game from /GAMES, with an autoexec; add AGON_NATIVE_IMG=1
# for a real FAT card, which lists a long file name by its 8.3 alias.
test-agon-native: agon
	AGON_NATIVE_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)
.PHONY: test-agon-sysmenu
test-agon-sysmenu: agon-vga
	AGON_SYSMENU_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_VGA_SD) $(AGON_TEST_HOST)

.PHONY: test-agon-appicon
test-agon-appicon: agon-vga
	AGON_APPICON_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_VGA_SD) $(AGON_TEST_HOST)
.PHONY: test-agon-effects
test-agon-effects: agon-vga
	AGON_EFFECTS_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_VGA_SD) $(AGON_TEST_HOST)
test-agon-guests: agon-vga
	AGON_GUESTS_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_VGA_SD) $(AGON_TEST_HOST)

# Resident accessories, input and window dispatch; the artwork and savers live on SD.
build/agon/system.bin build/agon/drop.bin &: Makefile tools/agon_sections.py kernel/agon/drop.c kernel/agon/workspace.h kernel/agon/geometry.h kernel/agon/system.c kernel/agon/bar.h kernel/agon/guest.c kernel/agon/document.c kernel/agon/storage.c kernel/agon/storage.h kernel/agon/fileops.c kernel/agon/workspace.c kernel/agon/saver_screen.c kernel/agon/system_entry.s apps/clock/main.c lib/gb/gbwin.c lib/gb/gblib.s lib/gb/gb.h lib/gb/gbagon.h lib/gb/agon_display.h
	mkdir -p $(@D)
	sdasz80 -o $(@D)/system_entry.rel kernel/agon/system_entry.s
	sdasz80 -o $(@D)/syslib.rel lib/gb/gblib.s
	sdcc -mz80 --opt-code-size --max-allocs-per-node 100000 -DGB_AGON -Ilib/gb -c kernel/agon/system.c -o $(@D)/sys.rel
	sdcc -mz80 --opt-code-size -c kernel/agon/saver_screen.c -o $(@D)/saver_screen.rel
	sdcc -mz80 --opt-code-size --max-allocs-per-node 100000 -DGB_AGON -Ilib/gb -c kernel/agon/workspace.c -o $(@D)/workspace.rel
	sdcc -mz80 --opt-code-size --max-allocs-per-node 100000 -DGB_AGON -Ilib/gb -c kernel/agon/document.c -o $(@D)/document.rel
	sdcc -mz80 --opt-code-size --max-allocs-per-node 100000 -Ilib/gb -c kernel/agon/storage.c -o $(@D)/storage.rel
	sdcc -mz80 --opt-code-size --max-allocs-per-node 100000 -DGB_AGON -Ilib/gb -c kernel/agon/fileops.c -o $(@D)/fileops.rel
	sdcc -mz80 --opt-code-size --max-allocs-per-node 30000 -c kernel/agon/guest.c -o $(@D)/guest.rel
	sdcc -mz80 --opt-code-size --max-allocs-per-node 100000 -DGB_AGON -Ilib/gb -c apps/clock/main.c -o $(@D)/clock.rel
	sdcc -mz80 --opt-code-size -DGB_AGON -Ilib/gb -c kernel/agon/maximize.c -o $(@D)/maximize.rel
	sdcc -mz80 --opt-code-size -DGB_AGON -DGBWIN_GRIP_ONLY -Ilib/gb -c lib/gb/gbwin.c -o $(@D)/syswin.rel
	sdcc -mz80 --opt-code-size --max-allocs-per-node 30000 --codeseg DROP -DGB_AGON -Ilib/gb -c kernel/agon/drop.c -o $(@D)/drop.rel
	sdcc -mz80 --no-std-crt0 --code-loc 0xa000 --data-loc 0xe700 -Wl-b_DROP=0xf700 $(addprefix $(@D)/,system_entry.rel sys.rel saver_screen.rel workspace.rel document.rel storage.rel fileops.rel guest.rel clock.rel maximize.rel syswin.rel syslib.rel drop.rel) -o $(@D)/system.ihx
	python3 -c 'import re; s=open("$(@D)/system.map").read(); assert all(0xe700<=int(a,16) and int(a,16)+int(n,16)<=0xeb00 for a,n in re.findall(r"^_(?:DATA|INITIALIZED|BSS)\s+(\w+)\s+(\w+)",s,re.M)), "Agon system data outside e700..eb00"'
	python3 -c 'import re; m=open("$(@D)/system.map").read(); q=[int(re.search(r,open(f).read()).group(1),16) for f,r in (("kernel/agon/input.inc",r"AG_KEYQ\s+equ\s+#(\w+)"),("kernel/agon/system_entry.s",r"AG_KEYQ = 0x(\w+)"))]; assert re.search(r"0000A093\s+key_stub\b",m), "Agon key_stub is not at AG_KEY_EVENT (a093)"; assert re.search(r"0000A098\s+key_off\b",m), "Agon key_off is not at AG_KEY_OFF (a098)"; assert q[0]==q[1], "AG_KEYQ differs between input.inc and system_entry.s"'
	makebin -s 65536 -p $(@D)/system.ihx $(@D)/system.flat
	# The drag handler sits above the gestures; keep 1 KiB below SP for the stack.
	python3 tools/agon_sections.py $(@D)/system CODE:0xa000:0xe700:system DROP:0xf700:0xfb00:drop

build/agon/window.bin build/agon/gesture.bin &: tools/agon_sections.py kernel/agon/window.c kernel/agon/gesture.c kernel/agon/geometry.h kernel/agon/window_entry.s lib/gb/gb.h lib/gb/agon_display.h
	mkdir -p $(@D)
	sdasz80 -o $(@D)/window_entry.rel kernel/agon/window_entry.s
	sdcc -mz80 --opt-code-size -DGB_AGON -Ilib/gb -c kernel/agon/window.c -o $(@D)/window.rel
	sdcc -mz80 --opt-code-size --codeseg GESTURE -DGB_AGON -Ilib/gb -c kernel/agon/gesture.c -o $(@D)/gesture.rel
	sdcc -mz80 --no-std-crt0 --code-loc 0x0900 --data-loc 0x1e00 -Wl-b_GESTURE=0xf240 $(@D)/window_entry.rel $(@D)/window.rel $(@D)/gesture.rel -o $(@D)/window.ihx
	makebin -s 65536 -p $(@D)/window.ihx $(@D)/window.flat
	python3 tools/agon_sections.py $(@D)/window CODE:0x900:0x1000:window GESTURE:0xf240:0xf700:gesture
	python3 -c 'import re; s=open("$(@D)/window.map").read(); assert all(0x1e00<=int(a,16) and int(a,16)+int(n,16)<=0x1e20 for a,n in re.findall(r"^_(?:DATA|INITIALIZED|BSS)\s+(\w+)\s+(\w+)",s,re.M)), "Agon window data overlaps the FX state at 1e20"'

build/agon/runtime.bin: kernel/agon/runtime.asm kernel/agon/draw.asm kernel/agon/input.inc lib/gbapp.inc kernel/lowram.inc QA/CPC/CARD/GBENCH/DEFAULT.FNT
	mkdir -p $(@D)
	$(RASM) $< -ob $@

# Resident MOS directory/icon services and compact long-name browser.
build/agon/system.bin: kernel/agon/prefs.h kernel/agon/effects.h kernel/agon/maximize.c
build/agon/files.bin: kernel/agon/files.c kernel/agon/viewport.c lib/gb/agon_viewport.h kernel/agon/icons.c kernel/agon/files_entry.s lib/gb/gb.h lib/gb/gblib.s lib/gb/agon_display.h
	mkdir -p $(@D)
	sdasz80 -o $(@D)/files_entry.rel kernel/agon/files_entry.s
	sdasz80 -o $(@D)/gblib.rel lib/gb/gblib.s
	sdcc -mz80 --fomit-frame-pointer -Ilib/gb -c $< -o $(@D)/files.rel
	sdcc -mz80 --opt-code-size -DGB_AGON -Ilib/gb -c kernel/agon/viewport.c -o $(@D)/viewport.rel
	sdcc -mz80 -c kernel/agon/icons.c -o $(@D)/icons.rel
	sdcc -mz80 --no-std-crt0 --code-loc 0x8800 --data-loc 0xf200 $(@D)/files_entry.rel $(@D)/files.rel $(@D)/icons.rel $(@D)/viewport.rel $(@D)/gblib.rel -o $(@D)/files.ihx
	python3 -c 'import re; s=open("$(@D)/files.map").read(); assert all(int(a,16)+int(n,16)<=0xf240 for a,n in re.findall(r"^_(?:DATA|INITIALIZED|BSS)\s+(\w+)\s+(\w+)",s,re.M)), "Agon Files data overlaps WM gestures"'
	makebin -s 65536 -p $(@D)/files.ihx $(@D)/files.flat
	tail -c +34817 $(@D)/files.flat > $@

# Only the boot icon set is a fixed kernel resource. Guests are in AGON.CAT.
build/agon/ist.inc: $(AGON_IST) tools/agon_signatures.py
	mkdir -p $(@D)
	python3 tools/agon_signatures.py $(AGON_IST) > $@

$(AGON_PREVIEW): kernel/agon/picview/main.c Makefile tools/build_capp.sh tools/build_cache.sh tools/check_app_layout.py lib/gb/gb.h lib/gb/gblib.s lib/gb/gbwin.c lib/gb/crt0.s
	APPDEFS=-DGB_AGON APP_CFLAGS=--fno-omit-frame-pointer GBWIN=1 bash tools/build_capp.sh kernel/agon/picview build/agon/PICVIEW.RAW
	mkdir -p $(@D)
	cp build/agon/PICVIEW.RAW $@

$(AGON_FM): apps/filemgr/main.c lib/gb/gbap.h Makefile tools/build_capp.sh tools/build_cache.sh tools/check_app_layout.py lib/gb/gb.h lib/gb/gbwin.c lib/gb/gbdoc.c lib/gb/gbscroll.c lib/gb/gbui_stub.c lib/gb/gblib.s lib/gb/crt0.s
	APPDEFS=-DGB_AGON APP_CFLAGS='--opt-code-size --max-allocs-per-node 30000' DATA_LOC=0x7700 DIALOGS=1 SCROLL=1 bash tools/build_capp.sh apps/filemgr build/agon/FILEMGR.RAW
	mkdir -p $(@D)
	cp build/agon/FILEMGR.RAW $@

$(AGON_PREVIEW) $(AGON_VIEWER): lib/gb/agon_pic.h
$(AGON_VIEWER): apps/viewer/main.c apps/viewer/zoom.h apps/viewer/agon_bitmap.h apps/viewer/icon.asm Makefile tools/build_capp.sh tools/build_cache.sh tools/check_app_layout.py lib/gb/gb.h lib/gb/gbagon.h lib/gb/gbscroll16.c lib/gb/gbwin.c lib/gb/gbui_stub.c lib/gb/gblib.s lib/gb/crt0.s
	APPDEFS=-DGB_AGON APP_ICON=apps/viewer/icon.asm APP_CFLAGS=--fno-omit-frame-pointer DATA_LOC=0x7000 SCROLL16=1 PICKER=1 bash tools/build_capp.sh apps/viewer build/agon/VIEWER.APP
	mkdir -p $(@D)
	cp build/agon/VIEWER.APP $@

$(AGON_IST): QA/CPC/CARD/GBENCH/DEFAULT.IST
	mkdir -p $(@D)
	cp $< $@

$(AGON_CARD)/GBENCH/CALC.APP: $(AGON_CALC)
	mkdir -p $(@D)
	cp $< $@

$(AGON_CARD)/PICS/%.PIC: assets/pictures/%.PIC
	mkdir -p $(@D)
	cp $< $@

run-agon: agon
	mkdir -p $(AGON_RUN_CARD)
	cp -R $(AGON_CARD)/. $(AGON_RUN_CARD)/
	flatpak run --filesystem="$(abspath $(AGON_RUN_CARD)):rw" io.github.tomm.fab_agon_emulator --sdcard "$(abspath $(AGON_RUN_CARD))"

# Separate disposable card with timer telemetry and the non-yielding test guest.
AGON_DIAG := build/agon-task-sd
.PHONY: agon-taskdiag run-agon-taskdiag test-agon-taskdiag
build/agon/task_probe.bin: PROBE_FLAGS := -DAGON_TASK_PROBE=1
build/agon/worker.bin build/agon/task_probe.bin: kernel/agon/worker.asm kernel/agon/input.inc lib/gbapp.inc
	mkdir -p $(@D)
	$(RASM) $< $(PROBE_FLAGS) -ob $@

build/agon/TASKDEMO.APP: kernel/agon/taskdemo/main.c tools/build_capp.sh lib/gb/gb.h
	APPDEFS=-DGB_AGON TASK_STACK_RESERVE=512 GBWIN=1 bash tools/build_capp.sh kernel/agon/taskdemo $@

$(AGON_XAOS): apps/xaos/main.c apps/xaos/agon.h apps/xaos/icon.asm lib/gb/gb.h lib/gb/gbagon.h lib/gb/gbdoc.c lib/gb/gbwin.c lib/gb/gblib.s lib/gb/gbui_stub.c lib/gb/gbwidgets.c tools/build_capp.sh Makefile
	APPDEFS=-DGB_AGON APP_ICON=apps/xaos/icon.asm DATA_LOC=0x7000 TASK_STACK_RESERVE=512 DOC=1 BUTTON=1 bash tools/build_capp.sh apps/xaos build/agon/XAOS.APP
	cp build/agon/XAOS.APP $@

agon-taskdiag: agon build/agon/task_probe.bin build/agon/TASKDEMO.APP
	mkdir -p $(AGON_DIAG)
	cp -R $(AGON_CARD)/. $(AGON_DIAG)/
	$(RASM) kernel/agon/boot.asm -DAGON_TASK_PROBE=1 -ob $(AGON_DIAG)/GEOBENCH.BIN
	cp build/agon/TASKDEMO.APP $(AGON_DIAG)/
	python3 tools/agon_catalog.py $(AGON_DIAG)/GBENCH/AGON.CAT $(AGON_GUESTS) 4:$(AGON_DIAG)/TASKDEMO.APP

run-agon-taskdiag: agon-taskdiag
	flatpak run --filesystem="$(abspath $(AGON_DIAG)):rw" io.github.tomm.fab_agon_emulator --sdcard "$(abspath $(AGON_DIAG))"

test-agon-taskdiag: agon-taskdiag
	AGON_TASK_ONLY=1 xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_DIAG) $(AGON_TEST_HOST)

build/agon/test_glyphs: tools/test_agon_glyphs.c kernel/agon/icons.c
	mkdir -p $(@D)
	$(CC) -std=c99 -O2 $< -o $@

build/agon/test_saver_screen: tools/test_agon_saver_screen.c kernel/agon/saver_screen.c
	mkdir -p $(@D)
	$(CC) -std=c99 -O2 $^ -o $@

build/agon/test_gbap: tools/test_gbap.c lib/gb/gbap.h
	mkdir -p $(@D)
	$(CC) -std=c99 -O2 -Wall $< -o $@

build/agon/test_window: tools/test_agon_window.c kernel/agon/gesture.c kernel/agon/geometry.h kernel/agon/window.c lib/gb/gb.h
	mkdir -p $(@D)
	$(CC) -std=c99 -O2 -fsanitize=bounds -fsanitize-trap=bounds -Ilib/gb $< -o $@

# The Files drag handler and the workspace's refresh rules, from their sources.
build/agon/test_drop: tools/test_agon_drop.c kernel/agon/drop.c kernel/agon/icon_drag.h kernel/agon/effects.h kernel/agon/workspace.h kernel/agon/geometry.h kernel/agon/storage.h lib/gb/gb.h lib/gb/agon_display.h
	mkdir -p $(@D)
	$(CC) -std=c11 -O2 -Ilib/gb -Ikernel/agon $< -o $@
build/agon/test_workspace: tools/test_agon_workspace.c kernel/agon/workspace.c kernel/agon/workspace.h kernel/agon/storage.h lib/gb/gb.h lib/gb/agon_display.h
	mkdir -p $(@D)
	$(CC) -std=c11 -O2 -Ilib/gb -Ikernel/agon $< -o $@

# Notepad's fullscreen editing, compiled from the app source onto a glyph-map screen.
build/agon/test_guest: tools/test_agon_guest.c kernel/agon/guest.c kernel/agon/storage.h lib/gb/gbap.h
	$(CC) -std=c99 -O2 -Wall -Wno-unused-function -Ikernel/agon $< -o $@

build/agon/test_notepad: tools/test_agon_notepad.c apps/notepad/main.c lib/gb/gb.h lib/gb/gbagon.h
	mkdir -p $(@D)
	$(CC) -std=c99 -O2 -Wall -Wno-unused-function -Ilib/gb $< -o $@

# SNDTEST's frame handler, compiled from the app source with stubbed audio.
build/agon/test_sndtest: tools/test_agon_sndtest.c apps/sndtest/main.c lib/gb/gb.h
	mkdir -p $(@D)
	$(CC) -std=c99 -O2 -Wall -Ilib/gb $< -o $@

test-agon: agon build/agon/test_glyphs build/agon/test_saver_screen build/agon/test_window build/agon/test_gbap build/agon/test_guest build/agon/test_sndtest build/agon/test_net build/agon/test_net_compact build/agon/test_net_pn build/agon/test_browser_ram build/agon/test_browser_page build/agon/test_browser_image build/agon/test_browser_io build/agon/test_browser_core build/agon/test_browser_core_pn build/agon/test_notepad build/agon/test_drop build/agon/test_workspace
	build/agon/test_gbap $(wildcard QA/AGON/CARD/GBENCH/*.APP QA/MSX/CARD/GBENCH/*.APP QA/CPC/CARD/GBENCH/*.APP)
	python3 tools/test_agon_catalog.py
	build/agon/test_guest $(AGON_CARD)/GBENCH/AGON.CAT $(AGON_GUESTS) -- $(wildcard QA/CPC/CARD/GBENCH/*.APP QA/MSX/CARD/GBENCH/*.APP)
	build/agon/test_glyphs
	build/agon/test_saver_screen
	build/agon/test_window
	build/agon/test_sndtest
	build/agon/test_net
	build/agon/test_net_compact
	build/agon/test_net_pn
	build/agon/test_browser_ram
	build/agon/test_browser_page
	build/agon/test_browser_image
	build/agon/test_browser_io
	build/agon/test_browser_core
	build/agon/test_browser_core_pn
	build/agon/test_notepad
	build/agon/test_drop
	build/agon/test_workspace
	python3 tools/test_agon_pen16.py
	xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py $(AGON_CARD) $(AGON_TEST_HOST)

build/agon/system.bin build/agon/window.bin build/agon/files.bin $(AGON_XAOS) $(AGON_VIEWER) $(AGON_PREVIEW) build/agon/test_glyphs build/agon/test_window: lib/gb/agon_display.h

$(AGON_NOTE) $(AGON_FM) $(AGON_PREVIEW) $(AGON_VIEWER): lib/gb/agon_viewport.h lib/gb/agon_display.h

cpc:
	bash tools/build_kernel.sh

# Compatibility alias: preemptive scheduling is the release default.
cpc-preemptive: cpc

cpc-cooperative:
	PREEMPTIVE=0 bash tools/build_kernel.sh

msx:
	bash tools/build_kernel_msx.sh

# Compatibility alias: preemptive scheduling is the release default.
msx-preemptive: msx

msx-cooperative:
	PREEMPTIVE=0 bash tools/build_kernel_msx.sh

# Explicit scheduler stress image: stage and auto-open TASKDEMO workers.
msx-preemptive-diagnostic:
	PREEMPTIVE=1 PREEMPTIVE_DIAGNOSTIC=1 bash tools/build_kernel_msx.sh

msx-floppies:
	bash tools/build_msx_floppy.sh

pcw:
	bash tools/build_kernel_pcw.sh

# Compatibility alias: preemptive scheduling is the release default.
pcw-preemptive: pcw

pcw-cooperative:
	PREEMPTIVE=0 bash tools/build_kernel_pcw.sh

# Explicit scheduler stress image: stage and auto-open TASKDEMO workers.
pcw-preemptive-diagnostic:
	PREEMPTIVE=1 PREEMPTIVE_DIAGNOSTIC=1 bash tools/build_kernel_pcw.sh

app:
	@if [ -z "$(APP)" ]; then echo "usage: make app APP=mahjong"; exit 2; fi
	bash tools/rebuild_app.sh "$(APP)"

formref:
	APP_ICON=apps/formref/icon.asm APP_ICON16=apps/formref/icon16.asm DATA_LOC=0x6200 WIDGETS=1 STEPPER=1 SELECTOR=1 ACTIONS=1 FORM=1 FORM_SELECT=1 tools/build_capp.sh apps/formref build/FORMREF.RAW
	APP_ICON=apps/formref/icon.asm APP_ICON16=apps/formref/icon16.asm APPDEFS="-DGB_MSX2" DATA_LOC=0x6200 WIDGETS=1 STEPPER=1 SELECTOR=1 ACTIONS=1 FORM=1 FORM_SELECT=1 tools/build_capp.sh apps/formref build/msx/FORMREF.RAW
	APP_ICON=apps/formref/icon.asm APP_ICON16=apps/formref/icon16.asm APPDEFS="-DGB_PCW" DATA_LOC=0x6200 WIDGETS=1 STEPPER=1 SELECTOR=1 ACTIONS=1 FORM=1 FORM_SELECT=1 tools/build_capp.sh apps/formref build/pcw/FORMREF.RAW

sndtest:
	DATA_LOC=0x6200 BUTTON=1 SOUND=1 tools/build_capp.sh apps/sndtest build/SNDTEST.RAW
	APPDEFS="-DGB_MSX2" DATA_LOC=0x6200 BUTTON=1 SOUND=1 tools/build_capp.sh apps/sndtest build/msx/SNDTEST.RAW
	APPDEFS="-DGB_PCW" DATA_LOC=0x6200 BUTTON=1 SOUND=1 tools/build_capp.sh apps/sndtest build/pcw/SNDTEST.RAW

# Development-only preemption proof. TASKDEMO's worker never yields, so do not
# run it with an explicit cooperative kernel (PREEMPTIVE_CONTEXT=0).
taskdemo:
	TASK=1 TASK_STACK_RESERVE=256 DATA_LOC=0x6200 tools/build_capp.sh apps/taskdemo build/TASKDEMO.RAW
	TASK=1 TASK_STACK_RESERVE=256 APPDEFS="-DGB_MSX2" DATA_LOC=0x6200 tools/build_capp.sh apps/taskdemo build/msx/TASKDEMO.RAW
	TASK=1 TASK_STACK_RESERVE=256 APPDEFS="-DGB_PCW" DATA_LOC=0x6200 tools/build_capp.sh apps/taskdemo build/pcw/TASKDEMO.RAW

titlebar-editor:
	python3 tools/titlebaredit.py assets/titlebars/ORIGINAL.TBR assets/gadgets/ORIGINAL.GDT

check:
	git diff --check
	$(MAKE) test-agon-session
	$(MAKE) test-desktop-links
	$(MAKE) test-pcw-net
	$(MAKE) test-msx-net
	python3 tools/gen_pic_luts.py --check
	python3 tools/test_picconv.py
	python3 tools/png2mahjong.py --check assets/katakana.png assets/hiragana.png apps/mahjong/kana.h
	python3 tools/check_pic_distribution.py
	python3 tools/check_msx_floppies.py
	python3 tools/check_lowram_map.py
	python3 tools/check_lowram_map.py --profile msx
	python3 tools/check_abi_table.py
	python3 tools/test_app_layout.py
	python3 tools/test_appicon.py
	python3 tools/test_iconedit_tools.py
	python3 tools/test_titlebaredit.py
	bash apps/calculator/run_tests.sh
	kernel/kc/run_tests.sh
	lib/gb/run_tests.sh

test: check

.PHONY: test-desktop-links
test-desktop-links: build/test_desktop_links
	$<
	python3 tools/test_desktop_icons.py
	python3 tools/test_desktop_tidy.py

build/test_desktop_links: tools/test_desktop_links.c apps/desktop/shortcuts.h lib/gb/gblinks.h
	mkdir -p build
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror -I lib/gb $< -o $@

.PHONY: test-msx-net
build/msx/test_gbnet: tools/test_msx_gbnet.c lib/gb/gbnet_unapi_stub.c lib/gb/gb.h
	mkdir -p build/msx
	cc -std=c99 -Wall -Wextra -Werror -I lib/gb tools/test_msx_gbnet.c -o $@

test-msx-net: build/msx/test_gbnet
	build/msx/test_gbnet

.PHONY: test-pcw-net
build/pcw/test_net: tools/test_pcw_net.c lib/gb/gbnet_pcw.h lib/gb/gbperrynet.h lib/gb/gb.h
	mkdir -p build/pcw
	cc -std=c99 -Wall -Wextra -Werror -Wno-unused-function -I lib/gb tools/test_pcw_net.c -o $@

test-pcw-net: build/pcw/test_net
	build/pcw/test_net

.PHONY: test-pcw-net-cfg
test-pcw-net-cfg:
	python3 tools/test_pcw_perrynet_cfg.py

PICOTRON_DIR ?= ../picotron232w
CPC1984_DIR ?= ../1984
PN_FW = $(PICOTRON_DIR)/firmware/pico-w
.PHONY: test-cpc-perrynet test-cpc-albireo test-cpc-net-owner test-cpc-blit
test-cpc-albireo:
	CC="$(CC)" RASM="$(RASM)" CPC1984_DIR="$(CPC1984_DIR)" bash tools/test_cpc_albireo.sh

# CPC screen routines (blit/fill/save/text/pointer) byte-checked on 1984's Z80, with
# timings; BASE=<git ref> times that revision too. Needs the make cpc products.
test-cpc-blit:
	CC="$(CC)" RASM="$(RASM)" CPC1984_DIR="$(CPC1984_DIR)" bash tools/test_cpc_blit.sh

test-cpc-net-owner:
	mkdir -p build/net-owner
	tools/build_netmod.sh build/net-owner/GBNET.RAW
	tools/build_m4netmod.sh build/net-owner/GBNETM4.RAW m4
	$(CC) -std=c99 -O2 -Wall -Wextra -I$(CPC1984_DIR)/src -Ikernel/kc \
	    tools/test_cpc_net_owner.c $(CPC1984_DIR)/src/z80.c -o build/net-owner/check
	$(CC) -std=c99 -O2 -Wall -Wextra -I$(CPC1984_DIR)/src \
	    tools/test_cpc_m4_owner.c $(CPC1984_DIR)/src/z80.c -o build/net-owner/check_m4
	build/net-owner/check build/net-owner/GBNET.RAW
	build/net-owner/check_m4 build/net-owner/GBNETM4.RAW

# Optional hardware-protocol integration test; PICO_SDK_PATH supplies lwIP headers.
test-cpc-perrynet:
	APPDEFS=-DGB_CPC_NET tools/build_cfgmod.sh build/perrynet-test/GBCFG.MOD
	tools/build_m4netmod.sh build/perrynet-test/GBNETPN.MOD pn
	APP_ICON=apps/telnet/icon.asm GBLIB_SRC=build/GBLIBTELNET.s DATA_LOC=0x74F0 \
	    GBWIN=0 NET=1 APPDEFS=-DGB_NET_SESSION \
	    APP_CFLAGS="--opt-code-size --max-allocs-per-node 100000" \
	    tools/build_capp.sh apps/telnet build/perrynet-test/TELNET.APP
	DATA_LOC=0x7000 NET=1 tools/build_capp.sh apps/nettest build/perrynet-test/NETTEST.APP
	APP_ICON=apps/browser/icon.asm GBWIN=0 GBLIB_SRC=lib/gb/gblib_browser.s \
	    APP_CFLAGS="--max-allocs-per-node 100000" DATA_LOC=0x7E00 NET=1 \
	    tools/build_capp.sh apps/browser build/perrynet-test/BROWSER.APP
	$(CC) -std=c11 -O2 -Ilib/gb -I$(CPC1984_DIR)/src -I$(PN_FW)/tests/net_stubs \
	    -I$(PN_FW)/src -I$(PICO_SDK_PATH)/lib/lwip/src/include \
	    tools/test_cpc_perrynet.c $(CPC1984_DIR)/src/z80.c \
	    $(addprefix $(PN_FW)/src/,perrynet.c pn_net.c tcp_serial.c pn_store.c protocol.c) \
	    $(PN_FW)/tests/net_harness.c -o build/perrynet-test/check
	build/perrynet-test/check build/perrynet-test/GBCFG.MOD build/perrynet-test/GBNETPN.MOD \
	    QA/CPC/CARD/GBALB.BIN QA/CPC/CARD/GBM4.BIN QA/CPC/CARD/GBENCH/SETTINGS.APP \
	    build/perrynet-test/TELNET.APP build/telnet/app.map build/telnet/main.sym \
	    build/perrynet-test/NETTEST.APP build/perrynet-test/BROWSER.APP \
	    build/browser/app.map build/browser/main.sym
