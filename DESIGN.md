# GetUp — Design System & UI Engineering Guide
**Version:** 1.0 · **Scope:** Windows desktop streaming and recording app · **Status:** implementation baseline  
**Reference:** Apple Liquid Glass (iOS 26 → iOS 27 / macOS 27), adapted to GetUp; not an Apple interface replica.

> **For any coding agent:** Read this file before planning or changing UI, UX, layout, visual assets, animations, shaders, themes, component states or accessibility. Treat MUST/MUST NOT as requirements, SHOULD as the default, and MAY as optional. Do not invent a parallel design system. Reuse existing tokens and components; if something is missing, extend the shared system before using it in a screen. Report significant deviations and their rationale rather than silently disregarding this guide.

## 0. Product and priorities

GetUp is a native desktop application for streaming, recording, creating clips and managing multiple streaming destinations. It targets creators who care about competitive gaming performance. Initial rendering/streaming parity with OBS is a goal, not a measured claim; future optimizations must be benchmarked.

**Design north star:** premium, tactile, fluid, calm and precise. A professional instrument that puts the stream in focus, not a decorative glass dashboard.

Priority order (highest first):
1. Stream stability, video/audio correctness and reliable controls.
2. Legibility, accessibility, safety and discoverability of critical actions.
3. Responsiveness and low CPU/GPU/VRAM/RAM overhead.
4. Consistent information hierarchy and predictable interactions.
5. Expressive materials and visual refinement.

Never sacrifice an earlier priority for a later one. GetUp's interface must not accidentally enter the rendered program output.

**Scope of inspiration:** Apple established Liquid Glass with iOS 26 (2025), then refined diffusion, refraction, contrast and icon definition in the 27 generation (2026). Study the philosophy, optical cues, shapes, typography, navigation and motion. GetUp must have an original identity, iconography, arrangement and implementation; do not reproduce an Apple app, OBS screen or proprietary artwork pixel-for-pixel. Apple does not publish its exact renderer, shaders or internal constants. Numeric values below are GetUp starting tokens unless explicitly marked as Apple reference.

---

## 1. Fundamental design principles

| Principle | Operational requirement |
|---|---|
| Content first | Preview, footage, clips, source data and the current task get the visual space; controls support them. |
| Functional hierarchy | Separate the content layer from the functional/navigation layer. Establish primary, secondary and contextual actions. |
| Material meaning | Glass indicates useful elevated interaction, not universal surface decoration. |
| Optical depth | Use coherent shadows, highlights, refraction, diffusion and separation to explain layers. |
| Harmony | Align spacing, radii, visual weight, typography and icon proportions across components. |
| Adaptivity | Material responds to underlying content, theme, density, focus and accessibility; layout responds to window size and DPI. |
| Continuity | Preserve orientation, selection, current task and spatial relationships through transitions and resizing. |
| Familiarity | Predictable actions, labels, selection states and keyboard conventions beat novel gestures for their own sake. |
| Expressiveness | A small amount of intentional motion/material adds personality; excess effects are visual noise. |
| Economy | Render and update only what is necessary; do not pay continuous resource costs for ornament. |

### 1.1 Layer model (back to front)

1. **Application canvas:** stable neutral background, appropriate light/dark theme.
2. **Content:** preview, clips, scene/source lists, charts, tables, forms and media. Use primarily opaque or standard differentiated surfaces; do not render every row or card as glass.
3. **Functional layer:** elevated navigation, select toolbars, contextual controls and other surfaces genuinely requiring separation. Glass can be appropriate here.
4. **Transient layer:** menus, popovers, tooltips, sheets, alerts. These have a clear source, focus policy and appropriate obscuration.
5. **Critical feedback:** status/error surfaces must remain clear, including during preview changes or low-performance rendering.

Do NOT stack multiple glass surfaces unnecessarily. Avoid transparent panels covering other transparent panels. Prefer a single shared surface around related controls. Do not place readable text underneath refraction. Static resting layouts should avoid overlapping controls with important content; overlap only when it supports the task and remains usable.

---

## 2. Liquid Glass material specification

### 2.1 What it is, and is not

Liquid Glass is a responsive digital material: a surface changes its visible interaction with the environment and its geometry as context changes. Traditional glassmorphism normally uses a static tinted perspective (transparency + blur + border). That alone is not the GetUp glass effect.

**Optical model** (conceptual, not Apple's implementation):
- **Transmission:** preserve some information from the background through the surface.
- **Diffusion/blur:** suppress distracting high-frequency background details, especially behind text.
- **Lensing/refraction:** gently displace background samples according to the surface geometry; strongest near perimeter/curved edges. Avoid random distortion.
- **Specular highlights:** directional, localized edge glints; vary coherently with geometry and interaction.
- **Tint/absorption:** modify color/brightness without erasing all environmental influence.
- **Depth/thickness:** convey a surface's mass, curvature and relative elevation; large or expanded surfaces may appear more substantial.
- **Shadow/ambient separation:** soft, restrained, coherent direction; enough separation, not black outlines everywhere.
- **Adaptive luminance/vibrancy:** keep glyphs, labels and controls legible regardless of content underneath.
- **Interaction response:** subtle brightening, compression/flex or shape transformations when they communicate interaction.

Avoid excessive chromatic aberration, rainbow outlines, harsh bloom, heavy bevels, noisy texture, anime-style glow or ubiquitous gradient cards. Do not distort the foreground labels, glyphs or video output: the shader affects the sampled background only.

### 2.2 Material roles

| Role | Visual behavior | Use | Avoid |
|---|---|---|---|
| `surface.base` | Stable opaque neutral | Main workspace | Unnecessary processing |
| `surface.content` | Opaque/low-cost tonal differentiation | Lists, tables, source/mixer panels, settings | Refracting every item |
| `material.glass.regular` | Adaptive diffusion, moderate tint, subtle refractive edge, stable contrast | Intentional navigation/tool groups, popovers; default glass | Data-dense regions that cannot stay legible |
| `material.glass.clear` | Low diffusion, more transmission and edge shape | Sparse controls over visually rich photo/video preview | Long text, bright/unpredictable background without contrast protection |
| `material.glass.accent` | Regular glass plus intentional color tint | One prominent action or meaningful emphasis | Coloring every action |
| `material.glass.opaque` | Same geometry/elevation; no backdrop sampling | Performance, high contrast, reduced transparency | Changing the actual action or layout |
| `surface.modal` | Stable, comparatively opaque focal surface | Critical alerts and focused tasks | Showing distracting video through long text |

Clear is reserved for media-rich backgrounds where obscuring a small area is acceptable and labels/icons have reliable contrast. Apple's guideline suggests considering a 35% dark dimming layer behind Clear on bright media; GetUp should use this as a starting reference, not a mandatory value. Use regular where legibility is uncertain. Keep compatible material choices within a group; do not arbitrarily mix clear and regular. Use no tint unless emphasis or context warrants it.

### 2.3 Material rendering tokens (initial tunable parameters)

These are **GetUp proposals**; implement in a single material registry, not per screen. Values represent logical units or normalized shader parameters, not exact Apple constants. Validate visually on SDR bright, dark, saturated and rapidly changing video. Adjust to maintain contrast.

| Token | Regular | Clear | Opaque / Performance |
|---|---:|---:|---:|
| Backdrop blur radius | 16–24 logical px | 0–6 logical px | 0 |
| Backdrop sampling scale | 0.5 | 0.5–1.0 if justified | disabled |
| Base tint opacity (dark) | 0.35–0.65 | 0.10–0.30 | 1 |
| Base tint opacity (light) | 0.45–0.75 | 0.10–0.30 | 1 |
| Edge highlight opacity | 0.12–0.40 | 0.18–0.55 | 0.08–0.16 |
| Refraction strength | subtle, 1–3 logical px edge displacement | 2–5 logical px at edge | 0 |
| Shadow | elevation tokens | elevation tokens | elevation tokens or none |

Refraction must diminish away from edges and when reduce-motion/performance calls for simplification. Derive contrasting foregrounds from resolved material context, not theme alone. Use hysteresis/smoothing for luminance switches to avoid flashing text as game frames change. Prefer a stable foreground plus adaptive scrim over repeated black/white flipping on dense surfaces. When a backdrop is unavailable, use a stable opaque fallback. No hard-coded brightness threshold across the entire app; calibrate against actual contrast.

### 2.4 User preferences

Provide independent appearance choices: theme (system/light/dark); glass intensity (clear ↔ more tinted); accent where appropriate; density; text scale; high contrast; reduced transparency; reduced motion. Accessibility overrides aesthetic settings. iOS 27 supports user-adjustable material tint; GetUp must preserve this principle without assuming Apple's APIs are available on Windows.

---

## 3. Design tokens (single source of truth)

Store semantic tokens in the existing project design/theme registry (e.g. QML singleton + C++ theme config). Expose light/dark/high-contrast variants. Components reference semantic roles, never scattered hex literals, arbitrary radii or unrelated duplicate constants. Token changes require testing affected components and both themes.

### 3.1 Color

Initial GetUp neutral and status palette; use contrast-adjusted variants per surface and appearance. The accents may evolve with the brand. Status colors are not a substitute for text or icon cues.

| Semantic token | Light starting value | Dark starting value | Role |
|---|---|---|---|
| canvas | #F4F4F7 | #101116 | Workspace |
| surface | #FFFFFF | #20232B | Content surface |
| surface.raised | #EAECF0 | #2C303A | Raised/local surface |
| surface.selected | #E3EDFF | #25405E | Selected row background |
| text.primary | #18202D | #F2F3F7 | Main text |
| text.secondary | #515B6C | #B8BECA | Supporting text |
| text.tertiary | #687383 | #929BAB | Lower-priority text |
| border.subtle | #DCE0E6 | #363B46 | Separator/border |
| accent | #2864D8 | #6EA8FF | Primary/selected |
| accent.on | #FFFFFF | #101827 | Text on filled accent (verify contrast) |
| success | #167744 | #45D883 | Connection healthy/complete |
| warning | #966000 | #FFB84D | Degraded performance/reconnecting |
| danger | #C52E3B | #FF6A6C | Critical error/destructive action |
| info | #176B95 | #66CFFF | Noncritical technical info |
| neutral | #667184 | #A0A9B7 | Idle / unavailable |

Inactive, disabled, pressed, focus, selected and hover states have distinct semantic tokens. Disabled state must not resemble normal active text. Do not use the disabled style to hide why an action is unavailable. Use accent fill for the primary action; keep secondary controls neutral unless selection/status requires color. Small colored platform glyphs may identify destinations, but connection status must use separate semantic signals. Do not use red to imply a healthy stream has failed; label recording/live states independently from actual faults.

Dark mode is not a negative/inversion of light mode. Design surfaces, text, reflections, borders and shadows for both. Respect system theme; never change user's setting without consent.

### 3.2 Typography

Apple reference: SF Pro system family on iPhone/macOS; SF Rounded in soft contexts; SF Mono for code; SF Compact for smaller contexts; New York for editorial content. Apple emphasizes adaptive type, legibility, weight, structure and optical balance. Apple HIG reference default text size: 17 pt iOS/iPadOS, 13 pt macOS; smaller minimums are not target sizes for normal body text.

GetUp on Windows: prefer **Segoe UI Variable** or **Inter** with available licensed fallback; don't bundle Apple fonts or SF Symbols without appropriate rights. Use one primary sans family, optional mono for technical readouts. Use variable weight where possible.

| Role | Logical px (GetUp default) | Weight | Example |
|---|---:|---:|---|
| display | 30–34 | 600–700 | Welcome or sparse hero |
| page.title | 24–28 | 600 | Studio / Clips / Settings |
| section.title | 18–20 | 600 | Video settings |
| group.title | 15–16 | 600 | Audio mixer |
| body | 14 | 400 | Description, row data |
| control | 13–14 | 500 | Labels and buttons |
| caption | 12–13 | 400–500 | Supporting metadata |
| metric | 20–28 | 600 | CPU, bitrate, timer |
| technical | 12–14 | 400–500 | IDs, logs, formats |

Default line-height 1.25–1.5 depending on role. Use tabular numerals for timers, meters and telemetry so changing values do not shift surrounding controls. Left-align long prose and group titles. Avoid thin fonts, overusing all caps, decorative text, and replacing meaningful labels with ambiguous icons. Support text scaling, reflow, truncation only with full accessible label/tooltip and no clipped critical text.

### 3.3 Geometry, spacing and layout

Use a 4-unit grid. `space.1=4`, `space.2=8`, `space.3=12`, `space.4=16`, `space.6=24`, `space.8=32`, `space.12=48` logical px. These values support consistent rhythm; align columns, baselines, titles and groups.

| Radius role | Starting value |
|---|---:|
| radius.sm / dense controls | 6 |
| radius.md / rows and compact controls | 8 |
| radius.lg / fields and groups | 12 |
| radius.xl / panels | 16 |
| radius.2xl / major surfaces | 24 |
| radius.capsule | min(width, height) / 2 |
| radius.concentric | max(0, parentRadius - inset), adjusted for geometry |

**Concentricity:** nest rounded corners around a shared optical center. Example: 32 outer radius, 12 inset, 20 inner radius. Apply when surfaces truly nest; not every unrelated rectangle needs identical radius. Prefer capsules for standout actions and sparse tools, circles for isolated icon actions, rounded rectangles for dense inspector/table controls, larger soft shapes for transient surfaces. Maintain curve continuity and avoid pinched/flared corners. Mathematically center where appropriate; adjust optically for asymmetric glyphs. Respect Windows window chrome, DPI and resize behavior.

Control heights: compact 28–32 logical px; regular 36–40; principal action 44–48; touch-friendly where requested. Apple references are 44×44 pt recommended for iOS/iPadOS and 28×28 pt for macOS; do not mistake mobile dimensions for an exact desktop requirement. Provide adequate hit areas and spacing, including between mute, stop or delete actions.

### 3.4 Elevation and layers

Use semantic elevation roles (flat, raised, floating, transient, modal) and coherent z-order. Example shadows: raised 0/2/8 with ~0.12 dark alpha; floating 0/6/20 ~0.22; transient 0/10/30 ~0.25; tune in light and dark. Larger physical surface can look more solid. Avoid huge shadows, thick borders, or nested decorative elevations. Use blur/opacity boundary only when actual overlap requires it. Reserve dimming scrims for a meaningful focus/context separation.

### 3.5 Icons and branding

Interface glyphs: one concept per icon, consistent visual weight, size family (16, 20, 24 logical px), stroke/caps/joins, optical alignment and intended role. Prefer Lucide or another appropriately licensed single icon family. Use outlined/filled or explicit indicator equivalents consistently across selected and unselected states. Avoid ambiguous symbols without labels or accessible names.

GetUp app icon: original, memorable silhouette; simple symbol with purposeful foreground and background layers, restrained reflections/refraction, definition at small sizes. Test taskbar/tray/installer and light/dark/monochrome variants. Study Apple's layered Icon Composer approach without using proprietary Apple icons/assets. Never rely on tiny details that vanish at 16–32 px. Keep the logo separate from ordinary UI glyphs.

---

## 4. Interaction, motion and physics

Every motion must communicate causality, change, spatial continuity or feedback. Apple treats material appearance and motion as linked; GetUp adapts this for pointer and keyboard rather than copying touch exaggeration.

| Motion role | Proposed duration | Behavior |
|---|---:|---|
| hover / focus transition | 80–120 ms | Subtle luminance/border change; no distracting layout shift |
| press / release | 100–150 ms | Slight compression/tint, quick release; immediate action feedback |
| selection indicator | 160–220 ms | Continuous movement, easy to track |
| menu/popover opening | 180–250 ms | Emerge from control, grow into content |
| panel expansion/collapse | 220–300 ms | Preserve anchor and group relationships |
| major view transition | 250–350 ms | Maintain orientation; do not delay availability |

Define durations/easing in motion tokens. Use natural ease-out/response and spring-like transitions with small or no overshoot; tactile motion can be more pronounced for direct touch than pointer. No exact Apple timing is claimed. Motion should be interruptible, retargetable, cancellable and never block action. Reduced Motion: remove pronounced spring effects, scale/flex and morphs; use brief simple transitions or immediate changes. No animation loops unless conveying active state; prefer event-driven updates.

Material behaviors:
- Press: immediate light/shape response, not a long decorative animation.
- Lift: a transient slider/thumb or dragged object can elevate during interaction; return to calm resting state.
- Morph: related elements can transform between geometries, preserving origin and identity.
- Merge/union: groups of genuinely related nearby surfaces may become one, not every pair of objects.
- Materialize/dismiss: animate edge, diffusion and opacity coherently where budget permits; normal fade is an acceptable fallback, not an excuse to lose context.
- Popover/menu originates near its invoker; sheet grows from relevant region when appropriate.
- When content scrolls under pinned controls, use a soft edge transition; stronger/opaque hard edge for dense table headers. Only one effect per overlapping boundary; do not stack decorative gradients. Avoid using edge effects when nothing overlaps.

Haptics are optional only on supporting hardware; do not depend on them for input or status. Never use autoplay sound solely as visual animation feedback.

---

## 5. Component contract and library

Implement reusable, accessible components before assembling screens. Avoid custom forks of the same button, color or spacing. Each component has a documented anatomy, semantic role, size variant, states, focus/accessibility behavior and material fallback.

**Common state matrix:** default, hover (pointer only), pressed, keyboard focus, selected/toggled where applicable, disabled, loading/busy, error; plus checked/mixed, drag-over or invalid as relevant. States must remain distinct in light, dark, high-contrast and Performance. Use enabled/disabled semantics, not just visual opacity. Make hit targets large enough. All actions require accessible names; nondecorative glyph-only controls need tooltips or equivalent discoverability. Focus order follows reading/order of tasks.

| Component | Required behavior and visual guidance |
|---|---|
| Window shell / splitter | Native resize, maximize/minimize, DPI handling; user-resizable accessible panes with sane min widths, preserved layout. |
| Sidebar / tree view | Stable top-level navigation; selected item obvious; grouped labels; collapsible/narrow icon rail with tooltips; no excessive glass per row. |
| Toolbar / button group | In logical clusters by related function and frequency, one shared material if appropriate; primary action separate; overflow secondary items into More. |
| Tab bar / tabs | Top-level view switching, not immediate commands; persistent selected state and keyboard navigation; mobile-style floating bar only where context supports it. |
| Breadcrumb / back | Preserve navigation context; support reliable back/escape behavior; do not require guesswork. |
| Inspector / dockable panel | Properties of current selection; clear label/role, stable dense surface; resize, collapse and restore without affecting editing state. |
| Primary button | Verb-based label, optional unambiguous glyph, accent fill or tinted glass, highest visual weight in scope. |
| Secondary / tertiary button | Neutral glass or flat, appropriate prominence; do not color all buttons. |
| Icon button | One action, tooltip + accessible name; individual circle or shared tool group according to context. |
| Destructive action | Use semantic danger styling with explicit label; confirm high-impact or irreversible changes; separate from routine controls. |
| Toggle / switch | Binary persistent state, explicit on/off and keyboard support; not a command that starts and immediately ends. |
| Checkbox / radio | Independent selections vs mutually exclusive selection; clear checked/mixed/focus states. |
| Segmented control | Few closely related choices or view modes; visible selection, logical labels, not unrelated commands. |
| Slider / fader | Continuous value with thumb and track; display value/unit where precision matters; keyboard adjustment, step behavior, immediate feedback; exact numeric entry when needed. |
| Stepper / number input | For discrete increments; min/max, unit, keyboard and validation. |
| Menu / dropdown / picker | Pull-down for actions, pop-up for values; group logically; show selection, text and shortcuts as appropriate; avoid deep nesting. |
| Context menu | Relevant to current item; no crucial feature available only via hidden right-click; destructive actions separated. |
| Popover | Small contextual task/information; anchored, not covering essential context, dismissal and focus restoration. |
| Sheet / modal | Scoped task with title and clear exit/apply; modal only if required; use backdrop dimming to express focus. |
| Alert | Urgent, actionable and concise; meaningful title, consequence and explicit commands; use sparingly. |
| Tooltip | Short clarification/shortcut, noninteractive; keyboard accessible where relevant. |
| Text field / text area | Persistent labels for important inputs, descriptive placeholder, suitable length, clear focus and inline error; multi-line when needed. |
| Secure input | Hide stream keys/tokens by default; explicit reveal, never log credentials or put them in preview/screenshot. |
| Search | Search icon, scope, clear affordance, results/empty/error feedback; do not conflate filtering with navigation. |
| Date/time/color/file picker | Recognizable input and preview, accessible selection plus keyboard/typed alternatives where supported; validate values and permit cancel. |
| List / table / accordion | Uniform surfaces, logical grouping, subtle separators, stable selection, row actions and reordering; pinned headings only where useful. |
| Card | Semantic content unit, not automatic glass; avoid universal card nesting; group instead of adding decorative boxes. |
| Badge / chip | Short meaningful status/filter; not decorative numbering; distinguish clickable from passive. |
| Progress / spinner | Determinate when measurable, indeterminate otherwise; stop when finished; avoid fake percentages. |
| Toast / inline feedback | Passive success/status; actionable errors inline where possible; reserve modal for critical interruption. |
| Chart / meter | Units, contrast, legend/labels, semantic status; no information conveyed solely via color; limit update cost. |
| Empty / loading / offline / error states | Explain current state and useful next action; distinguish no data from loading/failure; preserve retry and known data when safe. |
| Drag and drop | Visible drag target, valid/invalid state, preview; preserve ordering; undo/cancel and keyboard alternative where practical. |
| Notification / small widget | Glanceable essential info, contextually relevant; user control over interruptions; no constant decoration or redundant metrics. |

**Feedback rules:** convey operation state immediately; do not claim live/connected until backend confirms. Represent per-destination connection, reconnect attempts, dropped frames and failures transparently. If operations have independent outcomes, do not collapse them into a misleading global green status. Do not interrupt a stable stream with routine messages. Make stop/exit effects explicit and protect against inadvertent destructive actions.

---

## 6. GetUp workspace and screens

Use an original adaptable desktop workspace, not a mobile screen enlarged to desktop size. Sidebars, inspectors and toolbars reflect the task.

### 6.1 Studio (primary workflow)

- Center: **Preview Canvas** with validated 16:9/9:16 modes, fit/zoom, optional guides and selected source handles. Keep media dominant. Do not place a decorative permanent dashboard over video. Overlay only sparse functional controls, optionally Clear with adaptive scrim; controls must never enter program output unintentionally.
- Left: top-level navigation plus Scenes and Sources as context permits. Compact scene/source rows, selection highlight, visibility/lock controls, ordering/drag, add/delete/duplicate. Provide keyboard alternatives for essential actions.
- Right: inspector and audio mixer (or a context-specific panel). Dense neutral surfaces, editable settings, mute/solo, input levels, precise values.
- Top: contextual tool groups, current workspace/title, potentially project or profile selector. Separate primary controls from unrelated tools.
- Bottom/persistent command area: Go Live / Stop, Record, Save Clip, per-destination state, essential telemetry and timer. Keep critical controls visible even when editing settings.
- Optional chat dock: separate channels; no chat overlay in the outgoing stream by default.
- Optional preview/program separation for studio workflows; labels must unambiguously identify which image is live.

This arrangement is a starting proposal, not a frozen wireframe. Responsive changes must preserve selected scene, active stream and relevant controls. Store user pane sizes and visibility; allow reset layout.

### 6.2 Streaming destinations

Group Twitch, YouTube, TikTok and custom RTMP(S) by destination, showing credentials (masked), configured/connected status, labels, per-destination bitrate/resolution when applicable and independent failure/reconnect. Prioritize Start/Stop actions; settings can be popovers, inspectors or scoped sheets. Do not promise every platform can stream without account permission. Use recognizable licensed brand marks only when permitted, otherwise text.

### 6.3 Settings

- Organized hierarchy: General, Appearance, Video, Audio, Stream/Outputs, Recording, Hotkeys, Accessibility, Performance.
- Search settings; plain-language labels, units and supporting descriptions only where they add value.
- Show change impact, apply/restart requirements, validation and unsaved state. Do not silently reconfigure a live output.
- Theme/intensity/density controls update preview consistently; preserve a reset-to-default option.

### 6.4 Clips, recording and telemetry

- Clips library: media-centric thumbnail grid/list, sorting/filtering, duration, clear actions and accessible captions; clip editor with timeline, scrubbing, in/out markers and export progress.
- Recording: clear active state, elapsed time and storage/error feedback; distinguish recording from broadcasting.
- Performance: charts and metric groups with units and clear numeric text (CPU, GPU, RAM/VRAM, video FPS, bitrate, dropped frames, encoder/render/network lag). Never invent telemetry. Prefer a concise live summary plus detail view. Avoid live-updating each decorative element.
- Compact mode: retain actionable broadcast status, essential controls and meters; hide nonessential panels; optional preview off. Support a keyboard-first flow while gaming.

### 6.5 Hierarchy, density and window resizing

Wide layout: sidebar + central work area + inspector when beneficial. Medium: prioritize preview and essential functions; collapse secondary inspectors or expose by toggle. Narrow/compact: minimal workspace, accessible command area, no horizontal overflow of primary actions. Reflow instead of blindly scaling everything. Preserve groups and meaning of labels, symbols, selection and navigation across widths. For dense desktop, favor compact rounded rectangles and restrained opacity; for standout controls, capsules or a single floating group.

### 6.6 Lessons from Apple's apps (design references, not screens to copy)

| Reference experience | Transferable principle for GetUp |
|---|---|
| Camera | Minimize tools around live media; expose advanced commands contextually. |
| Photos | Large media, clear distinction between viewing and editing, smooth library-to-item transitions. |
| Music | Persistent playback accessory and adaptive navigation; similarly keep stream status/actions available across sections. |
| Safari | Maximize content and shrink/organize navigation on demand without losing key actions. |
| Maps | Maintain spatial context; floating exploration controls and expandable contextual information. |
| Home Screen / widgets | Personalizable modular layout, glanceable meaningful information. |
| Lock Screen | Typography and visual framing adapt to content without obscuring it. |
| Control Center | Functional groups, compact controls, consistent shape relationships. |
| Notifications | Show relevant temporal feedback without unnecessary interruption. |
| macOS 27 | Desktop density, structured toolbars, predictable menus/sidebars, clear window organization. |

---

## 7. Accessibility and usability requirements

The user must be able to operate GetUp without relying on glass, animation, color alone, fine motor control or a specific DPI.

- Target at least 4.5:1 contrast for normal text and 3:1 for qualifying large text and essential non-text indicators; verify actual rendered backgrounds, not only token values. Prefer stronger contrast for live-critical info. Adopt higher-contrast fallbacks if adaptive glass cannot maintain these targets.
- Test dark/light, bright white and black video, saturated colors, rapidly changing frames, high contrast, reduced transparency and reduced motion.
- Clearly indicate focus; complete keyboard navigation, tab/shift-tab, activate, escape and expected Windows shortcuts. Provide a configurable hotkey scheme with conflict detection; don't intercept game inputs without explicit user configuration.
- Appropriate screen-reader names, roles, values and checked/expanded/selected state; associate errors and labels. Do not require a glyph to communicate meaning.
- Scaling at 100%, 125%, 150%, 200% or representative Windows DPI settings; text scale independent where possible; avoid clipping, truncated dialogs or invisible controls.
- Use safe target sizes and spacing. Expose fine-grained values for faders/sliders, including keyboard/numeric adjustments.
- Status: icon + text and/or distinct visual state, not red/green alone. Maintain readable error descriptions.
- Accessible modal focus trap and return to previous focus on close; nonmodal panels must not block unrelated work.
- Respect reduced motion (no bouncy elastic morphs); reduced transparency should resolve material to opaque; high contrast should strengthen edges and text without flashing.
- Handle languages of different lengths, including Spanish and English; plan for localization and right-to-left layout where appropriate.
- Keep timestamps, units and values understandable and copyable. Sensitive data must remain masked unless the user explicitly reveals it.

---

## 8. Rendering strategy and performance contract

GetUp uses a separation of concerns: native streaming/rendering backend (initially expected to leverage libobs and compatible encoders) and custom UI. For Windows, Qt Quick/QML + C++ is the proposed UI direction; D3D-compatible GPU texture sharing and shaders should be evaluated in implementation rather than assumed. Keep UI peak costs bounded and independent of packet delivery, encoder or capture scheduling. Apple's own Liquid Glass APIs are Apple-platform APIs, not an implementation dependency on Windows.

### 8.1 Appearance quality profiles

| Profile | Rendering | Expected behavior |
|---|---|---|
| Glass Ultra | Highest allowed optical quality; real background sampling, refined edge refraction/reflections, purposeful transitions | Optional on sufficient hardware and benchmarked conditions |
| Glass Balanced (default candidate) | Reused/lower-resolution textures, moderate diffusion, limited effect regions, essential animations | Premium experience with bounded overhead |
| Performance | Opaque/near-opaque material, no dynamic backdrop/refraction, minimal motion, lower telemetry/preview update cost | Same functions and hierarchy; maximum streaming priority |

Keep these independent of theme and accessible preferences. Users may configure when to downgrade on stream start, window minimization or resource pressure. Any automatic change must be predictable, reversible and not stop or modify output settings without consent. Do not pretend switching profiles improves FPS until benchmarks show it.

### 8.2 GPU pipeline (conceptual)

1. Produce/capture the content texture through the existing video pipeline.
2. Acquire/reuse only the background region needed for an active glass group. Do not read pixels back to CPU for every control or frame.
3. Apply approximate low-resolution blur/diffusion only where necessary and any geometry-dependent displacement in a compiled shader.
4. Composite tint, specular highlight, shadow and adaptive contrast scrim within bounded regions.
5. Draw text and glyphs sharply on top, unwarped. Presentation remains separate from stream/recording composition.

Investigate texture sharing and synchronization between libobs and the UI; avoid copies and synchronization stalls. Never assume that an independently rendered Qt layer can see another control's backdrop or desktop pixels automatically. Use supported APIs and verify interop. Group neighboring effects and reuse textures rather than running a blur per button, avoid expensive full-window offscreen passes, nested sampling and unnecessary high-resolution effects. Cache when content is static; invalidate on real changes. Cull invisible regions; suspend minimized/occluded preview and effects without stopping capture/encode/network. Meter and graph updates at separately bounded rates (initial suggestion: audio visualization 20–30 Hz as needed, system telemetry ~2–4 Hz; backend measurements may continue independently). Avoid rebuilding entire view trees or synchronously updating UI from engine threads.

### 8.3 Benchmarking and guardrails

- Compare actual GetUp and OBS with identical game scene, capture, resolution, FPS, codec/bitrate, encoder, number of outputs, audio and preview state. Keep hardware/drivers/configuration constant; repeat trials.
- Measure average + low-percentile game FPS/frametimes, render/encode dropped frames, capture delay, network loss, CPU, GPU (including video engine), RAM, VRAM, UI frame time and input responsiveness.
- Test idle, editing, streaming, recording, multistream, moving video, resize, minimized, and profile switching. Compare glass enabled vs disabled within GetUp.
- Initial UI target: smooth interaction without compromising output; aim for 60 fps UI while active on suitable hardware, not a promise. Design for monitor refresh, offscreen throttling and resource contention.
- Before accepting a new visual effect, record a comparison under the same workload and verify meaningful UI value. If effect cost is material, optimize, simplify or make it optional.
- Stability and quality gate is higher priority than visual fidelity: no new render/encode stalls, regressions or dropped frames attributable to decorative work. Track real thresholds and baseline per hardware after first benchmark. Do not report invented metrics.
- Test non-GPU/fallback cases, resizing, multiple monitors, device lost/restored, high CPU/GPU load, app minimize/restore and live start/stop.

---

## 9. Agent workflow: how to implement UI changes

1. Inspect existing components, tokens, backend contracts, workspace and project instructions. Do not create a competing style layer.
2. Identify user workflow, primary action, information hierarchy, layer/material role, and state matrix before designing a view.
3. Define missing reusable semantic tokens/components centrally. Preserve compatible existing APIs and avoid broad unrelated refactors.
4. Build accessible layout first, with real app data/state where available; use clearly labeled fixtures only in a component demo or test.
5. Add appropriate material and interactions. Start with efficient fallback; add advanced shader effects only with performance validation.
6. Verify functionality, responsive layout, all states, light/dark/reduced-motion/high-contrast modes and keyboard/focus behavior.
7. Compare UI and output performance against baseline; verify stream state never depends on animation completion.
8. Report changes, files touched, tests actually run, known limitations, and any departures from this guide. Do not assert successful visual/performance tests that were not performed.

### Forbidden patterns (MUST NOT)
- Glass on all cards, every list row, every slider, every background.
- Glass on top of glass merely for decoration; blurred text or overlays masking essential media/data.
- One-off hex values, random radii, hardcoded dimensions causing clipped text, inconsistent glyphs or untested contrast.
- Several brightly tinted primary buttons in one action group; ambiguous status colors without labels.
- Mobile UI enlarged to desktop, unnecessary banners/headings/badges, gratuitous explanatory copy.
- Decorative active loops, excessive bounces, laggy transitions, blocking or tying engine actions to animation.
- Full-frame duplicate captures/blur/shader processing for simple ornament; expensive effects with no fallback.
- Hard-coded fake telemetry, fake connected state, leaking keys, accidental capture of private UI.
- Exact recreation of Apple or OBS interfaces; proprietary assets or fonts without suitable rights.

### UI acceptance checklist

- [ ] Preview/content is clearly the focal point in the active workflow.
- [ ] Glass has a functional purpose; controls and data are legible.
- [ ] Component tokens, shapes, optical alignment and density are consistent.
- [ ] All relevant component states and empty/error/loading scenarios exist.
- [ ] Primary, secondary and destructive actions are clear; critical actions are safe.
- [ ] Layout works at supported window sizes and DPI, including long/localized text.
- [ ] Keyboard, focus, accessible labels, reduced motion/transparency and high contrast work.
- [ ] Light/dark and all quality profiles retain identical core functionality.
- [ ] Actual streaming, recording and per-destination status are based on backend responses.
- [ ] Visual effects do not contaminate output and have measured resource cost.
- [ ] Benchmark or manual test notes identify environment, observed results and remaining uncertainties.
- [ ] No unauthorized Apple/OBS assets, fonts or pixel-identical layouts; GetUp identity is intact.

---

## 10. Primary sources and ongoing reference

Research basis: official Apple design/developer sources (iOS 26 introduction and iOS 27/macOS 27 refinements), plus Qt documentation for a potential Windows implementation. This file is an original synthesis and prescriptive GetUp specification, not Apple's official HIG itself. Review official guidance when revisiting platform changes; do not silently adopt new platform aesthetics that conflict with GetUp usability or performance.

**Design language and material**
- Apple, [Introducing Liquid Glass (2025)](https://www.apple.com/newsroom/2025/06/apple-introduces-a-delightful-and-elegant-new-software-design/).
- Apple, [WWDC25 — Meet Liquid Glass](https://developer.apple.com/videos/play/wwdc2025/219/): optical properties, dynamics, adaptation, usage principles.
- Apple, [WWDC25 — Get to know the new design system](https://developer.apple.com/videos/play/wwdc2025/356/): concentricity, hierarchy, structure, continuity, scroll edge effects.
- Apple, [WWDC26 Keynote](https://developer.apple.com/videos/play/wwdc2026/101/): generation 27 design refinements.
- Apple, [iOS 27](https://www.apple.com/os/ios/) and [display/text settings](https://support.apple.com/en-euro/guide/iphone/iphd6804774e/27/ios/27).
- Apple, [Liquid Glass technology overview](https://developer.apple.com/documentation/technologyoverviews/liquid-glass), [Adopting Liquid Glass](https://developer.apple.com/documentation/technologyoverviews/adopting-liquid-glass), [Custom views and GlassEffectContainer](https://developer.apple.com/documentation/swiftui/applying-liquid-glass-to-custom-views).
- Apple, [iOS 26 app examples](https://www.apple.com/newsroom/2025/06/apple-elevates-the-iphone-experience-with-ios-26/).

**Human Interface Guidelines (HIG)**
- Foundations: [HIG](https://developer.apple.com/design/human-interface-guidelines/), [Materials](https://developer.apple.com/design/human-interface-guidelines/materials/), [Color](https://developer.apple.com/design/human-interface-guidelines/color/), [Layout](https://developer.apple.com/design/human-interface-guidelines/layout/), [Typography](https://developer.apple.com/design/human-interface-guidelines/typography/), [Motion](https://developer.apple.com/design/human-interface-guidelines/motion/), [Accessibility](https://developer.apple.com/design/human-interface-guidelines/accessibility/).
- Navigation: [Toolbars](https://developer.apple.com/design/human-interface-guidelines/toolbars/), [Tab bars](https://developer.apple.com/design/human-interface-guidelines/tab-bars/), [Sidebars](https://developer.apple.com/design/human-interface-guidelines/sidebars/), [Search fields](https://developer.apple.com/design/human-interface-guidelines/search-fields/).
- Components: [Buttons](https://developer.apple.com/design/human-interface-guidelines/buttons/), [Toggles](https://developer.apple.com/design/human-interface-guidelines/toggles/), [Sliders](https://developer.apple.com/design/human-interface-guidelines/sliders/), [Segmented controls](https://developer.apple.com/design/human-interface-guidelines/segmented-controls/), [Text fields](https://developer.apple.com/design/human-interface-guidelines/text-fields/), [Lists and tables](https://developer.apple.com/design/human-interface-guidelines/lists-and-tables/).
- Temporary surfaces: [Menus](https://developer.apple.com/design/human-interface-guidelines/menus/), [Context menus](https://developer.apple.com/design/human-interface-guidelines/context-menus/), [Popovers](https://developer.apple.com/design/human-interface-guidelines/popovers/), [Sheets](https://developer.apple.com/design/human-interface-guidelines/sheets/), [Alerts](https://developer.apple.com/design/human-interface-guidelines/alerts/).
- Interaction/feedback: [Feedback](https://developer.apple.com/design/human-interface-guidelines/feedback/), [Progress indicators](https://developer.apple.com/design/human-interface-guidelines/progress-indicators/), [Charts](https://developer.apple.com/design/human-interface-guidelines/charts/), [Drag and drop](https://developer.apple.com/design/human-interface-guidelines/drag-and-drop/), [Keyboards](https://developer.apple.com/design/human-interface-guidelines/keyboards/), [Playing haptics](https://developer.apple.com/design/human-interface-guidelines/playing-haptics/), [Widgets](https://developer.apple.com/design/human-interface-guidelines/widgets/), [Notifications](https://developer.apple.com/design/human-interface-guidelines/notifications/).
- Icons: [Icons](https://developer.apple.com/design/human-interface-guidelines/icons/), [SF Symbols](https://developer.apple.com/design/human-interface-guidelines/sf-symbols/), [App icons](https://developer.apple.com/design/human-interface-guidelines/app-icons/), [Icon Composer](https://developer.apple.com/icon-composer/).
- Design kits: [Apple Design Resources (Figma/Sketch)](https://developer.apple.com/design/resources/).
- Implementation reference: [Qt Quick ShaderEffect](https://doc.qt.io/qt-6/qml-qtquick-shadereffect.html); consult current project SDK/docs before coding.

**Definition of done:** GetUp should feel like a thoughtfully engineered premium product, be visibly its own brand, and remain a dependable streaming tool even when all expensive visual effects are disabled.
