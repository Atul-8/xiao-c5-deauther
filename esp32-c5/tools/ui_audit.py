#!/usr/bin/env python3
"""Host-side audit of the round-display renders in esp32-c5/test/host/out/*.ppm.

Why this exists
---------------
`render_screens.c` draws the five UI pages with the same code the firmware uses,
masks everything outside r=120, and writes 240x240 P6 PPMs.  A human looking at
the PNGs cannot tell a control corner sitting at r=119 from one at r=112 -- but
the round panel's bezel hides everything past r=118.  This script turns the
"circle safety" rule of docs/design/round-ui-geometry.md into a machine check so
layout regressions fail the host test run instead of the product.

Checks per render
-----------------
  1. radius      every lit pixel (max RGB channel >= --threshold) must satisfy
                 hypot(x-120, y-120) <= --radius (default 118).
  2. size        240x240 unless --width/--height say otherwise.
  3. title       ink present in the title band y=24..47 and horizontally
                 centred (|center-120| <= 8; the 6x6 "mode pin" at y=40..45 can
                 shift the bbox right by <= 7px, hence the tolerance).
  4. rule        the 1px title rule at y=50 covers x=72..167 (>=94 of 96 px).
  5. back bar    renders that own a BACK bar have it at the compiled-in rows
                 (CHANNEL 52..83, ROOT 120..147, CONTROL/MODE 52..75): top and
                 bottom border rows lit across x=32..207, both side columns lit.
  6. page dots   the page-dot arc (r=93, 5 fixed positions) has 5 dots, all on
                 the r=93 arc, and the active dot (6x6 instead of 4x4) encodes
                 this render's page index.

Structural checks 3..6 only run for the renders that the *current*
render_screens.c emits (see RENDERS); stale files from older page layouts are
audited for radius only and are reported as `known_render: false`.

Output
------
JSON report at <dir>/ui-audit.json (override with --json), plus a one-line
verdict per file on stdout.  Exit code 1 if any check fails, 2 on usage/IO
error, 0 when everything passes.

Usage
-----
    python esp32-c5/tools/ui_audit.py                    # audit all *.ppm
    python esp32-c5/tools/ui_audit.py --current-only      # only current renders
    python esp32-c5/tools/ui_audit.py --radius 116        # stricter design radius
    python esp32-c5/tools/ui_audit.py --only 1,2,3        # by name substring
    python esp32-c5/tools/ui_audit.py --dir <other dir>

No ESP-IDF, no network, no hardware: pure stdlib PPM parsing.
"""
from __future__ import annotations

import argparse
import glob
import json
import math
import os
import sys

# ---------------------------------------------------------------- constants --
# Screen geometry, mirrored from esp32-c5/main/ui_theme.h / render_screens.c.
W_DEFAULT = 240
H_DEFAULT = 240
CENTER_DEFAULT = (120, 120)
RADIUS_DEFAULT = 118.0        # visible radius R of the round panel
THRESHOLD_DEFAULT = 20        # max(R,G,B); BG=(2,6,8) and BG_LIFT=(6,16,13) stay dark
TITLE_BAND = (24, 48)         # UI_TITLE_Y=24, UI_TITLE_H=24
RULE_ROW = 50                 # UI_RULE_Y
RULE_X0, RULE_X1 = 72, 168    # UI_RULE_X=72, UI_RULE_W=96
DOTS = ((79, 204), (99, 211), (120, 213), (141, 211), (161, 204))   # UI_DOT_R=93
DOT_R = 93.0
DOT_R_TOL = 2.0
TITLE_TOL = 10.0              # the 6x6 mode pin (y=40..45) shifts the bbox by <=7 px
TITLE_MIN_W = 40

# filename stem -> (page index or None, has title rule, back bar (y, h) or None)
# Mirrors the render sequence at the end of esp32-c5/test/host/render_screens.c.
RENDERS = {
    "01-attack-idle":      (0, True, None),
    "02-attack-running":   (0, True, None),
    "03-ap-list":          (1, True, None),
    "04-ap-list-scrolled": (1, True, None),
    "05-channel-root":     (2, True, None),
    "06-channel-sub":      (2, True, (52, 32)),    # UI_CH_BACK_Y=52, UI_CH_BACK_H=32
    "07-channel-grid":     (2, True, (52, 32)),
    "08-settings":         (3, True, None),
    "09-about":            (4, True, None),
    "10-duration-editor":  (None, False, None),    # modal: no rule, no page dots
    "11-about-taps":       (4, True, None),
    "12-root":             (None, True, (120, 28)),  # UI_ROOT_BACK_Y=120, H=28
    "13-root-control":     (None, True, (52, 24)),   # draw_back_bar(c, 52, 24)
    "14-root-mode":        (None, True, (52, 24)),
}


# ------------------------------------------------------------------- parsing --
class PpmError(Exception):
    """Malformed or unsupported PPM input."""


def read_ppm(path):
    """Parse a binary P6 PPM (maxval 255). Returns (width, height, pixel bytes)."""
    with open(path, "rb") as fh:
        raw = fh.read()
    toks = []
    i = 0
    n = len(raw)
    while len(toks) < 4:
        while i < n and raw[i] in b" \t\r\n":
            i += 1
        if i < n and raw[i] == 0x23:            # '#' comment to end of line
            while i < n and raw[i] != 0x0A:
                i += 1
            continue
        start = i
        while i < n and raw[i] not in b" \t\r\n":
            i += 1
        if start == i:
            raise PpmError("truncated PPM header")
        toks.append(raw[start:i])
    if toks[0] != b"P6":
        raise PpmError("not a binary PPM (expected P6, got %r)" % toks[0])
    try:
        w, h, maxval = int(toks[1]), int(toks[2]), int(toks[3])
    except ValueError:
        raise PpmError("non-numeric PPM header")
    if maxval != 255:
        raise PpmError("unsupported maxval %d (only 255)" % maxval)
    i += 1                                      # exactly one whitespace after maxval
    need = w * h * 3
    px = raw[i:i + need]
    if len(px) != need:
        raise PpmError("short pixel data: %d of %d bytes" % (len(px), need))
    return w, h, px


def lit_map(w, h, px, threshold):
    """Return a bytearray of 1/0: is this pixel brighter than the dark UI chrome?"""
    lit = bytearray(w * h)
    for y in range(h):
        row = y * w
        base = row * 3
        for x in range(w):
            j = base + x * 3
            m = px[j]
            g = px[j + 1]
            if g > m:
                m = g
            b = px[j + 2]
            if b > m:
                m = b
            if m >= threshold:
                lit[row + x] = 1
    return lit


# -------------------------------------------------------------------- checks --
def _bbox(points):
    xs = [p[0] for p in points]
    ys = [p[1] for p in points]
    return min(xs), min(ys), max(xs), max(ys)


def check_radius(lit, w, h, center, radius, max_samples):
    cx, cy = center
    r2 = radius * radius
    lit_n = 0
    worst2 = -1.0
    worst_xy = None
    bad_n = 0
    samples = []
    for y in range(h):
        dy = y - cy
        dy2 = dy * dy
        row = y * w
        for x in range(w):
            if not lit[row + x]:
                continue
            lit_n += 1
            dx = x - cx
            d2 = dx * dx + dy2
            if d2 > worst2:
                worst2 = d2
                worst_xy = (x, y)
            if d2 > r2:
                bad_n += 1
                if len(samples) < max_samples:
                    samples.append([x, y, round(math.sqrt(d2), 2)])
    max_r = round(math.sqrt(worst2), 2) if worst2 >= 0 else 0.0
    ok = bad_n == 0
    if ok:
        detail = "max lit r=%.2f <= %g (%d lit px)" % (max_r, radius, lit_n)
    else:
        detail = ("%d lit px outside r=%g; worst r=%.2f at (%d,%d)"
                  % (bad_n, radius, max_r, worst_xy[0], worst_xy[1]))
    return {
        "id": "radius",
        "ok": ok,
        "detail": detail,
        "lit_pixels": lit_n,
        "max_lit_radius": max_r,
        "max_lit_pixel": list(worst_xy) if worst_xy else None,
        "violations": bad_n,
        "violation_samples": samples,
    }


def check_size(w, h, want_w, want_h):
    ok = (w == want_w and h == want_h)
    return {"id": "size", "ok": ok,
            "detail": "%dx%d%s" % (w, h, "" if ok else " != %dx%d" % (want_w, want_h))}


def check_title(lit, w, h):
    y0b, y1b = TITLE_BAND
    pts = [(x, y) for y in range(max(y0b, 0), min(y1b, h))
           for x in range(w) if lit[y * w + x]]
    if not pts:
        return {"id": "title", "ok": False,
                "detail": "no ink in title band y=%d..%d" % (y0b, y1b - 1)}
    x0, y0, x1, y1 = _bbox(pts)
    width = x1 - x0 + 1
    center = (x0 + x1) / 2.0
    ok = width >= TITLE_MIN_W and abs(center - CENTER_DEFAULT[0]) <= TITLE_TOL
    return {
        "id": "title",
        "ok": ok,
        "detail": ("bbox=(%d,%d)-(%d,%d) width=%d center=%.1f (want width>=%d, "
                   "|center-120|<=%g)" % (x0, y0, x1, y1, width, center,
                                          TITLE_MIN_W, TITLE_TOL)),
        "rows": [y0, y1],
        "columns": [x0, x1],
        "center": round(center, 2),
    }


def check_rule(lit, w):
    cnt = 0
    for x in range(RULE_X0, min(RULE_X1, w)):
        if lit[RULE_ROW * w + x]:
            cnt += 1
    ok = cnt >= 94
    return {"id": "rule", "ok": ok,
            "detail": "row y=%d ink %d/96 px in x=%d..%d"
                      % (RULE_ROW, cnt, RULE_X0, RULE_X1 - 1),
            "row": RULE_ROW, "ink": cnt}


def check_back_bar(lit, w, h, y, hgt):
    x0, x1 = 32, 208                      # UI full width x=32..207
    if y < 0 or y + hgt > h:
        return {"id": "back", "ok": False,
                "detail": "back bar y=%d h=%d outside the %dx%d canvas"
                          % (y, hgt, w, h)}
    top = sum(1 for x in range(x0, min(x1, w)) if lit[y * w + x])
    bottom = sum(1 for x in range(x0, min(x1, w)) if lit[(y + hgt - 1) * w + x])
    left = sum(1 for yy in range(y, y + hgt) if lit[yy * w + x0])
    right = sum(1 for yy in range(y, y + hgt) if lit[yy * w + x1 - 1])
    ok = (top >= 170 and bottom >= 170 and left >= hgt - 2 and right >= hgt - 2)
    return {"id": "back", "ok": ok,
            "detail": ("y=%d..%d top=%d bottom=%d left=%d right=%d "
                       "(want >=170 / >=%d)" % (y, y + hgt - 1, top, bottom,
                                                 left, right, hgt - 2)),
            "rows": [y, y + hgt - 1], "height": hgt}


def check_dots(lit, w, h, expected_page):
    det = []
    missing = []
    for i, (cx, cy) in enumerate(DOTS):
        pts = [(x, y) for y in range(cy - 4, cy + 5) for x in range(cx - 4, cx + 5)
               if 0 <= x < w and 0 <= y < h and lit[y * w + x]]
        if not pts:
            missing.append(i)
            det.append({"index": i, "present": False})
            continue
        x0, y0, x1, y1 = _bbox(pts)
        bw = x1 - x0 + 1
        bh = y1 - y0 + 1
        gcx = (x0 + x1) / 2.0
        gcy = (y0 + y1) / 2.0
        r = math.hypot(gcx - CENTER_DEFAULT[0], gcy - CENTER_DEFAULT[1])
        det.append({"index": i, "present": True, "bbox": [x0, y0, x1, y1],
                    "w": bw, "h": bh, "radius": round(r, 2),
                    "on_arc": abs(r - DOT_R) <= DOT_R_TOL,
                    "active": bw >= 6})
    if missing:
        return {"id": "dots", "ok": False,
                "detail": "page dot(s) missing at arc position(s) %s" % missing,
                "dots": det}

    actives = [d["index"] for d in det if d.get("active")]
    arc_bad = [d["index"] for d in det if not d.get("on_arc")]
    shape_bad = [d["index"] for d in det if d["w"] not in (4, 5, 6, 7)
                 or abs(d["w"] - d["h"]) > 1]
    ok = True
    problems = []
    if len(actives) != 1:
        ok = False
        problems.append("expected exactly 1 active (6x6) dot, found %d %s"
                        % (len(actives), actives))
    elif expected_page is not None and actives[0] != expected_page:
        ok = False
        problems.append("active dot is %d, expected page %d" % (actives[0], expected_page))
    if arc_bad:
        ok = False
        problems.append("dot(s) %s off the r=%g arc (>%.1f px)"
                        % (arc_bad, DOT_R, DOT_R_TOL))
    if shape_bad:
        ok = False
        problems.append("dot(s) %s have a non 4x4/6x6 footprint" % shape_bad)
    if ok:
        detail = ("5 dots on the r=%g arc, active=%s%s"
                  % (DOT_R, actives[0] if actives else "?",
                     "" if expected_page is None else " (page %d)" % expected_page))
    else:
        detail = "; ".join(problems)
    return {"id": "dots", "ok": ok, "detail": detail, "active": actives[0] if actives else None,
            "dots": det}


# --------------------------------------------------------------------- audit --
def audit_file(path, params, max_samples):
    stem = os.path.splitext(os.path.basename(path))[0]
    entry = {"file": os.path.basename(path), "render": stem,
             "known_render": stem in RENDERS, "checks": []}
    try:
        w, h, px = read_ppm(path)
    except (PpmError, OSError) as exc:
        entry["ok"] = False
        entry["checks"].append({"id": "parse", "ok": False, "detail": str(exc)})
        return entry

    entry["size"] = [w, h]
    entry["checks"].append(check_size(w, h, params["width"], params["height"]))
    lit = lit_map(w, h, px, params["threshold"])
    radius = check_radius(lit, w, h, params["center"], params["radius"], max_samples)
    entry["checks"].append(radius)
    entry["lit_pixels"] = radius["lit_pixels"]
    entry["max_lit_radius"] = radius["max_lit_radius"]
    entry["max_lit_pixel"] = radius["max_lit_pixel"]
    entry["radius_violations"] = radius["violations"]
    entry["violation_samples"] = radius["violation_samples"]

    if stem not in RENDERS:
        entry["checks"].append({
            "id": "structure", "ok": True, "skipped": True,
            "detail": "unknown render name (stale layout?); radius audited only"})
    else:
        page, has_rule, back = RENDERS[stem]
        entry["checks"].append(check_title(lit, w, h))
        if has_rule:
            entry["checks"].append(check_rule(lit, w))
        else:
            entry["checks"].append({"id": "rule", "ok": True, "skipped": True,
                                    "detail": "this render has no title rule"})
        if back is None:
            entry["checks"].append({"id": "back", "ok": True, "skipped": True,
                                    "detail": "no BACK bar on this render"})
        else:
            entry["checks"].append(check_back_bar(lit, w, h, back[0], back[1]))
        if page is None:
            entry["checks"].append({"id": "dots", "ok": True, "skipped": True,
                                    "detail": "modal page: the pager dots are not drawn"})
        else:
            entry["checks"].append(check_dots(lit, w, h, page))

    entry["ok"] = all(c["ok"] for c in entry["checks"])
    return entry


def build_notes(entries):
    notes = [
        "radius %g px = visible radius R of the round panel "
        "(docs/design/round-ui-geometry.md); text/control corners target R<=116.",
        "lit pixel = max(R,G,B) >= threshold; the near-black page background "
        "(2,6,8) and its dot grid (6,16,13) are intentionally below it.",
        "structural checks only run for the %d renders that the current "
        "render_screens.c emits; other files are radius-only." % len(RENDERS),
    ]
    stale = [e["file"] for e in entries if not e["known_render"]]
    if stale:
        bad = [e["file"] for e in entries
               if not e["known_render"] and not e["ok"]]
        notes.append(
            "%d PPM(s) not produced by the current renderer (stale layout). "
            "Regenerate with esp32-c5/tools/run_host_tests.ps1 after deleting "
            "out/*.ppm, or audit only current renders with --current-only."
            % len(stale))
        if bad:
            notes.append("stale renders failing the radius check: %s"
                         % ", ".join(sorted(bad)))
    return notes


# ---------------------------------------------------------------------- main --
def parse_args(argv):
    default_dir = os.path.normpath(os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "test", "host", "out"))
    ap = argparse.ArgumentParser(
        description="Audit 240x240 round-display PPM renders (radius + layout rows).")
    ap.add_argument("dir", nargs="?", default=None,
                    help="directory holding *.ppm (default: esp32-c5/test/host/out)")
    ap.add_argument("--dir", dest="dir_opt", default=None,
                    help="same as the positional directory argument")
    ap.add_argument("--radius", type=float, default=RADIUS_DEFAULT,
                    help="max allowed radius of a lit pixel from the center (default %g)"
                         % RADIUS_DEFAULT)
    ap.add_argument("--center", default="%d,%d" % CENTER_DEFAULT,
                    help="screen center as X,Y (default 120,120)")
    ap.add_argument("--threshold", type=int, default=THRESHOLD_DEFAULT,
                    help="max(R,G,B) at or above this counts as lit (default %d)"
                         % THRESHOLD_DEFAULT)
    ap.add_argument("--width", type=int, default=W_DEFAULT, help="expected width")
    ap.add_argument("--height", type=int, default=H_DEFAULT, help="expected height")
    ap.add_argument("--json", default=None,
                    help="JSON report path (default <dir>/ui-audit.json)")
    ap.add_argument("--only", default=None,
                    help="comma-separated name substrings to include")
    ap.add_argument("--skip", default=None,
                    help="comma-separated name substrings to exclude")
    ap.add_argument("--current-only", action="store_true",
                    help="audit only the renders the current render_screens.c emits")
    ap.add_argument("--max-report", type=int, default=5,
                    help="violation samples kept per file (default 5)")
    ap.add_argument("--quiet", action="store_true", help="only print failures + summary")
    args = ap.parse_args(argv)
    if args.dir and args.dir_opt and args.dir != args.dir_opt:
        ap.error("give the render directory either positionally or with --dir, not both")
    args.dir = args.dir_opt or args.dir or default_dir
    try:
        cx, cy = [int(v) for v in args.center.split(",")]
    except ValueError:
        ap.error("--center must be X,Y (e.g. 120,120)")
    if args.radius <= 0 or args.width <= 0 or args.height <= 0:
        ap.error("--radius/--width/--height must be positive")
    args.center_px = (cx, cy)
    return args


def main(argv=None):
    args = parse_args(sys.argv[1:] if argv is None else argv)
    out_dir = os.path.abspath(args.dir)
    if not os.path.isdir(out_dir):
        print("FAIL: not a directory: %s" % out_dir)
        return 2
    files = sorted(glob.glob(os.path.join(out_dir, "*.ppm")))
    only = [s.strip().lower() for s in args.only.split(",")] if args.only else []
    skip = [s.strip().lower() for s in args.skip.split(",")] if args.skip else []
    picked = []
    for path in files:
        stem = os.path.splitext(os.path.basename(path))[0].lower()
        if only and not any(s in stem for s in only):
            continue
        if skip and any(s in stem for s in skip):
            continue
        if args.current_only and stem not in RENDERS:
            continue
        picked.append(path)
    if not picked:
        print("FAIL: no *.ppm to audit in %s" % out_dir)
        return 2

    params = {
        "width": args.width, "height": args.height,
        "center": list(args.center_px), "radius": args.radius,
        "threshold": args.threshold,
    }
    entries = [audit_file(p, params, args.max_report) for p in picked]

    for e in entries:
        if e["ok"]:
            if args.quiet:
                continue
            print("PASS %-22s r=%.2f lit=%d"
                  % (e["file"], e.get("max_lit_radius", 0.0), e.get("lit_pixels", 0)))
        else:
            failed = [c for c in e["checks"] if not c["ok"]]
            print("FAIL %-22s %s" % (e["file"], " | ".join(
                "%s: %s" % (c["id"], c["detail"]) for c in failed)))

    n_pass = sum(1 for e in entries if e["ok"])
    n_fail = len(entries) - n_pass
    notes = build_notes(entries)
    report = {
        "schema": "ui-audit/1",
        "tool": "esp32-c5/tools/ui_audit.py",
        "dir": out_dir,
        "params": params,
        "summary": {
            "files": len(entries),
            "passed": n_pass,
            "failed": n_fail,
            "known_renders": sorted(RENDERS.keys()),
            "ok": n_fail == 0,
        },
        "files": entries,
        "notes": notes,
    }
    json_path = args.json if args.json else os.path.join(out_dir, "ui-audit.json")
    try:
        with open(json_path, "w", encoding="utf-8") as fh:
            json.dump(report, fh, indent=2, sort_keys=False)
            fh.write("\n")
    except OSError as exc:
        print("FAIL: cannot write %s: %s" % (json_path, exc))
        return 2

    print("-" * 66)
    if n_fail:
        for note in notes[3:]:
            print("note: " + note)
    print("ui-audit: %d/%d files pass (r<=%g, center=%d,%d, threshold=%d)"
          % (n_pass, len(entries), args.radius, params["center"][0],
             params["center"][1], args.threshold))
    print("report: %s" % json_path)
    if n_fail:
        print("UI AUDIT FAILED (%d file(s))" % n_fail)
        return 1
    print("UI AUDIT OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
