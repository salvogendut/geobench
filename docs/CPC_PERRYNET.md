# CPC networking with PicoTron/232/W

**Port status:** The CPC Telnet menu, configuration keys, colour presets and
25-row session follow PicoTerm, and unrecognized joystick keys no longer clear
the screen. This is not yet a literal 1:1 PicoTerm port: XON/XOFF flow control,
selectable bus pacing and the full PicoTerm
character set and CRTC scrolling are still absent. The CPC app currently uses
GEOBENCH's terminal renderer and its separate network driver module.

Telnet and Browser can use the PicoTron/232/W's PerryNet v1 Wi-Fi firmware
on the same GEOBENCH card as the M4 and Albireo drivers. Storage selection
does not change. The optional module is on the **card**, not the boot floppy.

1. Use the adapter's CPC firmware and the MX4 connection. For unattended startup, save the
   credentials and enable auto-connect using PicoTron's setup tool. GEOBENCH
   does not need the password and does not change the radio's saved settings.
2. Open **System > Settings > Network**, choose **PerryNet**, then restart
   GEOBENCH. Choosing **Native** restores M4 TCP on M4 or Net4CPC on Albireo
   at the next startup. Neither choice interrupts a current connection.
   The selector saves to `NETWORK=` in the root `GEOBENCH.CFG`; you can also
   set it there manually to `PERRYNET` or `NATIVE` (the default).
3. Open `TELNET.APP`. Its Mode 2 main menu follows PicoTerm: **S** refreshes
   status, **R** rejoins Wi-Fi, **O** opens configuration, **C** connects and
   **Q** quits to GEOBENCH. If offline, Telnet uses the same recovery as
   PicoTron's `software/nettest/NETTEST.BAS`: check the loaded SSID, issue
   one JOIN and poll STATUS once a second for up to 35 seconds. Esc stops
   waiting; it does not turn off the radio. An existing connection or a join
   already in progress is not restarted. No credentials are written.
4. Choose **Wi-Fi / TCP** with **M** and **PicoTron Wi-Fi** with **V** on the
   configuration page, then return to the menu and press **C**. Connect performs the
   same check, so a separate refresh is optional. Try a known
   LAN server by IP and port, then by hostname to exercise DNS.
5. Disconnect Telnet, then **Q** to quit to the desktop and use Browser to open a known plain HTTP URL.
   For a local test, run `python3 -m http.server 8000` on a LAN computer
   in a directory with a small `index.html`; open
   `http://<computer-ip>:8000/`. Leave the Browser proxy blank for this check.
   Browser's existing optional GB-proxy support is unchanged; PerryNet does
   not itself add HTTPS. `DIAG/NETTEST.APP` also uses the selected backend.

The CPC selects Wi-Fi with control **33 decimal** at port `&FBD1` on first
network use, not at boot. Data uses `&FBD0`; no PCW baud selection or modem
commands are involved. A second network client cannot take over an active
connection. Disconnect the first client before switching. Do not select a
different route or drain the stream from the USB console during a session.
On the configuration page, **M** selects RS232 and **J** selects the serial
adapter independently of the network: choose **PicoTron DB9**, set the peer's
baud with **B**, return to the menu and press **C**.
The app selects RS232 (control
32) and waits for the board to confirm the speed. No SSID, Wi-Fi join, DNS,
Telnet negotiation or modem hang-up is involved. Disconnect before switching
ports; a subsequent PicoTron network connection selects Wi-Fi again.
**USIFAC II** uses the legacy CPC serial-board path instead.

## CPC terminal

The CPC app ports the session and terminal state machines from PicoTron's
`software/picoterm` ([PicoTerm license](licenses/PICOTERM.txt)) to
GEOBENCH's socket, menu and screen services. The
PerryNet module starts at PicoTerm's safe bus pace, then tries three checked
echo frames before enabling faster Wi-Fi transfers. A failed echo keeps the
safe pace; socket data is never replayed to test timing. The CPC card kernels
keep the active network module in its bank between calls, for Net4CPC, M4 and
PerryNet alike. Loading a dialog or other module in that space invalidates it.

- The landing page is PicoTerm's **main menu**, also shown after a failed, cancelled or
  disconnected session. **O** opens configuration. Network starts at the desktop's
  configured default unless a saved Telnet choice overrides it. No connection is opened at launch.
- The initial theme is **amber on black**. In configuration, **W** saves the
  current connection, terminal, host and colour choices to `TELNET.CFG` in the
  boot drive's root. The file is a versioned GEOBENCH record, not PicoTerm's
  text `PICOTERM.CFG`. Telnet loads it at the next launch; an invalid record
  leaves the defaults in place. A failed save reports an error on the page.
- Telnet negotiates BINARY, ECHO, SGA, terminal type ANSI and **80x25**.
  The COPY command bar temporarily covers row 25; it is restored on return to
  the terminal. Use **X** on the configuration page for raw TCP before connecting
  to a service that doesn't speak Telnet.
- **COPY** or **Ctrl-]** focuses the session bar without changing screen mode. **E** cycles
  local echo (auto/on/off), **N** Return (auto/CR/CRLF), **B** DEL (127/8),
  **M** ANSI/ASCII, and **D** disconnects to the main menu. Remote hang-up also
  returns there. **Q** on the main menu quits to the Mode 1 desktop.
  COPY or Esc returns keyboard focus to the host.
  These settings apply to the running app on every CPC transport.
- In fullscreen, arrows go to the host. Shift or Ctrl with Up/Down sends
  Page Up/Down; with Left/Right it sends Home/End. CLR sends Delete, Esc
  goes to the host when typing.
- The terminal supports cursor positioning, insert/delete, scrolling regions,
  delayed wrap and reverse video. It uses GEOBENCH's ASCII fonts; this is
  not the standalone program's extended character set or theme editor.
  Serial flow control is not implemented; start at 9600 for a text session.
  No BASIC loader or
  `PICOTERM.CFG` is needed.
- **No PicoTron reply** means there was no matching protocol reply; check the
  CPC firmware, MX4 and that `GBENCH/GBNETPN.MOD` was updated alongside
  `GBENCH/TELNET.APP`. **No SSID set on board** means communication worked
  but there were no loaded credentials. **Access point not found**, **Join
  failed** and **Wi-Fi join timed out** are radio/join results, not DNS or
  Telnet-server errors.

## Developer check

With the `1984` and `picotron232w` source checkouts beside GEOBENCH and
`PICO_SDK_PATH` pointing to a Pico SDK with lwIP headers, run
`make test-cpc-perrynet`. It runs the SDCC-built CPC modules on 1984's Z80
core against PicoTron's production protocol and TCP implementation with
simulated radio/lwIP callbacks. It also exercises the packaged Telnet app:
refresh, timeout/cancel, connect, negotiation, fullscreen pixels, terminal keys,
disconnect, reconnect and quit. The harness checks the interval between Z80 port cycles, not
physical MX4 timing or RF.

After a CPC build, `make test-cpc-albireo` checks the Albireo storage path
separately. It runs the kernel against 1984's CH376 and a copy of the QA image,
checks prefix and offset reads, and verifies that a storage filename left in
the transfer buffer cannot swallow a System-menu click.
