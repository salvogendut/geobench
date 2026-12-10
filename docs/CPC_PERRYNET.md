# CPC networking with PicoTron/232/W

Telnet and Browser can use the PicoTron/232/W's PerryNet v1 Wi-Fi firmware
on the same GEOBENCH card as the M4 and Albireo drivers. Storage selection
does not change. The optional module is on the **card**, not the boot floppy.

1. Use the adapter's CPC firmware and the MX4 connection. Join the WLAN and
   confirm the adapter has an IPv4 address. For unattended startup, save the
   credentials and enable auto-connect using PicoTron's setup tool. GEOBENCH
   does not need the password and does not change the radio's saved settings.
2. Open **System > Settings > Network**, choose **PerryNet**, then restart
   GEOBENCH. Choosing **Native** restores M4 TCP on M4 or Net4CPC on Albireo
   at the next startup. Neither choice interrupts a current connection.
   The selector saves to `NETWORK=` in the root `GEOBENCH.CFG`; you can also
   set it there manually to `PERRYNET` or `NATIVE` (the default).
3. In Telnet choose **Connect (net)...**, not **Connect serial**. Try a known
   LAN server by IP and port, then by hostname to exercise DNS.
4. Disconnect Telnet, then use Browser to open a known plain HTTP URL.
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
The adapter stays in Wi-Fi mode after close; to use DB9 again, exit GEOBENCH
and select RS232 (control 32) or reset the CPC.

## Developer check

With the `1984` and `picotron232w` source checkouts beside GEOBENCH and
`PICO_SDK_PATH` pointing to a Pico SDK with lwIP headers, run
`make test-cpc-perrynet`. It runs the SDCC-built CPC modules on 1984's Z80
core against PicoTron's production protocol and TCP implementation with
simulated radio/lwIP callbacks. It does not test physical MX4 timing or RF.

After a CPC build, `make test-cpc-albireo` checks the Albireo storage path
separately. It runs the kernel against 1984's CH376 and a copy of the QA image,
checks prefix and offset reads, and verifies that a storage filename left in
the transfer buffer cannot swallow a System-menu click.
