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
if source in {"quilt", "horizon"}:  # draw native pixels with their own VDU, and need the room
    flags.append("-DSAV_NATIVE")
if fx:
    # System > About and Ram Usage, as the shared GBUI module shows them
    # (tools/build_uimod.sh): VERSION, the commit, and GEOBENCH.BIN's size.
    kernel = Path(sys.argv[3])
    version = Path("VERSION").read_text().strip()
    commit = run(["git", "rev-parse", "--short=12", "HEAD"], capture_output=True,
                 text=True).stdout.strip() or "unknown"
    for value in (version, commit):
        if not re.fullmatch(r"[A-Za-z0-9._+-]{1,13}", value):
            raise ValueError(f"bad version or commit: {value!r}")
    flags += [f"-DAG_KSIZE_K={(kernel.stat().st_size + 512) // 1024}",
              f'-DGB_VERSION="{version}"', f'-DGB_GIT="{commit}"']
# The desktop page is near its 16 KiB limit: a deeper register search keeps
# it there. Savers keep the faster build.
search = ["--max-allocs-per-node","100000"] if fx else []
cmd("sdcc","-mz80","--opt-code-size",*search,"-Ilib/gb","-Ibuild/agon",*flags,"-c",
    "kernel/agon/effects.c" if fx else "kernel/agon/saver_guest.c","-o",work/"body.rel")
objs = [work/"entry.rel",work/"body.rel"]

def stub_subset(lib, rel, out):
    """The gblib.s stubs the page calls, not all of them: sdld can't drop
    unused code from one module, and the desktop page has no room for it.
    A stub runs from its label to the next; one that doesn't end in ret or an
    unconditional jump falls into the next stub, which comes along too."""
    lines = lib.read_text().splitlines()
    starts = [i for i, l in enumerate(lines) if re.match(r"_\w+:", l)]
    blocks = {re.match(r"(_\w+):", lines[a]).group(1): (a, b)
              for a, b in zip(starts, starts[1:] + [len(lines)])}
    order = [re.match(r"(_\w+):", lines[a]).group(1) for a in starts]
    labels = {m.group(1) for l in lines for m in [re.match(r"(\w+):", l)] if m}
    refs = set(re.findall(r"^S (_\w+) Ref", rel.read_text(), re.M)) & set(blocks)
    keep = set()
    for name in refs:
        while name not in keep:
            keep.add(name)
            a, b = blocks[name]
            code = [l.split(";")[0].strip() for l in lines[a+1:b]]
            code = [c for c in code if c]
            if code and re.fullmatch(r"(ret|jp\s+\(hl\)|jp\s+0x[0-9a-fA-F]+|jr\s+\w+)", code[-1]):
                break
            name = order[order.index(name) + 1]
    body = [l for name in order if name in keep for l in lines[slice(*blocks[name])]]
    words = {w for l in body for w in re.findall(r"\b[A-Za-z_]\w*\b", l.split(";")[0])}
    stray = (words & labels) - keep - {"sv_ret"} - {l.split(":")[0] for l in body if ":" in l.split(";")[0]}
    if stray:
        raise ValueError(f"{lib}: kept stubs reach {sorted(stray)}")
    out.write_text("\n".join([".module fxlib"] + [f".globl {n}" for n in sorted(keep)] +
                             [".area _BSS", "sv_ret: .ds 2", ".area _CODE"] + body) + "\n")

if fx:
    stub_subset(Path("lib/gb/gblib.s"), work/"body.rel", work/"lib.s")
    cmd("sdasz80","-o",work/"lib.rel",work/"lib.s")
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
