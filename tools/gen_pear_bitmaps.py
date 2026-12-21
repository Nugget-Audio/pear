#!/usr/bin/env python3
"""Generate native 480x360 (1.5x of 320x240) procedural RGBA PNG bitmaps for Pear.
All UI chrome, status bar icons (with recessed bevel & lower emboss), bars, stars,
scrubber knob, shuffle/repeat/volume icons, chevrons, and clock dial are rendered
natively at 480x360 with 8x supersampling using Classic 7G geometry.
Uses only Python stdlib + Pillow (PIL).
"""
import math
import os
import struct
from PIL import Image, ImageDraw, ImageFilter

REPO_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC_DIR = os.path.join(REPO_DIR, "assets", "src_bitmaps")
OUT_DIR = os.path.join(REPO_DIR, "assets", "bitmaps")

os.makedirs(OUT_DIR, exist_ok=True)


def save_png(im, name):
    im.save(os.path.join(OUT_DIR, name), "PNG")


def hexc(s):
    s = s.lstrip("#")
    return (int(s[0:2], 16), int(s[2:4], 16), int(s[4:6], 16))


def mix(a, b, t):
    return tuple(int(round(x + (y - x) * t)) for x, y in zip(a, b))


def load_src_bmp(name):
    path = os.path.join(SRC_DIR, name)
    data = open(path, "rb").read()
    off = struct.unpack_from("<I", data, 10)[0]
    w, h, _, bpp = struct.unpack_from("<iiHH", data, 18)
    top_down = h < 0
    ah = abs(h)
    if bpp == 32:
        im = Image.new("RGBA", (w, ah))
        px = im.load()
        for y in range(ah):
            sy = y if top_down else (ah - 1 - y)
            row_off = off + sy * w * 4
            for x in range(w):
                b, g, r, a = data[row_off + x * 4 : row_off + x * 4 + 4]
                px[x, y] = (r, g, b, a)
        return im
    elif bpp == 16:
        stride = (w * 2 + 3) & ~3
        im = Image.new("RGBA", (w, ah))
        px = im.load()
        for y in range(ah):
            sy = y if top_down else (ah - 1 - y)
            row_off = off + sy * stride
            for x in range(w):
                v = struct.unpack_from("<H", data, row_off + x * 2)[0]
                r = ((v >> 11) & 31) * 255 // 31
                g = ((v >> 5) & 63) * 255 // 63
                b = (v & 31) * 255 // 31
                px[x, y] = (r, g, b, 255)
        return im
    return Image.open(path).convert("RGBA")


def sample_stops(stops, t):
    t = max(0.0, min(1.0, t))
    for (ta, ca), (tb, cb) in zip(stops, stops[1:]):
        if t <= tb:
            return mix(ca, cb, (t - ta) / max(tb - ta, 1e-6))
    return stops[-1][1]


# ---- 1. Native 39x20 x 43-frame recessed/beveled Battery strip ----
def gen_status_battery():
    w, fh = 39, 20
    # Body: x=0..35 (36px), y=0..17 (18px), interior x=2..33 (32px), y=2..15 (14px)
    # Nub: x=36..38, y=5..12; white lower emboss line on y=18
    green_stops = [
        (0.00, (148, 201, 114)), (0.12, (220, 244, 198)), (0.28, (198, 236, 168)),
        (0.45, (166, 225, 122)), (0.52, (112, 178, 74)),  (0.66, (76, 147, 43)),
        (0.86, (92, 162, 57)),   (1.00, (84, 154, 50))
    ]
    red_stops = [
        (0.00, (214, 110, 86)),  (0.12, (248, 198, 184)), (0.28, (242, 158, 134)),
        (0.45, (238, 116, 84)),  (0.52, (194, 72, 36)),   (0.66, (166, 46, 6)),
        (0.86, (182, 62, 22)),   (1.00, (172, 52, 14))
    ]
    empty_rows = [mix((82, 88, 92), (166, 168, 167), i / 13.0) for i in range(14)]
    green_rows = [sample_stops(green_stops, i / 13.0) for i in range(14)]
    red_rows = [sample_stops(red_stops, i / 13.0) for i in range(14)]

    # Pre-render 8x supersampled charging bolt + white halo on 32x14 interior
    k = 8
    bolt_hi = Image.new("L", (32 * k, 14 * k), 0)
    pts = [(18.5, 0.8), (12.0, 8.6), (16.2, 8.6), (13.6, 14.8),
           (21.8, 6.2), (17.5, 6.2), (20.3, 0.8)]
    ImageDraw.Draw(bolt_hi).polygon([(x * k, y * k) for x, y in pts], fill=255)
    halo_img = bolt_hi.filter(ImageFilter.MaxFilter(2 * k - 1)).resize((32, 14), Image.LANCZOS)
    bolt_img = bolt_hi.resize((32, 14), Image.LANCZOS)
    halo_px = halo_img.load()
    bolt_px = bolt_img.load()

    def make_frame(lvl, red, charging):
        im = Image.new("RGBA", (w, fh), (0, 0, 0, 0))
        px = im.load()
        # Outer dark frame (2px recessed rim)
        for x in range(1, 35):
            px[x, 0] = (96, 94, 98, 255)
            px[x, 1] = (72, 71, 74, 255)
            px[x, 16] = (108, 106, 110, 255)
            px[x, 17] = (120, 118, 122, 255)
            px[x, 18] = (244, 243, 246, 235)  # crisp lower recessed emboss
        for y in range(1, 17):
            c_l = (96, 94, 98, 255) if y < 5 else (110, 108, 112, 255)
            c_r = (96, 94, 98, 255) if y < 5 else (118, 116, 120, 255)
            px[0, y] = c_l
            px[1, y] = (76, 76, 80, 255)
            px[34, y] = (76, 76, 80, 255)
            px[35, y] = c_r
        # Soft corners
        for cx, cy in ((0, 0), (35, 0), (0, 17), (35, 17)):
            px[cx, cy] = (126, 124, 128, 180)
        px[0, 18] = (220, 220, 224, 160)
        px[35, 18] = (220, 220, 224, 160)
        # Terminal nub
        for y in range(5, 13):
            px[36, y] = (112, 110, 114, 255) if y in (5, 12) else (196, 198, 202, 255)
            px[37, y] = (146, 146, 148, 255) if y in (5, 12) else (154, 155, 158, 255)
            px[38, y] = (130, 130, 134, 180) if y in (5, 12) else (96, 95, 98, 255)
        px[36, 13] = (244, 244, 246, 220)
        px[37, 13] = (244, 244, 246, 220)

        fill_cols = round(32 * lvl / 20.0)
        rows = red_rows if red else green_rows
        for y in range(14):
            for x in range(32):
                if x < fill_cols:
                    c = rows[y]
                elif x == fill_cols and fill_cols > 0:
                    c = mix(empty_rows[y], (40, 44, 48), 0.32)
                else:
                    c = empty_rows[y]
                if charging:
                    ha = (halo_px[x, y] / 255.0) * 0.48
                    ba = bolt_px[x, y] / 255.0
                    c = mix(c, (255, 255, 255), ha)
                    c = mix(c, (32, 48, 32), ba)
                px[2 + x, 2 + y] = (c[0], c[1], c[2], 255)
        return im

    strip = Image.new("RGBA", (w, fh * 43), (0, 0, 0, 0))
    strip.paste(make_frame(20, False, False), (0, 0))
    for i in range(21):
        strip.paste(make_frame(i, i <= 2, False), (0, (1 + i) * fh))
    for i in range(21):
        strip.paste(make_frame(i, False, True), (0, (22 + i) * fh))
    save_png(strip, "status_battery.png")


# ---- 2. Native 24x24 x 2-frame recessed/beveled Play & Pause strip ----
def gen_status_playing():
    w, fh = 24, 24
    tube_stops = [
        (0.00, (58, 202, 248)), (0.35, (48, 172, 230)),
        (0.57, (34, 138, 198)), (0.78, (25, 114, 174)), (1.00, (17, 90, 156))
    ]
    rim_col = (20, 80, 150)
    emboss_col = (232, 238, 245)

    def render_play():
        im = Image.new("RGBA", (w, fh), (0, 0, 0, 0))
        px = im.load()
        # Triangle from x=4..20, y=3..21 (16.5x18) with dark-blue rim, upper shadow, pale lower emboss
        k = 8
        for y in range(fh):
            for x in range(w):
                r_s = g_s = b_s = a_s = 0.0
                for sy in range(k):
                    py = y + (sy + 0.5) / k
                    cy = 12.0
                    u = 9.0 - abs(py - cy)
                    lower = py > cy
                    edge_x = 5.5 + 1.85 * max(0.0, u - 0.5)
                    for sx in range(k):
                        pxf = x + (sx + 0.5) / k
                        h = edge_x - pxf
                        perp = h / math.sqrt(1.0 + 1.85 * 1.85)
                        inside = (h > 0.0) and (pxf >= 4.0) and (u > 0.0)
                        if inside:
                            t = min(1.0, abs(py - (cy + 0.15)) / 7.2)
                            c = sample_stops(tube_stops, t)
                            rim = max(0.0, min(1.0, (1.5 - perp) / 0.9))
                            if pxf - 4.0 < 1.3:
                                rim = max(rim, 0.65)
                            c = mix(c, rim_col, rim)
                            r_s += c[0]; g_s += c[1]; b_s += c[2]; a_s += 255.0
                        elif pxf >= 4.0 and pxf < 21.5 and 3.0 <= py <= 21.0 and perp < 0.0:
                            if not lower and -perp < 1.5:
                                sh = 0.22 * max(0.0, 1.0 - (-perp) / 1.5)
                                a_s += sh * 255.0
                            elif lower and -perp < 2.0:
                                em = 0.92 * max(0.0, 1.0 - abs(-perp - 0.9) / 1.0)
                                r_s += emboss_col[0] * em; g_s += emboss_col[1] * em
                                b_s += emboss_col[2] * em; a_s += em * 255.0
                n = k * k
                al = int(round(a_s / n))
                if al > 0:
                    fa = a_s / 255.0
                    px[x, y] = (min(255, int(round(r_s / max(fa, 1e-6)))),
                                min(255, int(round(g_s / max(fa, 1e-6)))),
                                min(255, int(round(b_s / max(fa, 1e-6)))),
                                min(255, al))
        return im

    def render_pause():
        im = Image.new("RGBA", (w, fh), (0, 0, 0, 0))
        px = im.load()
        bars = ((4, 10), (14, 20))
        for y in range(fh):
            for x in range(w):
                in_bar = any(x0 <= x < x1 and 3 <= y < 21 for x0, x1 in bars)
                in_emb = any(x0 <= x < x1 and y == 21 for x0, x1 in bars)
                in_top = any(x0 <= x < x1 and y == 2 for x0, x1 in bars)
                if in_bar:
                    t = min(1.0, abs((y + 0.5) - 12.0) / 7.5)
                    c = sample_stops(tube_stops, t)
                    is_edge = any((x == x0 or x == x1 - 1 or y == 3 or y == 20)
                                  and x0 <= x < x1 for x0, x1 in bars)
                    if is_edge:
                        c = mix(c, rim_col, 0.72)
                    px[x, y] = (c[0], c[1], c[2], 255)
                elif in_emb:
                    px[x, y] = (emboss_col[0], emboss_col[1], emboss_col[2], 235)
                elif in_top:
                    px[x, y] = (0, 0, 0, 42)
        return im

    strip = Image.new("RGBA", (w, fh * 2), (0, 0, 0, 0))
    strip.paste(render_play(), (0, 0))
    strip.paste(render_pause(), (0, fh))
    save_png(strip, "status_playing.png")


# ---- 3. Native 14x20 recessed Hold padlock ----
def gen_status_hold():
    w, h, k = 14, 20, 8
    im = Image.new("RGBA", (w * k, h * k), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    # Shackle arch
    d.arc([2.2 * k, 1.0 * k, 11.8 * k, 12.0 * k], 180, 360, fill=(49, 52, 49, 255), width=int(2.1 * k))
    d.rectangle([2.2 * k, 6.0 * k, 4.3 * k, 9.0 * k], fill=(49, 52, 49, 255))
    d.rectangle([9.7 * k, 6.0 * k, 11.8 * k, 9.0 * k], fill=(49, 52, 49, 255))
    # Metallic body with vertical gradient
    body = Image.new("RGBA", (w * k, h * k), (0, 0, 0, 0))
    bd = ImageDraw.Draw(body)
    bd.rounded_rectangle([1.0 * k, 8.0 * k, 13.0 * k, 18.2 * k], radius=int(1.8 * k), fill=(64, 66, 64, 255))
    # Subtle lower emboss
    d.rounded_rectangle([1.0 * k, 18.2 * k, 13.0 * k, 19.4 * k], radius=int(0.6 * k), fill=(240, 242, 245, 200))
    out = Image.alpha_composite(im, body).resize((w, h), Image.LANCZOS)
    # Apply vertical shading to body rows
    px = out.load()
    for y in range(8, 19):
        t = (y - 8) / 10.0
        g = int(round(102 - 76 * t))
        for x in range(1, 13):
            r, gr, b, a = px[x, y]
            if a > 128 and r < 120:
                px[x, y] = (g, g + 2, g, a)
    save_png(out, "status_hold.png")


# ---- 4. Native 318x38 Now Playing Bar Track, Fill & 20x38 Diamond Scrub Knob ----
def gen_np_bars():
    w, h = 318, 38
    track_14 = [
        (231,231,231), (240,243,239), (248,251,247), (247,247,247), (240,243,239),
        (239,239,239), (239,239,239), (231,231,231), (223,227,222), (223,227,222),
        (223,227,222), (232,235,231), (232,235,231), (207,211,206)
    ]
    fill_14 = [
        (151,181,236), (137,173,235), (124,165,235), (117,157,235), (111,157,235),
        (113,161,235), (114,165,235), (100,161,235), (91,157,235),  (99,168,243),
        (110,184,243), (117,193,244), (120,201,244), (113,184,220)
    ]
    refl_a = [0.30, 0.27, 0.26, 0.19, 0.16, 0.13, 0.08, 0.04]

    def sample_row(rows, y, bh):
        f = y * (len(rows) - 1) / max(bh - 1, 1)
        i0 = int(f)
        i1 = min(len(rows) - 1, i0 + 1)
        return mix(rows[i0], rows[i1], f - i0)

    for name, src in (("bar_track.png", track_14), ("bar_fill.png", fill_14)):
        im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        px = im.load()
        bh = 21
        for y in range(bh):
            c = sample_row(src, y, bh)
            for x in range(w):
                if x == 0 or x == w - 1:
                    ec = mix(c, (150, 152, 156), 0.5)
                    px[x, y] = (ec[0], ec[1], ec[2], 255)
                else:
                    px[x, y] = (c[0], c[1], c[2], 255)
        # Fading reflection immediately touching bottom of bar (rows 21..34, 0px gap!)
        for r in range(14):
            ai = r * (len(refl_a) - 1) / 13.0
            a0 = int(ai)
            a1 = min(len(refl_a) - 1, a0 + 1)
            a = refl_a[a0] + (refl_a[a1] - refl_a[a0]) * (ai - a0)
            c = sample_row(src, bh - 1 - min(bh - 1, r), bh)
            al = int(round(a * 255))
            for x in range(w):
                if bh + 1 + r < h:
                    px[x, bh + 1 + r] = (c[0], c[1], c[2], al)
        save_png(im, name)

    # Native 20x38 glossy diamond scrubber knob + reflection
    kw, kh, k = 20, 38, 8
    hi = Image.new("RGBA", (kw * k, kh * k), (0, 0, 0, 0))
    d = ImageDraw.Draw(hi)
    cx, cy = 10.0 * k, 10.5 * k
    rx, ry = 9.2 * k, 10.0 * k
    # Upper glossy facet (matches #3FACE4 -> #1380CF Aqua selection color)
    d.polygon([(cx, cy - ry), (cx + rx, cy), (cx, cy), (cx - rx, cy)], fill=(63, 172, 228, 255))
    d.polygon([(cx, cy - ry + 1.5 * k), (cx + rx - 2.0 * k, cy), (cx - rx + 2.0 * k, cy)],
              fill=(122, 208, 245, 255))
    # Lower deep Aqua facet
    d.polygon([(cx - rx, cy), (cx + rx, cy), (cx, cy + ry)], fill=(19, 128, 207, 255))
    d.line([(cx, cy - ry), (cx + rx, cy), (cx, cy + ry), (cx - rx, cy), (cx, cy - ry)],
           fill=(14, 100, 168, 255), width=int(1.2 * k))
    knob = hi.resize((kw, kh), Image.LANCZOS)
    # Mirror reflection immediately touching bottom of knob (rows 21..32, 0px gap!)
    kpx = knob.load()
    for r in range(12):
        a_mul = max(0.0, 0.34 * (1.0 - r / 12.0))
        sy = 20 - r
        if sy < 0:
            break
        for x in range(kw):
            cr, cg, cb, ca = kpx[x, sy]
            if ca > 0 and 22 + r < 34:
                kpx[x, 22 + r] = (cr, cg, cb, int(round(ca * a_mul)))
    save_png(knob, "scrub_knob.png")


# ---- 5. Native 1.5x Small & Big Star Rating Strips (8x supersampled) ----
def star_pts(cx, cy, r, ratio, sy):
    out = []
    for i in range(10):
        a = -math.pi / 2.0 + i * math.pi / 5.0
        rr = r if i % 2 == 0 else r * ratio
        out.append((cx + rr * math.cos(a), cy + rr * sy * math.sin(a)))
    return out


def gen_stars():
    # Small stars: 99x20 x 11 frames (#525552)
    sw, sfh, k = 99, 20, 8
    s_strip = Image.new("RGBA", (sw, sfh * 11), (0, 0, 0, 0))
    for n in range(11):
        hi = Image.new("RGBA", (sw * k, sfh * k), (0, 0, 0, 0))
        d = ImageDraw.Draw(hi)
        for i in range((n + 1) // 2):
            cx = (9.75 + 19.5 * i) * k
            cy = 10.0 * k
            pts = star_pts(cx, cy, 10.0 * k, 0.38, 0.92)
            d.polygon(pts, fill=(82, 85, 82, 255))
            if 2 * i + 1 == n:
                d.rectangle([int(cx), 0, int(cx + 11 * k), sfh * k], fill=(0, 0, 0, 0))
        s_strip.paste(hi.resize((sw, sfh), Image.LANCZOS), (0, n * sfh))
    save_png(s_strip, "ratings_small.png")

    # Big glossy blue stars + grey dots + reflection: 162x40 x 11 frames
    bw, bfh = 162, 40
    b_strip = Image.new("RGBA", (bw, bfh * 11), (0, 0, 0, 0))
    for n in range(11):
        star_hi = Image.new("L", (bw * k, bfh * k), 0)
        dot_hi = Image.new("L", (bw * k, bfh * k), 0)
        sd = ImageDraw.Draw(star_hi)
        dd = ImageDraw.Draw(dot_hi)
        for i in range(5):
            cx = (15.0 + 33.0 * i) * k
            cy = 17.5 * k
            if 2 * i + 2 <= n:
                sd.polygon(star_pts(cx, cy, 16.5 * k, 0.36, 0.96), fill=255)
            elif 2 * i + 1 == n:
                sd.polygon(star_pts(cx, cy, 16.5 * k, 0.36, 0.96), fill=255)
                sd.rectangle([int(cx), 0, int(cx + 18 * k), bfh * k], fill=0)
            else:
                r = 2.9 * k
                dd.ellipse([cx - r, cy - r, cx + r, cy + r], fill=255)
        sm = star_hi.resize((bw, bfh), Image.LANCZOS).load()
        dm = dot_hi.resize((bw, bfh), Image.LANCZOS).load()
        frame = Image.new("RGBA", (bw, bfh), (0, 0, 0, 0))
        px = frame.load()
        for y in range(31):
            c = (66, 154, 226) if y < 14 else (0, 125, 247)
            if 10 <= y < 18:
                c = mix((66, 158, 240), (0, 121, 247), (y - 10) / 8.0)
            for x in range(bw):
                sa = sm[x, y]
                da = dm[x, y]
                if sa > 0:
                    px[x, y] = (c[0], c[1], c[2], sa)
                elif da > 0:
                    px[x, y] = (107, 105, 107, da)
        # Reflection in rows 31..39
        for r in range(9):
            sy = 30 - r
            mul = 0.42 * (1.0 - r / 9.0)
            for x in range(bw):
                cr, cg, cb, ca = px[x, sy]
                if ca > 0:
                    px[x, 31 + r] = (cr, cg, cb, int(round(ca * mul)))
        b_strip.paste(frame, (0, n * bfh))
    save_png(b_strip, "stars_big.png")


# ---- 6. Native 1.5x Disk Track & Fill (186x20) ----
def gen_disk_bars():
    w, h, k = 186, 20, 4
    for name, filled in (("disk_track.png", False), ("disk_fill.png", True)):
        hi = Image.new("RGBA", (w * k, h * k), (0, 0, 0, 0))
        d = ImageDraw.Draw(hi)
        d.rounded_rectangle([0, 0, w * k - 1, h * k - 1], radius=h * k // 2,
                            fill=(49, 56, 66, 255))
        d.rounded_rectangle([k, k, w * k - 1 - k, h * k - 1 - k], radius=(h - 2) * k // 2,
                            fill=(226, 232, 238, 255) if filled else (76, 84, 94, 255))
        im = hi.resize((w, h), Image.LANCZOS)
        # Subtle vertical gloss
        px = im.load()
        for y in range(1, h - 1):
            t = (y - 1) / float(h - 3)
            for x in range(1, w - 1):
                r, g, b, a = px[x, y]
                if a > 200 and (r > 60):
                    if filled:
                        c = mix((244, 248, 252), (186, 198, 212), t)
                    else:
                        c = mix((58, 64, 72), (96, 104, 116), t)
                    px[x, y] = (c[0], c[1], c[2], a)
        save_png(im, name)


# ---- 7. Crisp Chevrons & Checkmarks ----
def gen_chevrons_and_checks():
    # Thick, rounded iPod Classic 7G right chevron (12x18 at native 1.5x, 8x supersampled)
    w, h, k = 12, 18, 8
    for name, col in (("chevron_white.png", (255, 255, 255, 255)),
                      ("chevron_black.png", (0, 0, 0, 255))):
        im = Image.new("RGBA", (w * k, h * k), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        r = 1.65 * k
        p0 = (3.2 * k, 3.0 * k)
        p1 = (9.0 * k, 9.0 * k)
        p2 = (3.2 * k, 15.0 * k)
        d.line([p0, p1, p2], fill=col, width=int(round(r * 2.0)))
        for px, py in (p0, p1, p2):
            d.ellipse([px - r, py - r, px + r, py + r], fill=col)
        save_png(im.resize((w, h), Image.LANCZOS), name)

    w, h = 18, 18
    for name, col in (("check_white.png", (255, 255, 255, 255)),
                      ("check_blue.png", (31, 117, 212, 255))):
        im = Image.new("RGBA", (w * k, h * k), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        d.line([(3 * k, 9.5 * k), (7.2 * k, 13.5 * k), (15 * k, 4.5 * k)],
               fill=col, width=int(2.4 * k), joint="curve")
        save_png(im.resize((w, h), Image.LANCZOS), name)


# ---- 7b. Native 1.5x Classic 7G USB Connected Orange Disc + Dock Connector (148x148) ----
def gen_usb_disc():
    sz, k = 148, 8
    cx = cy = sz * k / 2.0
    r = 70.5 * k
    im = Image.new("RGBA", (sz * k, sz * k), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    # Outer dark rim + golden bezel + glossy orange disc
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(75, 52, 20, 255))
    r2 = r - 2.2 * k
    d.ellipse([cx - r2, cy - r2, cx + r2, cy + r2], fill=(220, 176, 112, 255))
    r3 = r - 4.0 * k
    d.ellipse([cx - r3, cy - r3, cx + r3, cy + r3], fill=(226, 132, 4, 255))
    out = im.resize((sz, sz), Image.LANCZOS)
    px = out.load()
    # Apply Classic 7G DISC_GLOSS & ORANGE vertical gradient inside disc
    gloss_stops = [(0.00, (251, 243, 200)), (0.08, (255, 239, 190)),
                   (0.15, (255, 231, 166)), (0.24, (255, 220, 142))]
    orange_stops = [(0.24, (254, 205, 114)), (0.33, (249, 180, 59)),
                    (0.46, (228, 134, 0)),   (0.65, (220, 120, 0)), (1.00, (232, 138, 8))]
    c0 = sz / 2.0
    r_in = 66.0
    for y in range(sz):
        for x in range(sz):
            dx, dy = x + 0.5 - c0, y + 0.5 - c0
            if dx * dx + dy * dy <= r_in * r_in:
                t = (y - (c0 - r_in)) / (2.0 * r_in)
                c = sample_stops(gloss_stops, t) if t < 0.24 else sample_stops(orange_stops, t)
                px[x, y] = (c[0], c[1], c[2], 255)
    # Crisp 8x-supersampled simple black checkmark in center
    conn = Image.new("RGBA", (sz * k, sz * k), (0, 0, 0, 0))
    cd = ImageDraw.Draw(conn)
    ink = (12, 13, 14, 255)
    p1 = (cx - 26 * k, cy + 2 * k)
    p2 = (cx - 6 * k,  cy + 22 * k)
    p3 = (cx + 28 * k, cy - 18 * k)
    sw = int(round(13 * k))
    cd.line([p1, p2, p3], fill=ink, width=sw, joint="curve")
    rr = sw / 2.0
    for pt in (p1, p2, p3):
        cd.ellipse([pt[0] - rr, pt[1] - rr, pt[0] + rr, pt[1] + rr], fill=ink)
    out = Image.alpha_composite(out, conn.resize((sz, sz), Image.LANCZOS))
    save_png(out, "usb_disc.png")


# ---- 8. Crisp 1.5x Pane Art & Mode Icons (Lanczos + UnsharpMask for crisp native Y1 look) ----
def gen_remaining_bitmaps():
    singles = [
        ("Shuffle Icon.bmp", "shuffle_icon.png"),
        ("Volume Left.bmp", "volume_left.png"),
        ("Volume Right.bmp", "volume_right.png"),
        ("Settings Logo.bmp", "settings_logo.png"),
        ("About Logo.bmp", "about_logo.png"),
        ("Extras.bmp", "extras_pane.png"),
        ("Shuffle Pane.bmp", "shuffle_pane.png"),
        ("Note Icon.bmp", "note_pane.png"),
        ("Photos Icon.bmp", "photos_pane.png"),
        ("Radio Icon.bmp", "radio_pane.png"),
        ("Radio Sign.bmp", "radio_sign.png"),
    ]
    for src, dst in singles:
        im = load_src_bmp(src)
        nw = max(1, int(round(im.size[0] * 1.5)))
        nh = max(1, int(round(im.size[1] * 1.5)))
        up = im.resize((nw, nh), Image.LANCZOS)
        # Apply gentle unsharp mask on RGB only to keep edges crisp at native 480x360
        r, g, b, a = up.split()
        rgb = Image.merge("RGB", (r, g, b)).filter(ImageFilter.UnsharpMask(radius=1.0, percent=115, threshold=2))
        r2, g2, b2 = rgb.split()
        save_png(Image.merge("RGBA", (r2, g2, b2, a)), dst)

    # Repeat Icon 4-frame strip
    im = load_src_bmp("Repeat Icon.bmp")
    w, h = im.size
    fh = h // 4
    nw, nfh = int(round(w * 1.5)), int(round(fh * 1.5))
    out = Image.new("RGBA", (nw, nfh * 4), (0, 0, 0, 0))
    for i in range(4):
        sub = im.crop((0, i * fh, w, (i + 1) * fh)).resize((nw, nfh), Image.LANCZOS)
        out.paste(sub, (0, i * nfh))
    save_png(out, "repeat_icon.png")


def gen_radio_screen():
    """Exact Classic 7G FM Radio screen backdrop (480x360), dark-bar radio/pause icons, and dark-bar battery."""
    clamp_u8 = lambda v: max(0, min(255, int(round(v))))
    W, H = 480, 360
    BAR_H = 33  # 1.5x of 22px
    INK = (214, 211, 214)

    # 1. Radio Backdrop (480x360)
    im = Image.new("RGBA", (W, H), (0, 0, 0, 255))
    px = im.load()

    # Exact classic7g_settings.py GROUND polynomial coefficients
    GROUND = [
        [154.241, -41.400, 19.754, -10.243, -76.039, 44.480, -254.077, 335.049, -195.518, 183.409, -245.913, 153.511],
        [173.963, -47.082, 23.317, -10.476, -40.452, 8.965, -280.741, 199.544, -58.318, 198.369, -108.674, 16.905],
        [190.323, -48.550, 23.712, -3.561, -109.234, 51.662, -330.622, 406.355, -181.994, 235.489, -261.212, 105.708],
    ]
    # Dark title bar rows 0..32 (#323532 -> #0A0D10)
    for y in range(BAR_H):
        t = y / max(1, BAR_H - 1)
        r = clamp_u8(50.0 + (10.0 - 50.0) * t)
        g = clamp_u8(53.0 + (13.0 - 53.0) * t)
        b = clamp_u8(50.0 + (16.0 - 50.0) * t)
        for x in range(W):
            px[x, y] = (r, g, b, 255)

    # Blue-grey metallic ground rows 33..297
    for y in range(BAR_H, 298):
        y320 = y / 1.5
        v = max(0.0, min(1.0, (y320 - 24.0) / 215.0))
        v2, v3 = v * v, v * v * v
        shade = 1.0
        if y == BAR_H:
            shade = 0.728
        elif y == BAR_H + 1:
            shade = 0.82
        elif y == BAR_H + 2:
            shade = 0.909
        for x in range(W):
            u = abs((x / 1.5) - 159.5) / 160.0
            s = u * u
            s2 = s * s
            rgb = [0, 0, 0]
            for ch in range(3):
                K = GROUND[ch]
                val = (K[0] + K[1] * s + K[2] * s2 +
                       v  * (K[3] + K[4] * s + K[5] * s2) +
                       v2 * (K[6] + K[7] * s + K[8] * s2) +
                       v3 * (K[9] + K[10] * s + K[11] * s2))
                rgb[ch] = clamp_u8(val * shade)
            px[x, y] = (rgb[0], rgb[1], rgb[2], 255)

    # Metallic bevel rows 298..305 (1.5x of SCREEN_BEVEL 199..203)
    BEVEL = [
        (298, (54, 57, 58),   (82, 85, 82),   1.1),
        (299, (80, 81, 82),   (124, 124, 124), 1.7),
        (300, (107, 105, 107),(165, 162, 165), 2.25),
        (301, (90, 89, 90),   (128, 126, 128), 2.0),
        (302, (74, 73, 74),   (90, 89, 90),   1.7),
        (303, (16, 19, 16),   (49, 48, 49),   1.15),
        (304, (41, 43, 41),   (70, 71, 70),   1.2),
        (305, (66, 67, 66),   (90, 93, 90),   1.25),
    ]
    for y, side, mid, fall in BEVEL:
        for x in range(W):
            u = abs((x / 1.5) - 159.5) / 160.0
            share = math.cos(min(1.0, u) * math.pi * 0.5) ** fall
            r = clamp_u8(side[0] + (mid[0] - side[0]) * share)
            g = clamp_u8(side[1] + (mid[1] - side[1]) * share)
            b = clamp_u8(side[2] + (mid[2] - side[2]) * share)
            px[x, y] = (r, g, b, 255)

    # Dark dial band rows 306..359 (1.5x of SCREEN_RAMP 204..239)
    for y in range(306, H):
        t = (y - 306) / max(1, H - 1 - 306)
        r = clamp_u8(4.5 + (47.5 - 4.5) * t)
        g = clamp_u8(6.5 + (48.5 - 6.5) * t)
        b = clamp_u8(4.5 + (47.5 - 4.5) * t)
        for x in range(W):
            px[x, y] = (r, g, b, 255)

    save_png(im, "radio_backdrop.png")

    # 2. Dark-bar Radio Status Strip (33x48: 2 frames of 33x24 — frame 0: ((o)) waves, frame 1: || pause)
    SW, SH = 33, 24
    k = 8
    strip = Image.new("RGBA", (SW, SH * 2), (0, 0, 0, 0))
    # Frame 0: waves
    m0 = Image.new("L", (SW * k, SH * k), 0)
    d0 = ImageDraw.Draw(m0)
    cx, cy = SW * 0.5 * k, SH * 0.5 * k
    dot_r = 2.7 * k
    d0.ellipse([cx - dot_r, cy - dot_r, cx + dot_r, cy + dot_r], fill=255)
    for rad in (8.7, 14.9):
        rk = rad * k
        wk = max(1, round(3.0 * k))
        for a0 in (-58, 122):
            d0.arc([cx - rk, cy - rk, cx + rk, cy + rk], a0, a0 + 116, fill=255, width=wk)
    m0 = m0.resize((SW, SH), Image.BOX)
    f0 = Image.new("RGBA", (SW, SH), INK + (0,))
    f0.putalpha(m0)
    strip.paste(f0, (0, 0))

    # Frame 1: pause bars
    f1 = Image.new("RGBA", (SW, SH), (0, 0, 0, 0))
    d1 = ImageDraw.Draw(f1)
    d1.rectangle([10, 4, 14, 19], fill=INK + (255,))
    d1.rectangle([19, 4, 23, 19], fill=INK + (255,))
    strip.paste(f1, (0, SH))
    save_png(strip, "radio_status.png")

    # 3. Dark-bar Outline Battery (36x85: 5 frames of 36x17 in INK #D6D3D6 for 0, 25, 50, 75, 100%)
    BW, BH = 36, 17
    bstrip = Image.new("RGBA", (BW, BH * 5), (0, 0, 0, 0))
    bd = ImageDraw.Draw(bstrip)
    fills = [0, 7, 14, 21, 27]
    for i, fw in enumerate(fills):
        yo = i * BH
        # Outer frame 33x17 (0..32, 0..16), 2px border
        bd.rectangle([0, yo, 32, yo + 1], fill=INK + (255,))
        bd.rectangle([0, yo + BH - 2, 32, yo + BH - 1], fill=INK + (255,))
        bd.rectangle([0, yo, 1, yo + BH - 1], fill=INK + (255,))
        bd.rectangle([31, yo, 32, yo + BH - 1], fill=INK + (255,))
        # Positive nub on right
        bd.rectangle([33, yo + 5, 35, yo + 11], fill=INK + (255,))
        # Fill inside (x=3..29, y=3..13)
        if fw > 0:
            bd.rectangle([3, yo + 3, 3 + fw - 1, yo + BH - 4], fill=INK + (255,))
    save_png(bstrip, "radio_battery.png")


def main():
    gen_status_battery()
    gen_status_playing()
    gen_status_hold()
    gen_np_bars()
    gen_stars()
    gen_disk_bars()
    gen_chevrons_and_checks()
    gen_usb_disc()
    gen_radio_screen()
    gen_remaining_bitmaps()
    print("Generated native 480x360 procedural Classic-7G bitmaps into", OUT_DIR)


if __name__ == "__main__":
    main()
