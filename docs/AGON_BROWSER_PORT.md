# Agon Browser port

`QA/AGON/CARD/GBENCH/BROWSER.APP` is the single Agon Browser. The app uses
`GBWEB.MOD` for HTML processing and `GBWIO.MOD` for storage helpers. Its
network calls go through `GBNETPN.MOD` or `GBNETAT.MOD` according to System >
Settings > Network. PerryNet is the default. These modules and `AGON.CAT` must
be copied with the app.

The CPC Browser cannot be linked unchanged on Agon: its low-RAM transfer
addresses overlap the kernel, and the 16 KiB Agon guest page cannot hold both
the Browser and a network driver. The Agon app therefore uses catalogued
class-9 helpers. The kernel saves the guest page, loads the requested helper
(from RAM for previously used network drivers), calls it, and restores the guest
page. Network driver state is snapshotted in
the guest's private RAM between calls. A helper must not recursively request
another helper. The Browser reserves the last 512 bytes of its private source
area for network state; larger page sources spool to SD.

During receive, Browser returns to the desktop after each pull (up to 48
bytes on PerryNet). Go becomes Stop, and the status line distinguishes page
from image traffic and shows byte progress. An idle socket times out after
12 seconds without data; an adapter timeout is reported separately. A reply
without a length or chunk framing completes on socket close, not on idle.
Images that do not start with GBPC are skipped after the first four body
bytes so a proxy can still supply GBPC regardless of the URL extension.

The current Browser covers HTTP/1.0, redirects, URL entry, links, Back,
scrolling, GET forms, tables, inline GBPC pictures, proxy requests, local
HTML and byte-exact Save Source of spooled pages. `make test-agon-browser-core`
covers forms and scrolling with an app-linked fake network. In VGA it drags
the window across the screen and checks controls, rows and a GBPC bitmap
below scanline 255 before navigating from the new location. The runtime
network tests cover page fetch, image, links, Back, spooling and proxy through
the selected module at 320x240 and 640x480, plus the AT selection route.

The runtime Browser loaded pages on a physical Agon with PerryNet. The
window-relative drawing and DNS retry changes still need a board check.
The ESP-AT route is emulator-tested only, and the stock
AT 1.3.0.0 firmware is not compatible. See [Agon networking](AGON_NETWORK.md)
for the card, firmware and hardware test instructions.
