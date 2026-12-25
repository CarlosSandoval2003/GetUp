# ADR-0003: Horizontal and vertical at the same time

Status: accepted, after the test of P08-01 and P08-02 (asked for by the owner); in the app since P08-05
Date: 2026-12-24, consequences updated 2026-12-25

## Context
The owner wants to stream the same content, the same capture, camera and microphone, to Twitch in horizontal and to TikTok in vertical, to see both, and to choose whether to record one, the other or both, whichever is streamed. Not always: only when they turn it on. Until now there is one canvas and every destination gets its shape.

## Decisions
1. **A second canvas of libobs** (`obs_canvas_create`, in the pinned 33.0.3, and not the private kind, which `obs_reset_video` forgets, so it ends up with a freed picture; no patch, no other process, no copy of the picture through the processor). It exists only while the vertical format is on.
2. **The same sources, another scene.** A source is in a scene of each canvas, with its own place, size and crop in each. The capture is opened once. A change of the source itself shows in both.
3. **Flags `ACTIVATE | EPHEMERAL`, without `MIX_AUDIO`:** the sound is the one of the main canvas, and one audio encoder serves both formats. A source with sound that is only in the vertical scene would not be heard.
4. **An encoder for each format.** They are different pictures, so nothing can be shared, unlike destinations of the same format.
5. **Each output has its own format:** every destination, and the recording, which can be one file or two. No output needs another one to run.
6. **GetUp resets the vertical canvas after a change of the frame rate.** libobs restores the other canvases with their old one.
7. **One id for both formats.** The vertical twin of a scene or an item has the same id with "v:" in front, so every call for items takes either one, and there is no second list to keep in step. Files with ids that begin like that are refused.
8. **What is of each format:** place, size, crop, order and lock. Adding, removing and hiding in horizontal count for both; the vertical one can also hide or show by itself. The arrangement is kept in the collection while the format is off.
9. **Size fixed at 1080x1920**, with the frame rate of the horizontal one.

## Consequences
- In vertical there is a new transition for each cut, and a stinger becomes a fade. The sound of the fade is the one of the main canvas; how a source that is in both sounds during it is not verified.
- libobs counts skipped frames for each canvas and forgets them with the next encoder: `ObsRuntime::load()` adds them up.
- With QuickSync, opening the second encoder froze the first picture for 1.2 s, so everything that starts together opens its encoders before anything is sent (89 skipped frames without it, 0 with it). An output that starts later still stops the ones that run for that long (88 to 105 frames measured in the app, 78 for a recording): Settings says so. NVENC and x264 did not do it.
- Two recordings that share the encoders of two streams on the air start at the keyframes of each, up to 2 s apart. The encoder groups of libobs would keep the keyframes together, but an encoder of a group waits for all the others to start, so one stream could hold the other back.
- Without a graphics encoder it takes about twice the processor and 0.95 GB more memory (x264).
