"""Designed pages: what MELVILLE's page designer lays out, drawn on the bridge.

A page is a list of blocks, each placed in fractions of the screen (so one design fits any
bridge, 1920 x 480 to 4K):

  {"type": "meters", "x": 0, "y": 0.07, "w": 1, "h": 0.93, ...}

Types, and what each takes besides x y w h:
  titlebar  clock (show the tape time in it, default true)
  meters    from (first track, 1 up), to (last; 0 the last one), rows (0 by itself), mains
            (the master / main pair after them), names, scale
  master    the master / main pair alone (names, scale)
  bigmeter  track (1 up; 0 the mix): a VU meter with a needle; style "vu" or "bar"
  clock     the tape counter
  barbeat   the bar and beat
  deck      what the deck's doing (STOP / PLAY / REC / FFW / REW)
  marker    the marker the tape's in
  markers   the song's markers, the current one lit
  title     the reel's (or the desk's) name
  rec       the REC lamp
  label     text (its words in "text"; "colour" as rrggbb)
  scope     the mix in stereo: a goniometer, and the correlation under it
"""
import math

AMBER, CREAM, TEAL, RED, DIM = (255, 186, 64), (232, 228, 214), (110, 200, 190), (255, 60, 44), (90, 90, 96)
DECK = {0: ("STOP", (150, 150, 150)), 1: ("PLAY", (90, 220, 110)), 2: ("REC", (255, 60, 44)),
        3: ("FFW  >>", (240, 196, 90)), 4: ("<<  REW", (240, 196, 90)), 5: ("< REVERSE", (110, 200, 190))}
TYPES = ("titlebar", "meters", "master", "bigmeter", "clock", "barbeat", "deck", "marker", "markers",
         "title", "rec", "label", "scope")


def parse(page):
    """A page as MELVILLE sent it (a list of blocks, or {"blocks": [...]}) made safe to draw."""
    if isinstance(page, dict):
        page = page.get("blocks", [])
    out = []
    for b in page if isinstance(page, list) else []:
        if not isinstance(b, dict) or b.get("type") not in TYPES:
            continue
        try:
            x, y = min(1.0, max(0.0, float(b.get("x", 0)))), min(1.0, max(0.0, float(b.get("y", 0))))
            w, h = min(1.0 - x, max(0.01, float(b.get("w", 0.2)))), min(1.0 - y, max(0.01, float(b.get("h", 0.2))))
        except (TypeError, ValueError):
            continue
        if w <= 0 or h <= 0:
            continue
        nb = dict(b)
        nb.update(x=x, y=y, w=w, h=h)
        out.append(nb)
    return out


def _colour(text, default):
    try:
        t = str(text).lstrip("#")
        return (int(t[0:2], 16), int(t[2:4], 16), int(t[4:6], 16)) if len(t) == 6 else default
    except ValueError:
        return default


class Pages:
    """Draws a designed page onto the screen's canvas."""

    def __init__(self, screen):
        self.sc = screen
        self.scopes = {}            # each scope block's phosphor (fades)

    # ---- helpers
    def rect(self, b):
        pg, W, H = self.sc.pg, self.sc.W, self.sc.H
        return pg.Rect(int(b["x"] * W), int(b["y"] * H), max(1, int(b["w"] * W)), max(1, int(b["h"] * H)))

    def fit(self, text, r, colour, fill=0.78, align="centre"):
        """Text as big as the rectangle takes (its height, then shrunk to its width)."""
        if not text:
            return
        size = max(8, int(r.h * fill / 0.72))
        f = self.sc._font(size)
        while f.size(text)[0] > r.w * 0.96 and size > 8:
            size = max(8, int(size * 0.9))
            f = self.sc._font(size)
        t = f.render(text, True, colour)
        x = r.x + (r.w - t.get_width()) // 2 if align == "centre" else r.x + int(r.h * 0.2)
        self.sc.canvas.blit(t, (x, r.y + (r.h - t.get_height()) // 2))

    # ---- the page
    def draw(self, page, d):
        for b in page:
            r = self.rect(b)
            getattr(self, "_" + b["type"])(b, r, d)

    def _titlebar(self, b, r, d):
        pg, c = self.sc.pg, self.sc.canvas
        pg.draw.rect(c, (24, 24, 26), r)
        pg.draw.line(c, (60, 60, 64), (r.x, r.bottom - 1), (r.right, r.bottom - 1))
        third = r.w // 3
        self.fit(d["title"] or "MELVILLE", pg.Rect(r.x, r.y, third, r.h), CREAM, 0.6, "left")
        tape = d["tape"]
        if tape and b.get("clock", True):
            counter, bar_beat, deck, _, _ = tape
            word, col = DECK.get(deck, DECK[0])
            self.fit(counter + ("    " + bar_beat if bar_beat else "") + "    " + word, pg.Rect(r.x + third, r.y, third, r.h),
                     col if deck else CREAM, 0.6)
        right = ("REC   " if d["recording"] else "") + ("MELVILLE" if d["connected"] else "LOOKING FOR MELVILLE")
        col = RED if d["recording"] else TEAL if d["connected"] else (200, 120, 60)
        f = self.sc._font(max(8, int(r.h * 0.6 / 0.72)))
        t = f.render(right, True, col)
        c.blit(t, (r.right - t.get_width() - int(r.h * 0.4), r.y + (r.h - t.get_height()) // 2))

    def _meters(self, b, r, d, only_mains=False):
        pg, c, sc = self.sc.pg, self.sc.canvas, self.sc
        n_all, mains = len(d["names"]), d["mains"]
        tracks = n_all - mains
        if only_mains:
            idx = list(range(tracks, n_all))
        else:
            first = max(1, int(b.get("from", 1) or 1))
            last = int(b.get("to", 0) or 0)
            last = tracks if last <= 0 else min(last, tracks)
            idx = list(range(first - 1, last))
            if b.get("mains", True):
                idx += list(range(tracks, n_all))
        if not idx:
            self.fit("NOTHING TO METER" if d["connected"] else "WAITING FOR MELVILLE", r, DIM, 0.3)
            return
        n = len(idx)
        aspect = r.w / float(max(1, r.h))
        rows = int(b.get("rows", 0) or 0) or max(1, -(-n // max(4, int(40 * aspect / 4.0))))
        rows = max(1, min(rows, n))
        per_row = -(-n // rows)
        row_h = r.h // rows
        names = b.get("names", True)
        name_h = max(10, int(row_h * 0.055)) if names else 0
        scale_w = int(max(name_h, row_h * 0.05) * 1.9) if b.get("scale", True) else 0
        pad = max(2, int(row_h * 0.015))
        meter_h = row_h - name_h - pad * 3
        gap_m = max(4, int(row_h * 0.04))
        flash_on = int(d["now"] * 3) % 2 == 0
        for row in range(rows):
            part = idx[row * per_row:(row + 1) * per_row]
            if not part:
                continue
            has_m = any(i >= tracks for i in part) and any(i < tracks for i in part)
            usable = r.w - scale_w - (gap_m if has_m else 0)
            w = max(4, usable // per_row)
            x = r.x + scale_w
            y = r.y + row * row_h + pad
            if scale_w:
                f = sc._font(max(8, int(name_h * 0.8)))
                for db in (0, -6, -12, -18, -24, -40):
                    yy = y + meter_h - int(sc_height(db) * meter_h)
                    t = f.render(str(db), True, (150, 150, 150))
                    c.blit(t, (x - t.get_width() - pad * 2, yy - t.get_height() // 2))
            for i in part:
                if has_m and i == tracks:
                    x += gap_m
                mr = pg.Rect(x + pad, y, w - pad * 2, meter_h)
                self._bar(mr, d["shown"][i], d["hold"][i], d["clip"][i], d["now"])
                if names:
                    sc._name(d["names"][i], pg.Rect(x + 1, y + meter_h + pad, w - 2, name_h),
                             d["colours"][i] if i < len(d["colours"]) else None,
                             d["armed"][i] if i < len(d["armed"]) else False, d["recording"], flash_on, i >= tracks)
                x += w

    def _master(self, b, r, d):
        self._meters(b, r, d, only_mains=True)

    def _bar(self, rect, shown, hold, clip, now):
        pg, c, sc = self.sc.pg, self.sc.canvas, self.sc
        if rect.w < 2 or rect.h < 4:
            return
        key = (rect.w, rect.h)
        if key not in sc.lit:
            sc.lit[key], sc.unlit[key] = sc._leds(rect.w, rect.h)
        c.blit(sc.unlit[key], rect)
        hgt = int(sc_height(shown) * rect.h)
        if hgt > 0:
            c.blit(sc.lit[key], (rect.x, rect.bottom - hgt), pg.Rect(0, rect.h - hgt, rect.w, hgt))
        hy = int(sc_height(hold) * rect.h)
        if hy > 2:
            c.blit(sc.lit[key], (rect.x, rect.bottom - hy), pg.Rect(0, rect.h - hy, rect.w, sc.S(3)))
        if now - clip < 2.0:
            pg.draw.rect(c, (255, 40, 30), (rect.x, rect.y - sc.S(5), rect.w, sc.S(3)))

    def _bigmeter(self, b, r, d):
        """One big meter: a VU with a needle (0 VU at -18 dBFS), or one big bargraph."""
        pg, c = self.sc.pg, self.sc.canvas
        n_all, mains = len(d["names"]), d["mains"]
        t = int(b.get("track", 0) or 0)
        if t <= 0:                                   # the mix: the louder side of the main pair
            ids = list(range(n_all - mains, n_all)) or list(range(n_all))
            name = "MIX"
        else:
            ids = [t - 1] if t - 1 < n_all else []
            name = d["names"][t - 1] if ids else "TRACK %d" % t
        level = max([d["shown"][i] for i in ids] or [-120.0])
        hold = max([d["hold"][i] for i in ids] or [-120.0])
        if b.get("style", "vu") == "bar":
            label_h = max(12, int(r.h * 0.1))
            self._bar(pg.Rect(r.x + r.w // 4, r.y + 6, r.w // 2, r.h - label_h - 12), level, hold, 0.0, d["now"])
            self.fit(name.upper(), pg.Rect(r.x, r.bottom - label_h, r.w, label_h), CREAM, 0.75)
            return
        # the face: cream, a black scale, red past 0
        face = r.inflate(-max(4, r.w // 40), -max(4, r.h // 20))
        pg.draw.rect(c, (40, 38, 34), r, border_radius=max(2, r.h // 30))
        pg.draw.rect(c, (236, 226, 192), face, border_radius=max(2, r.h // 40))
        cx, cy = face.centerx, face.bottom - face.h * 0.12
        rad = min(face.w * 0.46, face.h * 0.78)
        a0, a1 = math.radians(-48), math.radians(48)          # the scale's ends, from straight up

        def at(vu, k=1.0):
            p = (min(3.0, max(-20.0, vu)) + 20.0) / 23.0
            p = p ** 1.6 * 0.72 + p * 0.28                      # (a VU's scale crowds down low)
            a = a0 + (a1 - a0) * p
            return (cx + math.sin(a) * rad * k, cy - math.cos(a) * rad * k)
        for vu in (-20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3):
            col = (200, 30, 24) if vu > 0 else (20, 20, 20)
            pg.draw.line(c, col, at(vu, 0.92), at(vu, 1.0), max(1, int(rad / 90)))
            f = self.sc._font(max(8, int(rad * 0.11)))
            tt = f.render(str(abs(vu)) if vu else "0", True, col)
            p = at(vu, 1.12)
            c.blit(tt, (p[0] - tt.get_width() / 2, p[1] - tt.get_height() / 2))
        steps = 24
        arc = [at(-20 + 23 * k / steps, 0.96) for k in range(steps + 1)]
        pg.draw.lines(c, (20, 20, 20), False, arc[:int(steps * 20 / 23) + 1], max(1, int(rad / 120)))
        pg.draw.lines(c, (200, 30, 24), False, arc[int(steps * 20 / 23):], max(2, int(rad / 60)))
        f = self.sc._font(max(10, int(rad * 0.16)))
        vt = f.render("VU", True, (20, 20, 20))
        c.blit(vt, (cx - vt.get_width() / 2, cy - rad * 0.45))
        nt = self.sc._font(max(8, int(rad * 0.1))).render(name.upper(), True, (60, 56, 48))
        c.blit(nt, (cx - nt.get_width() / 2, cy - rad * 0.25))
        vu = level + 18.0
        tip = at(vu if level > -100 else -20.0, 1.02)
        pg.draw.line(c, (16, 16, 16), (cx, cy), tip, max(2, int(rad / 70)))
        pg.draw.circle(c, (30, 30, 30), (int(cx), int(cy)), max(3, int(rad / 18)))
        if level >= -0.1 or hold >= -1.0:                       # (the peak lamp)
            pg.draw.circle(c, (255, 50, 36), (int(face.right - rad * 0.12), int(face.y + rad * 0.12)), max(3, int(rad / 22)))

    def _clock(self, b, r, d):
        pg, c = self.sc.pg, self.sc.canvas
        tape = d["tape"]
        pg.draw.rect(c, (6, 6, 6), r, border_radius=max(2, r.h // 12))
        pg.draw.rect(c, (54, 54, 58), r, max(1, r.h // 60), border_radius=max(2, r.h // 12))
        self.fit(tape[0] if tape and tape[0] else "--:--:--.-", r.inflate(-r.h // 6, -r.h // 8), AMBER, 0.9)

    def _barbeat(self, b, r, d):
        tape = d["tape"]
        self.fit("BAR " + tape[1] if tape and tape[1] else "BAR --", r, CREAM, 0.8)

    def _deck(self, b, r, d):
        tape = d["tape"]
        word, col = DECK.get(tape[2] if tape else 0, DECK[0])
        self.fit(word, r, col, 0.8)

    def _marker(self, b, r, d):
        tape = d["tape"]
        self.fit((tape[3] or "").upper() if tape else "", r, TEAL, 0.8)

    def _title(self, b, r, d):
        self.fit(d["title"] or "MELVILLE", r, CREAM, 0.7)

    def _label(self, b, r, d):
        self.fit(str(b.get("text", "")), r, _colour(b.get("colour"), CREAM), 0.7)

    def _rec(self, b, r, d):
        pg, c = self.sc.pg, self.sc.canvas
        on = d["recording"]
        lit = on and int(d["now"] * 2) % 2 == 0 or on and not b.get("flash", True)
        rad = min(r.w * 0.25, r.h * 0.4)
        pg.draw.circle(c, (255, 50, 36) if lit else (70, 22, 18), (r.x + int(rad * 1.2), r.centery), int(rad))
        self.fit("REC", pg.Rect(r.x + int(rad * 2.6), r.y, r.w - int(rad * 2.6), r.h), (255, 70, 50) if on else (90, 50, 46), 0.7, "left")

    def _markers(self, b, r, d):
        pg, c = self.sc.pg, self.sc.canvas
        names, now_i = d["markers"]
        pg.draw.rect(c, (20, 20, 22), r)
        if not names:
            self.fit("NO MARKERS", r, DIM, 0.25)
            return
        line_h = max(12, min(int(r.h / max(1, len(names))), int(r.h / 4)))
        shown = max(1, r.h // line_h)
        first = 0 if now_i < 0 else max(0, min(now_i - shown // 2, len(names) - shown))
        for k, name in enumerate(names[first:first + shown]):
            i = first + k
            lr = pg.Rect(r.x, r.y + k * line_h, r.w, line_h)
            if i == now_i:
                pg.draw.rect(c, (60, 48, 20), lr)
            self.fit(name.upper(), lr, AMBER if i == now_i else (160, 160, 150), 0.7, "left")

    def _scope(self, b, r, d):
        """A goniometer (mid up, sides across) with a phosphor that fades, and the correlation."""
        pg, c = self.sc.pg, self.sc.canvas
        corr_h = max(10, int(r.h * 0.09))
        side = min(r.w, r.h - corr_h - 4)
        sq = pg.Rect(r.centerx - side // 2, r.y, side, side)
        key = (id(b), side)
        surf = self.scopes.get(key)
        if surf is None:
            surf = pg.Surface((side, side))
            surf.fill((4, 10, 6))
            self.scopes[key] = surf
        fade = pg.Surface((side, side))
        fade.fill((4, 10, 6))
        fade.set_alpha(70)
        surf.blit(fade, (0, 0))
        half = side / 2.0
        for l, rr in d["scope"][0]:
            m, s = (l + rr) * 0.7071, (l - rr) * 0.7071
            x, y = int(half - s * half * 0.95), int(half - m * half * 0.95)
            if 0 <= x < side and 0 <= y < side:
                surf.fill((120, 255, 150), (x, y, 2, 2))
        c.blit(surf, sq)
        g = (30, 60, 40)
        pg.draw.line(c, g, sq.midtop, sq.midbottom)
        pg.draw.line(c, g, sq.midleft, sq.midright)
        pg.draw.line(c, g, sq.topleft, sq.bottomright)
        pg.draw.line(c, g, sq.topright, sq.bottomleft)
        f = self.sc._font(max(8, int(side * 0.06)))
        for text, pos in (("M", (sq.centerx + 4, sq.y + 2)), ("L", (sq.x + 4, sq.y + 2)), ("R", (sq.right - 14, sq.y + 2))):
            c.blit(f.render(text, True, (80, 140, 100)), pos)
        # the correlation: -1 (out of phase) to +1 (mono)
        cr = pg.Rect(r.x + r.w // 10, r.bottom - corr_h, r.w - r.w // 5, corr_h)
        pg.draw.rect(c, (20, 20, 22), cr)
        pg.draw.line(c, (90, 90, 90), (cr.centerx, cr.y), (cr.centerx, cr.bottom))
        corr = max(-1.0, min(1.0, d["scope"][1]))
        x = cr.centerx + int(corr * cr.w / 2)
        pg.draw.rect(c, (90, 220, 110) if corr >= 0 else (255, 70, 50), (x - 3, cr.y, 6, cr.h))


height_of = None          # (meterbridge's: where a level sits up a meter; set when it starts)


def sc_height(db):
    return height_of(db)
