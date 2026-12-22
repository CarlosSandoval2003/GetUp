# OBS parity matrix (GetUp vs pinned OBS 33.0.3)

Owner directive 2026-12-21: reach functional parity with everything OBS has, front end and back end, ahead of the
PLAN order. Source of truth for OBS: `docs/obs-parity/inventory.md` (generated from `third_party/obs-studio`).
Status = what GetUp actually has now, verified against the code: DONE (tested), PARTIAL, TODO.
Windows only (Linux/macOS rows are N/A for this product). Tiers set the build order; each epic ends with tests.

Licensing note for the owner: GetUp embeds libobs (GPL-2.0+). Reading OBS's frontend to learn behavior is fine; copying
frontend code into GetUp would be a licensing decision (GPL), so frontend behavior is re-implemented, not pasted.

## Tier 1 - core studio (a usable recorder/streamer)
| # | Area | OBS has | GetUp now |
|---|---|---|---|
| 1.1 | Scenes | add, rename, duplicate, delete, reorder, scene list/grid | PARTIAL (E5): add, rename (button, F2), duplicate, delete, reorder (Up/Down buttons, Alt+Up/Down), cut; order persists. No grid view, no drag-reorder |
| 1.2 | Sources | all source classes, add dialog w/ reuse of existing source, per-source toolbars | PARTIAL: color, display, window, camera. image/media/text/game classes exist in engine, no UI; no "add existing" |
| 1.3 | Scene items | visibility, lock, order, transform, crop, flip, fit/stretch/center, bounds, alignment, groups, copy/paste | PARTIAL: visibility, lock, order, numeric transform+crop, rename, properties. Flip H/V, fit/stretch to screen, center / center H / center V (E5, one undo step each). No bounds/alignment, groups, copy/paste |
| 1.4 | Preview | selection, drag/resize handles, snapping, zoom, safe areas, scaling modes, lock | PARTIAL (E5): click selects topmost, drag moves, 8 handles (corners keep aspect, Shift frees, rotated items move only), snapping to canvas edges/center and other items with guides (Ctrl off), outline drawn inside the native display, one undo step per gesture. No Alt-crop, no rotate handle, no zoom/safe areas/scaling modes, no keyboard nudge |
| 1.5 | Audio mixer | per-source meters, fader, mute, monitoring, balance, sync offset, tracks, advanced audio | PARTIAL (E2, 2026-12-21): meter (volmeter -> atomics -> 30 Hz poll, peak hold, numeric peak), dB fader -60..+12 with -inf and exact entry, mute, for the two global inputs; the recording carries the mix (verified with ffmpeg: fader steps and mute silence). Missing: meters for scene sources (media, camera audio, process capture), monitoring, balance, sync offset, track assignment/6 tracks, advanced audio dialog, audio filters (E6), hotkeys, persistence (E4) |
| 1.6 | Global audio devices | desktop 1-2, mic/aux 1-4, WASAPI capture | PARTIAL (E2): one desktop (default or chosen output, loopback) + one mic/aux (default or chosen input), real device lists from the module, Missing state + Reopen, module retries every 3 s; verified with real desktop loopback (1 kHz tone) and real mic (live signal). Missing: desktop 2 and mic/aux 2-4, `wasapi_process_output_capture`, real unplug/re-plug test (UNVERIFIED), persistence (E4) |
| 1.7 | Recording | start/stop, path, format (mkv/mp4/mov/...), encoders, quality, tracks, split, remux, filename format | PARTIAL (E1, 2026-12-21): Record/Stop of the on-air scene, folder, mkv/mp4/mov, any registered encoder, CBR bitrates, OBS filename tokens, never overwrites, live timer/size/dropped, disk-space and path preflight. Missing: quality modes (CQP/CRF), multiple audio tracks, auto-split, automatic remux (manual MKV to MP4 queue done in P03-05), safe-MP4, open-folder, confirm-on-exit |
| 1.8 | Streaming | RTMP(S) custom + service presets, keys, start/stop, reconnect, delay, bandwidth test | PARTIAL (E3): custom + presets from `services.json`, key (memory only), Go live/Stop (non-blocking), bounded reconnect, delay, live status; verified on loopback only. No bandwidth test, no persistence, RTMPS and public services UNVERIFIED |
| 1.9 | Encoders | x264, NVENC, QSV, AMF, AAC, rate control/preset/profile/keyint/custom opts, simple/advanced modes | PARTIAL: every registered video/audio encoder is listed and selectable; only x264+AAC verified on real media. No per-encoder property UI (preset/profile/keyint/custom), no simple mode |
| 1.10 | Settings | General, Appearance, Stream, Output, Audio, Video, Hotkeys, Accessibility, Advanced | PARTIAL (E4): per-profile store + autosave for recording, stream and video (canvas size, fps) settings; window shortcuts (undo/redo, record); appearance (P07-01) and global shortcuts (P03-07). No remapping of window shortcuts, no scaled output resolution |
| 1.11 | Status bar / stats | dropped frames, CPU, fps, bitrate, timers, stats dock | TODO |
| 1.12 | Undo/redo | scenes, sources, items, filters, transforms, volume | PARTIAL: item edits only |
| 1.13 | Hotkeys | per-action hotkeys, push-to-talk/mute, global | PARTIAL (P03-07): global shortcuts for start/stop/pause recording, save replay, mute per input and each scene, with conflict and "taken by another program" reports; real key presses verified without focus and minimized. Missing: push-to-talk/mute, streaming, replay buffer start/stop, sources show/hide, transition, one key for both start and stop |
| 1.14 | Persistence | scene collections + profiles, autosave, crash recovery | PARTIAL (E4): scenes, sources, mixer, settings and the stream key (DPAPI vault) survive crashes and restarts; crash banner; verified with real restarts. One window per data folder. No power-loss test, no migrations yet |

## Tier 2 - production features
| # | Area | OBS has | GetUp now |
|---|---|---|---|
| 2.1 | Filters (video) | crop/pad, scale, scroll, chroma/color/luma key, color correction, LUT, sharpen, mask, delay, HDR tonemap, SDR-on-HDR | PARTIAL (E6): add/remove/reorder/enable/rename, every installed video filter type is offered and edited through the generic property editor, saved in the collection; colour and font properties editable (E8); recording-verified for color correction |
| 2.2 | Filters (audio) | gain, compressor, limiter, expander, noise gate/suppress, EQ, invert polarity, upward compressor, VST | PARTIAL (E6): same mechanism on audio sources; recording-verified for gain (-20.0 dB); VST not staged |
| 2.3 | Transitions | cut, fade, swipe, slide, stinger, luma wipe, fade to color, duration, per-scene override | PARTIAL (E6): cut, fade, swipe, slide, stinger/luma/fade-to-color engine-side; type + duration in the UI and saved; their extra settings (direction, stinger file) only via the engine property editor, no UI; no per-scene override |
| 2.4 | Studio Mode | preview/program, transition button, swap, double-click | PARTIAL (E6): preview + program displays, Transition button, swap, edits go to Preview; session-only (not saved); no double-click-to-transition |
| 2.5 | Replay buffer | save last N s, hotkey | PARTIAL (E7): start/stop, length 1-1200 s (saved with the profile), Save replay button + Ctrl+Shift+S, files in the recording folder named `Replay <format>`; real-media verified (only the last 5 s, tone intact). P03-06: never overwrites, each clip is read back before it counts as saved, memory limit computed from length and bitrate and shown, list of saved replays with show in folder. Global shortcut to save (P03-07). Missing: own memory limit, start with the stream, save from a stream-only session without Record settings, multitrack |
| 2.6 | Virtual camera | start/stop, source choice | PARTIAL (E8): start/stop of the program as a camera; real consumer (ffmpeg DirectShow) reads the red frame. Registration of the filter is a one-time administrator step (`virtualcam-install.bat`); the UI says so when missing. No source/scene choice (program only), no auto-start |
| 2.7 | Projectors / multiview | windowed + fullscreen, per-source/scene | PARTIAL (E7): program and per-scene windows with their own libobs display, F11/Esc fullscreen, close with the window or when the scene is deleted; pixel-checked on screen. No per-source projector, no multiview, no monitor picker |
| 2.8 | Media/VLC/slideshow/image/text/browser sources | full property sets | PARTIAL (E8): image, media file and text with file dialog, colour and font editors; real PNG/media/text verified. No browser/VLC/slideshow/game capture (not staged); no media transport controls (play/pause/seek) |
| 2.9 | Scene collections / profiles | new, dup, rename, remove, import/export, missing files | PARTIAL (E4): all of them, collections and profiles, native-dialog export/import; missing files warned, not relinked |
| 2.10 | Output extras | multitrack, simulcast, FLV dump, HLS, MPEG-TS, null | PARTIAL (E8): formats mkv/mp4/fmp4/mov/ts/flv and 6-track recording verified with ffprobe (mkv, fmp4, ts). Not done: HLS, simulcast, null, FLV dump, replay multitrack |

## Tier 3 - ecosystem and shell
| # | Area | OBS has |
|---|---|---|
| 3.1 | obs-websocket remote control (v5 protocol) | TODO |
| 3.2 | Scripting (Lua/Python), auto scene switcher, output timer, captions | TODO |
| 3.3 | Browser source + custom browser docks (CEF) | TODO (heavy; staged runtime excludes it on purpose) |
| 3.4 | Plugin manager, VST host, Decklink/AJA, NDI-style outputs | TODO |
| 3.5 | Auto-config wizard, bandwidth test, scene-collection importers (SLOBS, XSplit...) | TODO |
| 3.6 | Docks (lock, reset, float, full-height), themes/appearance, fullscreen UI, tray, always-on-top | TODO |
| 3.7 | Log viewer/upload, crash reports, safe mode, updater, about, file integrity | TODO |
| 3.8 | Platform logins (Twitch/YouTube/Restream OAuth, YouTube broadcast setup, chat docks) | TODO (needs owner-approved official integrations) |

## Order of work (this program)
1. **E1 Recording** (1.7 + 1.9 minimal): real recording of the on-air scene with settings, status bar timer.
2. **E2 Audio** (1.5, 1.6): WASAPI desktop/mic, mixer with meters/fader/mute. DONE as PARTIAL 2026-12-21 (see rows).
3. **E3 Streaming** (1.8): RTMP(S) custom output tested against a local receiver only; presets from `services.json`. DONE as PARTIAL 2026-12-21 (see row).
4. **E4 Settings + persistence** (1.10, 1.14, 2.9): settings store, collections/profiles, autosave. DONE as PARTIAL 2026-12-21 (see rows).
5. **E5 Scene/preview editing** (1.1, 1.3, 1.4): rename/reorder, flip/fit/center, handles, snapping. DONE as PARTIAL 2026-12-21 (see rows).
6. **E6 Filters + transitions + Studio Mode** (2.1-2.4). DONE as PARTIAL 2026-12-21 (see rows).
7. **E7 Replay buffer + projectors** (2.5, 2.7). DONE as PARTIAL 2026-12-21.
8. **E8 Source UIs, formats/multitrack, virtual camera, transition options** (2.6, 2.8, 2.10). DONE as PARTIAL 2026-12-21.
9. Tier 3.
Every epic: engine API + typed controller adapter + QML + tests with real media where applicable. Nothing is marked DONE
without evidence; broadcasts are only tested against a local receiver (CLAUDE.md).
