#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Design-time generator for assets/cursors/*.svg  (CursorMotion E style: Classic 2D, pure flat).

The SVG files are the single source of truth for cursor geometry:
  * arrow.svg has two layers: outer (white rim) + inner (theme fill) from the v1.1.2 arrow
    silhouette, additionally corner-rounded with closed Chaikin smoothing.
  * every other cursor has filled path(s) with data-layer="core" (and optionally "spin",
    "hole") describing the *core* silhouette; the runtime paints the uniform white rim
    (1.9 DIP) by stroking the core in white and filling it, then fills the core with the theme
    colour.  Overlapping sub-paths share the same winding, holes are reversed.
All curves are emitted as absolute M/L/C/Z cubic paths so the C++ SVG path parser only needs
those commands.  Re-run this script after editing coordinates; the build itself only needs
PowerShell (it extracts the d="..." attributes from the SVG files).
"""
import math
import os
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "assets" / "cursors"
OLD_RENDER = ROOT / "build" / "backup-v1.1.2-src" / "src" / "render.cpp"


# ----------------------------------------------------------------------------- formatting
def fmt(v):
    if abs(v) < 0.0005:
        v = 0.0
    s = f"{v:.3f}".rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s


def pt(p):
    return f"{fmt(p[0])} {fmt(p[1])}"


def seg_cmd(seg):
    if seg[0] in ("M", "L"):
        return f"{seg[0]} {fmt(seg[1])} {fmt(seg[2])}"
    if seg[0] == "C":
        return f"C {fmt(seg[1])} {fmt(seg[2])} {fmt(seg[3])} {fmt(seg[4])} {fmt(seg[5])} {fmt(seg[6])}"
    return seg[0]


def segs_to_d(segs):
    return " ".join(seg_cmd(s) for s in segs)


# ----------------------------------------------------------------------------- geometry helpers
def signed_area(pts):
    a = 0.0
    n = len(pts)
    for i in range(n):
        x1, y1 = pts[i]
        x2, y2 = pts[(i + 1) % n]
        a += x1 * y2 - x2 * y1
    return 0.5 * a


def ensure_positive(pts):
    return pts if signed_area(pts) >= 0 else list(reversed(pts))


def ellipse_segs(cx, cy, rx, ry, rev=False):
    k = 0.5522847498
    kx, ky = rx * k, ry * k
    if not rev:
        return [
            ("M", cx + rx, cy),
            ("C", cx + rx, cy + ky, cx + kx, cy + ry, cx, cy + ry),
            ("C", cx - kx, cy + ry, cx - rx, cy + ky, cx - rx, cy),
            ("C", cx - rx, cy - ky, cx - kx, cy - ry, cx, cy - ry),
            ("C", cx + kx, cy - ry, cx + rx, cy - ky, cx + rx, cy),
            ("Z",),
        ]
    return [
        ("M", cx + rx, cy),
        ("C", cx + rx, cy - ky, cx + kx, cy - ry, cx, cy - ry),
        ("C", cx - kx, cy - ry, cx - rx, cy - ky, cx - rx, cy),
        ("C", cx - rx, cy + ky, cx - kx, cy + ry, cx, cy + ry),
        ("C", cx + kx, cy + ry, cx + rx, cy + ky, cx + rx, cy),
        ("Z",),
    ]


def ellipse_d(cx, cy, rx, ry, rev=False):
    return segs_to_d(ellipse_segs(cx, cy, rx, ry, rev))


def arc_cubics(cx, cy, r, a0, a1):
    """Cubic segments from angle a0 to a1 (degrees, screen coords: +angle = clockwise)."""
    out = []
    span = a1 - a0
    n = max(1, int(math.ceil(abs(span) / 90.0)))
    for i in range(n):
        t0 = math.radians(a0 + span * i / n)
        t1 = math.radians(a0 + span * (i + 1) / n)
        dt = t1 - t0
        k = 4.0 / 3.0 * math.tan(dt / 4.0)
        p0 = (cx + r * math.cos(t0), cy + r * math.sin(t0))
        p3 = (cx + r * math.cos(t1), cy + r * math.sin(t1))
        c1 = (p0[0] - k * r * math.sin(t0), p0[1] + k * r * math.cos(t0))
        c2 = (p3[0] + k * r * math.sin(t1), p3[1] - k * r * math.cos(t1))
        out.append(("C", c1[0], c1[1], c2[0], c2[1], p3[0], p3[1]))
    return out


def arc_band_segs(cx, cy, r, width, a0, a1):
    """Closed capsule-ended arc band (a0 < a1, degrees, clockwise on screen)."""
    ro = r + width * 0.5
    ri = max(0.05, r - width * 0.5)
    hw = width * 0.5
    out = [("M", cx + ro * math.cos(math.radians(a0)), cy + ro * math.sin(math.radians(a0)))]
    out += arc_cubics(cx, cy, ro, a0, a1)
    ex, ey = cx + r * math.cos(math.radians(a1)), cy + r * math.sin(math.radians(a1))
    out += arc_cubics(ex, ey, hw, a1, a1 + 180.0)
    out += arc_cubics(cx, cy, ri, a1, a0)
    sx, sy = cx + r * math.cos(math.radians(a0)), cy + r * math.sin(math.radians(a0))
    out += arc_cubics(sx, sy, hw, a0 + 180.0, a0 + 360.0)
    out.append(("Z",))
    return out


def capsule_segs(x1, y1, x2, y2, r):
    ang = math.degrees(math.atan2(y2 - y1, x2 - x1))
    out = [("M", x2 + r * math.cos(math.radians(ang - 90)), y2 + r * math.sin(math.radians(ang - 90)))]
    out += arc_cubics(x2, y2, r, ang - 90.0, ang + 90.0)
    out += arc_cubics(x1, y1, r, ang + 90.0, ang + 270.0)
    out.append(("Z",))
    return out


def rounded_poly_segs(pts, rad, steps=2):
    """Closed path with cubic-rounded corners (quadratic corner -> exact cubic equivalent)."""
    pts = ensure_positive(list(pts))
    n = len(pts)
    if rad <= 1e-6:
        out = [("M", pts[0][0], pts[0][1])]
        for p in pts[1:]:
            out.append(("L", p[0], p[1]))
        out.append(("Z",))
        return out
    corners = []
    for i in range(n):
        a = pts[i]
        pv = pts[(i - 1) % n]
        nv = pts[(i + 1) % n]
        vin = (pv[0] - a[0], pv[1] - a[1])
        vout = (nv[0] - a[0], nv[1] - a[1])
        lin = math.hypot(*vin)
        lout = math.hypot(*vout)
        if lin < 1e-6 or lout < 1e-6:
            corners.append((a, a, a, a))
            continue
        d = min(rad, 0.48 * lin, 0.48 * lout)
        uin = (vin[0] / lin, vin[1] / lin)
        uout = (vout[0] / lout, vout[1] / lout)
        p1 = (a[0] + uin[0] * d, a[1] + uin[1] * d)
        p2 = (a[0] + uout[0] * d, a[1] + uout[1] * d)
        c1 = (p1[0] + 2.0 / 3.0 * (a[0] - p1[0]), p1[1] + 2.0 / 3.0 * (a[1] - p1[1]))
        c2 = (p2[0] + 2.0 / 3.0 * (a[0] - p2[0]), p2[1] + 2.0 / 3.0 * (a[1] - p2[1]))
        corners.append((p1, c1, c2, p2))
    out = [("M", corners[0][0][0], corners[0][0][1])]
    for i in range(n):
        p1, c1, c2, p2 = corners[i]
        out.append(("C", c1[0], c1[1], c2[0], c2[1], p2[0], p2[1]))
        np1 = corners[(i + 1) % n][0]
        out.append(("L", np1[0], np1[1]))
    out.append(("Z",))
    return out


def rrect_d(l, t, r, b, rad):
    return segs_to_d(rounded_poly_segs([(l, t), (r, t), (r, b), (l, b)], rad))


def rounded_poly_d(pts, rad):
    return segs_to_d(rounded_poly_segs(pts, rad))


def rotate_pts(pts, deg):
    a = math.radians(deg)
    ca, sa = math.cos(a), math.sin(a)
    return [(x * ca - y * sa, x * sa + y * ca) for x, y in pts]


# ----------------------------------------------------------------------------- arrow (v1.1.2 + Chaikin)
def _parse_mcz(d):
    toks = re.findall(r"[MCZ]|-?\d+(?:\.\d+)?", d)
    segs, i = [], 0
    while i < len(toks):
        t = toks[i]
        if t == "M":
            segs.append(("M", float(toks[i + 1]), float(toks[i + 2])))
            i += 3
        elif t == "C":
            segs.append(("C",) + tuple(float(v) for v in toks[i + 1:i + 7]))
            i += 7
        elif t == "Z":
            segs.append(("Z",))
            i += 1
        else:
            i += 1
    return segs


def _flatten(segs, steps):
    pts = []
    cur = None
    for s in segs:
        if s[0] == "M":
            cur = (s[1], s[2])
            pts.append(cur)
        elif s[0] == "C":
            p0 = cur
            p1, p2, p3 = (s[1], s[2]), (s[3], s[4]), (s[5], s[6])
            for i in range(1, steps + 1):
                t = i / steps
                u = 1 - t
                pts.append((u ** 3 * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t ** 3 * p3[0],
                            u ** 3 * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t ** 3 * p3[1]))
            cur = p3
    if len(pts) > 1 and math.hypot(pts[0][0] - pts[-1][0], pts[0][1] - pts[-1][1]) < 1e-6:
        pts = pts[:-1]
    return pts


def _chaikin(pts, iterations):
    p = list(pts)
    for _ in range(iterations):
        out = []
        n = len(p)
        for i in range(n):
            a, b = p[i], p[(i + 1) % n]
            out.append((0.75 * a[0] + 0.25 * b[0], 0.75 * a[1] + 0.25 * b[1]))
            out.append((0.25 * a[0] + 0.75 * b[0], 0.25 * a[1] + 0.75 * b[1]))
        p = out
    return p


def _rdp(pts, eps):
    if len(pts) < 3:
        return pts
    a, b = pts[0], pts[-1]
    ab = (b[0] - a[0], b[1] - a[1])
    lab = math.hypot(*ab)
    max_d, idx = 0.0, 0
    for i in range(1, len(pts) - 1):
        p = pts[i]
        if lab < 1e-9:
            d = math.hypot(p[0] - a[0], p[1] - a[1])
        else:
            d = abs(ab[0] * (p[1] - a[1]) - ab[1] * (p[0] - a[0])) / lab
        if d > max_d:
            max_d, idx = d, i
    if max_d <= eps:
        return [a, b]
    left = _rdp(pts[:idx + 1], eps)
    right = _rdp(pts[idx:], eps)
    return left[:-1] + right


def _simplify_closed(pts, eps):
    # split at two far-apart anchors so RDP keeps the overall shape
    n = len(pts)
    far = max(range(n), key=lambda i: (pts[i][0] - pts[0][0]) ** 2 + (pts[i][1] - pts[0][1]) ** 2)
    a = _rdp(pts[:far + 1], eps)
    b = _rdp(pts[far:] + [pts[0]], eps)
    out = a[:-1] + b[:-1]
    return out


def _smooth_closed_d(pts):
    n = len(pts)
    segs = [("M", pts[0][0], pts[0][1])]
    for i in range(n):
        p0 = pts[(i - 1) % n]
        p1 = pts[i]
        p2 = pts[(i + 1) % n]
        p3 = pts[(i + 2) % n]
        c1 = (p1[0] + (p2[0] - p0[0]) / 6.0, p1[1] + (p2[1] - p0[1]) / 6.0)
        c2 = (p2[0] - (p3[0] - p1[0]) / 6.0, p2[1] - (p3[1] - p1[1]) / 6.0)
        segs.append(("C", c1[0], c1[1], c2[0], c2[1], p2[0], p2[1]))
    segs.append(("Z",))
    return segs_to_d(segs)


def arrow_paths():
    if not OLD_RENDER.exists():
        return None
    txt = OLD_RENDER.read_text(encoding="utf-8-sig")
    res = []
    for name in ("kArrowOuterD", "kArrowInnerD"):
        m = re.search(name + r'\[\]\s*=\s*LR"\((.*?)\)";', txt, re.S)
        if not m:
            return None
        pts = _flatten(_parse_mcz(m.group(1)), steps=6)
        local = [((x - 122.0) * 0.0545, (y - 70.0) * 0.0545) for x, y in pts]
        sm = _chaikin(local, 3)
        simp = _simplify_closed(sm, 0.006)
        res.append(_smooth_closed_d(simp))
        print(f"  {name}: raw={len(pts)} chaikin={len(sm)} simplified={len(simp)} d={len(res[-1])} chars")
    return res


# ----------------------------------------------------------------------------- glyph definitions (E style)
def kind_defs():
    arrow = ARROW_PATHS

    defs = {}

    defs["Arrow"] = {"outer": arrow[0], "inner": arrow[1], "layers": []}

    defs["IBeam"] = {"core": [
        rrect_d(-1.95, -8.1, 1.95, -5.95, 1.45),
        rrect_d(-0.68, -8.1, 0.68, 8.1, 1.0),
        rrect_d(-1.95, 5.95, 1.95, 8.1, 1.45),
    ]}

    defs["Hand"] = {"core": [
        rrect_d(-1.95, 0.0, 1.95, 10.6, 2.45),
        rrect_d(1.65, 2.55, 5.65, 10.7, 2.55),
        rrect_d(5.35, 4.25, 9.2, 11.6, 2.45),
        rrect_d(8.85, 6.55, 12.35, 12.7, 2.2),
        rrect_d(-2.65, 7.9, 12.35, 19.7, 5.0),
        rrect_d(-7.05, 11.15, -0.75, 15.45, 2.7),
    ]}

    defs["Wait"] = {"core": [ellipse_d(0, 0, 2.15, 2.15)],
                    "spin": [segs_to_d(arc_band_segs(0, 0, 7.15, 2.9, -80.0, 170.0))],
                    "spinCx": 0.0, "spinCy": 0.0}

    defs["AppStarting"] = {
        "outer": arrow[0], "inner": arrow[1],
        "core": [ellipse_d(20.7, 15.7, 1.45, 1.45)],
        "spin": [segs_to_d(arc_band_segs(20.7, 15.7, 3.35, 2.45, -80.0, 170.0))],
        "spinCx": 20.7, "spinCy": 15.7,
    }

    defs["Cross"] = {"core": [
        segs_to_d(capsule_segs(-7.8, 0, -2.5, 0, 1.3)),
        segs_to_d(capsule_segs(2.5, 0, 7.8, 0, 1.3)),
        segs_to_d(capsule_segs(0, -7.8, 0, -2.5, 1.3)),
        segs_to_d(capsule_segs(0, 2.5, 0, 7.8, 1.3)),
    ]}

    up_pts = [(0, -9.7), (4.75, -3.1), (1.75, -3.1), (1.75, 8.8), (-1.75, 8.8), (-1.75, -3.1), (-4.75, -3.1)]
    defs["Up"] = {"core": [rounded_poly_d(up_pts, 2.15)]}

    dbl_pts = [(0, -9.6), (4.35, -4.0), (1.55, -4.0), (1.55, 4.0), (4.35, 4.0),
               (0, 9.6), (-4.35, 4.0), (-1.55, 4.0), (-1.55, -4.0), (-4.35, -4.0)]
    defs["SizeNS"] = {"core": [rounded_poly_d(dbl_pts, 1.9)]}
    defs["SizeWE"] = {"core": [rounded_poly_d(rotate_pts(dbl_pts, 90), 1.9)]}
    defs["SizeNWSE"] = {"core": [rounded_poly_d(rotate_pts(dbl_pts, -45), 1.9)]}
    defs["SizeNESW"] = {"core": [rounded_poly_d(rotate_pts(dbl_pts, 45), 1.9)]}

    head = [(-4.0, -4.9), (0.0, -10.1), (4.0, -4.9)]
    defs["SizeAll"] = {"core": [
        rounded_poly_d(head, 1.8),
        rounded_poly_d(rotate_pts(head, 90), 1.8),
        rounded_poly_d(rotate_pts(head, 180), 1.8),
        rounded_poly_d(rotate_pts(head, 270), 1.8),
        segs_to_d(capsule_segs(0, -6.4, 0, 6.4, 1.5)),
        segs_to_d(capsule_segs(-6.4, 0, 6.4, 0, 1.5)),
    ]}

    defs["No"] = {
        "core": [
            ellipse_d(0, 0, 7.25, 7.25),
            ellipse_d(0, 0, 4.85, 4.85, rev=True),
            segs_to_d(capsule_segs(-4.8, -4.8, 4.8, 4.8, 1.35)),
        ]
    }

    defs["Help"] = {"outer": arrow[0], "inner": arrow[1],
                    "core": [ellipse_d(20.8, 15.8, 6.3, 6.3)]}

    pin_d = segs_to_d([
        ("M", 0.0, 1.15),
        ("C", -1.9, -1.6, -8.2, -6.1, -8.2, -11.6),
        ("C", -8.2, -15.5, -4.6, -18.3, 0.0, -18.3),
        ("C", 4.6, -18.3, 8.2, -15.5, 8.2, -11.6),
        ("C", 8.2, -6.1, 1.9, -1.6, 0.0, 1.15),
        ("Z",),
    ])
    defs["Pin"] = {"core": [pin_d], "hole": [ellipse_d(0, -11.4, 3.0, 3.0, rev=True)]}

    defs["Person"] = {"core": [
        rrect_d(-4.5, -10.2, 4.5, -1.3, 4.5),
        rrect_d(-8.2, -0.7, 8.2, 8.9, 5.2),
    ]}
    return defs


KIND_ORDER = ["Arrow", "IBeam", "Hand", "Wait", "AppStarting", "Cross", "Up", "SizeNS",
              "SizeWE", "SizeNWSE", "SizeNESW", "SizeAll", "No", "Help", "Pin", "Person"]


# ----------------------------------------------------------------------------- SVG writer
def svg_document(kind, d):
    # generous view box for direct browser / vector editor preview
    vb = "-16 -18 56 52"
    parts = [
        '<?xml version="1.0" encoding="UTF-8"?>',
        f'<!-- CursorMotion E style cursor "{kind}". Generated by tools/gen_cursor_svg.py. '
        'Pure flat 2D: white silhouette + theme colour core, no shadow/gradient. -->',
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{vb}" width="280" height="260">',
    ]
    if "outer" in d:
        parts.append('  <g id="outer" fill="#ffffff">')
        parts.append(f'    <path data-layer="outer" d="{d["outer"]}" />')
        parts.append("  </g>")
        parts.append('  <g id="inner" fill="#2f81f7">')
        parts.append(f'    <path data-layer="inner" d="{d["inner"]}" />')
        parts.append("  </g>")
    else:
        stroke = 'stroke="#ffffff" stroke-width="3.8" stroke-linejoin="round" stroke-linecap="round"'
        parts.append(f'  <g id="base" fill="#ffffff" {stroke}>')
        for i, cd in enumerate(d.get("core", [])):
            parts.append(f'    <path data-layer="core" d="{cd}" />')
        for cd in d.get("spin", []):
            cx, cy = d.get("spinCx", 0.0), d.get("spinCy", 0.0)
            parts.append(f'    <path data-layer="spin" data-cx="{fmt(cx)}" data-cy="{fmt(cy)}" d="{cd}" />')
        parts.append("  </g>")
        parts.append('  <g id="fill" fill="#2f81f7">')
        for cd in d.get("core", []):
            parts.append(f'    <path data-layer="fill" d="{cd}" />')
        for cd in d.get("hole", []):
            parts.append(f'    <path data-layer="hole" d="{cd}" />')
        for cd in d.get("spin", []):
            parts.append(f'    <path data-layer="fill" d="{cd}" />')
        parts.append("  </g>")
        if kind == "Help":
            parts.append('  <text x="20.8" y="19.3" text-anchor="middle" font-family="Segoe UI, sans-serif" '
                         'font-weight="700" font-size="10.3" fill="#ffffff">?</text>')
    parts.append("</svg>")
    return "\n".join(parts) + "\n"


def main():
    global ARROW_PATHS
    OUT.mkdir(parents=True, exist_ok=True)
    arrow_svg = OUT / "arrow.svg"
    if OLD_RENDER.exists():
        print("building arrow paths from v1.1.2 backup (Chaikin-rounded)...")
        ARROW_PATHS = arrow_paths()
    elif arrow_svg.exists():
        # The shipped arrow.svg is the canonical source when the v1.1.2 design backup is absent.
        txt = arrow_svg.read_text(encoding="utf-8")
        m1 = re.search(r'data-layer="outer"\s+d="([^"]+)"', txt)
        m2 = re.search(r'data-layer="inner"\s+d="([^"]+)"', txt)
        ARROW_PATHS = [m1.group(1), m2.group(1)] if (m1 and m2) else None
    else:
        ARROW_PATHS = None
    if not ARROW_PATHS:
        raise SystemExit("arrow paths unavailable: need build/backup-v1.1.2-src/src/render.cpp "
                         "or an existing assets/cursors/arrow.svg")
    defs = kind_defs()
    for kind in KIND_ORDER:
        p = OUT / f"{kind.lower()}.svg"
        p.write_text(svg_document(kind, defs[kind]), encoding="utf-8", newline="\n")
        total = sum(len(x) for x in defs[kind].get("core", []) + defs[kind].get("spin", []))
        print(f"wrote {p.relative_to(ROOT)}  ({total} path chars)")
    print("done:", OUT)


if __name__ == "__main__":
    main()
