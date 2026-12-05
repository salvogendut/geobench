"""Run via make test-agon on a private X server. Requires the Fab Agon Flatpak."""

from io import BytesIO
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

from PIL import Image, ImageChops


def run(*args, **kw):
    return subprocess.check_output(args, timeout=10, **kw)


def wallpaper_matches(image, pic):
    width, height = image.size
    # Sample the centre of each guest pixel; the SDL window may be scaled.
    colours = ((0, 0, 170), (255, 255, 255), (0, 0, 0), (255, 0, 0))
    for y in range(176):
        for x in range(176):
            bits = pic[14 + 44 * y + x // 4] >> (3 - x % 4)
            pen = (bits >> 4 & 1) | (bits & 1) << 1
            point = ((2*(72+x)+1)*width//640, (2*(32+y)+1)*height//480)
            if image.getpixel(point) != colours[pen]:
                return False
    return True


def calc_display_matches(image, text, font):
    # Calculator's black display is 27 byte-columns wide and right aligned.
    # Check every pixel of its interior, including the margin and blank area.
    start = (26 + 27 - (6*len(text)+3)//4 - 1)*4
    for y in range(42, 60):
        for x in range(108, 208):
            digit, bit = divmod(x-start, 6)
            ink = False
            if 0 <= digit < len(text) and 47 <= y < 55:
                row = font[16 + 8*(ord(text[digit])-32) + y-47]
                ink = bool(row & (128 >> bit))
            point = ((2*x+1)*image.width//640, (2*y+1)*image.height//480)
            if image.getpixel(point) != ((255, 0, 0) if ink else (0, 0, 0)):
                return False
    return True


def preview_matches(image, raw, mouse, viewport=(40,34,240,144)):
    from struct import unpack_from
    w, h = unpack_from("<HH", raw, 6)
    dw, dh = w, h
    left, top, vw, vh = viewport
    if w > vw or h > vh:
        dw, dh = ((vw, max(1, h*vw//w)) if w*vh > h*vw
                  else (max(1, w*vh//h), vh))
    left, top = left+(vw-dw)//2, top+(vh-dh)//2
    mode = raw[5]
    pens = {0:(0,0,170), 1:(255,255,255), 2:(0,0,0), 3:(255,0,0)}
    seen = set()
    for y in range(dh):
        sy = y*h//dh
        for x in range(dw):
            if (0 <= left+x-mouse[0] < 8 and 0 <= top+y-mouse[1] < 8):
                continue
            sx = x*w//dw
            if mode == 7:
                b = raw[14+sy*((w+1)//2)+sx//2]
                pen = b & 15 if sx & 1 else b >> 4
            elif mode == 6:
                b = raw[14+sy*((w+3)//4)+sx//4]
                pen = (b >> (6-2*(sx%4))) & 3
            else:
                b = raw[14+sy*((w+3)//4)+sx//4] >> (3-sx%4)
                pen = ((b>>4)&1) | ((b&1)<<1)
            rgb = image.getpixel(((2*(left+x)+1)*image.width//640,
                                  (2*(top+y)+1)*image.height//480))
            if pens.setdefault(pen, rgb) != rgb: return False
            seen.add(rgb)
    return len(seen) >= (8 if mode == 7 else 3)


def label_matches(image, font, x, y, text, selected=False, blue=False):
    ink, paper = ((255, 255, 255), (0, 0, 0)) if selected else ((0, 0, 0), (255, 255, 255))
    if blue:
        ink, paper = (255, 255, 255), (0, 0, 170)
    for n, char in enumerate(text):
        for dy in range(8):
            bits = font[16 + (ord(char)-32)*8 + dy]
            for dx in range(6):
                point = ((2*(x+6*n+dx)+1)*image.width//640, (2*(y+dy)+1)*image.height//480)
                if image.getpixel(point) != (ink if bits & (128 >> dx) else paper):
                    return False
    return True


def close_matches(image, sd, x, title_text_y, size=(320,240)):
    from agon_effects_smoke import art_matches
    return art_matches(image.resize(size,Image.Resampling.NEAREST),
                       (sd/"GBENCH/ORIGINAL.GDT").read_bytes(),x,title_text_y-1,8,10)


def xaos_pixels(scale):
    """Independent Q4.12 reference, including the Z80's signed truncation."""
    def s16(x):
        return ((x+32768) & 65535)-32768
    def mul(a,b):
        n=abs(a*b)>>12
        return s16(-n if (a<0)!=(b<0) else n)
    out=bytearray()
    for y in range(56):
        for x in range(80):
            cx,cy=-2048+(x-40)*scale,(y-28)*scale
            zx=zy=0
            for i in range(20):
                xx,yy=mul(zx,zx),mul(zy,zy)
                if ((xx+yy)&65535)>=0x4000: break
                zx,zy=s16(xx-yy+cx),s16(2*mul(zx,zy)+cy)
            else: i=20
            out.extend((0,0,0) if i==20 else (0,0,170) if i<5 else
                       (255,0,0) if i<11 else (255,255,255))
    return bytes(out)


def smoke(card, host):
    pic = (card / "PICS/LOGO.PIC").read_bytes()
    cpc = Path(__file__).resolve().parents[1] / "QA/CPC/CARD/GBENCH"
    font = (cpc / "DEFAULT.FNT").read_bytes()
    calc = (cpc / "CALC.APP").read_bytes()
    ist = (cpc / "DEFAULT.IST").read_bytes()
    assert (card / "GBENCH/CALC.APP").read_bytes() == calc, "not the release Calculator"
    # Place the private SD copy under the checkout: Flatpak has a private /tmp.
    with tempfile.TemporaryDirectory(dir=card.parent) as temp:
        sd = Path(temp, "card")
        shutil.copytree(card, sd)
        # The interactive emulator card may have the user's resolution/theme.
        # Tests start at launcher defaults; never alter the original card.
        (sd/"GBENCH/AGON.CFG").unlink(missing_ok=True)
        logo = sd / "PICS/LOGO.PIC"
        cmd = [*host, "env", f"DISPLAY={os.environ['DISPLAY']}",
               f"XAUTHORITY={os.environ['XAUTHORITY']}", "flatpak", "run",
               "--socket=x11", "--nosocket=wayland", "--env=SDL_VIDEODRIVER=x11",
               "--env=SDL_AUDIODRIVER=dummy", f"--filesystem={sd}:rw",
               "io.github.tomm.fab_agon_emulator", "--renderer", "sw", "--sdcard", str(sd)]
        image = None
        if os.environ.get("AGON_FREE_ONLY") or os.environ.get("AGON_CLOCK_ONLY") == "midnight":
            # A real FAT card runs MOS's own FatFS, which can report free space;
            # a host-folder card cannot. FAT16 has 2 KiB clusters, FAT32 512 bytes.
            # "drag16" and "drag32": FAT16 and FAT32 cards (512-byte clusters)
            # padded to about 900 KiB free, on which files are also dragged.
            image = Path(temp, "card.img")
            fat = os.environ.get("AGON_FREE_ONLY", "fat16")
            if fat.startswith("drag"):
                from agon_dnd_smoke import stage_free
                stage_free(sd)
            bits, cluster, size = {"drag16": ("16", "1", "2560"), "drag32": ("32", "1", "36864"),
                                   "fat16": ("16", "4", "32768"), "fat32": ("32", "1", "65536")}[fat]
            subprocess.check_call(["mkfs.fat", "-F", bits, "-s", cluster, "-C", str(image), size],
                                  stdout=subprocess.DEVNULL)
            subprocess.check_call(["mcopy", "-s", "-i", str(image), *map(str, sd.iterdir()), "::/"])
            if fat.startswith("drag"):
                from agon_dnd_smoke import free_bytes
                pad = Path(temp, "PAD.BIN")
                pad.write_bytes(bytes(free_bytes(image) - 900 * 1024))
                subprocess.check_call(["mcopy", "-i", str(image), str(pad), "::/"])
            at = cmd.index("--sdcard")
            cmd[at:at + 2] = ["--sdcard-img", str(image)]
            app = cmd.index("io.github.tomm.fab_agon_emulator")
            cmd[app:app] = [f"--filesystem={temp}:rw"]
        audio = None
        if os.environ.get("AGON_SOUND_ONLY"):
            # Record the VDP's sound: SDL's disk driver writes Fab's mix in real time.
            audio = Path(temp, "audio")
            audio.mkdir()
            cmd[cmd.index("--env=SDL_AUDIODRIVER=dummy")] = "--env=SDL_AUDIO_DRIVER=disk"
            app = cmd.index("io.github.tomm.fab_agon_emulator")
            cmd[app:app] = [f"--env=SDL_AUDIO_DISK_OUTPUT_FILE={audio}/fab.raw",
                            f"--filesystem={audio}:rw"]
        vdp = os.environ.get("AGON_VDP")
        if vdp:  # e.g. the board-ordered VDP from tools/build_fab_deferred_vdp.sh
            app = cmd.index("io.github.tomm.fab_agon_emulator")
            cmd[app:app] = [f"--filesystem={Path(vdp).parent}:ro"]
            cmd += ["--vdp", vdp]
        process = subprocess.Popen(cmd)
        try:
            win = run("xdotool", "search", "--sync", "--onlyvisible", "--name",
                      "Fab Agon Emulator").splitlines()[0].decode()
            run("xdotool", "windowfocus", win)
            run("xdotool", "mousemove", "--window", win, "150", "120")

            def screen():
                return Image.open(BytesIO(run("import", "-window", win, "png:-"))).convert("RGB")

            def key(name):
                # Hold through a guest video frame, like a person: burst()
                # below is the deliberate no-hold case.
                run("xdotool", "key", "--clearmodifiers", "--delay", "80", name)

            def burst(*names):
                # Back to back, no hold: the later keys arrive while GEOBENCH
                # is still acting on the first, released before it can poll.
                # Only the queue filled by MOS's keyboard vector keeps them.
                run("xdotool", "key", "--clearmodifiers", "--delay", "0", *names)

            def move_keys(name, count):
                run("xdotool", "keydown", "Shift_L")
                try:
                    run("xdotool", "key", "--repeat", str(count), "--delay", "80", name)
                finally:
                    run("xdotool", "keyup", "Shift_L")

            def launch(command="geobench"):
                run("xdotool", "type", "--delay", "75", command)
                key("Return")

            def wait_for(matches, message, timeout=8):
                until = time.monotonic() + timeout
                while time.monotonic() < until:
                    shot = screen()
                    if matches(shot):
                        return shot
                    time.sleep(.2)
                capture = os.environ.get("AGON_CAPTURE_DIR")
                if capture:
                    Path(capture).mkdir(parents=True, exist_ok=True)
                    shot.save(Path(capture, "last-failure.png"))
                raise AssertionError(message)

            def wait_wallpaper():
                return wait_for(lambda s: wallpaper_matches(s, pic), "VDP wallpaper differs")

            def error_footer(s):
                box=(0,232*s.height//240,s.width,s.height)
                return wallpaper_matches(s,pic) and s.crop(box).tobytes()!=desktop.crop(box).tobytes()

            def calculator(value):
                wait_for(lambda s: calc_display_matches(s, value, font),
                         f"Calculator display does not read {value}")

            def same_screen(reference):
                def difference(s):
                    diff = ImageChops.difference(s,reference)
                    # The System clock remains live while windows are open.
                    diff.paste((0,0,0),(268*s.width//320,0,316*s.width//320,8*s.height//240))
                    return diff.getbbox()
                try:
                    wait_for(lambda s: difference(s) is None,
                             "desktop not fully restored")
                except AssertionError:
                    actual = screen()
                    capture = os.environ.get("AGON_CAPTURE_DIR")
                    if capture:
                        Path(capture).mkdir(parents=True, exist_ok=True)
                        reference.save(Path(capture, "expected.png"))
                        actual.save(Path(capture, "actual.png"))
                    raise AssertionError(f"desktop differs at {difference(actual)}")

            def label(x, y, text):
                return wait_for(lambda s: label_matches(s, font, x, y, text), f"missing {text!r}")

            def title(text):
                return wait_for(lambda s: label_matches(s, font, 36, 19, text, True),
                                f"File Manager did not show {text!r}")

            def filename(x, y, text):
                return wait_for(lambda s: label_matches(s, font, x, y, text, blue=True),
                                f"File Manager entry {text!r} missing")

            def double_click():
                key("space")
                time.sleep(.15)
                key("space")

            def drag(horizontal, vertical, text_entry=False):
                if text_entry:
                    run("xdotool", "keydown", "Shift_L")
                run("xdotool", "keydown", "space")
                time.sleep(.15)
                try:
                    for delta, positive, negative in ((horizontal, "Right", "Left"),
                                                       (vertical, "Down", "Up")):
                        if delta:
                            move_keys(positive if delta > 0 else negative, abs(delta))
                finally:
                    run("xdotool", "keyup", "space")
                    if text_entry:
                        run("xdotool", "keyup", "Shift_L")

            def icon(slot, x, y, half=False):
                import struct
                start, wb, h = struct.unpack_from("<HBB", ist, 16+4*slot)
                if half and h > 16:
                    start += wb*((h-16)//2)
                    h = 16
                def matches(s):
                    for dy in range(h):
                        for dx in range(wb*4):
                            b = ist[start+dy*wb+dx//4] >> (3-dx%4)
                            pen = ((b>>4)&1) | ((b&1)<<1)
                            color = ((0,0,170), (255,255,255), (0,0,0), (255,0,0))[pen]
                            if s.getpixel(((2*(x+dx)+1)*s.width//640,
                                           (2*(y+dy)+1)*s.height//480)) != color:
                                return False
                    return True
                return wait_for(matches, f"IST icon {slot} missing at {x},{y}")

            def select(name):
                def row(image, active):
                    return next((r for r in range(10) if label_matches(
                        image, font, 44, 53+r*11, name, active)), None)
                shot = wait_for(lambda s: row(s, True) is not None or row(s, False) is not None,
                                f"directory entry {name!r} missing")
                if row(shot, True) is not None:
                    return
                # A letter cycles through matching entries on this page.
                for _ in range(10):
                    key(name[0].lower())
                    time.sleep(.15)
                    if row(screen(), True) is not None:
                        return
                raise AssertionError(f"could not select {name!r}")

            time.sleep(3)  # MOS and the VDP boot independently
            if os.environ.get("AGON_SHELL_ONLY"):
                data=b"Test document\n"*100+b"Last shell line\n"
                binary=bytes(range(256))*265
                pics=sd/"PICS"
                (pics/"SCRATCH.TXT").write_bytes(data)
                (pics/"BLOCK.BIN").write_bytes(binary)
                (pics/"LONG.BIN").write_bytes(binary*20)
                (pics/"EMPTY.TXT").touch()
                for command,w,h in (("geobench",320,240),("gbvga",640,480)):
                    def has(im,x,y,text,selected=False,blue=False):
                        return label_matches(im.resize((w,h),Image.Resampling.NEAREST)
                                             .crop((x,y,x+320,y+240)),font,0,0,text,selected,blue)
                    def cmd(text):
                        run("xdotool","type","--delay","100",text)
                        key("Return")
                    def output(text):
                        return wait_for(lambda s:any(has(s,32,y,text,blue=True)
                                                for y in range(32,184,8)), f"Shell: missing {text}",25)
                    pos=[16,16]
                    def point(x,y):
                        for i,v in enumerate((x,y)):
                            steps=(v-pos[i])//8
                            if steps: move_keys((("Left","Right"),("Up","Down"))[i][steps>0],abs(steps))
                            pos[i]=v
                    launch(command); wait_for(lambda s:has(s,40,0,"System"),"no desktop")
                    key("f"); wait_for(lambda s:has(s,36,19,"SD:",True),"no Files")
                    point(64,40); double_click()
                    wait_for(lambda s:has(s,200,152,"SHELL.APP",blue=True),"no packaged Shell")
                    point(224,128); double_click(); output("GEOBENCH Shell")
                    if w==640:
                        point(288,24); key("shift+space")
                        wait_for(lambda s:has(s,20,455,"SD:/>",blue=True),"no VGA prompt after maximize")
                        point(608,16); key("shift+space")
                        wait_for(lambda s:has(s,32,192,"SD:/>",blue=True),"no prompt after restore")
                    cmd("cd sd:/pics")
                    wait_for(lambda s:has(s,32,192,"SD:/PICS>",blue=True),"Space or cd failed")
                    cmd("ls"); output("SCRATCH.TXT")
                    cmd("cat scratch.txt"); output("Last shell line")
                    cmd("cp block.bin /copy.bin")
                    wait_for(lambda _: (sd/"COPY.BIN").is_file() and (sd/"COPY.BIN").read_bytes()==binary,
                             "multi-chunk binary copy differed",30)
                    cmd("cp empty.txt /copy.bin"); output("cp: destination not free")
                    assert (sd/"COPY.BIN").read_bytes()==binary
                    cmd("rm /copy.bin"); output("removed /copy.bin")
                    assert not (sd/"COPY.BIN").exists()
                    cmd("cp empty.txt /copy.txt"); output("copied empty.txt")
                    assert (sd/"COPY.TXT").read_bytes()==b""
                    cmd("rm /copy.txt"); output("removed /copy.txt")
                    cmd("cp long.bin /partial.bin")
                    wait_for(lambda _: (sd/"GBSHCOPY.TMP").exists(),"copy never started")
                    key("ctrl+c"); output("cancelled")
                    assert not (sd/"GBSHCOPY.TMP").exists() and not (sd/"PARTIAL.BIN").exists()
                    cmd("cp scratch.txt /note.txt"); output("copied scratch.txt")
                    assert (sd/"NOTE.TXT").read_bytes()==data
                    if w==640:
                        cmd("cp long.bin /partial.bin")
                        wait_for(lambda _: (sd/"GBSHCOPY.TMP").exists(),"copy never started")
                        key("Escape")
                    else: cmd("exit")
                    wait_for(lambda s:has(s,36,19,"SD:/GBENCH",True),"parent not restored")
                    assert not (sd/"GBSHCOPY.TMP").exists() and not (sd/"PARTIAL.BIN").exists()
                    point(64,40); double_click(); wait_for(lambda s:has(s,200,64,"NOTE.TXT",blue=True),"copy missing in Files")
                    point(224,40); double_click(); wait_for(lambda s:has(s,16,30,"Test document",blue=True),"copy did not open in Notepad")
                    key("Escape"); key("Escape"); key("Escape"); time.sleep(.7)
                    (sd/"NOTE.TXT").unlink()
                    print(f"Agon Shell: {w}x{h} launch, ls/cd/cat, copy/cancel, overwrite refusal, rm and Notepad OK",flush=True)
                return
            if os.environ.get("AGON_NOTEPAD_FS_ONLY"):
                from agon_notepad_smoke import exercise
                exercise(sd,launch,key,run,screen,wait_for,label_matches,font,double_click,
                         move_keys,close_matches)
                return
            if os.environ.get("AGON_VIEWER_FIT_ONLY"):
                from agon_viewer_smoke import exercise
                exercise(sd,launch,key,run,screen,wait_for,label_matches,font,double_click,
                         move_keys,close_matches)
                return
            if os.environ.get("AGON_CLOCK_ONLY"):
                from agon_clock_smoke import exercise, no_rtc, readonly_rtc, midnight
                if os.environ["AGON_CLOCK_ONLY"] == "midnight":
                    midnight(image,launch,key,run,screen,wait_for,label_matches,font,
                             double_click,move_keys)
                    return
                {"nortc": no_rtc, "readonly": readonly_rtc}.get(os.environ["AGON_CLOCK_ONLY"], exercise)(
                    sd,launch,key,run,screen,wait_for,label_matches,font,double_click,move_keys)
                return
            if os.environ.get("AGON_FREE_ONLY"):
                from agon_dnd_smoke import free_space
                free_space(image,launch,key,run,screen,wait_for,label_matches,font,
                           double_click,move_keys)
                return
            if os.environ.get("AGON_DND_ONLY"):
                from agon_dnd_smoke import exercise
                exercise(sd,launch,key,run,screen,wait_for,label_matches,font,double_click,
                         move_keys)
                return
            if os.environ.get("AGON_SOUND_ONLY"):
                from agon_sndtest_smoke import exercise
                exercise(sd,audio/"fab.raw",launch,key,run,screen,wait_for,label_matches,font,
                         double_click,move_keys,close_matches,drag)
                return
            if os.environ.get("AGON_POINTER_ONLY"):
                from agon_pointer_smoke import exercise
                exercise(sd,launch,key,run,screen,wait_for,label_matches,font,double_click,move_keys)
                return
            if os.environ.get("AGON_ICONED_ONLY"):
                from agon_iconed_smoke import exercise
                exercise(sd,launch,key,run,screen,wait_for,label_matches,font,double_click,move_keys)
                return
            if os.environ.get("AGON_APPICON_ONLY"):
                from agon_appicon_smoke import exercise
                exercise(sd,launch,key,run,screen,wait_for,label_matches,font,double_click,move_keys)
                return
            if os.environ.get("AGON_ART_VARIANTS_ONLY"):
                from agon_effects_smoke import variants
                variants(sd,launch,key,move_keys,screen,wait_for,label_matches)
                return
            if os.environ.get("AGON_EFFECTS_ONLY"):
                from agon_effects_smoke import exercise
                exercise(sd,launch,key,move_keys,screen,wait_for,label_matches,font,double_click)
                return
            if os.environ.get("AGON_GUESTS_ONLY"):
                from png2mahjong import ATLAS_SPECS, atlas_masks, tile_art
                faces={}
                for spec in ATLAS_SPECS:
                    masks=atlas_masks(Path("assets")/(spec[0].lower()+".png"),*spec)
                    faces[spec[0]]={}
                    for name,mask in masks.items():
                        data=bytes(255 if b & (0x80>>i) else 0 for b in tile_art(mask) for i in range(4))
                        face=Image.frombytes("L",(16,18),data).resize((64,72),Image.Resampling.NEAREST)
                        faces[spec[0]][face.tobytes()]=name
                for command,w,h in (("geobench",320,240),("gbvga",640,480)):
                    def native(s):
                        return s.resize((w,h),Image.Resampling.NEAREST)
                    def word(x,y,s,selected=False,blue=False):
                        return wait_for(lambda im:label_matches(native(im).crop(
                            (x,y,x+320,y+240)),font,0,0,s,selected,blue),
                            f"{command}: missing {s} at {x},{y}",20)
                    pos=[16,16]
                    def point(x,y):
                        for i,v in enumerate((x,y)):
                            steps=(v-pos[i])//8
                            if steps:
                                move_keys((("Left","Right"),("Up","Down"))[i][steps>0],abs(steps))
                            pos[i]=v
                    launch(command); word(4,0,"512K"); word(40,0,"System")
                    key("t"); word(40,0,"Options"); word(100,23,"Clock",True)
                    point(48,0); key("space"); word(44,22,"Toggle Seconds"); key("t")
                    word(w-22,0,":"); word(158,126,":",blue=True)
                    point(216,0); key("space"); word(40,0,"System")
                    key("Escape"); word(100,23,"Clock",True)
                    point(48,0); key("space"); word(44,10,"Settings"); key("s")
                    word(156,93,"On"); key("Escape"); point(96,0); word(40,0,"System")
                    point(160,80); key("space"); word(40,0,"Options")
                    point(48,0); key("space"); word(44,22,"Toggle Seconds"); key("2")
                    word(w-24,0,":"); word(148,126,":",blue=True)
                    key("Escape"); point(96,0); word(40,0,"System")
                    point(48,0); key("space"); word(44,10,"Settings"); key("1")
                    word(68,94,"Show seconds"); point(168,96); key("space"); key("Return")
                    start=w-52
                    word(start+12,0,":"); tick=native(word(start+30,0,":")).crop((start+36,0,start+48,8))
                    wait_for(lambda im:native(im).crop((start+36,0,start+48,8))!=tick,"bar seconds not ticking")
                    key("f"); word(36,19,"SD:",True); word(40,0,"File")
                    shot=word(68,0,"View")
                    assert not label_matches(native(shot).crop((244,19,564,259)),font,0,0,"View",True)
                    point(72,0); key("space"); word(72,22,"List"); key("2")
                    word(84,36,"GBENCH",blue=True)
                    key("space"); word(72,10,"Icons"); key("Escape"); word(84,36,"GBENCH",blue=True)
                    key("space"); word(72,10,"Icons"); key("1"); word(48,64,"GBENCH",blue=True)
                    point(216,0); key("space"); word(40,0,"System")
                    point(120,24); key("space"); word(68,0,"View")
                    point(64,40); double_click(); word(36,19,"SD:/GBENCH",True)
                    def app_icon(name,x,y):
                        raw=(sd/"GBENCH"/name).read_bytes()
                        assert raw[3:8]==b"GBAP\x01", f"{name} has no v1 GBAP icon"
                        art=raw[16:16+256]
                        pens=((0,0,170),(255,255,255),(0,0,0),(255,0,0))
                        def matches(im):
                            im=native(im)
                            for dy in range(32):
                                for dx in range(32):
                                    b=art[dy*8+dx//4]>>(3-dx%4)
                                    if im.getpixel((x+dx,y+dy))!=pens[((b>>4)&1)|((b&1)<<1)]:
                                        return False
                            return True
                        wait_for(matches,f"{command}: {name} embedded icon missing at {x},{y}",20)
                    def app_icon16(name,x,y):
                        from agon_pen16 import pens16, codec7_pen
                        raw=(sd/"GBENCH"/name).read_bytes()
                        assert raw[3:9]==b"GBAP\x02\x02" and raw[24]==7, f"{name} has no 16-colour icon"
                        art=raw[raw[30]|raw[31]<<8:][:512]; pens=pens16()
                        def matches(im):
                            im=native(im)
                            return all(im.getpixel((x+dx,y+dy))==pens[codec7_pen(art,dx,dy)]
                                       for dy in range(32) for dx in range(32))
                        wait_for(matches,f"{command}: {name} 16-colour icon missing at {x},{y}",20)
                    app_icon16("FORMREF.APP",68,75)
                    app_icon("ICONED.APP",144,75); app_icon("MAHJONG.APP",220,75)
                    app_icon("NOTEPAD.APP",68,119); app_icon("SHELL.APP",220,119)
                    word(48,108,"FORMREF.APP",blue=True); point(64,88); double_click()
                    word(88,63,"GEOBENCH")
                    point(112,104); key("space"); word(84,71,"Name")
                    key("space"); key("o"); key("k"); key("Tab"); key("plus"); key("Tab"); key("plus")
                    key("Return"); word(88,63,"GEOBENCH ok"); word(88,74,"Compact")
                    parent=native(word(88,85,"Level 4")).crop((72,48,256,142))
                    key("space"); word(84,71,"Name"); key("BackSpace"); key("Escape")
                    word(88,63,"GEOBENCH ok")
                    wait_for(lambda im:native(im).crop((72,48,256,142)).tobytes()==parent.tobytes(),
                             "Cancel did not restore the entire form footprint")
                    key("Escape"); word(36,19,"SD:/GBENCH",True)
                    word(200,108,"MAHJONG.APP",blue=True); point(224,88); double_click()
                    word(4,13,"Kana Mahjong",True); word(280,28,"144",blue=True)
                    word(40,0,"Game"); word(68,0,"Tiles")
                    point(216,0); key("space"); word(40,0,"System")
                    key("Escape"); word(4,13,"Kana Mahjong",True)
                    point(48,0); key("space"); word(44,10,"Settings"); key("Escape")
                    point(136,16); key("space"); word(40,0,"Game"); word(68,0,"Tiles")
                    point(272,232); key("space"); word(40,0,"System")
                    point(136,16); key("space"); word(40,0,"Game")
                    key("ctrl+w"); word(40,0,"File"); key("ctrl+w"); word(68,0,"Tiles")
                    point(80,0); key("space"); word(72,22,"Hiragana"); key("space")
                    word(4,13,"Kana Mahjong",True)
                    for script in ("Katakana","Hiragana"):
                        point(48,0); key("space"); word(44,34,"Hint"); point(64,40)
                        shot=word(44,34,"Hi",True)
                        if script=="Katakana" and (capture:=os.environ.get("AGON_CAPTURE_DIR")):
                            Path(capture).mkdir(parents=True,exist_ok=True)
                            shot.save(Path(capture,f"mahjong-menu-{w}.png"))
                        key("space"); word(8,28,"Matching pair",blue=True)
                        # First pair in the certified removal order, regardless of shuffle.
                        point(128,120); key("space"); word(8,28,"Tile selected",blue=True)
                        def face_name(im):
                            return faces[script].get(native(im).crop((248,102,312,174)).convert("L").tobytes())
                        name=face_name(wait_for(face_name,"enlarged Kana differs from its source atlas"))
                        word(248+4*((16-len(name))//2),178,name,blue=True)
                        point(96,96); key("space"); word(8,28,"Pair removed",blue=True)
                        word(280,28,"142",blue=True)
                        key("u"); word(8,28,"Move restored",blue=True); word(280,28,"144",blue=True)
                        point(80,0); key("space"); word(72,22,"Hiragana")
                        key("2" if script=="Katakana" else "1")
                        word(8,28,("Hiragana" if script=="Katakana" else "Katakana")+" tiles",blue=True)
                    key("n"); word(8,28,"New game",blue=True)
                    key("Escape"); word(36,19,"SD:/GBENCH",True)
                    key("Escape"); word(40,0,"System")
                    key("s"); point(168,96); key("space"); key("Return")
                    word(w-24,0,":")
                    assert native(screen()).crop((start,0,start+16,8)).getextrema()==((255,255),)*3
                    point(48,0); key("space"); word(44,58,"Exit to MOS"); key("5"); time.sleep(.7)
                    (sd/"GBENCH/AGON.CFG").unlink()
                    print(f"{command}: focus menus, hover, clock seconds, form, both Kana scripts and exit OK",flush=True)
                return
            if os.environ.get("AGON_RESOLUTION_ONLY"):
                config=sd/"GBENCH/AGON.CFG"
                def native(s):
                    return s.resize((640,480),Image.Resampling.NEAREST)
                def vga_word(x,y,text,selected=False):
                    return wait_for(lambda s:label_matches(native(s).crop((x,y,x+320,y+240)),
                                    font,0,0,text,selected),f"missing VGA {text!r}")
                def wide_desktop():
                    wait_for(lambda s:wallpaper_matches(native(s).crop((160,120,480,360)),pic),
                             "saved VGA mode did not display the centered wallpaper")
                    vga_word(40,0,"System")
                # Old records, even with non-default preferences, boot normally.
                config.write_bytes(b"GBA1\x01\x00\x01\xa5")
                launch(); wait_wallpaper(); key("s"); label(156,111,"320x240")
                label(156,57,"Blank"); label(156,93,"On")
                move_keys("Right",26); move_keys("Down",12); key("space")
                label(156,111,"640x480")
                key("Escape")
                wait_for(lambda s:label_matches(s,font,40,0,"System") and
                         not label_matches(s,font,64,40,"Settings",True),
                         "Cancel did not restore the normal desktop")
                assert config.read_bytes()==b"GBA1\x01\x00\x01\xa5"
                key("s"); label(156,111,"320x240"); key("space"); key("Return")
                wide_desktop()
                assert config.read_bytes()==b"GBA1\x01\x00\x03\xa7"
                key("Escape"); time.sleep(.7); launch(); wide_desktop()
                key("f"); vga_word(36,19,"SD:",True)
                move_keys("Right",6); move_keys("Down",3); double_click()
                vga_word(36,19,"SD:/GBENCH",True)
                tile=(128,32,160,63)
                before=wait_for(lambda s:label_matches(native(s).crop((0,0,320,240)),
                                font,124,64,"CALC.APP",blue=True),"missing Calculator tile")
                icon_tile=native(before).crop(tile)
                assert len(icon_tile.getcolors())>1, "empty Calculator icon in reference screen"
                icon=icon_tile.tobytes()
                key("o"); vga_word(48,27,"SD:",True)
                move_keys("Right",26); move_keys("Up",1); key("space")
                vga_word(4,11,"SD:",True)  # maximized second Files window
                move_keys("Left",34); move_keys("Up",4); key("space")
                vga_word(4,10,"Settings"); key("s"); vga_word(156,111,"640x480")
                move_keys("Right",27); move_keys("Down",14); key("space")
                vga_word(156,111,"320x240")
                move_keys("Left",8); move_keys("Down",2); key("space")  # Save
                # The pointer resets to (16,16), overlapping the title's colon.
                wait_for(lambda s:label_matches(s,font,4,11,"SD",True)
                         and label_matches(s,font,40,0,"File")
                         and close_matches(s,sd,304,11,(320,240)),
                         "Save did not switch to 320x240 with both Files windows open")
                assert config.read_bytes()==b"GBA1\x01\x00\x01\xa5"
                key("Escape"); title("SD:/GBENCH")
                wait_for(lambda s:s.resize((320,240),Image.Resampling.NEAREST).crop(tile).tobytes()==icon,
                         "the Files window lost its embedded icon in the new mode")
                move_keys("Left",2); move_keys("Up",2); key("space"); label(4,10,"Settings")
                key("s"); label(156,111,"320x240")
                move_keys("Right",27); move_keys("Down",14); key("space")
                label(156,111,"640x480"); key("Return")
                vga_word(36,19,"SD:/GBENCH",True)
                # Another app keeps its live display until it closes. Files
                # must not then keep the saved resolution pending.
                move_keys("Right",16); move_keys("Down",3); double_click()
                vga_word(100,27,"Calculator",True)
                move_keys("Left",18); move_keys("Up",5); key("space")
                vga_word(4,10,"Settings"); key("s"); vga_word(156,111,"640x480")
                move_keys("Right",27); move_keys("Down",14); key("space")
                vga_word(68,145,"Applies when apps close")
                key("Return"); vga_word(100,27,"Calculator",True)
                key("Escape"); title("SD:/GBENCH")
                key("Escape"); wait_wallpaper()
                key("Escape"); time.sleep(.7); launch(); wait_wallpaper(); key("Escape")
                print("Agon resolution: Cancel, live switches with Files, folder restoration and relaunch OK")
                return
            if os.environ.get("AGON_VGA_ONLY"):
                launch("gbvga")
                def region(s,x,y):
                    return s.resize((640,480),Image.Resampling.NEAREST).crop((x,y,x+320,y+240))
                def word(x,y,text,selected=False,blue=False):
                    return wait_for(lambda s:label_matches(region(s,x,y),font,0,0,text,selected,blue),
                                    f"missing VGA {text} at ({x},{y})")
                wait_for(lambda s:wallpaper_matches(region(s,160,120),pic),"VGA wallpaper not centered")
                word(40,0,"System"); word(592,50,"Clock",blue=True)
                key("f"); word(36,19,"SD:",True)
                def grip_from_origin():
                    move_keys("Right",35); move_keys("Down",22)
                    for _ in range(3):
                        run("xdotool","keydown","Down","sleep",".025","keyup","Down")
                move_keys("Left",4); move_keys("Up",4)
                grip_from_origin(); drag(39,31)
                wait_for(lambda s:close_matches(s,sd,588,19,(640,480)),"Files did not enlarge")
                word(48,64,"GBENCH",blue=True)
                drag(-39,-31)
                wait_for(lambda s:close_matches(s,sd,276,19,(640,480)),"Files did not shrink")
                move_keys("Left",33); move_keys("Up",22)
                move_keys("Right",6); move_keys("Down",3)
                drag(40,32)
                word(356,275,"SD:",True)
                word(368,320,"GBENCH",blue=True)
                move_keys("Down",2); double_click()
                word(356,275,"SD:/GBENCH",True)
                shot=word(520,408,"SHELL.APP",blue=True)
                if os.environ.get("AGON_CAPTURE_DIR"):
                    folder=Path(os.environ["AGON_CAPTURE_DIR"]); folder.mkdir(parents=True,exist_ok=True)
                    shot.save(folder/"agon-vga-files.png")
                move_keys("Left",50); move_keys("Up",40)
                key("space"); word(4,10,"Settings")
                key("v")
                wait_for(lambda s:not label_matches(region(s,0,0),font,40,0,"File"),
                         "VGA saver did not start",20)
                key("Escape"); word(356,275,"SD:/GBENCH",True)
                # Open PICS/1984.PIC from this moved Files window. At 640x480 its
                # window fits the whole 320x264 picture at 1:1 (#512): the
                # bottom row, below scanline 255, shows without scrolling.
                move_keys("Right",48); move_keys("Down",37); double_click()
                word(356,275,"SD:",True)
                move_keys("Right",10); double_click(); word(356,275,"SD:/PICS",True)
                double_click(); word(40,20,"1984.PIC",True)
                raw=(sd/"PICS/1984.PIC").read_bytes()
                colours=((0,0,170),(255,255,255),(0,0,0),(255,0,0))
                def patch(left,top,scale,x,y,w,h):
                    return bytes(c for j in range(y,y+h) for i in range(x,x+w)
                                 for sx in [(i-left)//scale]
                                 for b in [raw[14+80*((j-top)//scale)+sx//4]>>(3-sx%4)]
                                 for c in colours[((b>>4)&1)|((b&1)<<1)])
                def whole(left,top):
                    expected=patch(left,top,1,left,top,320,264)
                    return lambda s:s.resize((640,480),Image.Resampling.NEAREST).crop(
                        (left,top,left+320,top+264)).tobytes()==expected
                shot=wait_for(lambda s:close_matches(s,sd,356,20,(640,480)) and whole(44,32)(s),
                              "Viewer did not open 1984.PIC fitted at 1:1",35)
                if os.environ.get("AGON_CAPTURE_DIR"):
                    shot.save(folder/"agon-vga-viewer-fitted.png")
                # Resize still works: enlarge from the fitted window's grip,
                # then operate the + button below scanline 255.
                move_keys("Left",60); move_keys("Up",40)
                move_keys("Right",45); move_keys("Down",38)
                for _ in range(5):
                    run("xdotool","keydown","Down","sleep",".025","keyup","Down")
                drag(28,18)
                wait_for(lambda s:close_matches(s,sd,580,20,(640,480)),"Viewer did not enlarge")
                move_keys("Left",3); key("space")
                expected_patch=patch(56,32,2,420,305,48,32)
                shot=wait_for(lambda s:region(s,420,305).crop((0,0,48,32)).tobytes()==expected_patch,
                              "enlarged Viewer bitmap or zoom button failed",35)
                if os.environ.get("AGON_CAPTURE_DIR"):
                    shot.save(folder/"agon-vga-viewer-enlarged.png")
                key("minus")
                move_keys("Right",3); drag(-28,-18)
                wait_for(lambda s:close_matches(s,sd,356,20,(640,480)),"Viewer did not shrink")
                move_keys("Left",60); move_keys("Up",40)
                move_keys("Right",8); move_keys("Down",3); drag(17,19)
                move_keys("Up",40)  # clear the pointer sprite from the title
                word(176,172,"1984.PIC",True)
                shot=wait_for(whole(180,184),"VGA Viewer pixels wrapped or differ from the PIC")
                if os.environ.get("AGON_CAPTURE_DIR"):
                    shot.save(folder/"agon-vga-viewer.png")
                key("Escape"); word(356,275,"SD:/PICS",True)
                key("q"); word(40,20,"1984.PIC",True)
                move_keys("Left",80); move_keys("Up",60)
                grip_from_origin(); drag(39,31)
                original=patch(156,98,1,450,300,16,24)
                wait_for(lambda s:region(s,450,300).crop((0,0,16,24)).tobytes()==original,
                         "large Quick Preview did not fit the original 320x264 bitmap",35)
                key("Escape"); word(356,275,"SD:/PICS",True)
                key("Escape")
                wait_for(lambda s:wallpaper_matches(region(s,160,120),pic),"VGA window left damage")
                # Only the disposable emulator card gets the wide/tall text fixture.
                (sd/"AATEST.TXT").write_text("W"*60+"Wide\n"+"\n".join(
                    f"Row {i:02d}" for i in range(1,36))+"\n")
                key("f"); word(36,19,"SD:",True); word(200,64,"AATEST.TXT",blue=True)
                move_keys("Left",80); move_keys("Up",60)
                move_keys("Right",28); move_keys("Down",6); double_click()
                word(12,17,"AATEST.TXT",True)
                move_keys("Right",5); move_keys("Down",15); drag(39,31,text_entry=True)
                word(376,30,"Wide",blue=True); word(16,350,"Row 32",blue=True)
                key("Escape"); word(36,19,"SD:",True)
                key("Escape"); wait_for(lambda s:wallpaper_matches(region(s,160,120),pic),"VGA Files did not close")
                key("Escape"); time.sleep(.8); launch()
                wait_wallpaper(); key("Escape")
                print("Agon VGA: large Files, Notepad, Quick Preview, zoomed Viewer and lower-right windows, saver wake, restore and 320x240 relaunch OK")
                return
            launch()
            # The reference for every later restore check: wait for the top
            # bar's text too, which can still be drawing when the logo matches.
            desktop = wait_for(lambda s: wallpaper_matches(s, pic) and label_matches(s, font, 4, 0, "512K")
                               and label_matches(s, font, 40, 0, "System"), "desktop did not finish drawing")
            def pointer_at(s, x, y):
                # Foreground pixels from the 8x8 GEOBENCH pointer sprite.
                for dx, dy, expected in ((0,0,0), (0,1,0), (1,2,255), (2,2,0),
                                         (2,3,255), (3,3,0), (1,6,255), (1,7,0)):
                    point = ((2*(x+dx)+1)*s.width//640, (2*(y+dy)+1)*s.height//480)
                    if s.getpixel(point) != (expected,)*3: return False
                return True
            def tap_arrow(name):
                run("xdotool", "keydown", name, "sleep", ".025", "keyup", name)
            def at(x,y):
                move_keys("Left",40); move_keys("Up",30)
                if x: move_keys("Right",x//8)
                if y: move_keys("Down",y//8)
            def pick_row(name):
                def row(s):
                    return next((i+1 for i in range(6) if label_matches(
                        s,font,56,67+12*i,f"{i+1} {name}")),0)
                key(str(row(wait_for(row,f"no picker row {name!r}"))))
            def viewer():
                from struct import pack
                folder=sd/"AAA"; folder.mkdir()
                def pen(x,y,mode):
                    return (x+3*y+(x//17)^(y//13)) % (16 if mode==7 else 4)
                def fixture(name,w,h,mode):
                    raw=bytearray(b"GBPC"+bytes((2,mode))+pack("<HH",w,h)+bytes((1,26,0,6)))
                    ppb=2 if mode==7 else 4
                    for y in range(h):
                        for x in range(0,w,ppb):
                            b=0
                            for i in range(ppb):
                                p=pen(x+i,y,mode)
                                if mode==1: b|=(p&1)<<(7-i)|(p>>1)<<(3-i)
                                else: b=(b<<(8//ppb))|p
                            raw.append(b)
                    (folder/name).write_bytes(raw)
                from agon_viewer_smoke import fitted
                def check(name,w,h,mode,level,sx=0,sy=0,win=None):
                    # Each picture opens in a window fitted to it at 1:1 (#512);
                    # zoom and scrolling then happen inside that window.
                    x,y,ww,wh,_=win or fitted(w,h,False)
                    scale=2**(level-1)
                    view_h=wh-33
                    rows=int(h*scale+.5)
                    view_w=ww-3-(3 if rows>view_h else 0)
                    left=(x+ww-1-view_w)*4
                    dh=min(view_h,rows)
                    dw=min(view_w*4,int(w*scale+.5))
                    def matches(s):
                        if not label_matches(s,font,(x+1)*4,y+3,name,True): return False
                        crop=s.resize((320,240),Image.Resampling.NEAREST).crop((left,y+15,left+dw,y+15+dh))
                        colors={0:(0,0,170),1:(255,255,255),2:(0,0,0),3:(255,0,0)}
                        data=crop.load()
                        for i in range(dw*dh):
                            rgb=data[i%dw,i//dw]
                            p=pen(sx+int((i%dw)/scale),sy+int((i//dw)/scale),mode)
                            if colors.setdefault(p,rgb)!=rgb: return False
                        return len(set(colors.values()))>=(8 if mode==7 else 4)
                    wait_for(matches,f"Viewer: {name} at zoom {scale}, source ({sx},{sy})",35)
                def to(x,y):
                    at(x-x%8,y-y%8)
                    for _ in range(x%8): tap_arrow("Right")
                    for _ in range(y%8): tap_arrow("Down")
                fixture("A.PIC",113,77,1); fixture("B.PIC",273,510,7); fixture("C.PIC",59,15,6)
                (folder/"BAD.PIC").write_bytes((folder/"B.PIC").read_bytes()[:2000])
                ax,ay,aw,ah,_=a=fitted(113,77,False)
                key("f"); title("SD:"); at(64,40); double_click(); title("SD:/AAA")
                at(144,40); double_click()
                at(48,0); check("A.PIC",113,77,1,1)
                key("minus"); check("A.PIC",113,77,1,0)
                key("equal"); key("equal"); check("A.PIC",113,77,1,2)
                zoom_x,zoom_y=ax+aw-14,ay+ah-17
                to((zoom_x+5)*4+8,zoom_y+8); key("space"); check("A.PIC",113,77,1,3)
                to((zoom_x-2)*4,zoom_y+7); key("space")  # last column of the horizontal track
                to((ax+1)*4+4,ay+15+(ah-33)-1); key("space"); at(48,0)  # last line of the left track
                a_end=(113-(aw-6),77-((ah-33+3)>>2))     # both scrolled to their ends at 4x
                check("A.PIC",113,77,1,3,*a_end)
                bx,by,bw,bh,_=fitted(273,510,False)
                key("ctrl+w"); title("SD:/AAA"); at(224,40); key("space"); key("i")
                to((bx+1)*4+4,by+15+(bh-33)-1); key("space"); at(48,0)
                check("B.PIC",273,510,7,1,0,510-(bh-33))
                key("Escape"); title("SD:/AAA"); key("ctrl+w")
                check("A.PIC",113,77,1,3,*a_end)
                key("space"); key("1"); pick_row(" C.PIC")
                c_win=fitted(59,15,False,(ax,ay))
                check("C.PIC",59,15,6,1,win=c_win)
                key("space"); key("1"); pick_row(" BAD.PIC")
                filename((c_win[0]+2)*4,c_win[1]+15,"Invalid picture")
                key("space"); key("1"); pick_row(" A.PIC"); check("A.PIC",113,77,1,1)
                key("Escape"); title("SD:/AAA"); key("Escape")
                for p in folder.iterdir(): p.unlink()
                folder.rmdir(); at(16,16); same_screen(desktop)
                print("Agon Viewer: fitted 1:1 windows, four zoom levels, clipped scrolling, two windows and GBPC 1/6/7 OK",flush=True)
            if os.environ.get("AGON_VIEWER_ONLY"):
                viewer()
                return
            def xaos_picture(step,timeout=90):
                expected=xaos_pixels(step)
                wait_for(lambda s:s.resize((320,240),Image.Resampling.NEAREST)
                         .crop((144,111,224,167)).tobytes()==expected,
                         f"XAOS output differs from reference at step {step}",timeout)
            def open_xaos():
                # ICONED and SHELL occupy visible cells; XAOS is on the next
                # row, after SNDTEST and VIEWER.
                filename(200,152,"SHELL.APP")
                at(40,176); key("space"); filename(200,152,"XAOS.APP")
                at(224,128); double_click()
                at(64,128)  # keep the pointer sprite off the rendered picture
            def xaos_files():
                def action(n):
                    key("space"); label(44,58,"Export PIC"); key(str(n))
                def name_file(n,name):
                    action(n); label(56,41,"Save in folder"); key("Return")
                    label(80,85,"Save as:" if n==4 else "Export PIC as:")
                    run("xdotool","type","--delay","100",name); key("Return")
                bad=sd/"BAD.TXT"; bad.write_bytes(b"XAOS\n-2048\n0\n32768\n")
                view=sd/"VIEW.TXT"; exported=sd/"FRACTAL.PIC"
                key("f"); title("SD:")
                at(64,40); double_click(); title("SD:/GBENCH")
                open_xaos()
                wait_for(lambda s:label_matches(s,font,144,99,"XAOS",True),"no XAOS window")
                key("ctrl+w"); title("SD:/GBENCH"); key("v"); key("v"); key("ctrl+w")
                xaos_picture(160)
                assert not label_matches(screen(),font,200,0,"Task ")
                key("equal"); at(48,0); xaos_picture(80)
                name_file(4,"VIEW")
                wait_for(lambda _:view.exists() and view.read_bytes()==b"XAOS\n-2048\n0\n80\n",
                         "incorrect saved fractal definition")
                name_file(5,"FRACTAL")
                wait_for(lambda _:exported.exists(),"no exported picture")
                raw=exported.read_bytes()
                assert raw[:14]==b"GBPC"+bytes((2,1,80,0,56,0,1,26,0,6)) and len(raw)==1134
                name_file(5,"FRACTAL"); label(56,87,"Choose an unused"); key("Return")
                action(1); xaos_picture(160)
                action(2); pick_row(" VIEW.TXT"); xaos_picture(80)
                action(2); pick_row(" BAD.TXT"); label(56,87,"Invalid document")
                key("Return"); xaos_picture(80)
                key("equal"); action(3)
                wait_for(lambda _:view.read_bytes()==b"XAOS\n-2048\n0\n40\n",
                         "Save did not preserve the reopened view's path")
                assert exported.read_bytes()==raw and bad.read_bytes().endswith(b"32768\n")
                key("Escape"); title("SD:/GBENCH"); at(64,40); double_click(); title("SD:")
                def exported_cell(s):
                    return next(((x,y) for y in (64,108,152) for x in (48,124,200)
                                 if label_matches(s,font,x,y,"FRACTAL.PIC",blue=True)),None)
                x,y=exported_cell(wait_for(exported_cell,"export missing from Files"))
                at(x+16,y-24); double_click()
                wait_for(lambda s:label_matches(s,font,40,20,"FRACTAL.PIC",True) and
                         preview_matches(s,raw,(x+16,y-24),(44,32,80,56)), "exported PIC did not reopen in Viewer")
                # Decode all packed pixels, independently from the preview renderer.
                rgb=((0,0,170),(255,255,255),(0,0,0),(255,0,0))
                assert bytes(c for b in raw[14:] for i in (3,2,1,0)
                             for c in rgb[((b>>(4+i))&1)|(((b>>i)&1)<<1)])==xaos_pixels(80)
                key("Escape"); title("SD:"); key("Escape")
                bad.unlink(); view.unlink(); exported.unlink()
                at(16,16); same_screen(desktop)
                print("Agon XAOS: normal card, zoom, definition round trip, invalid Open, PIC export and preview OK",flush=True)
            if os.environ.get("AGON_XAOS_FILES_ONLY"):
                xaos_files()
                return
            def xaos():
                # Booted desktop, pointer at 16,16. The real diagnostic guest
                # is opened through Files and is not auto-started by the card.
                key("f"); title("SD:")
                move_keys("Right",6); move_keys("Down",3); double_click()
                title("SD:/GBENCH"); open_xaos()
                def window():
                    wait_for(lambda s:label_matches(s,font,144,99,"XAOS",True),"no XAOS window")
                def complete():
                    return lambda s:label_matches(s,font,200,0,"Task 0038")
                window()
                key("ctrl+w"); title("SD:/GBENCH")
                shot=wait_for(lambda s:label_matches(s,font,200,0,"Task ") and
                              not complete()(s),"no partial background render")
                region=lambda s:s.resize((320,240),Image.Resampling.NEAREST).crop((230,0,254,8)).tobytes()
                first=region(shot)
                key("v")
                wait_for(lambda s:region(s)!=first and label_matches(s,font,36,19,"SD:/GBENCH",True),
                         "render did not advance while Files had focus")
                key("v")
                wait_for(complete(),"background render did not finish",90)
                key("ctrl+w"); window(); xaos_picture(160)
                key("equal"); xaos_picture(80)
                key("r")
                wait_for(lambda s:label_matches(s,font,200,0,"Task ") and not complete()(s),
                         "reset did not start a new job")
                key("Escape"); label(116,92,"Save"); key("2"); title("SD:/GBENCH")
                wait_for(lambda s:not label_matches(s,font,200,0,"Task "),"worker survived close")
                open_xaos(); window()
                wait_for(complete(),"reopened XAOS did not complete",90); xaos_picture(160)
                key("Escape"); title("SD:/GBENCH"); key("Escape"); key("Escape")
                time.sleep(.5); launch(); wait_wallpaper()
                print("Agon XAOS: background rows, exact home/zoom pixels, cancel, reopen and MOS relaunch OK",flush=True)
            if os.environ.get("AGON_XAOS_ONLY"):
                xaos()
                return
            def xaos_busy():
                key("f"); title("SD:")
                at(216,40); double_click(); filename(164,116,"Worker never yields")
                key("ctrl+w"); title("SD:"); at(64,40); double_click(); title("SD:/GBENCH")
                open_xaos()
                wait_for(lambda s:label_matches(s,font,144,99,"XAOS",True),"no fallback XAOS")
                xaos_picture(160,120)
                key("Escape"); title("SD:/GBENCH")
                label(200,0,"Task ")  # closing XAOS must not release another guest's vector
                key("ctrl+w"); filename(164,116,"Worker never yields")
                key("Escape"); title("SD:/GBENCH"); key("Escape"); key("Escape")
                time.sleep(.5); launch(); wait_wallpaper()
                print("Agon XAOS: completed with a busy timer and preserved its owner",flush=True)
            if os.environ.get("AGON_TASK_ONLY"):
                note=sd/"NOTES.TXT"
                note.write_bytes(b"Testing")
                for attempt in range(2):
                    key("f"); title("SD:")
                    filename(200,64,"TASKDEMO.APP")
                    move_keys("Right",25); move_keys("Down",3); double_click()
                    filename(164,116,"Worker never yields")
                    key("ctrl+w"); title("SD:")
                    move_keys("Left",19); move_keys("Down",6); double_click()
                    filename(16,30,"Testing")
                    label(200,0,"Task ")
                    def counter(s):
                        return s.crop((230*s.width//320,0,254*s.width//320,8*s.height//240)).tobytes()
                    first=counter(screen())
                    run("xdotool","type","--delay","100"," background")
                    filename(16,30,"Testing background")
                    wait_for(lambda s: label_matches(s,font,200,0,"Task ") and counter(s)!=first,
                             "timer did not preempt the worker while editing")
                    key("ctrl+w"); filename(164,116,"Worker never yields"); key("Escape")
                    filename(16,30,"Testing background")
                    wait_for(lambda s:not label_matches(s,font,200,0,"Task "),"task status not removed")
                    key("Escape"); label(116,92,"Save"); key("2"); title("SD:")
                    key("Escape"); key("Escape"); time.sleep(.5)
                    if attempt==0:
                        launch(); wait_wallpaper()
                print("Agon diagnostic: timer-preempted worker, foreground editing, stop, MOS relaunch OK")
                launch(); wait_wallpaper(); xaos_busy(); xaos()
                return
            def file_writes():
                src=sd/"AAA"; src.mkdir()
                payload=bytes(range(256))*512
                (src/"SAMPLE.TXT").write_bytes(payload)
                (src/"ZERO.TXT").touch()
                dst=sd/"BBB"
                # Pointer starts at (16,16); both views retain their scroll
                # and path when focus is cycled or the other view mutates.
                key("f"); title("SD:")
                key("o")
                def second(path):
                    wait_for(lambda s:label_matches(s,font,48,27,"SD:"+path,True),
                             f"second Files should be in {path}")
                second("")
                key("n"); label(80,85,"New folder name")
                run("xdotool","type","--delay","100","BBB"); key("Return")
                wait_for(lambda _:dst.is_dir(),"New folder did not create BBB")
                filename(136,72,"BBB"); key("Escape")
                filename(124,64,"BBB")  # closing must not restore a stale root
                move_keys("Right",6); move_keys("Down",3); double_click()
                title("SD:/AAA"); filename(124,64,"SAMPLE.TXT")
                move_keys("Right",10); key("space"); key("c")
                key("m"); label(44,10,"New window"); key("1")
                second("")
                filename(136,72,"BBB"); double_click(); second("/BBB")
                stage=dst/"GBCOPY.TMP"
                stage.write_bytes(b"unrelated")
                key("p"); label(56,87,"Cannot create copy temp file"); key("Return")
                assert stage.read_bytes()==b"unrelated"
                stage.unlink()
                key("p")
                copied=dst/"SAMPLE.TXT"
                wait_for(lambda _:copied.exists(),"Copy did not finish",25)
                assert copied.read_bytes()==payload and not stage.exists()
                filename(136,72,"SAMPLE.TXT")
                key("p"); label(56,87,"Destination not free"); key("Return")
                key("space"); key("r"); label(80,85,"Rename to")
                run("xdotool","type","--delay","100","SECOND.TXT"); key("Return")
                filename(136,72,"SECOND.TXT")
                assert (dst/"SECOND.TXT").read_bytes()==payload and not copied.exists()
                key("p")
                wait_for(lambda _:stage.exists() and stage.stat().st_size>0,
                         "no partial copy to cancel")
                key("Escape")
                wait_for(lambda _:not stage.exists(),"cancel leaked a partial file")
                assert not copied.exists() and (src/"SAMPLE.TXT").read_bytes()==payload
                second("/BBB"); key("ctrl+w"); title("SD:/AAA")
                move_keys("Right",10); key("space"); key("c")
                key("ctrl+w"); second("/BBB"); key("p")
                wait_for(lambda _:(dst/"ZERO.TXT").exists(),"empty file did not copy")
                assert not (dst/"ZERO.TXT").read_bytes()
                key("Escape"); title("SD:/AAA"); key("Escape")
                move_keys("Left",40); move_keys("Up",30)
                move_keys("Right",2); move_keys("Down",2)
                same_screen(desktop)
                shutil.rmtree(src); shutil.rmtree(dst)
            if os.environ.get("AGON_FILES_ONLY"):
                file_writes()
                print("Agon Files: two directories, mkdir, rename, copy, collision, cancel and empty file OK")
                return
            def documents():
                # This is the emulator's private SD copy. Start with a real
                # file and inspect the resulting bytes from outside the guest.
                source=sd/"NOTES.TXT"
                source.write_bytes(b"Board note")
                def note_title(name):
                    wait_for(lambda s: label_matches(s,font,12,17,name,True),
                             f"Notepad title did not update to {name!r}")
                def file_action(n):
                    key("shift+space"); label(44,58,"Exit"); key(str(n))
                key("f")
                title("SD:")
                filename(200,64,"NOTES.TXT")
                move_keys("Right",25)
                move_keys("Down",3)
                double_click()
                filename(16,30,"Board note")
                run("xdotool","type","--delay","110","sx")
                filename(16,30,"Board notesx")
                key("BackSpace")
                filename(16,30,"Board notes")
                # Exposed right edge of Files. Raise it, then re-focus the
                # exposed left edge of Notepad without losing its unsaved edit.
                move_keys("Right",8)
                key("shift+space")
                title("SD:")
                move_keys("Left",35)
                move_keys("Right",2)
                key("space")
                filename(16,30,"Board notes")
                move_keys("Up",6)
                move_keys("Right",4)  # x48: File
                # A stationary pointer over File must not turn typed spaces
                # into clicks. Conversely Shift+Space must open that menu.
                key("space"); key("space"); key("x")
                edited="Board notes  x"
                filename(16,30,edited)
                key("shift+space")
                label(44,46,"Save As")
                key("4")
                label(56,41,"Save in folder"); key("Return")
                label(80,85,"Save as:")
                run("xdotool","type","--delay","110","COPY.TXT")
                label(88,99,"COPY.TXT")
                key("Return")
                dest=sd/"COPY.TXT"
                try:
                    wait_for(lambda _: dest.exists() and dest.read_bytes()==edited.encode(),
                             "Save As did not write the edited file")
                except AssertionError:
                    print("Scratch card after Save As:",[(p.name,p.stat().st_size)
                          for p in sd.iterdir() if p.is_file()],flush=True)
                    raise
                assert source.read_bytes()==b"Board note"
                note_title("COPY.TXT")
                def save():
                    key("shift+space"); label(44,46,"Save As"); key("3")
                run("xdotool","type","--delay","110","2")
                filename(16,30,edited+"2")
                backup=sd/"GBSAVE.BAK"
                backup.write_bytes(b"keep recovery")
                save()
                label(56,87,"Not saved")
                assert dest.read_bytes()==edited.encode() and backup.read_bytes()==b"keep recovery"
                key("Return"); backup.unlink()
                save()
                wait_for(lambda _:dest.read_bytes()==(edited+"2").encode(),"overwrite did not persist")
                assert not backup.exists() and not (sd/"GBSAVE.TMP").exists()
                key("ctrl+w")
                title("SD:")
                at(144,40); double_click(); title("SD:/PICS")
                key("space"); key("q")
                picture=(sd/"PICS/1984.PIC").read_bytes()
                move_keys("Up",8)  # keep the pointer outside the pixel comparison
                wait_for(lambda s: label_matches(s,font,40,20,"1984.PIC",True)
                         and preview_matches(s,picture,(-8,-8)),
                         "could not open a third guest")
                key("ctrl+w")
                filename(16,30,edited+"2")
                key("Escape")
                wait_for(lambda s: label_matches(s,font,40,20,"1984.PIC",True),
                         "closing Notepad did not restore the picture")
                key("Escape"); title("SD:/PICS"); key("Escape")
                # Go all the way back to MOS. Neither the guest page nor a
                # File Manager directory cache can supply this second read.
                key("Escape"); time.sleep(.5); launch(); wait_wallpaper()
                # Closing the first guest (slot 0) must leave the keyboard
                # queue on for the rest of the session: no restart below.
                key("f"); title("SD:"); key("Escape"); wait_wallpaper()
                key("f"); title("SD:"); filename(200,64,"COPY.TXT")
                at(224,40); double_click(); filename(16,30,edited+"2")
                # File > New then plain Save: check the new name on the
                # still-focused window, before any focus change or reopen.
                at(48,0); filename(16,30,edited+"2")
                key("shift+space"); label(44,46,"Save As")
                move_keys("Down",2); key("space")  # ordinary click in the open menu: New
                move_keys("Up",2)  # move the pointer sprite off the title glyphs
                note_title("UNTITLED")
                run("xdotool","type","--delay","110","two words")
                filename(16,30,"two words")
                save()
                label(56,41,"Save in folder"); pick_row("[GBENCH]")
                label(56,54,"/GBENCH"); key("Return")
                label(80,85,"Save as:")
                run("xdotool","type","--delay","110","NEW.TXT"); key("Return")
                note_title("NEW.TXT")
                new=sd/"GBENCH/NEW.TXT"
                assert new.read_bytes()==b"two words" and not (sd/"NEW.TXT").exists()
                file_action(2); label(56,54,"/GBENCH"); key("BackSpace")
                pick_row(" COPY.TXT"); note_title("COPY.TXT"); filename(16,30,edited+"2")
                # Cancel Save As at its name prompt, then type at once (no
                # delay): the key must reach the document and mark it unsaved,
                # and Save must write COPY.TXT where it is, not in /GBENCH.
                saveas_target=sd/"GBENCH/COPY.TXT"
                file_action(4); pick_row("[GBENCH]"); key("Return")
                label(80,85,"Save as:"); burst("Escape","x")
                wait_for(lambda s: label_matches(s,font,16,30,"x"+edited,blue=True),
                         "the key typed after cancelling Save As did not reach the document")
                assert not saveas_target.exists(), "cancelled Save As created GBENCH/COPY.TXT"
                def exit_prompt():
                    file_action(5)
                    shown=wait_for(lambda s: label_matches(s,font,116,92,"Save")
                                   or label_matches(s,font,116,92,"Exit program"),
                                   "File > Exit opened no prompt")
                    assert label_matches(shown,font,116,92,"Save"), \
                        "File > Exit offers no Save: the edit is not marked unsaved"
                exit_prompt(); key("3")  # Cancel
                filename(16,30,"x"+edited)
                # A key typed straight after a dialog is real typing: in three
                # more rounds, cancel File > Exit and type at once.
                lead="x"
                for c in "yzw":
                    exit_prompt(); burst("3",c)
                    lead+=c
                    wait_for(lambda s: label_matches(s,font,16,30,lead+edited,blue=True),
                             f"{c!r} typed straight after cancelling File > Exit did not reach the document")
                # Shift+Space straight after a dialog is still a click, though
                # both keys are up before it's processed: it opens File.
                exit_prompt(); burst("3","shift+space")
                wait_for(lambda s: label_matches(s,font,44,46,"Save As"),
                         "Shift+Space typed straight after cancelling File > Exit did not open the File menu")
                key("Escape"); filename(16,30,lead+edited)
                backup.write_bytes(b"keep recovery")
                exit_prompt(); key("1")
                label(56,87,"Not saved"); key("Return"); filename(16,30,lead+edited)
                assert dest.read_bytes()==(edited+"2").encode()
                assert backup.read_bytes()==b"keep recovery"
                backup.unlink()
                exit_prompt(); key("1")
                title("SD:")
                assert dest.read_bytes()==(lead+edited+"2").encode(), \
                    f"Save wrote {dest.read_bytes()!r}, not the edit"
                assert not saveas_target.exists(), "Save after a cancelled Save As wrote GBENCH/COPY.TXT"
                assert new.read_bytes()==b"two words"
                at(224,40); double_click(); filename(16,30,lead+edited)
                at(48,0); file_action(5); label(116,92,"Exit program")
                burst("2","z")           # opened from Files: the caret is at the end
                wait_for(lambda s: label_matches(s,font,16,30,lead+edited+"2z",blue=True),
                         "the key typed after cancelling a clean File > Exit did not reach the document")
                exit_prompt(); key("2")  # Discard
                title("SD:"); assert dest.read_bytes()==(lead+edited+"2").encode()
                key("Escape")
                source.unlink(); dest.unlink(); new.unlink()
                at(16,16)
                same_screen(desktop)
            if os.environ.get("AGON_DOCUMENT_ONLY"):
                documents()
                print("Agon Notepad: three-window focus, safe save/overwrite, cancelled Save As, "
                      "keys and Shift+Space typed straight after six dialogs, Files closed and reopened, "
                      "and reopen from MOS OK")
                return
            def accessories():
                capture=os.environ.get("AGON_CAPTURE_DIR")
                if capture: Path(capture).mkdir(parents=True,exist_ok=True)
                def menu_roundtrip():
                    # Compare at the same pointer position over both the bare
                    # desktop and a guest. Clock must not paint to its left.
                    move_keys("Up",2)
                    before=wait_for(lambda s: pointer_at(s,16,0), "pointer not on System")
                    for dismiss in ("Escape", "t", "Escape"):
                        key("space")
                        label(4,34,"Activate screensaver")
                        key(dismiss)
                        if dismiss=="t":
                            label_clock=lambda s: label_matches(s,font,100,23,"Clock",True)
                            left=(0,8*before.height//240,96*before.width//320,142*before.height//240)
                            wait_for(lambda s: label_clock(s) and s.crop(left)==before.crop(left),
                                     "opening Clock damaged pixels to its left")
                            key("Escape")
                        same_screen(before)
                    move_keys("Down",2)
                menu_roundtrip()
                # Wake Squares from the desktop twice. F must not open Files;
                # an arrow is pointer motion, so undo its nudge for comparison.
                for wake in ("f", "Right"):
                    key("v")
                    wait_for(lambda s: not label_matches(s,font,40,0,"System"),
                             "desktop saver did not take over")
                    if wake == "Right":
                        tap_arrow("Right")
                        wait_for(lambda s: pointer_at(s,17,16), "arrow did not wake the pointer")
                        tap_arrow("Left")
                    else:
                        key(wake)
                    same_screen(desktop)
                # The System menu also works over a guest, and waking a saver
                # must consume the event instead of closing that guest.
                key("f")
                title("SD:")
                manager=wait_for(lambda s: any(label_matches(s,font,x,y,"GEOBENCH.BIN",blue=True)
                                 for x,y in ((200,64),(48,108))), "File Manager did not finish drawing")
                menu_roundtrip()
                move_keys("Up",2)
                key("space")
                label(4,34,"Activate screensaver")
                move_keys("Down",5)
                key("space")
                wait_for(lambda s: not label_matches(s,font,40,0,"File"),
                         "System menu did not start Squares over Files")
                time.sleep(.4)
                key("Escape")  # must not close the underlying File Manager
                title("SD:")
                move_keys("Up",3)
                same_screen(manager)
                move_keys("Up",2)
                key("space")
                label(4,10,"Settings")
                move_keys("Down",2)
                key("space")
                settings = wait_for(lambda s: label_matches(s,font,64,40,"Settings",True) and
                                    label_matches(s,font,196,128,"Cancel"),
                                    "Settings did not open")
                if capture: settings.save(Path(capture,"agon-settings.png"))
                key("p")
                wait_for(lambda s: not label_matches(s,font,64,40,"Settings",True) and
                         not label_matches(s,font,40,0,"File"), "Squares did not start")
                time.sleep(.25)
                squares=screen()
                wait_for(lambda s: s.tobytes()!=squares.tobytes(), "Squares did not animate")
                key("z")
                same_screen(settings)
                move_keys("Right",18)
                move_keys("Down",6)   # x160, y64: Squares -> Blank
                key("space")
                move_keys("Down",2)   # y80: 2 min -> 5 min -> Off -> 15 seconds
                for _ in range(3):
                    key("space")
                    time.sleep(.15)
                move_keys("Down",2)   # y96: seconds hand on
                key("space")
                move_keys("Left",18)
                label(156,57,"Blank")
                label(156,75,"15 seconds")
                label(156,93,"On")
                # A failed write (e.g. write-protected SD) must not report
                # success or throw away the pending edits.
                blocked = sd/"GBENCH/AGON.CFG"
                blocked.mkdir()
                key("Return")
                label(68,145,"Cannot write AGON.CFG")
                blocked.rmdir()
                key("Return")
                wait_for(lambda s: not label_matches(s,font,64,40,"Settings",True) and
                         label_matches(s,font,36,19,"SD:",True), "Settings did not save and close")
                config=next(p for p in (sd/"GBENCH").iterdir() if p.name.upper()=="AGON.CFG")
                assert config.read_bytes()==b"GBA1\x01\x01\x01\xa4", "wrong MOS preference record"
                wait_for(lambda s: s.getextrema()==((0,0),)*3,
                         "idle timeout did not start Blank over File Manager", timeout=21)
                key("Escape")
                title("SD:")
                key("Escape")
                key("Escape")
                time.sleep(.5)
                launch()
                wait_wallpaper()
                key("s")
                label(156,57,"Blank")
                label(156,75,"15 seconds")
                label(156,93,"On")
                key("Escape")
                key("t")
                clock=wait_for(lambda s: label_matches(s,font,100,23,"Clock",True) and
                               label_matches(s,font,140,126,":",blue=True), "no analog clock/RTC")
                if capture: clock.save(Path(capture,"agon-clock.png"))
                def digital(s):
                    return s.crop((128*s.width//320,126*s.height//240,
                                   176*s.width//320,134*s.height//240)).tobytes()
                wait_for(lambda s: digital(s)!=digital(clock), "clock did not tick while idle")
                key("Escape")
                key("Escape")

            if os.environ.get("AGON_SYSTEM_ONLY"):
                accessories()
                print("Agon System menu, Settings, RTC and screensavers OK")
                return
            xaos_files()
            viewer()
            file_writes()
            documents()
            tap_arrow("Right")
            wait_for(lambda s: pointer_at(s,17,16), "Right tap was not one pixel")
            tap_arrow("Left")
            same_screen(desktop)
            run("xdotool", "keydown", "Right")
            run("xdotool", "keydown", "Down")
            try:
                wait_for(lambda s: any(pointer_at(s,x,y) for x in range(19,72)
                                       for y in range(x-3,x+4)), "held arrows did not move diagonally")
            finally:
                run("xdotool", "keyup", "Right", "Down")
            time.sleep(.12)
            stopped = screen()
            time.sleep(.2)
            assert screen().tobytes() == stopped.tobytes(), "pointer moved after release"
            move_keys("Left", 10)
            move_keys("Up", 10)
            move_keys("Right", 2)
            move_keys("Down", 2)
            same_screen(desktop)
            key("c")
            calculator("0")
            # Move the pointer from (16,16) to the 7 key; holding Space must
            # produce one ordinary GB_MSG_CLICK, even past keyboard repeat.
            move_keys("Right", 12)
            move_keys("Down", 10)
            run("xdotool", "keydown", "space")
            time.sleep(1.3)
            run("xdotool", "keyup", "space")
            calculator("7")
            move_keys("Left", 12)
            move_keys("Up", 10)
            key("c")
            calculator("0")
            run("xdotool", "type", "--delay", "100", "6x7=")
            calculator("42")
            key("Escape")
            same_screen(desktop)
            # Move from the title, then shrink from the lower-right grip.
            # The SD artwork and uncovered wallpaper must survive both.
            move_keys("Right", 6)
            card_icon = icon(13, 8, 16)
            if os.environ.get("AGON_CAPTURE_DIR"):
                folder = Path(os.environ["AGON_CAPTURE_DIR"])
                folder.mkdir(parents=True, exist_ok=True)
                card_icon.save(folder / "agon-desktop.png")
            key("f")
            title("SD:")
            drag(2,2)
            wait_for(lambda s: label_matches(s,font,52,35,"SD:",True),
                     "File Manager title did not move")
            filename(64,80,"GBENCH")
            move_keys("Right",27)
            move_keys("Down",20)
            for _ in range(3):
                tap_arrow("Down")
            drag(-6,-3)
            wait_for(lambda s: close_matches(s,sd,244,35),
                     "File Manager did not resize")
            def exposed(s):
                area = (260*s.width//320, 60*s.height//240,
                        304*s.width//320, 200*s.height//240)
                return s.crop(area).tobytes() == desktop.crop(area).tobytes()
            wait_for(exposed, "resizing left window pixels on the desktop")
            key("Escape")
            move_keys("Left",40)
            move_keys("Up",30)
            move_keys("Right",2)
            move_keys("Down",2)
            same_screen(desktop)
            key("f")
            title("SD:")
            icon(8, 68, 31)  # first sorted directory: GBENCH
            move_keys("Right", 6)
            move_keys("Down", 3)
            double_click()
            title("SD:/GBENCH")
            icon(20, 144, 31)
            filename(200, 152, "SHELL.APP")
            # These draws are submitted consecutively. Check the whole set in
            # one frame, not just the last glyph to reach the display.
            def folder_frame(s):
                return (label_matches(s,font,36,19,"SD:/GBENCH",True)
                        and label_matches(s,font,68,0,"View")
                        and close_matches(s,sd,276,19)
                        and all(label_matches(s, font, x, y, name, blue=True)
                                for x, y, name in ((124, 64, "CALC.APP"),
                                                   (200, 64, "FILEMGR.APP"),
                                                   (48, 108, "FORMREF.APP"),
                                                   (124, 108, "ICONED.APP"),
                                                   (200, 108, "MAHJONG.APP"),
                                                   (48, 152, "NOTEPAD.APP"),
                                                   (124, 152, "PICVIEW.APP"),
                                                   (200, 152, "SHELL.APP"))))
            wait_for(folder_frame, "corrupt File Manager title, controls or directory labels")
            capture = os.environ.get("AGON_CAPTURE_DIR")
            if capture:
                folder = Path(capture)
                folder.mkdir(parents=True, exist_ok=True)
                screen().save(folder / "agon-file-manager.png")
            move_keys("Right", 10)
            double_click()
            wait_for(lambda s: label_matches(s, font, 100, 27, "Calculator", True),
                     "File Manager did not launch Calculator")
            move_keys("Up", 3)  # keep the sprite off the display being compared
            calculator("0")
            run("xdotool", "type", "--delay", "100", "6x7=")
            calculator("42")
            key("Escape")
            title("SD:/GBENCH")
            at(72,0); key("space"); label(72,22,"List"); key("2")
            icon(20, 48, 49, half=True)
            at(16,16)
            key("Escape")
            same_screen(desktop)
            manager = sd / "GBENCH/FILEMGR.APP"
            manager_bytes = manager.read_bytes()
            manager.write_bytes(manager_bytes[:-1])
            key("f")
            wait_for(error_footer, "missing File Manager error")
            manager.write_bytes(manager_bytes)
            key("f")
            title("SD:")
            move_keys("Right", 16)
            move_keys("Down", 3)
            double_click()
            title("SD:/PICS")
            filename(124, 64, "1984.PIC")
            def preview(name, mouse):
                raw = (sd / "PICS" / name).read_bytes()
                key("space")
                if name == "1984.PIC":
                    key("m"); label(44,70,"Quick preview"); key("6")
                else:
                    key("q")
                shot = wait_for(lambda s: label_matches(s, font, 40, 20, name, True)
                                and preview_matches(s, raw, mouse),
                                f"preview differs for {name}", timeout=30)
                if capture:
                    shot.save(Path(capture, f"preview-{name}.png"))
                if name == "1984.PIC":
                    # Moving must reuse the bitmap even without the source file.
                    path = sd / "PICS" / name
                    path.unlink()
                    move_keys("Up",2)
                    drag(2,2)
                    wait_for(lambda s: preview_matches(s,raw,(160,40),(56,50,240,144)),
                             "moving the preview lost its bitmap")
                    path.write_bytes(raw)
                    move_keys("Right",17)
                    move_keys("Down",19)
                    drag(-4,-2)
                    wait_for(lambda s: preview_matches(s,raw,(264,176),(56,50,208,128)),
                             "resizing did not refit the picture", timeout=30)
                    move_keys("Left",15)
                    move_keys("Up",17)
                key("Escape")
                title("SD:/PICS")

            preview("1984.PIC", (144,40))
            move_keys("Left", 10)
            move_keys("Down", 6)
            preview("46416.PIC", (64,88))
            move_keys("Right", 20)
            move_keys("Up", 6)
            damaged = sd / "PICS/464.PIC"
            original = damaged.read_bytes()
            damaged.write_bytes(original[:1000])
            key("space"); key("q")
            filename(48, 45, "Invalid or unsupported")  # sprite covers the end
            key("Escape")
            title("SD:/PICS")
            # Odd width and nonzero padding in Mode 6: neither the padding
            # nor the previous (failed) upload may leak into the bitmap.
            damaged.write_bytes(b"GBPC" + bytes((2,6,5,0,3,0,1,26,0,6,
                                                 0x1b,0x3f,0x6c,0x7f,0xb1,0xbf)))
            preview("464.PIC", (224,40))
            damaged.write_bytes(original)
            move_keys("Left", 10)
            move_keys("Left", 13)
            move_keys("Down", 17)
            key("space")  # down arrow on the shared scrollbar
            filename(48, 64, "46416.PIC")
            filename(200, 152, "POLYMAR.PIC")  # last cell has finished painting
            key("v")
            filename(84, 54, "1984.PIC")
            move_keys("Right", 6)
            move_keys("Up", 18)
            double_click()  # ".."
            filename(84, 72, "GEOBENCH.BIN")  # pointer covers first row
            move_keys("Left", 9)
            move_keys("Up", 2)
            key("Escape")
            same_screen(desktop)
            key("b")  # compact long-name browser remains separately accessible
            select("GBENCH")
            key("Return")
            label(44, 35, "/GBENCH")
            select("CALC.APP")
            key("Return")
            calculator("0")
            run("xdotool", "type", "--delay", "100", "6x7=")
            calculator("42")
            key("Escape")
            label(44, 35, "/GBENCH")
            wait_for(lambda s: any(label_matches(s, font, 44, 53+r*11, "CALC.APP", True)
                                   for r in range(10)),
                     "Calculator selection was not restored")
            other = sd / "EXAMPLES"
            other.mkdir()
            (other / "CALC.APP").write_bytes(b"not Calculator")
            (other / "EMPTY").mkdir()
            many = other / "MANY"
            many.mkdir()
            for i in range(13):
                (many / f"ITEM{i:02}.TXT").touch()
            key("BackSpace")
            select("EXAMPLES")
            key("Return")
            select("EMPTY")
            key("Return")
            label(44, 169, "Empty directory")
            key("BackSpace")
            select("MANY")
            key("Return")
            label(44, 169, "More files below")
            for r in range(1, 11):
                key("plus")
                if r < 10:
                    wait_for(lambda s: s.getpixel((81*s.width//640,
                             (2*(52+11*r)+1)*s.height//480)) == (0, 0, 0),
                             f"+ did not select row {r+1}")
            label(44, 169, "Last page")
            key("Return")
            label(44, 169, "No application for this file")
            key("minus")
            label(44, 169, "More files below")
            key("BackSpace")
            select("CALC.APP")
            key("Return")
            label(44, 169, "CALC.APP missing or invalid")
            (other / "CALC.APP").write_bytes(calc)
            key("Return")
            calculator("0")
            key("Escape")
            label(44, 35, "/EXAMPLES")
            key("Escape")
            same_screen(desktop)
            # Erase, then redraw with the SD file missing: this requires the cached bitmap.
            logo.unlink()
            key("w")
            time.sleep(.3)
            hidden = screen()
            w, h = hidden.size
            region = hidden.crop((72*w//320, 32*h//240, 248*w//320, 208*h//240))
            assert region.getextrema() == ((0, 0), (0, 0), (170, 170)), "logo not erased"
            key("b")
            select("GBENCH")
            key("Escape")
            same_screen(hidden)
            key("c")
            calculator("0")
            key("Escape")
            same_screen(hidden)
            key("w")
            wait_wallpaper()

            # Refuse corrupt/unsupported executables without entering the last
            # app still in RAM. A valid replacement must work without rebooting.
            guest = sd / "GBENCH/CALC.APP"
            for payload in (None, calc[:-1], calc+b"!", bytes([calc[0] ^ 1])+calc[1:]):
                if payload is None:
                    guest.unlink()
                else:
                    guest.write_bytes(payload)
                key("c")
                wait_for(error_footer, "no guest load error")
                guest.write_bytes(calc)
                key("c")
                calculator("0")
                key("Escape")
                same_screen(desktop)
            key("Escape")
            time.sleep(.5)
            for fault, payload in (("missing", None), ("truncated", pic[:20])):
                if payload is not None:
                    logo.write_bytes(payload)
                launch()
                time.sleep(.5)
                if wallpaper_matches(screen(), pic):
                    raise AssertionError(f"display entered on {fault} file")
            logo.write_bytes(pic)
            launch()  # Also proves the prior invocations returned to a functioning MOS.
            wait_wallpaper()
            run("xdotool", "mousedown", "1")  # first physical input is a click
            time.sleep(.12)
            run("xdotool", "mouseup", "1")
            title("SD:")
            filename(48, 108, "GEOBENCH.BIN")
            move_keys("Right", 6)  # title bar, away from the window gadgets
            run("xdotool", "mousedown", "1", "sleep", ".15", "mousemove_relative",
                "--", "28", "16", "sleep", ".15", "mouseup", "1")
            wait_for(lambda s: any((x,y) != (36,19) and label_matches(
                        s,font,x,y,"SD:",True) for y in range(11,67)
                        for x in range(4,65,4)), "PS/2 mouse did not drag File Manager")
            key("Escape")
            move_keys("Left",40)
            move_keys("Up",30)
            move_keys("Right",2)
            move_keys("Down",2)
            same_screen(desktop)
            # SDL forwards these as relative PS/2 packets. Establish the
            # physical position, then use keyboard motion to reach the SD
            # target regardless of the host's mouse speed or starting point.
            run("xdotool", "mousemove_relative", "--", "24", "8")
            wait_for(lambda s: s.tobytes() != desktop.tobytes(),
                     "physical mouse motion did not move the pointer")
            move_keys("Left", 40)
            move_keys("Up", 25)
            move_keys("Right", 2)
            move_keys("Down", 2)
            same_screen(desktop)
            run("xdotool", "mousedown", "1")
            time.sleep(.12)
            run("xdotool", "mouseup", "1")
            title("SD:")
            filename(48, 108, "GEOBENCH.BIN")
            key("Escape")
            same_screen(desktop)
            accessories()
            print("Agon MOS: GBPC previews (modes 1/6/7) and short-read recovery, "
                  "external FILEMGR.APP, full/half IST icons, view, scrolling, child return, "
                  "SD card artwork, window drag/resize and bitmap restore, keyboard pointer, "
                  "held Space, PS/2 mouse, wallpaper, directories, paging, "
                  "unchanged CALC.APP (6 x 7 = 42), close, invalid-file recovery and relaunch OK")
        finally:
            if process.poll() is None:
                subprocess.run(["xdotool", "key", "Control_R+q"], check=False)
                try:
                    process.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    process.terminate()
                    process.wait(timeout=5)


if __name__ == "__main__":
    smoke(Path(sys.argv[1]).resolve(), sys.argv[2:])
