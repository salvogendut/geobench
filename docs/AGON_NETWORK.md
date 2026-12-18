# AgonLight2 networking

AgonLight2 is an official GEOBENCH target. Networking is experimental.
Net Test, Telnet and Browser have worked on a physical AgonLight2 with a
PerryNet development build. The latest disconnect, DNS retry and Browser
window fixes still need a board retest. The ESP-AT route has only been
tested in the emulator.

## One card, two drivers

The [SD card](../QA/AGON/CARD) has one
`BROWSER.APP`, one `TELNET.APP` and one `NETTEST.APP`. In System > Settings,
Network is on the first page, below Resolution. Click its value to switch
between PerryNet (the default) and ESP-AT. Save writes the choice to
`/GEOBENCH.CFG` as `NETWORK=PERRYNET` or `NETWORK=ESPAT`; it is restored on the
next launch. An open network session
keeps its current backend until it closes. `GBNETPN.MOD` and `GBNETAT.MOD` are
the two runtime network drivers, not duplicate apps. Copy the whole card when
testing; the kernel, Settings renderer, apps, drivers and catalogue must match.

On first use the kernel loads and checks the selected driver against
`AGON.CAT`. The driver saves a clean copy in extended RAM before restoring
any per-guest state. Subsequent calls use this copy until GEOBENCH exits.
Backing pages 0-3 hold the three guests and Settings, 4-9 hold guest private
RAM, and 10-11 hold the PerryNet and ESP-AT images respectively.

Both drivers use Agon UART1 on UEXT. PerryNet owns Wi-Fi, DNS and TCP on the
Olimex MOD-WIFI-ESP8266. Use the
[PerryNet `modwifi_agon` profile](https://github.com/salvogendut/PerryNet/blob/main/docs/flashing-and-wifi.md)
for the 2 MB module. Configure Wi-Fi on the module first and keep its UART
at 9600 8N1 without flow control. ESP-AT requires passive receive commands
(`AT+CIPRECVMODE=1`, `AT+CIPRECVLEN?`, `AT+CIPRECVDATA`). The original 2016
AT 1.3.0.0 firmware is too old for that driver. `ATPROBE.APP` remains a
read-only diagnostic for AT modules. Do not connect MOD-WIFI and MOD-RS232 to
UART1 simultaneously. Telnet's RS232 mode is independent of the Network
setting and sends no modem commands.

## Applications

- **Net Test** checks the adapter, DNS, a TCP connection and an HTTP reply.
- **[Browser](AGON_BROWSER_PORT.md)** works at both resolutions. Use
  **File > Open HTML** for a local file or enter an `http://` URL.
  **Net > HTTP Proxy** accepts a proxy such as `http://192.168.1.10:5001`;
  leave it blank for a direct connection. Browser saves `PROXY=` in
  `/GEOBENCH.CFG`. Direct HTTPS is not supported.
- **Telnet** uses an 80x25 terminal. Set the desktop to 640x480 first.
  Press **C** to enter a host or `host:port`, **O** for options and **W**
  there to save `/GBENCH/TELNET.CFG`. During a session **Tab** shows local
  commands. **Tab**, then **D** disconnects and returns to the main menu;
  **Q** there restores the desktop.

## Board check

1. Copy `QA/AGON/CARD/*` to a spare SD card. Run `geobench` in MOS and
   choose 640x480 in System > Settings. Alternatively, on an unconfigured
   card add `QA/AGON/VGA/GBVGA.BIN` at its root and run `gbvga`. Telnet uses native
   640x240 text mode and restores the 640x480 desktop when it quits.
2. With the PerryNet module attached, leave Network at PerryNet. Open Net Test
   and confirm Wi-Fi status, DNS, connect and HTTP receive. Once the test
   ends, its result window can stay open: Ctrl-W switches back to Files.
   Open Telnet, use `C` to enter a host (default port 23, or specify
   `host:port`), then Tab and `D` to disconnect and `Q` to quit. Check the
   pointer moves. Run Net Test again immediately, without using Rejoin.
   Open Browser and try
   `http://example.com`, then `http://frogfind.au`. Check the byte count advances and the
   pointer can move to the menu bar while receiving. Try Stop, then Go again.
   In VGA drag the window down and right. Check the URL, status and page
   move together, then use a link and Back at the new location.
3. Optional: open System > Settings, change Network to ESP-AT, and Save.
   Reopen Settings to confirm the choice persists. With compatible ESP-AT
   firmware attached, repeat Net Test, Telnet and Browser. AT hardware has not
   yet been board-tested for this runtime build. Switch back to PerryNet before
   using the PerryNet module again.
4. For direct serial, attach MOD-RS232 instead of MOD-WIFI and select RS232 in
   Telnet Options (**O**, then **M**). Set the baud rate and check both directions with a known
   serial peer.

Browser and Telnet run DNS, socket open and TCP connect separately, like
Net Test. `DNS lookup failed` means the address lookup failed; `TCP connect
failed` means the address was obtained but the connection failed.
`Adapter timeout` means a driver command did not get a reply in time.
`No free TCP channel` means the module has run out of channels. In PerryNet
mode Telnet's `R` explicitly restarts the saved Wi-Fi connection and closes
the module's channels. Wait a few seconds and use `S` to check the result.
The driver retries one missing close acknowledgement before releasing UART1.
On a DNS timeout or failed lookup it checks Wi-Fi status and, if online,
retries once. This does not rejoin Wi-Fi, reopen a socket or resend data.

## Automated checks

`make test-agon-network-settings` checks the default and saved choice in Fab.
`make test-agon-network-runtime` drives the real Browser through a fake
PerryNet module at both resolutions, including Stop and navigation after
the driver file is removed from the test card. It also checks a 19 KB
spool/save and proxy request. `make test-agon-network-runtime-at` verifies
that the same app routes to the AT module when Settings selects it. `make
test-agon-net` covers the real driver protocols on the host.

With a native Fab installation supporting `--uart1-device`, run the release
Browser and PerryNet driver against a local serial peer (no Internet access).
Set `FAB_ROOT` to the directory containing `bin/fab-agon-emulator` and
`share/fab-agon-emulator`. The Browser test checks adapter handoff from Net
Test, DNS and TCP retries, mouse movement during a close-delimited response
and early rejection of a GIF. The Telnet test checks rejoin, explicit and
default ports, retry and keyboard and mouse after quitting. It drops the first
close request and fails the first Net Test lookup after Tab, D, Q.
These tests do not measure board performance.

```sh
AGON_BROWSER_UART="$FAB_ROOT" AGON_BROWSER_CORE_ONLY=1 AGON_BROWSER_REAL=1 \
  xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py QA/AGON/CARD
make agon-browser-card
AGON_BROWSER_UART="$FAB_ROOT" AGON_TELNET_ONLY=1 \
  xvfb-run -a -s "-screen 0 1024x768x24" python3 tools/test_agon_boot.py build/agon-browser-card
```

## Firmware recovery

Before replacing the module firmware, keep a verified full flash backup
and record the module identity and flash settings privately. A backup may
include saved Wi-Fi credentials. Restore only the matching module's image;
this also restores the settings from the time of the backup.
