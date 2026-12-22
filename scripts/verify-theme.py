#!/usr/bin/env python3
"""Contrast check of every palette in Theme.qml (DESIGN 7): text 4.5:1, control outlines and focus 3:1."""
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


qml = (pathlib.Path(__file__).resolve().parent.parent / "src/ui/qml/GetUp/Theme.qml").read_text(encoding="utf-8")
palettes = {name: dict(re.findall(r'(\w+): "(#[0-9A-Fa-f]{6})"', body))
            for name, body in re.findall(r"\b(dark|light|hcDark|hcLight): \{(.*?)\}", qml, re.S)}
assert len(palettes) == 4, f"expected 4 palettes, found {sorted(palettes)}"

failures = []
for name, p in palettes.items():
    pairs = [(fg, bg, 4.5) for fg in TEXT for bg in SURFACES]
    pairs += [("textPrimary", "surfaceSelected", 4.5), ("accentOn", "accent", 4.5)]
    pairs += [(fg, bg, 3.0) for fg in ("borderControl", "accent") for bg in SURFACES]
    failures += [f"{name}: {fg} on {bg} = {ratio(p[fg], p[bg]):.2f} (needs {need})"
                 for fg, bg, need in pairs if ratio(p[fg], p[bg]) < need]
print("\n".join(failures) or "theme contrast: all palettes pass")
sys.exit(1 if failures else 0)
