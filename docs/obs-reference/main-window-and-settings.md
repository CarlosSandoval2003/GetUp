# OBS Studio 30.1.2 reference inventory (main window + Settings)

Captured 2026-12-21 from the owner's running OBS (profile TWITCH, Spanish UI). Functional inventory only:
no OBS pixels, icons or strings are to be copied into GetUp (DESIGN.md owns the visual identity).
Stream key was masked and was not revealed.

## Main window layout (top to bottom)
1. Menu bar: Archivo, Editar, Vista, Paneles, Perfil, Colección de escenas, Herramientas, Ayuda.
2. Program preview (centered, letterboxed, red selection box + 8 handles on selected item; it is the
   same surface that shows the transform handles).
3. Source strip under the preview: `[source icon] name | Propiedades | Filtros` plus a per-source
   inline control row (for a display capture: a "Pantalla" combo, e.g. `1920x1080 @ 0,0 (Monitor principal)`).
4. Dock row (all dockable/floatable, each with a "Float" button):
   - Escenas: list + `+`, delete, filter/"scene filters", up, down.
   - Fuentes: list rows = type icon, name, visibility eye, lock; footer `+`, delete, properties gear, up, down.
   - Mezclador de audio: per-input name, dB value, meter (-60..0 with warn/clip colors), slider, mute, `⋮` menu; footer gear (advanced audio) and `⋮`.
   - Transiciones de escena: transition combo, `+`, delete, `⋮` (properties), Duración spinner (ms).
   - Controles: Iniciar Transmisión, Iniciar Grabación, Iniciar Cámara Virtual (+ gear), Modo Estudio, Ajustes, Salir.
5. Status bar: network/dropped-frames icon, stream timer, record timer, `CPU: x%`, `fps`.

## Add-source menu (Fuentes `+`), in order
Captura de audio de aplicación (BETA) · Captura de entrada de audio · Captura de juego · Captura de pantalla ·
Captura de salida de audio · Captura de ventana · Dispositivo de captura de video · Escena · Fuente de video VLC ·
Fuente multimedia · Galería de imágenes · Imagen · Navegador · Origen de color · Texto (GDI+) · Grupo · Obsoleto ▸

## Settings dialog (8 sections; footer Aceptar / Cancelar / Aplicar)
| Section | Contents seen |
|---|---|
| General | Idioma, Tema; open stats dialog at start; hide OBS windows from capture; update channel + auto-check; Salida confirmations (start/stop stream, stop record), auto-record when streaming, keep recording when stream stops, replay buffer auto-start/keep; source alignment snapping |
| Emisión | Servicio (Personalizado…), Servidor, Clave de retransmisión (masked + Mostrar), Usar autenticación |
| Salida | Modo de salida (Simple/Avanzado). Advanced tabs: Emisión, Grabación, Audio, Búfer de repetición. Emisión: audio track 1-6, audio encoder, video encoder (e.g. NVENC H.264), output rescale, rate control (CBR), bitrate, keyframe interval, preset (P4), tuning, multipass, profile, look-ahead, psycho visual tuning. Grabación: Tipo, path, no-space names, format (mkv), video/audio encoder, tracks, rescale, custom muxer settings, auto-split file, rate control CQP + CQ level |
| Audio | Sample rate 48 kHz, channels, global devices (desktop 1-2, mic/aux 1-4), meter decay, peak meter type, advanced (monitoring device…) |
| Vídeo | Base (canvas) res, output (scaled) res, scale filter, FPS (common values) |
| Atajos | Filter + "filter by key", per-action hotkeys (list loads async) |
| Accesibilidad | UI color blind palette options (not captured: tab was slow to switch) |
| Avanzado | Process priority, warn-on-exit, Renderer (Direct3D 11), color format NV12, color space Rec.709, range, SDR white level, HDR peak, recording filename format, overwrite, auto-remux mp4, replay prefix/suffix, stream delay (not captured), network/reconnect/bind IP (not captured) |

## Mapping to GetUp P02 gaps (from docs/progress.md)
- P02-04 gaps: rename UI, property editor (generic from `obs_properties_t`), numeric transform/crop panel + handles, snapping, selection model, source-strip with Propiedades/Filtros.
- P02-05 gaps: fade transition + duration, Studio Mode (preview/program two-pane), selected-source preview.
- P02-06 untested: game capture, alt-tab, fullscreen/borderless, display change, camera hot-unplug, protected content.

## Source Properties dialog (display capture example)
Modal. Top: live preview of the source. Below: form generated from the source's `obs_properties_t`
(display capture: Método de captura [Automático], Pantalla [monitor list], Captura de cursor [check], Forzar SDR [check]).
Footer: Por defecto (left) | Aceptar | Cancelar (right). Changes apply live to the preview; Cancelar reverts.

## Edit menu
Deshacer/Rehacer (undo label names the action, e.g. "Dejar de silenciar 'Mic/Aux'" -> audio mute is in the undo stack) ·
Copiar · Pegar (Referencia) · Pegar (Duplicado) · Copiar/Pegar filtros ·
Transformar ▸ · Ordenar ▸ · Vista previa y escala ▸ · Bloquear vista previa · Propiedades de audio avanzadas.

Transformar ▸: Editar transformación… (Ctrl+E), Copiar/Pegar/Restablecer transformación, Girar 90° CW/CCW, Girar 180°,
Rotar horizontalmente/verticalmente, Ajustar a la pantalla (Ctrl+F), Estirar a la pantalla (Ctrl+S),
Centrar en la pantalla (Ctrl+D), Centrar vertical/horizontalmente.

## Edit Transform dialog (numeric panel; the template for P02-04's side-panel fallback)
Modal "Editar transformación para '<source>'": Posición X/Y (px, 4 decimals), Rotación (deg), Tamaño W/H (px),
Alineamiento posicional (9-point combo), Tipo de cuadro delimitador (Sin límites / …), Alineamiento en el cuadro
delimitador, Tamaño del cuadro delimitador W/H, "Recortar hasta el cuadro limitador", Recorte Izquierda/Derecha/Arriba/Abajo (px).
Footer: Reiniciar | Cerrar. Edits apply live (no Aceptar).

## Not yet inspected (next pass)
Studio Mode layout (not toggled: it would change the owner's live OBS), Filtros dialog, scene/source context menus,
Vista/Paneles menus, Accesibilidad and Avanzado lower sections (stream delay, reconnect, bind IP).
