"""Run inside the existing Fab harness, on its disposable card only."""
import os
from pathlib import Path
from PIL import Image
from agon_config import parse


def art_matches(im, asset, x, y, width, height):
    pens=((0,0,170),(255,255,255),(0,0,0),(255,0,0))
    for dy in range(height):
        for dx in range(width):
            b=asset[dy*(width//4)+dx//4]<<(dx%4)
            if im.getpixel((x+dx,y+dy))!=pens[((b>>7)&1)|((b>>2)&2)]: return False
    return True


def exit_to_mos(key,wait):
    import time
    key("Escape")
    def prompt(s):
        im=s.resize((320,240),Image.Resampling.NEAREST)
        return im.crop((0,40,320,240)).getbbox() is None and im.crop((0,0,30,40)).getbbox()
    wait(prompt,"desktop did not return to the MOS console",15)
    time.sleep(.25)


def variants(sd, launch, key, move, screen, wait, matches):
    """Boot a non-default card and check all three bitmap consumers independently."""
    from agon_config import config
    art=sd/"GBENCH"
    cfg=sd/"GEOBENCH.CFG"
    cfg.write_bytes(config(SAVERTIME="0",WALLPAPER="NONE",ICONS="REFINED",CURSOR="Pointer",
                           PAPER="Black",FONT="CLASSIC",PENS="2,15,0,10"))
    font=bytearray((art/"CLASSIC.FNT").read_bytes())
    for i,b in enumerate(font[16:],16):
        # Sample all eight columns into the six-pixel desktop cell.
        groups=((0,),(1,2),(3,),(4,),(5,6),(7,))
        font[i]=sum(128>>j for j,cols in enumerate(groups) if any(b&(128>>c) for c in cols))
    ist=(art/"REFINED.IST").read_bytes()
    entry=ist[16+4*13:20+4*13]
    off=int.from_bytes(entry[:2],"little")
    pens=((0,170,0),(255,255,255),(0,0,0),(0,255,0))
    expected=bytes(c for b in ist[off:off+entry[2]*entry[3]] for i in range(4)
                   for c in pens[(((b<<i)>>7)&1)|(((b<<i)>>2)&2)])
    spr=(art/"POINTER.SPR").read_bytes()
    launch(); wait(lambda s:matches(s,font,4,0,"512K"),"Classic font did not load")
    move("Right",6); move("Down",6)
    def changed(s):
        im=s.resize((320,240),Image.Resampling.NEAREST)
        if im.crop((8,16,8+entry[2]*4,16+entry[3])).tobytes()!=expected: return False
        for y in range(16):
            for x in range(16):
                b=y+(x//8)*16; mask=128>>(x%8)
                col=pens[1] if spr[2+b]&mask else pens[3] if spr[34+b]&mask else (0,0,0)
                if im.getpixel((64-spr[0]+x,64-spr[1]+y))!=col: return False
        return True
    wait(changed,"custom ink, icon set, paper or cursor hotspot differs",15)
    (art/"SQUARES.SAV").rename(art/"SQUARES.OFF")
    key("v"); wait(lambda s:s.getbbox() is None,"missing saver did not fall back to black",15)
    key("z"); wait(changed,"missing saver did not restore desktop and pointer",15)
    exit_to_mos(key,wait); (art/"SQUARES.OFF").rename(art/"SQUARES.SAV"); cfg.unlink()
    print("Agon: Classic font, Refined SD icon, four-pen theme, pointer hotspot and missing-saver fallback OK",flush=True)


def exercise(sd, launch, key, move, screen, wait, matches, font, double_click):
    (sd/"PICS/MYWALL.PIC").write_bytes((sd/"PICS/464.PIC").read_bytes())
    (sd/"DIRECT.SAV").write_bytes((sd/"GBENCH/ANT.SAV").read_bytes())
    names = ("Squares", "Blank", "Ant", "Cat Clock", "Deco", "Forest", "Fractalic",
             "Helix", "Henon", "Horizon", "Lightning", "Mountain", "Munch", "Pyro", "Quilt", "Rorschach",
             "Starfield", "Truchet", "XMatrix", "XRoach")
    for command, w, h in (("geobench",320,240),("gbvga",640,480)):
        pos=[16,16]
        def point(x,y):
            for i,target in enumerate((x,y)):
                delta=(target-pos[i])//8
                if delta: move((("Left","Right"),("Up","Down"))[i][delta>0],abs(delta))
                pos[i]=target
        def native(s):
            return s.resize((w,h),Image.Resampling.NEAREST)
        def text(s,x,y,value,inv=False):
            return matches(native(s).crop((x,y,x+320,y+240)),font,0,0,value,inv)
        def word(x,y,value,inv=False):
            return wait(lambda s:text(s,x,y,value,inv),f"{command}: missing {value}",20)
        def click(x,y):
            point(x,y); key("space")
        launch(command); word(40,0,"System")
        key("f"); word(36,19,"Disk C",True)
        wait(lambda s:matches(native(s).crop((200,64,520,304)),font,0,0,"DIRECT.SAV",False,True),
             "direct saver missing from the Files listing")
        point(216,40); double_click()
        wait(lambda s:not text(s,4,0,"512K"),"Files did not run the selected saver",15)
        key("z"); word(36,19,"Disk C",True)
        click(8,0); key("s"); word(64,40,"Settings",True)
        for i,name in enumerate(names):
            if i: click(240,64)
            word(156,57,name)
            if name in ("Mountain","Starfield","XMatrix"):
                click(160,160)   # Options
                word(68,58,{"Mountain":"Peaks","Starfield":"Stars","XMatrix":"Glyphs"}[name])
                click(240,64)
                word(156,57,{"Mountain":"16","Starfield":"72","XMatrix":"Kana"}[name])
                click(96,160); word(156,57,name)
            point(240,64)
            before=native(screen()).crop((0,8,w,h))
            key("p")
            wait(lambda s:not text(s,4,0,"512K"),f"{name} did not start",15)
            def visible(s):
                im=native(s)
                if text(s,64,40,"Settings",True) or text(s,4,0,"512K"): return False
                colors=im.getcolors(w*h)
                return colors==[(w*h,(0,0,0))] if name=="Blank" else len(colors)>1
            shot=wait(visible,f"{command}: {name} drew nothing",25)
            if capture:=os.environ.get("AGON_CAPTURE_DIR"):
                dest=Path(capture); dest.mkdir(exist_ok=True,parents=True)
                shot.save(dest/f"{command}-{name.replace(' ','')}.png")
            key("z"); word(156,57,name)
            wait(lambda s:native(s).crop((0,8,w,h)).tobytes()==before.tobytes(),
                 f"{command}: {name} failed to restore Settings/Files",10)
        click(96,160); word(68,58,"Title bar")
        click(240,64); word(156,57,"FANCY")
        click(240,80); word(156,75,"IMPROVED")
        motif=(sd/"GBENCH/FANCY.TBR").read_bytes()
        gadget=(sd/"GBENCH/IMPROVED.GDT").read_bytes()
        def frame(s,x,y,close_x,zoom=False):
            im=native(s)
            return (art_matches(im,motif,x,y,16,14) and
                    art_matches(im,gadget,close_x,y+2,8,10) and
                    (not zoom or art_matches(im,gadget[20:],close_x-16,y+2,12,10)))
        wait(lambda s:frame(s,156,37,248),"live Settings title or gadget preview differs",10)
        # Cycle back through ORIGINAL to the new motif, then forward to its gadgets.
        click(152,64); point(240,64); word(156,57,"ORIGINAL")
        click(152,64); click(240,80)
        word(156,57,"TWM"); word(156,75,"TWM")
        motif=(sd/"GBENCH/TWM.TBR").read_bytes()
        gadget=(sd/"GBENCH/TWM.GDT").read_bytes()
        wait(lambda s:frame(s,156,37,248),"live TWM title or gadget preview differs",10)
        click(240,96); word(156,93,"DARKER")
        click(240,112); word(156,111,"NONE")
        click(240,112); word(156,111,"1984")
        click(240,112); word(156,111,"464")
        cfg=sd/"GEOBENCH.CFG"
        # Compare a repeated BDP tile and a nontrivial patch of the selected PIC
        # with their canonical bytes, independently of the Agon implementation.
        pic=(sd/"PICS/464.PIC").read_bytes()
        width=int.from_bytes(pic[6:8],"little"); height=int.from_bytes(pic[8:10],"little")
        tile=(sd/"GBENCH/DARKER.BDP").read_bytes()
        def decode(b,x):
            v=b<<(x%4); return ((v>>7)&1)|((v>>2)&2)
        bg=((0,0,170),(255,255,255),(0,0,0),(255,0,0))
        x0,y0=8,h-28
        pixels=bytes(c for y in range(16) for x in range(16)
                     for c in bg[decode(tile[((y+y0-8)%16)*4+((x+x0)%16)//4],x+x0)])
        def themed(s):
            im=native(s)
            if im.crop((x0,y0,x0+16,y0+16)).tobytes()!=pixels: return False
            # The image is centred and never scaled.
            x=w//2-12;y=h//2-8
            levels=(0,170,255)
            palette=[(levels[(ink//3)%3],levels[ink//9],levels[ink%3]) for ink in pic[10:14]]
            for dy in range(16):
                for dx in range(24):
                    sx=width//2-12+dx; sy=height//2-8+dy
                    b=pic[14+sy*((width+3)//4)+sx//4]
                    if im.getpixel((x+dx,y+dy))!=palette[decode(b,sx)]: return False
            return True
        # In 320 mode a wide wallpaper may cover the test tile horizontally;
        # its original height determines whether there is a bare bottom margin.
        key("p"); wait(themed,f"{command}: preview differs from BDP/PIC",20)
        key("z"); word(156,111,"464")
        assert not cfg.exists()
        key("Return"); wait(lambda s:frame(s,176,16,276,True),f"{command}: Files did not inherit theme",20)
        key("Escape"); word(40,0,"System")
        saved=cfg.read_bytes()
        assert (parse(saved)["TITLEBAR"],parse(saved)["GADGETS"])==("TWM","TWM"),saved
        point(16,16)
        wait(themed,f"{command}: painted desktop differs from BDP/PIC",18)
        exit_to_mos(key,wait)
        launch(command); wait(themed,"appearance did not survive MOS relaunch",18)
        pos[:]=[16,16]
        old=cfg.read_bytes()
        key("s"); word(64,40,"Settings",True)
        wait(lambda s:frame(s,156,37,248),"TWM did not survive MOS relaunch",10)
        click(96,160); click(96,160); word(68,58,"Icons")
        click(240,64); word(156,57,"REFINED")
        click(240,80); word(156,75,"Pointer")
        click(240,112); word(156,111,"CLASSIC")
        click(96,160); word(68,58,"Window")
        click(240,112); word(156,111,"Lime")
        wait(lambda s:native(s).getpixel((235,114))==(0,255,0),"accent swatch not green")
        key("Escape"); wait(themed,"Cancel lost desktop",15)
        assert cfg.read_bytes()==old
        key("s"); word(64,40,"Settings",True); click(96,160); word(156,111,"464")
        for value in ("1984","NONE","LOGO","MYWALL"):
            click(152,112); point(240,112); word(156,111,value)
        key("Return"); wait(themed,"custom wallpaper not applied",18)
        saved=cfg.read_bytes()
        assert parse(saved)["WALLPAPER"]=="MYWALL",saved
        exit_to_mos(key,wait); launch(command)
        wait(themed,"custom wallpaper not restored by filename",18)
        exit_to_mos(key,wait); cfg.unlink()
        print(f"{command}: all savers, wake over Files, saved decoration and wallpaper pixels OK",flush=True)
    variants(sd,launch,key,move,screen,wait,matches)
