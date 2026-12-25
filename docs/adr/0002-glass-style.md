# ADR-0002: A Glass style for the whole interface

Status: accepted (asked for by the owner)
Date: 2026-12-24

## Context
DESIGN.md 1.1 keeps panels, lists and forms opaque and leaves glass to menus and popups. The owner asked for a style, for those who choose it, in which the whole interface is glass, as long as everything stays easy to read.

## Decisions
1. **Settings > Appearance > Style** has Standard (as before, the default) and Glass. High contrast, reduced transparency and performance mode always give solid surfaces.
2. **The light behind the glass is calculated**, not sampled: `src/ui/shaders/glass.frag` has the colours and the orbit of the logo, and a sheet draws the same light softer, bent at its rim and tinted. There is no copy of the window to blur, so what is behind a panel or a menu is that light, never other controls or text. The desktop behind GetUp does not show through.
3. **Same names, other colours:** in this style the tokens of `Theme.qml` that are surfaces are see-through. `Theme.solid` is for what must hide what is behind it. `scripts/verify-theme.py` checks each text over the worst place of the light, at the three levels of transparency.
4. **Each sheet is kept as a texture** and drawn again only when it changes.
5. Windows paints the title bar and libobs the bars beside the picture, each in one flat colour. Both now follow the theme; the title bar also does in the Standard style.

## Consequences
- Time of the graphics card for one picture of the main window, 1800 x 975, Intel UHD: 1.4 ms in the Standard style, 2.2 ms with Glass, 1.5 ms in performance mode (measured with the controls of 2026-12-24; before them 1.3, 2.1 and 1.3 ms, and 3.5 ms for Glass without decision 4). It is spent only when something in the window changes.
- A new surface uses `GPanel` or `GSheet`; a new window needs a `GSheet { radius: 0 }` at its back.
