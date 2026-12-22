<p align="center">
  <img src="logo.png" alt="GEOBENCH logo" width="280">
</p>

# GEOBENCH

GEOBENCH is a graphical desktop inspired by **Commodore GEOS** and **Amiga
Workbench**. **AgonLight2** is now its fourth official target, alongside the
**Amstrad CPC**, **MSX2** and **Amstrad PCW**.

![The GEOBENCH desktop on the Amstrad CPC — file manager, picture viewer, clock](geobench.png)

*The GEOBENCH desktop on the **Amstrad CPC** — file manager, picture viewer and clock.*

![The GEOBENCH desktop on the MSX2](screenshots/MSX2-desktop.png)

*The same desktop on the **MSX2**, selectable between V9938 Screen 6
(4 colours) and Screen 7 (16 colours).*

![The GEOBENCH desktop with a sixteen-colour MSX2 Screen 7 wallpaper](screenshots/MSX-Mode7.png)

*MSX2 **Screen 7** displaying a sixteen-colour `.PIC` as the desktop wallpaper.*

![The GEOBENCH desktop on the Amstrad PCW](screenshots/PCW-desktop.png)

*The standalone **Amstrad PCW** port, shown in the 1985 emulator's monochrome
green display mode.*

![AgonLight2 Settings with PerryNet selected](screenshots/AgonLight2-settings.png)

*The **AgonLight2** desktop in Fab Agon Emulator, with Settings open over Files.*

![GEOBENCH on AgonLight2 with TWM-style windows, Files, Viewer and Clock](screenshots/AgonLight2-TWM-desktop.png)

*The **AgonLight2** port with the optional TWM window style, Files, Viewer and Clock open.*

The **apps are written in C** (SDCC) and call a resident kernel through
`libgb`. The kernel provides the window system, storage and input services.
GEOBENCH runs on top of DOS on CPC and MSX2, boots standalone on PCW, and
runs under MOS on the AgonLight2's eZ80.

Release builds use an app-carried, RAM-resident preemptive scheduler on CPC,
MSX2, and PCW. The desktop remains the non-preemptible owner of hardware,
storage, modules, input, and composition; pure application computation can run
in preemptible workers, while I/O-heavy apps advance through bounded root jobs.
AgonLight2 uses cooperative window callbacks and one optional compute worker.
No GEOBENCH ROM is required.

The desktop, file tools and graphical Shell build for all targets from the same
source tree. All four include Browser and Telnet. AgonLight2 networking is
still experimental: the same apps use PerryNet or ESP-AT, selected in
**System > Settings > Network**. See the [Agon networking guide](docs/AGON_NETWORK.md)
for firmware requirements and hardware test status.

<p align="center">
  <img src="screenshots/CPC-Browser.gif" alt="GEOBENCH Browser showing FrogFind, Google, Ask, and Lycos on the Amstrad CPC" width="48%">
  <img src="screenshots/PCW-browser.png" alt="GEOBENCH Browser running on the Amstrad PCW" width="48%">
</p>

*The GEOBENCH Browser on the **Amstrad CPC** (left, showing FrogFind, Google,
Ask, and Lycos) and **Amstrad PCW** (right). Displaying inline website images
requires [GB-proxy](https://github.com/salvogendut/GB-proxy), which converts
them into GEOBENCH's compact picture format.*

![Kana Mahjong running in GEOBENCH on the Amstrad CPC](screenshots/CPC-Mahjong.png)

*Kana Mahjong on the **Amstrad CPC**, the first native game made for GEOBENCH.*

## Quick start

The ready-to-run media is committed under `QA/` — no build needed. Copy it to real
hardware, or use the disk images in an emulator.

### AgonLight2

Copy the **entire contents** of [`QA/AGON/CARD/`](QA/AGON/CARD) to the SD
card root and run `geobench` at the MOS prompt. Press **F** to open Files.
The desktop starts at 320x240. Choose **System > Settings > Resolution**
and save **640x480** for a larger workspace and fullscreen Telnet.

For Wi-Fi, use an Olimex MOD-WIFI-ESP8266 on UEXT with the
[PerryNet](https://github.com/salvogendut/PerryNet) `modwifi_agon` firmware.
Leave **Network** at **PerryNet** and run `GBENCH/NETTEST.APP` first.
Browser works at either resolution. The optional ESP-AT driver requires
passive receive support, which the original 2016 AT firmware lacks.

### Amstrad CPC

- **Albireo / M4 card** — copy the **contents of [`QA/CPC/CARD/`](QA/CPC/CARD)** onto the
  root of the card (an Albireo SD card, or an M4 card). On the CPC type `RUN"GB` —
  the loader detects the board and boots the right kernel. The picture gallery is
  in `PICS/`; standalone diagnostics are in `DIAG/`.
- **PicoTron/232/W networking** (card): with Wi-Fi joined on the adapter,
  choose **System > Settings > Network > PerryNet** and restart GEOBENCH.
  Use Telnet's TCP connection or open an HTTP URL in
  Browser. See [CPC PerryNet setup and checks](docs/CPC_PERRYNET.md).
- **Floppy** — write **`QA/CPC/Floppies/GEOBENCH.DSK`** (the main disk) and
  **`QA/CPC/Floppies/COMPANION.DSK`** (the larger apps and extra savers) to the
  working disk set. **`QA/CPC/Floppies/EXTRAS.DSK`** holds the complete picture
  gallery, Disk Utility, and the XRoach, Cat Clock, Helix, Henon, Forest, and Mountain
  savers (plus Mountain's configuration module). The Quilt and Horizon savers
  have no room there and come on the card only. The Extras disk is an extended 80-track
  data image for a Gotek/emulator or compatible drive because the gallery does
  not fit a 180K CF2. Boot with `RUN"GB` (or `RUN"GBKERN`).
- **Live disks** — test the CPC distribution directly in the
  [js1984 web emulator](https://salvogendut.github.io/chimeric/js1984/?memory=512&diska=../media/CPC/GEOBENCH.DSK&diskb=../media/CPC/COMPANION.DSK&autorun=GB),
  with the main disk in drive A and the companion disk in drive B.

### MSX2

- Copy the **contents of [`QA/MSX/CARD/`](QA/MSX/CARD)** onto storage your MSX-DOS 2 / Nextor
  setup mounts (SD, IDE, …) and run **`GBMSX.COM`** — keep the companion
  `GBMSX6.COM` and `GBMSX7.COM` files beside it. Select 4-colour Screen 6 or
  16-colour Screen 7 for the next boot in **System > Settings**; Screen 7 also
  lets Viewer and the desktop wallpaper display 16-colour `.PIC` files. You can
  also use openMSX (see
  [docs/MSX2.md](docs/MSX2.md)). Pictures are under `PICS/` and
  low-level diagnostics under `DIAG/`; app diagnostics such as `SNDTEST.APP`
  are under `GBENCH/`. Browser and Telnet additionally require
  a compatible TCP/IP UNAPI implementation; the openMSXnet setup is documented in
  [the MSX2 networking guide](docs/MSX2.md#browser-and-telnet-networking).
- For floppy systems, boot **[`QA/MSX/Floppies/GEOBENCH.DSK`](QA/MSX/Floppies/GEOBENCH.DSK)**
  from a 720K drive and mount **`EXTRAS.DSK`** in drive B, or swap it into a
  single drive after boot. The system disk includes `PICS/LOGO.PIC`, so the
  default wallpaper does not depend on the extras disk. As shipped, the disk
  requires a Nextor kernel ROM; it supplies the redistributable Nextor system
  files, not an IDE requirement.
  The system disk also starts openMSXnet's `UNAPINET.COM` before GEOBENCH, so
  Browser and Telnet work when the matching openMSX `unapinet` extension is
  enabled.
  See [the MSX2 deployment guide](docs/MSX2.md#floppy-distribution).
- **Live disk** — test the MSX distribution directly in the
  [js1983 web emulator](https://salvogendut.github.io/chimeric/js1983/?machine=nms8250&extensions=sdmapper%2Cunapi&disk=../media/MSX/GEOBENCH.DSK),
  preconfigured with the NMS 8250, SD mapper, and UNAPI extension.

### Amstrad PCW

- Boot **`QA/PCW/Floppies/GEOBENCH.DSK`** on a real PCW 8256/8512 (e.g. from a Gotek) or
  in the [1985 emulator](docs/PCW.md) with `video_mode = cga2` and the
  DK'tronics board enabled (`debug/1985-pcw.conf`); **`QA/PCW/Floppies/COMPANION.DSK`**
  contains backdrops and network apps, while **`QA/PCW/Floppies/EXTRAS.DSK`** is the 720K
  picture gallery and carries GB-PAINT, GB-BASIC, BASIC examples, and additional
  PCW-compatible screensavers. No CP/M is needed — the disc boots GEOBENCH directly. Real machines show the native 1bpp monochrome; the CGA2
  colours are an emulator feature (see [docs/PCW.md](docs/PCW.md)).
- **Live disks** — test the PCW distribution directly in the
  [js1985 web emulator](https://salvogendut.github.io/chimeric/js1985/?disk=../media/PCW/GEOBENCH.DSK&diskb=../media/PCW/COMPANION.DSK),
  with the main disk in drive A and the companion disk in drive B.
- On real PCW hardware, automatic desktop time sync uses a PerryFi card running
  PerryNet firmware. Enable it with `TIMESYNC=true` and set the local whole-hour
  UTC offset with `TIMEZONE=+H` or `TIMEZONE=-H` in `GEOBENCH.CFG`; see
  [docs/PCW.md](docs/PCW.md).

### Browser proxy

The optional [GB-proxy](https://github.com/salvogendut/GB-proxy) companion makes
modern HTTPS pages practical for Browser. It simplifies HTML,
shortens destination URLs, and converts web images into bounded GBPC pictures.
Browser retains simple table rows from that HTML and lays them out as a compact
grid: up to three columns on MSX2, or two on CPC and PCW with wider rows
reflowed. Text and linked pictures inside cells remain clickable; CSS table
layout, spanning cells, and nested-table geometry are intentionally outside the
bounded renderer.
The MSX2 Browser advertises sixteen-colour mode-7 support when GEOBENCH is
running in Screen 7 and can reserve the extra image page; every other case
continues to request the portable four-colour mode:

```shell
git clone https://github.com/salvogendut/GB-proxy.git
cd GB-proxy
cp config.py.example config.py
```

Set `PRESET = "geobench"` in `config.py`, then start it:

```shell
./start_macproxy.sh --port=5001
```

In `BROWSER.APP`, open **Net > HTTP Proxy** on AgonLight2 or **Settings > Proxy**
on CPC, MSX2 and PCW. Enter
`http://127.0.0.1:5001` when the emulator and proxy run on the same computer.
Real hardware must use the proxy computer's LAN address, for example
`http://192.168.1.10:5001`. The value is persisted as `PROXY=` in
`GEOBENCH.CFG`. GB-proxy serves plain HTTP to the 8-bit client, so run it only
on a trusted network and do not use it for sensitive accounts.

To build from source, `make all` builds all four distributions. Use `make agon`
for the AgonLight2 card alone. See [docs/BUILDING.md](docs/BUILDING.md).

## Documentation

- **[About](docs/ABOUT.md)** — what GEOBENCH is, why, how it works, design
  inspirations, target hardware, goals and non-goals, project layout.
- **[Features](docs/FEATURES.md)** — what works today, with screenshots.
- **[Building & running](docs/BUILDING.md)** — CPC, MSX2, PCW and AgonLight2 builds, deploy
  targets, and the optional GEOBENCH ROM.
- **[The MSX2 target](docs/MSX2.md)** — selectable Screen 6/7, TCP/IP UNAPI, and
  the openMSX harness.
- **[The AgonLight2 target](docs/BUILDING.md#agonlight2-target)**: MOS, SD card,
  video modes, Fab emulator and [network setup](docs/AGON_NETWORK.md).
- **[Portable picture format](docs/PIC_FORMAT.md)** — the byte-identical GBPC v2
  payload shared by CPC, MSX2, and PCW.
- **[Architecture](docs/ARCHITECTURE.md)** — current memory, execution, storage,
  module, and media contracts.
- **[Preemptive multitasking](docs/PREEMPTIVE_MULTITASKING.md)** — scheduler
  boundaries, platform interrupt paths, builds, and diagnostics.
- **[Development](docs/DEVELOPMENT.md)** — toolchain, emulators, reusable UI,
  assets, and incremental workflows.
- **[Roadmap](docs/ROADMAP.md)** — current priorities and longer-term work.

## Where it's going

The core desktop, windowing, file manager and C app model work across all four
targets. App availability and scheduling vary by target. Current work is tracked in the
[roadmap](docs/ROADMAP.md); the main remaining areas are deeper directory
navigation, finishing bounded responsiveness audits for network applications,
and target-specific ports or enhancements that can stay outside the resident
kernel.

## License

BSD 3-Clause License. See [`LICENSE`](LICENSE). The MSX floppy distribution
also carries Nextor components under their upstream non-commercial distribution
terms; see [`docs/licenses/NEXTOR.md`](docs/licenses/NEXTOR.md). Its openMSXnet
guest driver is distributed under the MIT License; see
[`docs/licenses/OPENMSXNET.md`](docs/licenses/OPENMSXNET.md).
