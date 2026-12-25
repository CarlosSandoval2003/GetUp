#!/usr/bin/env python3
"""Contrast check of every palette in Theme.qml (DESIGN 7): text 4.5:1, control outlines and focus 3:1; and of the text on glass."""
import itertools
import pathlib
import re
import sys

SURFACES = ("canvas", "surface", "surfaceRaised")
TEXT = ("textPrimary", "textSecondary", "textTertiary", "accent", "success", "warning", "danger", "info", "neutral")


def luminance(hex_color):
    channels = [int(hex_color[i:i + 2], 16) / 255 for i in (1, 3, 5)]
    lin = [c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4 for c in channels]
    return 0.2126 * lin[0] + 0.7152 * lin[1] + 0.0722 * lin[2]


def ratio(a, b):
    hi, lo = sorted((luminance(a), luminance(b)), reverse=True)
    return (hi + 0.05) / (lo + 0.05)


ROOT = pathlib.Path(__file__).resolve().parent.parent
qml = (ROOT / "src/ui/qml/GetUp/Theme.qml").read_text(encoding="utf-8")
palettes = {name: dict(re.findall(r'(\w+): "(#[0-9A-Fa-f]{6})"', body))
            for name, body in re.findall(r"(\w+): \{(.*?)\}", re.search(r" palettes: \(\{(.*?)\}\)", qml, re.S)[1], re.S)}
assert len(palettes) == 4, f"expected 4 palettes, found {sorted(palettes)}"



def mix(top, below, alpha):
    return "#" + "".join(f"{round(int(top[i:i + 2], 16) * alpha + int(below[i:i + 2], 16) * (1 - alpha)):02X}" for i in (1, 3, 5))


# Controls. A label starts a quarter of the way down its button, where about half of the light of its upper edge is left.
reds = [float(x) for x in re.search(r"dangerFills: \[([\d.]+), ([\d.]+)\]", qml).groups()]
sheens = [float(x) / 2 for x in re.search(r"mainSheens: \[([\d.]+), ([\d.]+)\]", qml).groups()]
glass_sheen = float(re.search(r"real sheen: .*?glassy \? \(dark \? ([\d.]+)", qml)[1]) / 2


def main_action(name, p):
    return [f"{name}: mainOn on {bg} = {r:.2f} (needs 4.5)" for bg in ("mainA", "mainB") for s in sheens if (r := ratio(p["mainOn"], mix("#FFFFFF", p[bg], s))) < 4.5]


failures = []
for name, p in palettes.items():
    failures += main_action(name, p)
    failures += [f"{name}: dangerOn on its red over {bg} = {r:.2f} (needs 4.5)" for bg in SURFACES + ("surfaceSelected",) for red in reds
                 if (r := ratio(p["dangerOn"], mix(p["dangerBody"], p[bg], red))) < 4.5]
    pairs = [(fg, bg, 4.5) for fg in TEXT for bg in SURFACES]
    pairs += [("textPrimary", "surfaceSelected", 4.5), ("accentOn", "accent", 4.5)]
    pairs += [(fg, bg, 3.0) for fg in ("borderControl", "accent") for bg in SURFACES]
    pairs += [(fg, bg, 4.5) for fg, bg in (("textPrimary", "control"), ("textPrimary", "controlHover"), ("textPrimary", "thumb"), ("textPrimary", "track"), ("textSecondary", "track"))]
    pairs += [("mainOn", bg, 3.0) for bg in ("mainA", "switchOff")] + [(fg, bg, 3.0) for fg in ("mainA", "switchOff") for bg in ("canvas", "surface")]
    pairs += [("mainA", "track", 3.0)] + [("danger", bg, 3.0) for bg in ("control", "surfaceRaised", "surfaceSelected")] + [("textSecondary", "controlHover", 3.0)]  # glyphs
    failures += [f"{name}: {fg} on {bg} = {ratio(p[fg], p[bg]):.2f} (needs {need})"
                 for fg, bg, need in pairs if ratio(p[fg], p[bg]) < need]

# Glass: its tint over what may be behind it. The accent button is the largest flat colour of the window; the smaller text is only asked
# to hold over the panels.
def levels(table):
    found = {level: (float(dark), float(light)) for level, dark, light in
             re.findall(r"(clear|normal|tinted): \[([\d.]+), ([\d.]+)\]", re.search(table + r": \(\{(.*?)\}\)", qml)[1])}
    assert len(found) == 3, f"expected 3 levels in {table}, found {sorted(found)}"
    return found


tints = levels("glassTints")
for level, pair in tints.items():
    for name, tint in zip(("dark", "light"), pair):
        p = palettes[name]
        for fg, behind in [("textPrimary", "accent")] + [(t, b) for t in ("textPrimary", "textSecondary") for b in SURFACES + ("surfaceSelected",)]:
            r = ratio(p[fg], mix(p["surfaceRaised"], p[behind], tint))
            if r < 4.5:
                failures.append(f"{name}: {fg} on {level} glass over {behind} = {r:.2f} (needs 4.5)")

# The Glass style: see-through surfaces over the light of the window. Its colours blend into each other, so all their blends count, and each
# text is asked to hold over the worst of them. The orbit counts where a sheet spreads it; outside it is a line 3 px wide. The rim of a
# sheet has no text.
glass = {name: dict(re.findall(r'(\w+): "(#(?:[0-9A-Fa-f]{2})?[0-9A-Fa-f]{6})"', body))
         for name, body in re.findall(r"(\w+): \{(.*?)\}", re.search(r"glassPalettes: \(\{(.*?)\}\)", qml, re.S)[1], re.S)}
assert len(glass) == 2, f"expected 2 glass palettes, found {sorted(glass)}"


def over(top, below):  # top is #AARRGGBB, or opaque
    return mix("#" + top[3:], below, int(top[1:3], 16) / 255) if len(top) == 9 else top


shader = (ROOT / "src/ui/shaders/glass.frag").read_text(encoding="utf-8")
spread = float(re.search(r"through \? ([\d.]+) : 1\.0", shader)[1])
for column, (name, p) in enumerate(glass.items()):
    lights = [p[k] for k in ("base", "lightA", "lightB", "lightC")]
    lights += [mix(a, b, s / 4) for a, b in itertools.combinations(lights, 2) for s in (1, 2, 3)]
    seen = lights + [mix("#" + p["orbit"][3:], c, int(p["orbit"][1:3], 16) / 255 * spread) for c in lights]
    for level, covers in levels("sheetCovers").items():
        cover = covers[column]
        places = {"the light": lights, "a panel": [mix(p["tint"], c, cover) for c in seen], "a menu": [mix(p["tintRaised"], c, (1 + cover) / 2) for c in seen]}
        for place, backs in places.items():
            on = {"": backs}
            for s in ("canvas", "surface", "surfaceRaised", "surfaceSelected", "control", "controlHover", "track"):
                on[s + " on "] = [over(p[s], c) for c in backs]
            on["thumb on "] = [over(p["thumb"], c) for c in on["track on "]]
            rows = () if place == "the light" else ("surfaceRaised on ", "surfaceSelected on ")  # the rows of the lists have buttons
            for row in rows:
                on["control on " + row] = [over(p["control"], c) for c in on[row]]
            for bg in ("",) + rows:
                on["red on " + bg] = [mix(p["dangerBody"], c, red) for c in on[bg] for red in reds]
            if name == "dark":
                on = {s: [mix("#FFFFFF", c, glass_sheen) for c in b] if s.startswith(("control", "thumb", "red", "surfaceSelected")) else b for s, b in on.items()}
            for s, colours in on.items():
                asked = [("textPrimary", 4.5), ("textSecondary", 4.5)] if s == "track on " else \
                    [("textPrimary", 4.5), ("textSecondary", 3.0), ("danger", 3.0)] if s in ("control on ", "controlHover on ") else \
                    [("textPrimary", 4.5)] if s.startswith(("control", "thumb")) else [("dangerOn", 4.5)] if s.startswith("red") else \
                    [("textPrimary", 4.5), ("borderControl", 3.0), ("accent", 3.0), ("danger", 3.0)] if s.startswith("surfaceSelected") else \
                    [(t, 4.5) for t in TEXT] + [("borderControl", 3.0), ("accent", 3.0)]
                if place != "the light" and s == "" and name == "light":  # the body of a switch; in the dark its white thumb is what stands out
                    asked += [("mainA", 3.0), ("switchOff", 3.0)]
                for fg, need in asked:
                    r = min(ratio(over(p[fg], c), c) for c in colours)
                    if r < need:
                        failures.append(f"glass {name}, {level}: {fg} on {s}{place} = {r:.2f} (needs {need})")
    failures += main_action("glass " + name, p)
    failures += [f"glass {name}: {fg} on {bg} (needs {need})" for fg, bg, need in (("accentOn", "accent", 4.5), ("mainOn", "mainA", 3.0), ("mainOn", "switchOff", 3.0)) if ratio(p[fg], p[bg]) < need]
print("\n".join(failures) or "theme contrast: all palettes pass")
sys.exit(1 if failures else 0)
