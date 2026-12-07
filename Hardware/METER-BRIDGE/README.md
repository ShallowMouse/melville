# METER BRIDGE — Hawthorne's and WHITMAN's meters on a 1920 x 480 screen

A Raspberry Pi Zero 2 W and a 1920 x 480 bar screen (HDMI) showing MELVILLE's meters as LED
bargraphs: Hawthorne's tracks (up to 96, on two rows past 40) and its master, or WHITMAN's
channels and its main pair. It follows what you're doing — Hawthorne's tracks while anything is
armed or recording, WHITMAN's channels otherwise — or stays on one: TWAIN's **METER BRIDGE**
keys (FOLLOW / HAWTHORNE / WHITMAN), on its window or a TWAIN surface (`/twain/meters/follow`,
`/hawthorne`, `/whitman`).

The bars: green to -12 dBFS (0 VU is -18 dBFS), amber to -3, red above; up at once, down at
26 dB/s; the peak held 1.5 s; a clip lamp over each bar for 2 s. Armed tracks' names are red,
flashing while recording. Track colours from the reel show on the name strips.

## What you need

- Raspberry Pi Zero 2 W, a good 5 V 2.5 A supply, a 16 GB+ microSD card
- a 1920 x 480 HDMI screen (8.8" bar screens) and a mini-HDMI to HDMI cable
- the network: **Wi-Fi**, or a **micro-USB OTG Ethernet adapter** for a cable (either works; if
  both are connected the cable wins)
- a push button for **PAIR**: between **GPIO17 (pin 11)** and **GND (pin 9)**

## Putting it on

1. **Raspberry Pi Imager**: *Raspberry Pi OS Lite (64-bit)*. In its settings (the cog / *Edit
   settings*): a hostname (`meterbridge`), a user and password, your **Wi-Fi** (skip it for a cable
   only), and **SSH** on. Write the card, put it in the Pi, power up.
2. From a computer on the same network: `ssh <user>@meterbridge.local`, then:

   ```
   curl -fsSL https://github.com/ShallowMouse/Melville-Releases/releases/latest/download/meterbridge-install.sh | sudo bash
   ```

   It installs what it needs, checks the software is signed by MELVILLE, sets the screen up and
   starts. Screen mounted upside down or on its side: add `-s -- --rotate 180` (or 90 / 270) after
   `sudo bash`. A screen that comes up in the wrong mode: `-s -- --mode 1920x480`. Then
   `sudo reboot`.

## Finding MELVILLE (nothing to type in)

As with the HAWTHORNE box: it takes its address from the router and calls out to the network
until MELVILLE answers (MELVILLE listens on UDP 8100 and answers on 9100 — the defaults).

1. MELVILLE → INTERFACE → CONTROL SURFACE: *Heard from …: METER BRIDGE* → **ADD METER BRIDGE**.
2. **PAIR**: the screen asks *PAIR WITH MELVILLE?* — press the **PAIR** button, or ENTER on a USB
   keyboard, or run `sudo meterbridge-pair` on the Pi, within 30 seconds. It makes a new key and
   gives it to MELVILLE.
3. **SETTINGS** (once paired): a fixed address instead of the router's, or MELVILLE at a fixed
   address (for another VLAN, where a call-out can't reach), and the screen on or off. A network
   change is tried for 30 s: if it can't reach MELVILLE with it, it goes back.
4. **UPDATE**: MELVILLE carries the newest meter bridge software and offers it when the bridge
   runs an older one. It's signed; the bridge takes nothing else, and goes back to the version
   before if a new one won't start.

**PAIR held 5 seconds**: back to the router's address and finding MELVILLE by itself (its pairing
stays).

## The software

`app/` is what runs on the Pi (Python 3 and pygame, drawing straight to the screen — no desktop):
`meterbridge.py` (the meters, finding MELVILLE, pairing, settings), `net.py` (its address, through
NetworkManager), `update.py` (taking updates), `osc.py`. `launch.py` starts it and undoes a bad
update; `meterbridge.service` runs it. Bump `app/VERSION` when it changes: MELVILLE's build signs
it (`make_release.py`, with the `FIRMWARE_SIGNING_KEY` secret, checked against
`signing_key.pem` — the same key as the HAWTHORNE box), carries it, and puts the installer on the
release.

Trying it on a computer: `METERBRIDGE_WINDOW=1 METERBRIDGE_STATE=/tmp/mb METERBRIDGE_HTTP=8080 python3 app/meterbridge.py`
(Esc quits). A MELVILLE on the same computer: list it as a METER BRIDGE at 127.0.0.1.

## If the screen stays black (or the log says "EGL not initialised")

It draws through KMS/DRM, which wants Mesa's EGL and GBM; the installer adds them and switches
the KMS display driver on (reboot after). If KMS/DRM still won't start, the bridge tries each
DRM card in turn and then draws straight onto the framebuffer (/dev/fb0) instead — slower, but
it works. `journalctl -u meterbridge` says which it used.

## Designing its pages

TWAIN → the meter bridge key → **Design its pages...** lays out each bridge's own HAWTHORNE,
WHITMAN and TIME pages: drag blocks (track meters, the master, a big VU, the top bar, the tape
counter, bar.beat, the deck's state, a REC lamp, the marker, the markers list, a scope, the reel's
name, your own labels) onto a picture of its screen, move and size them. They're placed in
fractions of the screen, so a design fits any bridge from 1920 x 480 to 4K. A page with no design
is the built-in one, which lays itself out to fit (more rows on a squarer screen).

## Its boot: the MELVILLE logo

The installer quietens the Pi's boot (the kernel's text goes to a console nobody sees, no
raspberries, no cursor, no rainbow square) and puts the MELVILLE logo up as soon as the screen's
there (meterbridge-splash.service copies a picture the bridge leaves ready, turned the way its
screen is). Then the bridge powers on: its LEDs sweep up and fall back behind the logo, and it
fades into its meters. (A second of black while the Pi's firmware starts can't be helped.)
Courier Prime: SIL Open Font Licence (CourierPrime-OFL.txt).

