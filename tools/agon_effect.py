"""Link a checked, zero-initialized Agon effects page without a desktop crt0."""
import re
from pathlib import Path
from subprocess import run
import sys

out, source = Path(sys.argv[1]), sys.argv[2]
work = Path("build/agon/effects") / out.stem
work.mkdir(parents=True, exist_ok=True)
def cmd(*args):
    run(args, check=True)

fx = source == "desktop"
asm = "fx_entry" if fx else "saver_entry"
cmd("sdasz80", "-o", work/"entry.rel", f"kernel/agon/{asm}.s")
flags = ["-DGB_AGON"] if fx else ["-DGB_AGON_SAVER", f'-DSAVER_SOURCE="../../apps/{source}/main.c"']
# The desktop page is near its 16 KiB limit: a deeper register search keeps
# it there. Savers keep the faster build.
search = ["--max-allocs-per-node","100000"] if fx else []
cmd("sdcc","-mz80","--opt-code-size",*search,"-Ilib/gb","-Ibuild/agon",*flags,"-c",
    "kernel/agon/effects.c" if fx else "kernel/agon/saver_guest.c","-o",work/"body.rel")
objs = [work/"entry.rel",work/"body.rel"]
if fx:
    cmd("sdasz80","-o",work/"lib.rel","lib/gb/gblib.s")
    objs.append(work/"lib.rel")
# Size code first; BSS placement follows the actual image (CATCLK carries a
# large bitmap, whereas ANT and FRACTALI need much more uninitialized data).
def link(data):
    cmd("sdcc","-mz80","--no-std-crt0","--code-loc","0x4000","--data-loc",hex(data),
        *objs,"-o",work/"page.ihx")
def areas():
    return {k:(int(a,16),int(n,16)) for k,a,n in re.findall(
        r"^_(\w+)\s+([\dA-F]{8})\s+([\dA-F]{8})", (work/"page.map").read_text(), re.M)}
link(0x7000)
a,n = areas()["CODE"]
link(a+n)
for k,(a,n) in areas().items():
    if n and not (0x4000<=a and a+n<=0x8000):
        raise ValueError(f"{out.name}: {k} outside the effects page: {a:x}+{n:x}")
cmd("makebin","-s","65536","-p",work/"page.ihx",work/"page.flat")
flat=(work/"page.flat").read_bytes()
data=bytearray(flat[0x4000:])
# A raw guest has no C startup. Materialize initialized variables and don't
# let makebin's FF padding become BSS when initializers follow it.
sections=areas()
for k in ("DATA","BSS"):
    a,n=sections.get(k,(0x4000,0))
    lo=a-0x4000; count=min(n,max(0,len(data)-lo))
    if count: data[lo:lo+count]=bytes(count)
src,n=sections.get("INITIALIZER",(0,0))
if n:
    dst,size=sections["INITIALIZED"]
    if n!=size: raise ValueError("inconsistent initializers")
    data[dst-0x4000:dst-0x4000+n]=flat[src:src+n]
if len(data)>0x3f00: raise ValueError(f"{out}: oversized")
out.parent.mkdir(parents=True,exist_ok=True)
out.write_bytes(data)
