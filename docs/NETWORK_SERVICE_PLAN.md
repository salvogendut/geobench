# GEOBENCH Network Service

## Decision

Build on `GB_NET`, not a second TCP/IP stack. Net4CPC/W5100, M4, PicoTron and
MSX TCP/IP UNAPI already expose TCP connections. A software IP/TCP stack would
still need device drivers and would duplicate their transport work. Revisit a
small stack only if a future adapter exposes raw packets instead of sockets.

## Current Boundary

- Apps call `gb_net_*`; CPC dispatches to `GBNET.MOD`, `GBNETM4.MOD` or
  `GBNETPN.MOD`. Albireo and M4 card builds cache the selected module in
  `PAGE_DATA` until another data module replaces it; floppy builds reload it.
  MSX apps use UNAPI through their linked stub. On AgonLight2, NETTEST, Telnet
  and Browser share cached UART1 modules selected in System > Settings (see
  [AGON_NETWORK.md](AGON_NETWORK.md)). PCW Telnet, WGET and Browser
  use the same app-linked PerryNet socket code; NETTEST and TIMESYNC retain
  their diagnostic/maintenance commands.
- The CPC ABI has one logical TCP socket, a 1 KiB transfer buffer at `#2200`,
  and a low-RAM request/result block at `#1490`. Calls can block inside a
  backend. CPC app-page ownership bits now keep one app from operating on
  another's connection; freeing an app page clears its ownership.
- The app-side service offers `gb_net_set_backend()` for a CPC session and
  `gb_net_device()` for optional adapter commands. The kernel still uses the
  request opcode's high bit to route the call. The boot default comes from
  Settings. Device maintenance (Wi-Fi refresh, PicoTron serial mode) remains
  backend-specific.
- `gb_net_send` accepts at most `GB_NET_MAXIO` bytes and succeeds only when the
  whole request succeeds. `gb_net_recv` bounds the returned length to the
  caller's request and reports data, idle, close, timeout or error separately.

## Macro Steps

1. **Measure and own (steps 1-2).** Measure sustained receive rate and time
   spent in the driver, terminal parser and renderer on a streaming fixture.
   Record bytes per second and frame latency for native, M4 and PicoTron where
   hardware is available. The module cache must be checked before blaming a
   storage reload. Enforce one connection owner per backend, denying a second
   app access and reclaiming a connection after its owner exits. A single
   logical owner matches the current backends; do not add handles yet. Keep
   transfer buffers out of resident kernel RAM.
2. **Poll and route (steps 3-4).** Add bounded, pollable receive with consistent
   ready/closed/error results. No backend may block a desktop frame waiting
   for network traffic; preserve backpressure and unread TCP bytes. Test
   interleaved Telnet IAC replies and receive during a stream. Then move CPC
   backend selection and lifecycle policy behind the shared service, keeping
   Wi-Fi/serial maintenance as optional backend capabilities. Audit module
   size and preemption before adding any resident kernel entry.
3. **Extend platforms (step 5).** Bring PCW's PerryNet path under the same
   socket/result contract, then consider OS-managed connections on MSX. Do not
   copy the whole transport into resident memory. Keep HTTP and Telnet parsing
   in their respective apps.

## Macro Step 1: Implemented And Benchmarked

- CPC native, M4 and PicoTron modules enforce ownership using bits in the app
  page pool. The bits disappear when a page is freed, so a later occupant
  cannot inherit the prior app's socket. The modules reclaim abandoned sockets
  before a new owner opens one. Same-owner init remains idempotent while a
  connection is open. The resident kernel and its memory limit are unchanged.
- `make test-cpc-net-owner` runs the compiled W5100 and M4 modules on 1984's
  Z80 against synthetic adapters. It checks foreign-app denial, same-owner
  init, close, and socket reclaim after a page is freed and reused. The
  PicoTron firmware/Z80 test checks the same ownership cases and verifies the
  CPC module-cache path. A failed connect closes the reservation.
- Baseline at simulated 4 MHz (network transport waits are not modeled for
  W5100 or M4):

| Path | Payload | Z80 cycles | Driver-only rate |
| --- | ---: | ---: | ---: |
| W5100 receive | 512 bytes | 278,992 | 7,341 bytes/s |
| M4 receive | 240 bytes | 257,760 | 3,724 bytes/s |
| PicoTron fast receive | 256 bytes | 402,128 | 2,546 bytes/s |
| PicoTron safe receive | 256 bytes | 839,116 | 1,220 bytes/s |

- The PicoTron end-to-end profile uses the freshly built Telnet binary and
  compiled PicoTron firmware with emulated radio/lwIP callbacks. Cycle buckets
  use Telnet's linker symbols; `parser` includes the hot receive/text loop,
  ANSI and Telnet parsing, while `renderer` covers Mode 2 row drawing.

| Fixture | Bytes | Latency | End-to-end rate | Driver cycles | Parser cycles | Renderer cycles | Other cycles |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Screen fill | 1,958 | 1,474.9 ms | 1,328 bytes/s | 2,904,520 | 1,519,820 | 1,100,360 | 375,008 |
| Animation frame | 517 | 624.0 ms | 828 bytes/s | 850,264 | 409,980 | 1,100,332 | 135,544 |

  The animation's rendering share is larger than its driver share. This
  baseline separates work to optimize in macro step 2; it does not claim a
  real-hardware throughput improvement.
- `make test-cpc-perrynet` needs `PICO_SDK_PATH` pointing to an SDK with
  `lib/lwip/src/include`; the run above used upstream lwIP 2.2.0 headers at
  commit `0a0452b2`, without changing the firmware source. Physical W5100,
  M4 and PicoTron timings remain unmeasured here. A board-ready card with the
  updated modules and network apps is staged in `build/network-step1-card/`,
  with a FAT16/MBR image at `build/network-step1.img`. The Albireo emulator
  smoke test passes against that image. The final network binaries are now in
  the QA card.
- Board feedback: NETTEST initially failed while PicoTron was still joining;
  TELNET's Wi-Fi refresh made it work. NETTEST now requests a join once if
  PerryNet init fails, polls at one-second intervals, and reports a specific
  error or a 35-second timeout. The native path is unchanged. The emulator
  test covers joining, missing SSID, unavailable AP, timeout and native mode.
  `build/network-step1-card/`, its image, and `/tmp/geobench-network-step1-card/`
  include the updated NETTEST.APP.
- Browser now handles the same CPC/PerryNet cold-join case at its initial
  network step: it requests one rejoin, waits without blocking the desktop,
  then retries initialization. The wait is capped at 35 seconds, and native
  CPC networking is unchanged. The compiled-Browser emulator test covers a
  delayed join, immediate online response, missing SSID, unavailable AP,
  timeout, and native mode. The staged card, image, and `/tmp` loose files
  also include this BROWSER.APP; the final binary is now in the QA card.

## Macro Step 2: Implemented For CPC

- `gb_net_recv()` is the common poll: it returns a bounded byte count plus
  `DATA`, `IDLE`, `CLOSED`, `TIMEOUT` or `ERROR`. W5100 and M4 inspect local RX
  state before reading; neither waits for the peer to send. M4 reports and
  drains buffered bytes even after the peer closes. W5100 command completion
  is bounded, including `RECV`, so a stuck chip reports an error.
- PicoTron answers an empty pull immediately in normal operation. A missing
  adapter reply now times out after three VSync intervals without framed
  progress, with a separate 40-interval total cap. A lost pull ACK terminates
  that stream: firmware may already have consumed bytes, so resuming at an
  unknown offset would silently corrupt Telnet or HTTP. The transfer of an
  *already ready* large payload is still synchronous and can consume several
  frames on the CPC bus; this step removes waits for absent network traffic,
  not the physical transfer cost.
- Telnet selects its native or PicoTron backend through the shared app-side
  stub; Browser and NETTEST send optional Wi-Fi commands through it too.
  Connection ownership and abandoned-socket reclaim remain in the paged
  modules, not resident kernel RAM. The PicoTron serial mode and Wi-Fi
  refresh UI remain in Telnet as backend-specific capabilities.
- Compiled-code tests cover empty polls, closed-but-buffered M4 data, a stuck
  W5100 command, a missing PicoTron reply, PicoTron safe/fast receive, and
  Telnet's IAC replies interleaved with a continuous stream. Telnet, Browser,
  NETTEST and WGET fit their CPC app banks. The native, M4 and PicoTron modules
  remain below the 8 KiB page limit.
- The hardware-test distribution was staged separately in
  `build/network-step2-card/` and `build/network-step2.img` (FAT16/MBR), with
  loose files at `/tmp/geobench-network-step2-card/`. The final network apps
  and modules are now in `QA/CPC/CARD`; `build/network-final.img` is a fresh
  image of that card, leaving the ignored QA image untouched. The boot floppy
  omits the optional debug splash so the larger GBNET.MOD fits; normal boot
  still uses SPLASH.MOD, and the card retains SPLASHD.MOD.
- Board feedback: PicoTron and native M4 both work with this card, including
  streaming `towel.blinkenlights.nl`. Streaming remains slower than PicoTerm.
  The current GEOBENCH Mode-2 terminal redraws entire dirty rows and software
  scrolls its grid; PicoTerm blits glyphs directly and uses CRTC hardware
  scrolling. The emulator's 517-byte animation fixture spent about 1.1 million
  Z80 cycles rendering versus 0.86 million in the PicoTron driver. These are
  different workloads from PicoTerm's published benchmark, not a direct speed
  comparison. Check the GEOBENCH `Bus fast/safe` indicator and PicoTerm pacing
  setting on the board before changing the display engine. A direct-glyph and
  hardware-scroll port needs its own memory-layout and restoration tests;
  TELNET.APP currently has less than 32 bytes free at either app-page boundary.

## Macro Step 3: PCW Socket Contract

- PCW Telnet, WGET and Browser now include `gbnet_pcw.h` for PerryNet SLIP,
  serial profile negotiation, host-open, send, bounded receive, status and
  close. The transport remains in each app bank; no resident PCW RAM was
  added. PCW's firmware resolves a hostname as part of open, so these clients
  use `gb_net_connect_host()` rather than the CPC/MSX resolve-then-connect pair.
  Receive results use the same `GB_NET_RX_*` states as the other targets.
- NETTEST and TIMESYNC still own their firmware diagnostics, Wi-Fi join and
  clock commands. Those are device capabilities, not TCP sockets. PCW's raw
  serial Telnet mode is unchanged.
- `make test-pcw-net` exercises the framed request/ACK exchange, receive
  bounds, idle, timeout, close, error and an asynchronous close event during
  a data reply. The three PCW clients build within their app limits. Browser
  is particularly tight, with 16 bytes below its load limit in this build.
  On a PerryFi2 board with PerryNet 0.3, NETTEST completed DNS, HTTP receive
  and NTP, and Browser and Telnet worked. WGET has not been tested on hardware.
  The shared baud reader previously lost an explicit `9600` setting when a
  later config line was scanned; a compiled-Z80 regression test covers that
  case. New PCW boot images and missing/invalid settings now default to 9600,
  with faster profiles still available explicitly. The host test does not
  model CPS8256 timing or PerryNet firmware.
- MSX remains app-linked to TCP/IP UNAPI. Each app bank keeps its own UNAPI
  handle and the UNAPI implementation owns the sockets; moving handles into
  GEOBENCH's resident kernel would add indirection without a current client
  requirement. Browser, Telnet, NETTEST and WGET consume the same `gb_net_*`
  contract. A host test covers direct and mapped UNAPI discovery, DNS, bounded
  send/receive, and receive status. Network calls run on the root desktop task;
  preemptible workers cannot touch the shared `#2200` bounce buffer. Browser
  and Telnet close sockets on their normal window-close paths. Two simultaneous
  network apps and abnormal app exit still need emulator or board tests before
  considering resident socket ownership. A physical MSX with an existing
  TCP/IP UNAPI installation completed NETTEST: init, DNS, connect, send and
  a 128-byte `HTTP/1.1 200 OK` response, ending in PASS. The adapter and UNAPI
  implementation were not identified. In 1983 with its UNAPI bridge, Browser
  rendered `example.com`, Telnet connected to `aardwolf.org:4000` and displayed
  its welcome screen, and WGET wrote a 577-byte `INDEX.HTM` from
  `http://example.com:80/`. WGET's first MSX build rejected a valid URL because
  SDCC lost the URL pointer in its host and path copy loops; the MSX-only
  scan-then-copy parser passed a repeat download. Browser, Telnet and WGET
  still need a physical MSX check. No MSX wire or kernel code changed.

## Detailed Steps

1. Measure sustained receive rate and time spent in the driver, terminal parser
   and renderer on a streaming fixture. Record bytes per second and frame
   latency for native, M4 and PicoTron where hardware is available. The module
   cache must be checked before blaming a storage reload.
2. Give the service explicit connection ownership. A second app must not reuse
   or close the first app's socket. Start with one owner because the existing
   backends expose one logical socket; add handles only when backend capabilities
   and simultaneous-app tests justify them. Keep transfer buffers out of
   resident kernel RAM.
3. Add a bounded, pollable receive operation with consistent ready/closed/error
   results. No backend may block a desktop frame waiting for network traffic.
   Preserve backpressure and do not discard unread TCP bytes. Test interleaved
   send (Telnet IAC replies) and receive while a stream is active.
4. Move CPC backend selection and lifecycle policy behind the shared service.
   Telnet's app bank is nearly full, so avoid adding per-app wrappers; place
   common logic in the paged service or a small kernel entry only after a size
   and preemption audit. Keep Wi-Fi/serial maintenance as optional capabilities.
5. Bring PCW's PerryNet path under the same socket/result contract, then
   consider OS-managed connections on MSX. Do not copy the whole transport into
   resident memory. Keep HTTP and Telnet parsing in their respective apps.

## Acceptance Gates

- Host tests exercise transfer bounds and result states; emulator tests cover
  driver selection, close/timeout, app switching and uninterrupted streaming.
- Physical CPC checks cover the three adapters, including a continuous stream
  such as `towel.blinkenlights.nl`; record the measured improvement and verify
  the desktop remains responsive.
- Existing CPC, MSX and PCW network clients build within their app banks and
  retain their current wire behavior. No build should silently move an app's
  data boundary or consume a second resident socket buffer.
