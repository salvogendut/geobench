# Window title-bar tiles

`.TBR` files are canonical four-pen GEOBENCH window-title motifs. Each current
file is a headerless 16x14 repeated background (56 CPC Mode-1 bytes). Close and
maximize artwork lives independently in `assets/gadgets/*.GDT`, so either part
can be selected without duplicating the other. The same sources are decoded at
runtime by the CPC, MSX2, PCW and AgonLight2 builds. CPC, MSX2 and PCW also
support legacy 106-byte combined `.TBR` themes.

The renderer repeats the background horizontally, then stamps the reusable
gadget tiles and draws the window title.

The [TWM style](../../docs/BUILDING.md#twm-window-style) uses the dark ink
behind the title text as the base for a stippled grip, with two accent rules.
Pair `TWM.TBR` with `TWM.GDT` or use either on its own.

Edit a tile and preview it repeated across several complete window bars with:

```sh
python3 tools/titlebaredit.py assets/titlebars/ORIGINAL.TBR assets/gadgets/ORIGINAL.GDT
```

The toolchest works on the last-clicked title, close, or maximize canvas. It
provides pencil and line drawing, outlined and filled rectangles/circles,
bucket fill, spray paint, and undo. The four arrow controls shift the active
canvas by one pixel and clear the newly exposed edge with paper colour.

All `.TBR` files in this directory are validated and staged for card and MSX
distributions. Space-constrained CPC and PCW boot floppies carry
`ORIGINAL.TBR`; their `EXTRAS.DSK` carries the remaining themes. Select an
available motif live in Settings with **Title bar**, or on CPC, MSX2 and PCW
set the following in `GEOBENCH.CFG`:

```ini
TITLEBAR=WEAVE
```

`ORIGINAL.TBR` is the default. The renderer carries the composed ORIGINAL title
and gadgets as a fallback, so missing configured files cannot leave window
titles unpainted. Rebuild all distributions with:

```sh
make cpc
make msx
make pcw
make agon
```
