"""Generate the Agon Settings choices from the actual distribution assets."""
from pathlib import Path
import sys

def names(folder, ext, defaults):
    return defaults + sorted({p.stem.upper() for p in Path(folder).glob("*."+ext)}-set(defaults))

if __name__ == "__main__":
    # AGON.CFG stores distributed artwork by index. Keep the existing order:
    # sorting TWM into the old list would change saved WEAVE windows to TWM.
    choices = {
        "motifs": names("assets/titlebars", "TBR", [
            "ORIGINAL", "FANCY", "IMPROVED", "INDO", "ROME", "SOLID",
            "STRIPED", "THAI", "WEAVE", "TWM",
        ]),
        "gadgets": names("assets/gadgets", "GDT", ["ORIGINAL", "IMPROVED", "TWM"]),
        "backs": names("assets/backdrops","BDP",["SOLID"]),
        "walls": names("assets/pictures","PIC",["LOGO","NONE"]),
    }
    original=(Path("assets/titlebars/ORIGINAL.TBR").read_bytes()+
              Path("assets/gadgets/ORIGINAL.GDT").read_bytes())
    Path(sys.argv[1]).write_text("static const unsigned char original[]={"+
        ",".join(map(str,original))+"};\n"+"".join(
        "static const char *const "+key+"[]={"+",".join('"'+v+'"' for v in values)+"};\n"
        for key,values in choices.items()))
