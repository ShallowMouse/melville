#!/usr/bin/env python3
"""MELVILLE's meter bridge: a Raspberry Pi Zero 2 W and a 1920 x 480 screen showing Hawthorne's track
meters or WHITMAN's channel meters, as LED bargraphs.

It finds MELVILLE by itself (a broadcast hello on UDP 8100 until MELVILLE answers on 9100), as the
HAWTHORNE box does; MELVILLE then sends it, 30 times a second:
  /meters/levels  i source (0 Hawthorne, 1 WHITMAN), i recording, b one byte a meter
                  (0 silence, else 1 + (dBFS + 80) * 2.5)
  /meters/layout  i source (2: the time page), i mains, s names (a line each), s armed, s colours, s title, i busy
  /meters/config  i rotate, i rate, i rows (0 by itself), i speed (0 peak, 1 VU), f hold, i mains, i clock
                  (TWAIN's METER BRIDGE settings, taken at once)
  /meters/time    s counter, s bar.beat, i deck (0 stop 1 play 2 rec 3 ffw 4 rew 5 reverse), s marker, s reel
  /meters/page    i page (0 HAWTHORNE, 1 WHITMAN, 2 TIME), s its design (JSON; "" the built-in page)
  /meters/markers s the song's markers (a line each), i the one the tape's in (-1 none)
  /meters/scope   b the mix's L R pairs (a signed byte each), f the correlation
and pairing, settings and updates go as they do for HAWTHORNE (see MELVILLE's UI/OscControl.h).

A push button between GPIO17 (pin 11) and GND (pin 9) is its PAIR button (any key on a keyboard, or
a touch, does too); held 5 seconds it goes back to DHCP and finding MELVILLE by itself."""
import json
import math
import os
import secrets
import socket
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import net      # noqa: E402
import osc      # noqa: E402
import pages    # noqa: E402
import splash   # noqa: E402
import update   # noqa: E402

VERSION = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "VERSION")).read().strip()
MELVILLE_PORT, OWN_PORT = 8100, 9100
STATE_DIR = os.environ.get("METERBRIDGE_STATE", "/var/lib/meterbridge")
NAME = "METER BRIDGE"
INTRO_S = 2.8              # the power-on sweep, on starting
PAIR_FILE = os.environ.get("METERBRIDGE_PAIR_FILE", "/run/meterbridge-pair")   # ("sudo meterbridge-pair": PAIR from a shell)


# --------------------------------------------------------------------------------------------- state
class State:
    """What it keeps: its key, its network settings, the last MELVILLE, the screen on or off."""

    def __init__(self):
        self.path = os.path.join(STATE_DIR, "state.json")
        try:
            os.makedirs(STATE_DIR, exist_ok=True)
        except OSError:
            self.path = os.path.expanduser("~/.meterbridge.json")
        d = {}
        try:
            d = json.load(open(self.path))
        except (OSError, ValueError):
            pass
        self.key = d.get("key") or secrets.token_hex(16)
        self.net = d.get("net", {"fixedIp": False, "ip": "", "mask": "255.255.255.0", "gateway": "", "dns": "",
                                 "fixedMelville": False, "melvilleIp": ""})
        self.melville_last = d.get("melvilleLast", "")
        self.screen = d.get("screen", True)
        self.trial = d.get("trial")          # a network change being tried: {"was": {...}, "since": t}
        self.result = d.get("result", "")    # "kept" / "reverted", to tell MELVILLE when it's heard again
        self.save()

    def save(self):
        try:
            tmp = self.path + ".tmp"
            json.dump({"key": self.key, "net": self.net, "melvilleLast": self.melville_last, "screen": self.screen,
                       "trial": self.trial, "result": self.result}, open(tmp, "w"))
            os.replace(tmp, self.path)
        except OSError:
            pass


# --------------------------------------------------------------------------------------------- link
class Link:
    """Talking to MELVILLE (its own thread for listening)."""

    def __init__(self, state, bridge):
        self.state, self.bridge = state, bridge
        self.serial = net.serial()
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        self.sock.bind(("", int(os.environ.get("METERBRIDGE_PORT", OWN_PORT))))
        self.melville = state.net["melvilleIp"] if state.net.get("fixedMelville") else ""
        self.last_heard = 0.0
        self.pair_asked = 0.0
        self.lock = threading.Lock()
        threading.Thread(target=self._listen, daemon=True).start()
        threading.Thread(target=self._keep_in_touch, daemon=True).start()

    # (out)
    def send(self, address, *args, to=None):
        to = to or self.melville
        if not to:
            return
        try:
            self.sock.sendto(osc.encode(address, *args), (to, MELVILLE_PORT))
        except OSError:
            pass

    def hello(self, to=None):
        self.send("/melville/hello", "meters", NAME, self.serial, VERSION, to=to)

    def connected(self):
        return self.last_heard and time.time() - self.last_heard < 6.0

    def _keep_in_touch(self):
        while True:
            if self.connected():
                self.hello()
                self.send("/melville/sync")
            else:
                # not hearing MELVILLE: call out to the whole network (and the last MELVILLE it knew)
                if self.state.net.get("fixedMelville") and self.state.net.get("melvilleIp"):
                    targets = [self.state.net["melvilleIp"]]
                else:
                    targets = net.broadcasts() + ["255.255.255.255"]
                    if self.state.melville_last:
                        targets.append(self.state.melville_last)
                for t in dict.fromkeys(targets):
                    self.hello(t)
                    self.send("/melville/sync", to=t)
            self._check_trial()
            time.sleep(2.0 if not self.connected() else 3.0)

    # (in)
    def _listen(self):
        while True:
            try:
                data, (host, _) = self.sock.recvfrom(65536)
            except OSError:
                time.sleep(0.2)
                continue
            fixed = self.state.net.get("fixedMelville") and self.state.net.get("melvilleIp")
            if fixed and host != self.state.net["melvilleIp"]:
                continue
            for address, args in osc.decode(data):
                if not (address.startswith("/meters/") or address.startswith("/melville/")):
                    continue
                first = not self.connected()
                self.melville = host
                self.last_heard = time.time()
                if host != self.state.melville_last:
                    self.state.melville_last = host
                    self.state.save()
                if first:
                    self.hello()
                    if self.state.result:
                        self.send("/melville/settings/result", self.serial, self.state.result)
                        self.state.result = ""
                        self.state.save()
                self._handle(address, args)

    def _handle(self, a, args):
        if a == "/meters/levels" and len(args) >= 3:
            self.bridge.levels(args[0], args[1], args[2])
        elif a == "/meters/layout" and len(args) >= 7:
            self.bridge.layout(args[0], args[1], args[2], args[3], args[4], args[5], args[6])
        elif a == "/meters/config" and len(args) >= 7:
            self.bridge.configure(*args[:7])
        elif a == "/meters/time" and len(args) >= 5:
            self.bridge.tape(*args[:5])
        elif a == "/meters/page" and len(args) >= 2:
            self.bridge.page(args[0], args[1])
        elif a == "/meters/markers" and len(args) >= 2:
            self.bridge.set_markers(args[0], args[1])
        elif a == "/meters/scope" and len(args) >= 2:
            self.bridge.set_scope(args[0], args[1])
        elif a == "/melville/pair":
            self.pair_asked = time.time()
            self.bridge.asking = True
        elif a == "/melville/settings/get":
            self.settings_now()
        elif a == "/melville/settings":
            self.settings(args)

    # pairing: MELVILLE asks; the PAIR button (or a key, or a touch) says yes
    def pair_yes(self):
        if not self.pair_asked or time.time() - self.pair_asked > 30:
            return False
        self.state.key = secrets.token_hex(16)      # a new key: any MELVILLE that had the old one can't update it now
        self.state.save()
        self.send("/melville/paired", self.serial, self.state.key)
        self.pair_asked = 0
        self.bridge.asking = False
        self.bridge.flash("PAIRED WITH MELVILLE")
        return True

    def pair_tick(self):
        if self.pair_asked and time.time() - self.pair_asked > 30:
            self.send("/melville/pair/declined", self.serial)
            self.pair_asked = 0
            self.bridge.asking = False

    # settings (MELVILLE's SETTINGS window for it)
    def settings_now(self):
        ip, mask, gw, dns = net.now()
        n = self.state.net
        self.send("/melville/settings/now", self.serial, "fixed" if n.get("fixedIp") else "dhcp", ip, mask, gw, dns,
                  n.get("ip", ""), n.get("mask", ""), n.get("gateway", ""), n.get("dns", ""),
                  "fixed" if n.get("fixedMelville") else "auto", n.get("melvilleIp", ""), self.melville,
                  "on" if self.state.screen else "off", VERSION)

    def refuse(self, why):
        self.send("/melville/settings/refused", self.serial, why)

    def settings(self, a):
        a = [str(x) for x in a]
        if len(a) < 9:
            return self.refuse("MELVILLE sent too little")
        import hmac
        if not hmac.compare_digest(a[0], self.state.key):
            return self.refuse("not paired with this MELVILLE: pair it again")
        want = {"fixedIp": a[1] == "fixed", "ip": a[2].strip(), "mask": a[3].strip(), "gateway": a[4].strip(),
                "dns": a[5].strip(), "fixedMelville": a[6] == "fixed", "melvilleIp": a[7].strip()}
        if want["fixedIp"]:
            if not net.valid_address(want["ip"]):
                return self.refuse("the bridge's address isn't an address")
            if not net.valid_mask(want["mask"]):
                return self.refuse("the subnet mask isn't one")
            if want["gateway"] and not net.valid_address(want["gateway"]):
                return self.refuse("the gateway isn't an address")
            if want["dns"] and not net.valid_address(want["dns"]):
                return self.refuse("the DNS server isn't an address")
        if want["fixedMelville"] and not net.valid_address(want["melvilleIp"]):
            return self.refuse("MELVILLE's address isn't an address")
        # the screen: straight away
        self.state.screen = a[8] != "off"
        self.state.save()
        n = self.state.net
        same = (want["fixedIp"] == n.get("fixedIp") and want["fixedMelville"] == n.get("fixedMelville")
                and (not want["fixedIp"] or all(want[k] == n.get(k) for k in ("ip", "mask", "gateway", "dns")))
                and (not want["fixedMelville"] or want["melvilleIp"] == n.get("melvilleIp")))
        if same:
            return self.send("/melville/settings/done", self.serial, "kept")
        # the network: tried for 30 s, kept only if MELVILLE is heard with it
        self.send("/melville/settings/done", self.serial, "trying")
        self.state.trial = {"was": dict(n), "since": time.time()}
        self.state.net = want
        self.state.save()
        self.bridge.flash("TRYING THE NEW NETWORK")
        threading.Thread(target=self._apply_network, args=(want,), daemon=True).start()

    def _apply_network(self, n):
        if n["fixedMelville"]:
            self.melville = n["melvilleIp"]
        self.last_heard = 0
        net.apply(n["fixedIp"], n["ip"], n["mask"], n["gateway"], n["dns"])

    def _check_trial(self):
        t = self.state.trial
        if not t:
            return
        if self.connected() and time.time() - t["since"] > 3:
            self.state.trial = None
            self.send("/melville/settings/result", self.serial, "kept")
            self.state.save()
        elif time.time() - t["since"] > 30:
            # couldn't reach MELVILLE with it: back to what it had
            was = t["was"]
            self.state.net = was
            self.state.trial = None
            self.state.result = "reverted"
            self.state.save()
            self.bridge.flash("NEW NETWORK DIDN'T WORK: BACK TO THE OLD ONE")
            net.apply(was.get("fixedIp", False), was.get("ip", ""), was.get("mask", ""), was.get("gateway", ""), was.get("dns", ""))
            self.melville = was["melvilleIp"] if was.get("fixedMelville") else ""

    def network_reset(self):
        """The PAIR button held 5 s: DHCP, and find MELVILLE by itself (pairing kept)."""
        self.state.net = {"fixedIp": False, "ip": "", "mask": "255.255.255.0", "gateway": "", "dns": "",
                          "fixedMelville": False, "melvilleIp": ""}
        self.state.trial = None
        self.state.save()
        self.melville = ""
        self.last_heard = 0
        self.bridge.flash("NETWORK RESET: DHCP, FINDING MELVILLE")
        threading.Thread(target=net.apply, args=(False,), daemon=True).start()


# --------------------------------------------------------------------------------------------- meters
# the scale: dBFS to height (0..1), more room at the top where it matters
SCALE = [(-60.0, 0.0), (-50.0, 0.06), (-40.0, 0.14), (-30.0, 0.26), (-24.0, 0.35), (-18.0, 0.45),
         (-12.0, 0.58), (-9.0, 0.66), (-6.0, 0.75), (-3.0, 0.86), (0.0, 0.96), (3.0, 1.0)]
MARKS = [0, -3, -6, -9, -12, -18, -24, -30, -40, -50]
AMBER_FROM, RED_FROM = -12.0, -3.0          # (0 VU is -18 dBFS: amber from +6 VU, red from 3 dB below full scale)
FALL_DB_PER_S, HOLD_S, CLIP_HOLD_S = 26.0, 1.5, 2.0


def height_of(db):
    if db <= SCALE[0][0]:
        return 0.0
    for (d0, h0), (d1, h1) in zip(SCALE, SCALE[1:]):
        if db <= d1:
            return h0 + (h1 - h0) * (db - d0) / (d1 - d0)
    return 1.0


class Bridge:
    """What the screen shows (written by the link's thread, read by the drawing)."""

    def __init__(self):
        self.lock = threading.Lock()
        self.source, self.mains, self.busy, self.recording = -1, 0, False, False
        self.names, self.armed, self.colours, self.title = [], [], [], ""
        self.level = []                     # dBFS, newest from MELVILLE
        self.shown, self.hold, self.hold_at, self.clip_at = [], [], [], []
        self.levels_at = 0.0
        self.layout_rev = 0
        self.asking = False
        self.message, self.message_at = "", 0.0
        # TWAIN's settings (None: as the options file says)
        self.rotate, self.rate, self.rows, self.speed, self.hold_s = None, 30, 0, 0, HOLD_S
        self.show_mains, self.clock = True, True
        self.config_rev = 0
        # the tape transport
        self.counter, self.bar_beat, self.deck, self.marker, self.reel, self.time_at = "", "", 0, "", "", 0.0
        # designed pages (MELVILLE's page designer; none: the built-in ones), markers, the scope
        self.pages, self.page_text = {}, {}
        self.markers, self.marker_now = [], -1
        self.scope, self.corr, self.scope_at = [], 0.0, 0.0

    def page(self, which, text):
        text = str(text)
        with self.lock:
            if self.page_text.get(int(which)) == text:
                return
            self.page_text[int(which)] = text
            try:
                design = pages.parse(json.loads(text)) if text.strip() else []
            except ValueError:
                design = []
            if design:
                self.pages[int(which)] = design
            else:
                self.pages.pop(int(which), None)

    def set_markers(self, lines, now):
        with self.lock:
            self.markers = [m for m in str(lines).split("\n") if m] if lines else []
            self.marker_now = int(now)

    def set_scope(self, blob, corr):
        b = bytes(blob)
        pts = []
        for k in range(0, len(b) - 1, 2):
            l, r = b[k], b[k + 1]
            pts.append(((l - 256 if l > 127 else l) / 127.0, (r - 256 if r > 127 else r) / 127.0))
        with self.lock:
            self.scope, self.corr, self.scope_at = pts, float(corr), time.time()

    def configure(self, rotate, rate, rows, speed, hold, mains, clock):
        with self.lock:
            new = (int(rotate) % 360 if int(rotate) in (0, 90, 180, 270) else 0, max(10, min(60, int(rate))),
                   max(0, min(3, int(rows))), 1 if int(speed) else 0, max(0.0, min(30.0, float(hold))), bool(mains), bool(clock))
            old = (self.rotate, self.rate, self.rows, self.speed, self.hold_s, self.show_mains, self.clock)
            if new != old:
                (self.rotate, self.rate, self.rows, self.speed, self.hold_s, self.show_mains, self.clock) = new
                self.config_rev += 1

    def tape(self, counter, bar_beat, deck, marker, reel):
        with self.lock:
            self.counter, self.bar_beat, self.deck = str(counter), str(bar_beat), int(deck)
            self.marker, self.reel, self.time_at = str(marker), str(reel), time.time()

    def layout(self, source, mains, names, armed, colours, title, busy):
        names = [n for n in str(names).split("\n")] if names else []
        with self.lock:
            changed = source != self.source or names != self.names
            self.source, self.mains, self.busy, self.title = source, int(mains), bool(busy), str(title)
            self.names = names
            self.armed = [c == "1" for c in str(armed)] + [False] * len(names)
            cols = str(colours).split(",") if colours else []
            self.colours = [(int(c[0:2], 16), int(c[2:4], 16), int(c[4:6], 16)) if len(c) == 6 else None for c in cols] + [None] * len(names)
            if changed:
                n = len(names)
                self.level = [-120.0] * n
                self.shown = [-120.0] * n
                self.hold = [-120.0] * n
                self.hold_at = [0.0] * n
                self.clip_at = [0.0] * n
                self.layout_rev += 1

    def levels(self, source, recording, blob):
        with self.lock:
            if source != self.source:
                return
            self.recording = bool(recording)
            now = time.time()
            for i, code in enumerate(blob[:len(self.level)]):
                db = -120.0 if code == 0 else (code - 1) / 2.5 - 80.0
                self.level[i] = max(self.level[i], db)          # (the drawing takes it)
            self.levels_at = now

    def flash(self, text):
        self.message, self.message_at = text, time.time()


# --------------------------------------------------------------------------------------------- drawing
class Framebuffer:
    """/dev/fb0, drawn on directly: for when SDL's KMS/DRM won't start (no EGL)."""

    def __init__(self, path=None):
        import mmap
        self.path = path or os.environ.get("METERBRIDGE_FB", "/dev/fb0")
        name = os.path.basename(self.path)
        sysfs = os.environ.get("METERBRIDGE_FB_SYSFS", "/sys/class/graphics/" + name)     # (tests: a stand-in)

        def read(f):
            with open(os.path.join(sysfs, f)) as fh:
                return fh.read().strip()
        self.w, self.h = (int(v) for v in read("virtual_size").split(","))
        self.bpp = int(read("bits_per_pixel"))
        try:
            self.stride = int(read("stride"))
        except (OSError, ValueError):
            self.stride = self.w * self.bpp // 8
        if self.bpp not in (16, 32):
            raise RuntimeError("%s: %d bits a pixel" % (self.path, self.bpp))
        self.file = open(self.path, "r+b")
        self.map = mmap.mmap(self.file.fileno(), self.stride * self.h)

    def surface(self, pg):
        masks = (0xF800, 0x07E0, 0x001F, 0) if self.bpp == 16 else (0xFF0000, 0x00FF00, 0x0000FF, 0)
        self.frame = pg.Surface((self.w, self.h), 0, self.bpp, masks)
        return self.frame

    def show(self, surface):
        data = surface.get_buffer().raw
        row = self.w * self.bpp // 8
        pitch = surface.get_pitch()
        if pitch == row == self.stride:
            self.map.seek(0)
            self.map.write(data)
        else:
            for y in range(self.h):
                self.map[y * self.stride:y * self.stride + row] = data[y * pitch:y * pitch + row]


class Screen:
    def __init__(self, bridge, link, state):
        import pygame
        self.pg = pygame
        self.bridge, self.link, self.state = bridge, link, state
        self.fb = None
        if os.environ.get("METERBRIDGE_WINDOW"):
            pygame.display.init()
            w, h = 1920, 480
            self.display = pygame.display.set_mode((w, h))
        else:
            self.display, w, h = self._open_screen()
        pygame.font.init()
        try:
            pygame.mouse.set_visible(False)
        except pygame.error:
            pass
        self.dw, self.dh = w, h
        self.env_rotate = int(os.environ.get("METERBRIDGE_ROTATE", "0") or 0)
        self._set_rotation(None)
        self.rev = -1
        self.config_rev = -1
        pages.height_of = height_of
        self.pages = pages.Pages(self)
        self.started = time.time()
        self.cols = []
        self.clock = pygame.time.Clock()
        self.last = time.time()
        self.born = self.last

    def _open_screen(self):
        """The screen: SDL's KMS/DRM on each DRM card in turn (newer kernels put the display on
        card1, the 3D unit on card0); if none comes up (no EGL / GBM), straight onto the Linux
        framebuffer (/dev/fb0) instead."""
        pg = self.pg
        why = []
        # the framebuffer first: KMS/DRM through SDL can open happily and still show nothing (a
        # Zero 2 W on Trixie did); METERBRIDGE_DRIVER=kms in the options tries KMS/DRM first
        fb_path = os.environ.get("METERBRIDGE_FB", "/dev/fb0")
        if os.environ.get("METERBRIDGE_DRIVER", "fb") != "kms" and os.path.exists(fb_path):
            try:
                return self._framebuffer("the framebuffer, as usual")
            except (OSError, RuntimeError, ValueError) as e:
                why.append("%s: %s" % (fb_path, e))
        if os.environ.get("SDL_VIDEODRIVER", "kmsdrm") in ("kmsdrm", "fbdev"):
            cards = sorted(int(n[4:]) for n in os.listdir("/dev/dri") if n.startswith("card") and n[4:].isdigit()) \
                if os.path.isdir("/dev/dri") else []
            for index in (cards or [0]):
                os.environ["SDL_VIDEODRIVER"] = "kmsdrm"
                os.environ["SDL_KMSDRM_DEVICE_INDEX"] = str(index)
                try:
                    pg.display.init()
                    info = pg.display.Info()
                    w, h = info.current_w or 1920, info.current_h or 480
                    return pg.display.set_mode((w, h), pg.FULLSCREEN), w, h
                except pg.error as e:
                    why.append("card%d: %s" % (index, e))
                    pg.display.quit()
        return self._framebuffer("KMS/DRM didn't start (%s)" % ("; ".join(why) or "not tried"))

    def _framebuffer(self, why):
        pg = self.pg
        fb = Framebuffer()                     # (raises if there's no framebuffer)
        print("meter bridge: drawing on %s, %dx%d %d-bit (%s)" % (fb.path, fb.w, fb.h, fb.bpp, why), flush=True)
        os.environ["SDL_VIDEODRIVER"] = "dummy"          # (events and fonts still want a display)
        pg.display.init()
        self.fb = fb
        return fb.surface(pg), fb.w, fb.h

    def _intro(self, t):
        """Powering on: the logo (as the boot splash left it), the LEDs behind it sweeping up to the
        top and falling back, the peak lamps flashing once, then the logo fading into the bridge."""
        pg, c = self.pg, self.canvas
        if self.logo is None or self.logo.get_size() != (self.W, self.H):
            self.logo = splash.draw(pg, (self.W, self.H), clear=True)
        c.fill(splash.BG)
        n = 40
        w = self.W / float(n)
        top = int(self.H * 0.08)
        tall = self.H - top * 2
        for i in range(n):
            # each column a little after the one to its left: up by 1.2 s, down by 2.2 s
            k = (t - 0.35 - i * 0.012) / 0.7
            up = 0.0 if k <= 0 else min(1.0, k) if k < 1.0 else max(0.0, 1.0 - (k - 1.0) * 0.9)
            if up <= 0:
                continue
            h = int(tall * up)
            x = int(i * w + w * 0.2)
            seg = max(2, self.S(3))
            for y in range(0, h, seg + self.S(1)):
                frac = y / float(tall)
                col = (60, 230, 90) if frac < 0.7 else (240, 200, 60) if frac < 0.88 else (255, 60, 44)
                pg.draw.rect(c, col, (x, self.H - top - y - seg, int(w * 0.6), seg))
            if 1.0 < k < 1.35:                 # (the peak lamps, as the sweep tops out)
                pg.draw.rect(c, (255, 40, 30), (x, top - self.S(8), int(w * 0.6), self.S(4)))
        # the logo over the sweep, then away at the end
        fade = 255 if t < INTRO_S - 0.6 else int(255 * max(0.0, (INTRO_S - t) / 0.6))
        self.logo.set_alpha(fade)
        c.blit(self.logo, (0, 0))

    def _set_rotation(self, twain):
        """TWAIN's rotation (or, until MELVILLE says, the options file's); a portrait screen on its side."""
        rot = twain if twain is not None else self.env_rotate
        if self.dh > self.dw:
            rot += 90                         # (a bar screen that says it's portrait, as most do: on its side first)
        self.rotate = rot % 360
        self.W, self.H = (self.dh, self.dw) if self.rotate in (90, 270) else (self.dw, self.dh)
        self.canvas = self.pg.Surface((self.W, self.H)) if self.rotate else self.display
        # everything sized for a 1920 x 480 bar, then scaled to this screen (a 3840 x 960 bar
        # draws twice as big; a 4K 16:9 screen, twice as big in more rows)
        self.k = max(1.0, min(self.W / 1920.0, self.H / 480.0))
        F = lambda px: self.pg.font.Font(None, self.S(px))
        self.font_title, self.font_name, self.font_scale, self.font_small = F(30), F(19), F(17), F(15)
        self.font_big, self.font_counter, self.font_mid = F(64), F(300), F(110)
        self.rev = -1                         # (laid out again)
        self.logo = None
        if self.fb is not None:               # (the boot splash, the way up the screen now is)
            try:
                splash.save_raw(self.pg, self.fb, self.rotate, os.path.join(STATE_DIR, "splash.raw"))
            except Exception as e:            # (never worth not starting over)
                print("meter bridge: no boot splash (%s)" % e, flush=True)

    def _font(self, px):
        """A font of this many pixels (kept: making one each frame is slow on a Zero)."""
        cache = self.__dict__.setdefault("_fonts", {})
        if px not in cache:
            cache[px] = self.pg.font.Font(None, px)
        return cache[px]

    def S(self, v):
        """A size on a 1920 x 480 bar, on this screen."""
        return max(1, int(round(v * self.k)))

    # ---- layout: one row of meters, or more (TWAIN's track layout; by itself two past 40)
    def _layout(self):
        pg = self.pg
        b = self.bridge
        n = len(b.names)
        self.cols = []
        S = self.S
        self.header = S(34)
        scale_w = S(40)
        # by itself: up to 40 tracks a row on a 4:1 bar, fewer as the screen gets squarer (more
        # rows on a 16:9 screen, so it fills with meters, not with very tall ones)
        per_row_max = max(8, int(40 * (self.W / float(self.H)) / 4.0))
        rows = b.rows if b.rows else max(1, -(-n // per_row_max))
        rows = max(1, min(rows, n)) if n else 1
        per_row = (n + rows - 1) // rows if n else 0
        row_h = (self.H - self.header) // rows
        name_h = S(22)
        self.meter_h = row_h - name_h - S(14)
        mains_gap = S(18)
        for r in range(rows):
            first = r * per_row
            count = min(per_row, n - first)
            if count <= 0:
                continue
            has_mains = b.mains and first + count == n
            usable = self.W - scale_w - S(10) - (mains_gap if has_mains else 0)
            w = max(8, usable // max(1, per_row))
            x = scale_w + S(4)
            y = self.header + r * row_h + S(6)
            for k in range(count):
                i = first + k
                if has_mains and i == n - b.mains:
                    x += mains_gap
                self.cols.append((i, pg.Rect(x + S(2), y, w - S(4), self.meter_h), pg.Rect(x + 1, y + self.meter_h + S(4), w - 2, name_h), r))
                x += w
        self.rows = rows
        self.row_h = row_h
        self.scale_w = scale_w
        # each column's LEDs, lit and unlit (drawn once)
        self.lit, self.unlit = {}, {}
        for _, rect, _, _ in self.cols:
            key = (rect.w, rect.h)
            if key not in self.lit:
                self.lit[key], self.unlit[key] = self._leds(rect.w, rect.h)

    def _leds(self, w, h):
        pg = self.pg
        lit = pg.Surface((w, h))
        unlit = pg.Surface((w, h))
        lit.fill((8, 8, 8))
        unlit.fill((8, 8, 8))
        seg, gap = self.S(3), self.S(1)
        y = h
        while y - seg >= 0:
            frac = (h - (y - seg / 2)) / h
            db = self._db_at(frac)
            if db >= RED_FROM:
                on, off = (255, 46, 36), (52, 12, 10)
            elif db >= AMBER_FROM:
                on, off = (255, 176, 32), (50, 34, 8)
            else:
                on, off = (60, 230, 80), (12, 40, 15)
            lit.fill(on, (0, y - seg, w, seg))
            unlit.fill(off, (0, y - seg, w, seg))
            y -= seg + gap
        return lit, unlit

    @staticmethod
    def _db_at(frac):
        for (d0, h0), (d1, h1) in zip(SCALE, SCALE[1:]):
            if frac <= h1:
                return d0 + (d1 - d0) * (frac - h0) / max(1e-6, h1 - h0)
        return SCALE[-1][0]

    # ---- a frame
    def frame(self):
        pg = self.pg
        for e in pg.event.get():
            if e.type in (pg.KEYDOWN, pg.MOUSEBUTTONDOWN, pg.FINGERDOWN):
                if e.type == pg.KEYDOWN and e.key == pg.K_ESCAPE and os.environ.get("METERBRIDGE_WINDOW"):
                    raise SystemExit
                self.link.pair_yes()
            elif e.type == pg.QUIT:
                raise SystemExit
        self.link.pair_tick()
        if time.time() - self.started < INTRO_S and not os.environ.get("METERBRIDGE_NO_INTRO"):
            self._intro(time.time() - self.started)
            self._present()
            shot = os.environ.get("METERBRIDGE_SHOT")
            if shot and time.time() - self.born > float(os.environ.get("METERBRIDGE_SHOT_AFTER", "8")):
                self.pg.image.save(self.canvas, shot)
                raise SystemExit
            self.clock.tick(60)
            return
        if os.path.exists(PAIR_FILE):                  # (PAIR from a shell on the Pi: root only, so as good as the button)
            try:
                os.remove(PAIR_FILE)
            except OSError:
                pass
            if not self.link.pair_yes():
                self.bridge.flash("NOTHING TO PAIR: PAIR IN MELVILLE FIRST")
        if self.bridge.config_rev != self.config_rev:
            with self.bridge.lock:
                self.config_rev = self.bridge.config_rev
                rotate = self.bridge.rotate
            if rotate is not None and rotate != self.rotate:
                self._set_rotation(rotate)
            self.rev = -1
        now = time.time()
        dt = min(0.1, now - self.last)
        self.last = now
        c = self.canvas
        b = self.bridge
        if not self.state.screen:
            c.fill((0, 0, 0))
            self._present()
            self.clock.tick(10)
            return
        with b.lock:
            if b.layout_rev != self.rev:
                self.rev = b.layout_rev
                self._layout()
            # ballistics: peak, up at once and down at 26 dB/s; or VU, 300 ms both ways (on the
            # level, not the dB); the peak held as TWAIN says; clip lamps 2 s
            stale = now - b.levels_at > 1.0
            vu = b.speed == 1
            k = 1.0 - math.exp(-dt / 0.065) if vu else 0.0      # (99 % in about 300 ms)
            for i in range(len(b.level)):
                lv = -120.0 if stale else b.level[i]
                b.level[i] = -120.0
                if vu:
                    a0 = 10 ** (b.shown[i] / 20.0)
                    a1 = a0 + (10 ** (lv / 20.0) - a0) * k
                    b.shown[i] = 20.0 * math.log10(max(a1, 1e-6))
                else:
                    b.shown[i] = lv if lv > b.shown[i] else max(lv, b.shown[i] - FALL_DB_PER_S * dt)
                top = b.shown[i] if vu else lv
                if b.hold_s <= 0:
                    b.hold[i] = -120.0
                elif top >= b.hold[i]:
                    b.hold[i], b.hold_at[i] = top, now
                elif now - b.hold_at[i] > b.hold_s:
                    b.hold[i] = max(top, b.hold[i] - 2.0 * FALL_DB_PER_S * dt)
                if lv >= -0.1:
                    b.clip_at[i] = now
            shown, hold, clip = list(b.shown), list(b.hold), list(b.clip_at)
            names, armed, colours = list(b.names), list(b.armed), list(b.colours)
            title, recording, busy, mains = b.title, b.recording, b.busy, b.mains
            time_page = b.source == 2
            tape = (b.counter, b.bar_beat, b.deck, b.marker, b.reel) if now - b.time_at < 2.0 else None
            clock = b.clock
            design = b.pages.get(2 if time_page else b.source)
            if design:
                data = dict(names=list(b.names), shown=shown, hold=hold, clip=clip, colours=colours, armed=armed,
                            mains=mains, recording=recording, title=title, tape=tape, connected=self.link.connected(),
                            now=now, markers=(list(b.markers), b.marker_now),
                            scope=(list(b.scope), b.corr) if now - b.scope_at < 1.0 else ([], 0.0))
            if not b.show_mains and mains and not time_page:
                cut = len(names) - mains        # (the master / main pair left off)
                names, mains = names[:cut], 0
        c.fill((14, 14, 15))
        if design:
            self.pages.draw(design, data)
        else:
            self._header(title, recording, tape if clock and not time_page else None)
        if design:
            pass
        elif time_page:
            self._time_page(tape)
        elif not names:
            self._centre("WAITING FOR MELVILLE" if not self.link.connected() else "NOTHING TO METER")
        else:
            self._scales()
            flash_on = int(now * 3) % 2 == 0
            for i, rect, name_rect, _ in self.cols:
                if i >= len(names):
                    continue
                key = (rect.w, rect.h)
                c.blit(self.unlit[key], rect)
                hgt = int(height_of(shown[i]) * rect.h)
                if hgt > 0:
                    c.blit(self.lit[key], (rect.x, rect.bottom - hgt), pg.Rect(0, rect.h - hgt, rect.w, hgt))
                hy = int(height_of(hold[i]) * rect.h)
                if hy > 2:
                    seg_y = rect.bottom - hy
                    c.blit(self.lit[key], (rect.x, seg_y), pg.Rect(0, rect.h - hy, rect.w, self.S(3)))
                if now - clip[i] < CLIP_HOLD_S:
                    pg.draw.rect(c, (255, 40, 30), (rect.x, rect.y - self.S(5), rect.w, self.S(3)))
                self._name(names[i], name_rect, colours[i] if i < len(colours) else None,
                           armed[i] if i < len(armed) else False, recording, flash_on, i >= len(names) - mains)
        if not self.link.connected() and names:
            self._banner("LOST MELVILLE: LOOKING")
        if b.asking:
            self._banner("PAIR WITH MELVILLE?   PRESS PAIR")
        elif now - b.message_at < 4.0 and b.message:
            self._banner(b.message)
        self._present()
        shot = os.environ.get("METERBRIDGE_SHOT")      # (trying it out: a picture after a while, then quit)
        if shot and now - self.born > float(os.environ.get("METERBRIDGE_SHOT_AFTER", "8")):
            pg.image.save(self.canvas, shot)
            raise SystemExit
        self.clock.tick(int(os.environ.get("METERBRIDGE_FPS", "0")) or max(30, b.rate + 10))

    def _present(self):
        if self.rotate:
            self.display.blit(self.pg.transform.rotate(self.canvas, -self.rotate), (0, 0))
        if self.fb is not None:
            self.fb.show(self.display)
        else:
            self.pg.display.flip()

    DECK = {0: ("STOP", (150, 150, 150)), 1: ("PLAY", (90, 220, 110)), 2: ("REC", (255, 60, 44)),
            3: ("FFW  >>", (240, 196, 90)), 4: ("<<  REW", (240, 196, 90)), 5: ("< REVERSE", (110, 200, 190))}

    def _header(self, title, recording, tape=None):
        pg, c = self.pg, self.canvas
        pg.draw.rect(c, (24, 24, 26), (0, 0, self.W, self.header))
        pg.draw.line(c, (60, 60, 64), (0, self.header - 1), (self.W, self.header - 1))
        t = self.font_title.render(title or "MELVILLE", True, (232, 228, 214))
        c.blit(t, (self.S(14), (self.header - t.get_height()) // 2))
        if tape:                      # the tape time in the middle of the top bar
            counter, bar_beat, deck, _, _ = tape
            word, col = self.DECK.get(deck, self.DECK[0])
            text = counter + ("    " + bar_beat if bar_beat else "") + "    " + word
            m = self.font_title.render(text, True, col if deck else (232, 228, 214))
            c.blit(m, ((self.W - m.get_width()) // 2, (self.header - m.get_height()) // 2))
        right = "MELVILLE" if self.link.connected() else "LOOKING FOR MELVILLE"
        col = (110, 200, 190) if self.link.connected() else (200, 120, 60)
        if recording:
            right, col = "REC   " + right, (255, 70, 50)
        r = self.font_title.render(right, True, col)
        c.blit(r, (self.W - r.get_width() - self.S(14), (self.header - r.get_height()) // 2))

    def _scales(self):
        pg, c = self.pg, self.canvas
        rows = {}
        for _, rect, _, r in self.cols:
            rows.setdefault(r, rect)
        for r, rect in rows.items():
            for db in MARKS:
                y = rect.bottom - int(height_of(db) * rect.h)
                t = self.font_scale.render(str(db), True, (150, 150, 150))
                c.blit(t, (self.scale_w - t.get_width() - self.S(4), y - t.get_height() // 2))
                pg.draw.line(c, (70, 70, 70), (self.scale_w - self.S(2), y), (self.scale_w + self.S(2), y), self.S(1))

    def _name(self, text, rect, colour, armed, recording, flash_on, main):
        pg, c = self.pg, self.canvas
        bg = colour if colour else ((48, 48, 52) if not main else (70, 66, 54))
        if armed and (flash_on or not recording):
            bg = (200, 30, 24)
        pg.draw.rect(c, bg, rect)
        lum = 0.3 * bg[0] + 0.59 * bg[1] + 0.11 * bg[2]
        ink = (16, 16, 16) if lum > 140 else (236, 236, 230)
        label = text.upper()
        font = self.font_name
        if font.size(label)[0] > rect.w - 2:
            # too narrow for the name: an unnamed track is just its number; the main pair, L and R
            words = label.split()
            if len(words) == 2 and words[0] in ("TRACK", "CH", "CHANNEL") and words[1].isdigit():
                label = words[1]
            elif len(words) == 2 and words[0] in ("MASTER", "MAIN", "MIX") and words[1] in ("L", "R"):
                label = words[1]
        t = font.render(label, True, ink)
        if t.get_width() > rect.w - 2:
            font = self.font_small          # (a long name: smaller first, then shortened)
            t = font.render(label, True, ink)
        while t.get_width() > rect.w - 2 and len(label) > 1:
            label = label[:-1]
            t = font.render(label, True, ink)
        c.blit(t, (rect.centerx - t.get_width() // 2, rect.centery - t.get_height() // 2))

    def _time_page(self, tape):
        """The tape transport, big: the counter, the bar and beat, what the deck's doing, the marker."""
        pg, c = self.pg, self.canvas
        if tape is None:
            self._centre("WAITING FOR MELVILLE" if not self.link.connected() else "NO TAPE TIME")
            return
        counter, bar_beat, deck, marker, reel = tape
        word, col = self.DECK.get(deck, self.DECK[0])
        top, bottom = self.header, self.H
        # the counter as big as the screen takes (a squarer screen: taller), then the line under it
        text = counter or "--:--:--.-"
        size = max(self.S(300), int((bottom - top) * 0.62))
        big = self._font(size)
        while big.size(text)[0] > self.W - self.S(100) and size > 40:
            size = int(size * 0.92)
            big = self._font(size)
        t = big.render(text, True, (255, 186, 64))       # (an amber counter)
        mid = self._font(max(self.S(110), int(size * 0.37)))
        # a dark readout window behind it
        S = self.S
        win = pg.Rect(0, 0, t.get_width() + S(60), t.get_height() + S(10))
        win.centerx = self.W // 2
        win.y = top + (bottom - top - win.h - S(22) - mid.get_height()) // 2
        pg.draw.rect(c, (6, 6, 6), win, border_radius=S(8))
        pg.draw.rect(c, (54, 54, 58), win, S(2), border_radius=S(8))
        c.blit(t, (win.centerx - t.get_width() // 2, win.centery - t.get_height() // 2 + S(6)))
        # under it: the deck's state lamp, the bar and beat, the marker
        y = win.bottom + S(22)
        lamp = mid.render(word, True, col)
        bits = [lamp]
        if bar_beat:
            bits.append(mid.render("BAR " + bar_beat, True, (232, 228, 214)))
        if marker:
            bits.append(mid.render(marker.upper(), True, (110, 200, 190)))
        gap = S(90)
        total = sum(b.get_width() for b in bits) + gap * (len(bits) - 1)
        scale = min(1.0, (self.W - S(40)) / max(1, total))
        x = (self.W - total * scale) / 2
        for b in bits:
            if scale < 1.0:
                b = pg.transform.smoothscale(b, (int(b.get_width() * scale), int(b.get_height() * scale)))
            c.blit(b, (int(x), y))
            x += b.get_width() + gap * scale
        if deck == 2 and int(time.time() * 2) % 2 == 0:
            pg.draw.circle(c, (255, 50, 36), (win.x - S(30), win.centery), S(14))

    def _centre(self, text):
        t = self.font_big.render(text, True, (90, 90, 96))
        self.canvas.blit(t, ((self.W - t.get_width()) // 2, (self.H - t.get_height()) // 2))

    def _banner(self, text):
        pg, c = self.pg, self.canvas
        t = self.font_big.render(text, True, (16, 16, 16))
        box = pg.Rect(0, 0, t.get_width() + self.S(60), t.get_height() + self.S(24))
        box.center = (self.W // 2, self.H // 2)
        pg.draw.rect(c, (240, 196, 90), box)
        c.blit(t, (box.x + self.S(30), box.y + self.S(12)))


# --------------------------------------------------------------------------------------------- the button
def start_button(link):
    """The PAIR button on GPIO17: pressed, pair; held 5 s, network reset."""
    try:
        from gpiozero import Button
    except ImportError as e:
        print("meter bridge: no PAIR button (gpiozero: %s)" % e, flush=True)
        return None
    try:
        b = Button(int(os.environ.get("METERBRIDGE_BUTTON", "17")), pull_up=True, hold_time=5.0)
    except Exception as e:
        print("meter bridge: no PAIR button on GPIO%s (%s)" % (os.environ.get("METERBRIDGE_BUTTON", "17"), e), flush=True)
        return None
    print("meter bridge: PAIR button on GPIO%s" % os.environ.get("METERBRIDGE_BUTTON", "17"), flush=True)
    b.when_pressed = lambda: link.pair_yes()
    b.when_held = lambda: link.network_reset()
    return b


def start_keyboard(link):
    """A keyboard on the Pi (its tty1), or the terminal it was started from: ENTER says yes to PAIR
    (the framebuffer gets no keys through SDL)."""
    if not sys.stdin or not sys.stdin.isatty():
        return

    def listen():
        while True:
            try:
                line = sys.stdin.readline()
            except (OSError, ValueError):
                return
            if line == "":
                return
            link.pair_yes()
    threading.Thread(target=listen, daemon=True).start()


def main():
    state = State()
    bridge = Bridge()
    link = Link(state, bridge)
    button = start_button(link)  # noqa: F841 (kept alive)
    start_keyboard(link)

    def restart(version):
        bridge.flash("UPDATED TO " + version + ": RESTARTING")
        time.sleep(1.0)
        os._exit(0)          # (systemd starts it again, on the new one)

    update.Server(lambda: state.key, restart, lambda f: bridge.flash("UPDATING: %d %%" % int(f * 100)),
                  port=int(os.environ.get("METERBRIDGE_HTTP", "80")))
    screen = Screen(bridge, link, state)
    # (the launcher's trial: running happily for a minute means this version is good)
    started = time.time()
    while True:
        screen.frame()
        if started and time.time() - started > 60:
            started = 0
            try:
                os.remove(os.path.join(STATE_DIR, "trial.json"))
            except OSError:
                pass


if __name__ == "__main__":
    main()
