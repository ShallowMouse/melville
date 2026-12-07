"""The MELVILLE logo: the bridge's boot splash (written straight to the framebuffer early in boot,
before anything else is up) and the start of its power-on sweep.

The splash is kept as a raw picture in the framebuffer's own format (STATE_DIR/splash.raw); the
app writes it again whenever the screen or its rotation changes, so the next boot shows the logo
the right way up, and meterbridge-splash.service just copies it to /dev/fb0.
"""
import hashlib
import os

HERE = os.path.dirname(os.path.abspath(__file__))
BG = (22, 24, 26)                 # (the badge's own dark)
TEAL = (95, 168, 160)             # (its M)
TEAL_LIGHT = (150, 205, 196)      # (its underline)


def draw(pg, size, alpha=255, clear=False):
    """The logo on its dark (or, clear, on nothing), for a landscape canvas of this size: the M
    badge, MELVILLE beside it."""
    W, H = size
    s = pg.Surface((W, H), pg.SRCALPHA if clear else 0)
    s.fill((0, 0, 0, 0) if clear else BG)
    badge_h = int(H * 0.5)
    badge = pg.transform.smoothscale(pg.image.load(os.path.join(HERE, "melville-logo.png")), (badge_h, badge_h))
    font = pg.font.Font(os.path.join(HERE, "CourierPrime-Bold.ttf"), max(12, int(H * 0.3)))
    word = font.render("MELVILLE", True, TEAL)
    gap = int(H * 0.08)
    total = badge_h + gap + word.get_width()
    if total > W * 0.9:                       # (a narrow screen: smaller all round)
        k = W * 0.9 / total
        badge = pg.transform.smoothscale(badge, (int(badge_h * k), int(badge_h * k)))
        word = pg.transform.smoothscale(word, (int(word.get_width() * k), int(word.get_height() * k)))
        gap, badge_h = int(gap * k), int(badge_h * k)
        total = badge_h + gap + word.get_width()
    x = (W - total) // 2
    s.blit(badge, (x, (H - badge_h) // 2))
    wy = (H - word.get_height()) // 2
    s.blit(word, (x + badge_h + gap, wy))
    pg.draw.rect(s, TEAL_LIGHT, (x + badge_h + gap + int(word.get_width() * 0.02), wy + word.get_height() + int(H * 0.02),
                                  int(word.get_width() * 0.96), max(2, int(H * 0.012))))
    if alpha < 255:
        s.set_alpha(alpha)
    return s


def save_raw(pg, fb, rotate, path):
    """The logo, turned as the screen is, in the framebuffer's format: written only if it's changed
    (an SD card lasts longer for not being written every start)."""
    W, H = (fb.h, fb.w) if rotate in (90, 270) else (fb.w, fb.h)
    canvas = draw(pg, (W, H))
    frame = fb.surface(pg).copy()
    frame.blit(pg.transform.rotate(canvas, -rotate) if rotate else canvas, (0, 0))
    data = frame.get_buffer().raw
    row, pitch = fb.w * fb.bpp // 8, frame.get_pitch()
    if pitch != fb.stride:                    # (laid out as the framebuffer's rows are)
        pad = b"\0" * (fb.stride - row)
        data = b"".join(data[y * pitch:y * pitch + row] + pad for y in range(fb.h))
    digest = hashlib.sha1(data).hexdigest()
    try:
        if open(path + ".sha1").read().strip() == digest:
            return False
    except OSError:
        pass
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + ".tmp", "wb") as f:
        f.write(data)
    os.replace(path + ".tmp", path)
    with open(path + ".sha1", "w") as f:
        f.write(digest)
    return True
