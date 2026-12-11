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
  MSX apps use UNAPI through their linked stub. PCW Telnet still has its own
  PerryNet transport.
- The CPC ABI has one logical TCP socket, a 1 KiB transfer buffer at `#2200`,
  and a low-RAM request/result block at `#1490`. Calls can block inside a
  backend. The kernel does not yet own a connection across app lifetimes.
- Telnet selects a CPC backend per session using the request opcode's high bit.
  The boot default comes from Settings. Device maintenance (Wi-Fi refresh,
  PicoTron serial mode) is necessarily backend-specific.
- `gb_net_send` accepts at most `GB_NET_MAXIO` bytes and succeeds only when the
  whole request succeeds. `gb_net_recv` bounds the returned length to the
  caller's request and reports data, idle, close, timeout or error separately.

## Next Steps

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
