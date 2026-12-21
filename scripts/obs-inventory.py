#!/usr/bin/env python3
"""Generates docs/obs-parity/inventory.md from the pinned OBS source tree (third_party/obs-studio).

Reads only OBS's own sources: frontend .ui forms + en-US.ini (menus, settings, docks, dialogs) and the
libobs/plugin registration structs (sources, filters, transitions, encoders, outputs, services, hotkeys).
Dev tool, stdlib only. Run: python -I scripts/obs-inventory.py
"""
import json
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OBS = ROOT / "third_party" / "obs-studio"
OUT = ROOT / "docs" / "obs-parity" / "inventory.md"

ini = {}
for line in (OBS / "frontend/data/locale/en-US.ini").read_text(encoding="utf-8-sig").splitlines():
    if "=" in line:
        k, v = line.split("=", 1)
        ini[k.strip()] = v.strip().strip('"')


def tr(s):
    return ini.get(s, s) if s else s


def ui_text(e):
    for n in ("title", "text"):
        s = e.find("./property[@name='%s']/string" % n)
        if s is not None and s.text:
            return tr(s.text).replace("&", "")
    return None


out = []
w = out.append


def sec(title, level=2):
    w("\n" + "#" * level + " " + title + "\n")


w("# OBS Studio reference inventory (generated)\n")
w("Source: `third_party/obs-studio` (pinned tag in docs/progress.md). Regenerate with `python -I scripts/obs-inventory.py`.")
w("Functional inventory only: names of features and controls, not OBS visuals, icons or strings to ship.")

# ---------------------------------------------------------------- menus
ui = ET.parse(OBS / "frontend/forms/OBSBasic.ui").getroot()
actions = {a.get("name"): ui_text(a) for a in ui.iter("action")}
shortcuts = {}
for a in ui.iter("action"):
    s = a.find("./property[@name='shortcut']/string")
    if s is not None and s.text:
        shortcuts[a.get("name")] = s.text


def walk(menu, depth):
    for ch in menu:
        if ch.tag == "addaction":
            n = ch.get("name")
            if n == "separator":
                continue
            label = actions.get(n)
            if label:
                sc = shortcuts.get(n)
                w("  " * depth + "- " + label + (" `%s`" % sc if sc else ""))
            else:
                w("  " * depth + "- (menu: %s)" % n)
        elif ch.tag == "widget" and ch.get("class") == "QMenu":
            w("  " * depth + "- **%s**" % (ui_text(ch) or ch.get("name")))
            walk(ch, depth + 1)


sec("1. Main menu bar")
mbar = [x for x in ui.iter("widget") if x.get("class") == "QMenuBar"][0]
names = {"menu_File": "File", "menuBasic_MainMenu_Edit": "Edit", "viewMenu": "View", "menuDocks": "Docks",
         "profileMenu": "Profile", "sceneCollectionMenu": "Scene Collection", "menuTools": "Tools",
         "menuBasic_MainMenu_Help": "Help"}
for m in mbar.findall("widget"):
    w("\n**%s**" % names.get(m.get("name"), m.get("name")))
    walk(m, 0)

# ---------------------------------------------------------------- docks / widgets
sec("2. Docks and main-window panels")
for d in ui.iter("widget"):
    if d.get("class") == "QDockWidget":
        w("- %s (`%s`)" % (ui_text(d) or "-", d.get("name")))
for f in sorted((OBS / "frontend/docks").glob("*.cpp")) if (OBS / "frontend/docks").exists() else []:
    w("- (code dock) `%s`" % f.name)
for f in sorted((OBS / "frontend/components").glob("*Toolbar.cpp")):
    w("- source toolbar: `%s`" % f.stem)

# ---------------------------------------------------------------- settings
sec("3. Settings dialog (every page, group and control)")
st = ET.parse(OBS / "frontend/forms/OBSBasicSettings.ui").getroot()
pages = [x for x in st.iter("widget") if x.get("name") == "settingsPages"][0]
SKIP = {"QWidget", "QFrame", "QSpacer", "QScrollArea", "QStackedWidget", "QLayout"}


def controls(node, depth, seen):
    for ch in node:
        if ch.tag != "widget":
            controls(ch, depth, seen)
            continue
        cls = ch.get("class")
        label = ui_text(ch)
        if cls == "QGroupBox":
            w("  " * depth + "- **%s**" % (label or ch.get("name")))
            controls(ch, depth + 1, seen)
        elif cls in ("QLabel",) and label:
            pass  # labels are folded into the control they describe
        elif cls in ("QCheckBox", "QRadioButton", "QPushButton", "QToolButton") and label:
            w("  " * depth + "- [%s] %s" % ({"QCheckBox": "check", "QRadioButton": "radio"}.get(cls, "button"), label))
        elif cls in ("QComboBox", "QSpinBox", "QDoubleSpinBox", "QLineEdit", "QSlider", "QKeySequenceEdit", "QTextEdit",
                     "QPlainTextEdit", "QListWidget", "QTableWidget", "QTabWidget", "QTabBar"):
            w("  " * depth + "- [%s] `%s`" % (cls[1:].lower(), ch.get("name")))
            controls(ch, depth + 1, seen)
        else:
            controls(ch, depth, seen)


# Label buddies give the human name of an input control.
buddy = {}
for lab in st.iter("widget"):
    if lab.get("class") == "QLabel":
        b = lab.find("./property[@name='buddy']/cstring")
        if b is not None and b.text:
            buddy[b.text] = ui_text(lab)


def controls2(node, depth):
    for ch in node:
        if ch.tag != "widget":
            controls2(ch, depth)
            continue
        cls, name = ch.get("class"), ch.get("name")
        label = ui_text(ch)
        if cls == "QGroupBox":
            w("  " * depth + "- **%s**" % (label or name))
            controls2(ch, depth + 1)
        elif cls in ("QCheckBox", "QRadioButton") and label:
            w("  " * depth + "- [%s] %s" % ("check" if cls == "QCheckBox" else "radio", label))
        elif cls == "QPushButton" and label:
            w("  " * depth + "- [button] %s" % label)
        elif cls in ("QComboBox", "QSpinBox", "QDoubleSpinBox", "QLineEdit", "QSlider", "QKeySequenceEdit", "QListWidget"):
            nm = buddy.get(name)
            if nm:
                w("  " * depth + "- [%s] %s" % (cls[1:].lower(), nm))
            controls2(ch, depth + 1)
        else:
            controls2(ch, depth)


for p in pages.findall("widget"):
    w("\n#### %s (`%s`)" % ({"generalPage": "General", "appearancePage": "Appearance", "streamPage": "Stream",
                             "outputPage": "Output", "audioPage": "Audio", "videoPage": "Video",
                             "hotkeyPage": "Hotkeys", "accessPage": "Accessibility",
                             "advancedPage": "Advanced"}.get(p.get("name"), p.get("name")), p.get("name")))
    controls2(p, 0)

# ---------------------------------------------------------------- registrations
sec("4. Engine registrations (libobs + plugins)")
REG = re.compile(r"struct\s+obs_(source|encoder|output|service)_info\s+[\w\[\]]+\s*=\s*\{(.*?)\n\s*\};", re.S)
ID = re.compile(r'\.id\s*=\s*"([^"]+)"')
found = {"source": {}, "encoder": {}, "output": {}, "service": {}}
for base in ("libobs", "plugins"):
    for f in (OBS / base).rglob("*"):
        if f.suffix not in (".c", ".cpp", ".h", ".hpp") or "build" in f.parts:
            continue
        try:
            text = f.read_text(encoding="utf-8", errors="ignore")
        except OSError:
            continue
        for kind, body in REG.findall(text):
            m = ID.search(body)
            if m:
                mod = f.relative_to(OBS).parts[1] if base == "plugins" else "libobs"
                found[kind][m.group(1)] = mod
        # C++ "info.id = ..." style
        for m in re.finditer(r'\b(\w+)\.id\s*=\s*"([^"]+)"', text):
            ctx = text[max(0, m.start() - 600): m.start()]
            kinds = re.findall(r"obs_(source|encoder|output|service)_info", ctx)
            if kinds:
                mod = f.relative_to(OBS).parts[1] if base == "plugins" else "libobs"
                found[kinds[-1]].setdefault(m.group(2), mod)

for kind, title in (("source", "Sources, filters, transitions (`obs_source_info`)"), ("encoder", "Encoders"),
                    ("output", "Outputs"), ("service", "Services (protocols)")):
    items = found[kind]
    w("\n**%s** - %d" % (title, len(items)))
    bymod = {}
    for i, m in items.items():
        bymod.setdefault(m, []).append(i)
    for m in sorted(bymod):
        w("- `%s`: %s" % (m, ", ".join("`%s`" % x for x in sorted(bymod[m]))))

# streaming services catalog
for cand in ("plugins/rtmp-services/data/package.json", "plugins/rtmp-services/data/services.json"):
    p = OBS / cand
    if p.exists() and p.name == "services.json":
        data = json.loads(p.read_text(encoding="utf-8"))
        names = sorted(s["name"] for s in data.get("services", []))
        w("\n**Streaming service presets (`services.json`)** - %d" % len(names))
        w(", ".join(names))

# ---------------------------------------------------------------- hotkeys
sec("5. Hotkeys registered by name")
hk = set()
for f in list((OBS / "frontend").rglob("*.cpp")) + list((OBS / "libobs").rglob("*.c")) + list((OBS / "plugins").rglob("*.c*")):
    try:
        text = f.read_text(encoding="utf-8", errors="ignore")
    except OSError:
        continue
    for m in re.finditer(r'obs_hotkey_(?:register_\w+|pair_register_\w+)\s*\(\s*[^,]*,\s*"([^"]+)"(?:\s*,\s*"([^"]+)")?', text):
        hk.add(m.group(1))
    for m in re.finditer(r'Hotkey\w*\s*\(\s*"([^"]+)"', text):
        hk.add(m.group(1))
w(", ".join("`%s`" % h for h in sorted(hk)) or "(none parsed)")

# ---------------------------------------------------------------- dialogs
sec("6. Dialogs and windows (frontend forms)")
for f in sorted((OBS / "frontend/forms").glob("*.ui")):
    r = ET.parse(f).getroot()
    top = r.find("widget")
    title = None
    if top is not None:
        t = top.find("./property[@name='windowTitle']/string")
        title = tr(t.text) if t is not None and t.text else None
    w("- `%s`%s" % (f.stem, " - %s" % title if title else ""))

sec("7. Frontend tools and plugins (non-engine features)")
for p in sorted(x.name for x in (OBS / "plugins").iterdir() if x.is_dir()):
    w("- `%s`" % p)
w("\nFrontend-tools sub-features: scripts (Lua/Python), auto scene switcher, output timer, captions.")

sec("8. Locale groups (feature surface by string family)")
groups = {}
for k in ini:
    g = ".".join(k.split(".")[:2])
    groups[g] = groups.get(g, 0) + 1
for g, n in sorted(groups.items(), key=lambda x: -x[1])[:40]:
    w("- `%s` (%d strings)" % (g, n))

OUT.parent.mkdir(parents=True, exist_ok=True)
OUT.write_text("\n".join(out) + "\n", encoding="utf-8")
print("wrote", OUT, "(%d lines)" % len(out))
for k, v in found.items():
    print(k, len(v))
sys.exit(0)
