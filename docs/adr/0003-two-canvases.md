# ADR-0003: Horizontal and vertical at the same time

Status: accepted for the engine, after the test of P08-01 and P08-02 (asked for by the owner)
Date: 2026-12-24

## Context
The owner wants to stream the same content, the same capture, camera and microphone, to Twitch in horizontal and to TikTok in vertical, to see both, and to choose whether to record one, the other or both, whichever is streamed. Not always: only when they turn it on. Until now there is one canvas and every destination gets its shape.

## Decisions
1. **A second canvas of libobs** (`obs_canvas_create_private`, in the pinned 33.0.3; no patch, no other process, no copy of the picture through the processor). It exists only while the vertical format is on.
2. **The same sources, another scene.** A source is in a scene of each canvas, with its own place, size and crop in each. The capture is opened once. A change of the source itself shows in both.
3. **Flags `ACTIVATE | EPHEMERAL`, without `MIX_AUDIO`:** the sound is the one of the main canvas, and one audio encoder serves both formats. A source with sound that is only in the vertical scene would not be heard.
4. **An encoder for each format.** They are different pictures, so nothing can be shared, unlike destinations of the same format.
5. **Each output has its own format:** every destination, and the recording, which can be one file or two. No output needs another one to run.
6. **GetUp makes the vertical canvas again after a change of the frame rate.** libobs restores the other canvases with their old one.

## Consequences
- libobs counts skipped frames for each canvas: the status line has to add them up.
- With QuickSync, opening the second encoder froze the first picture for 1.2 s, so both have to be opened before anything is sent. NVENC and x264 did not do it.
- Without a graphics encoder it takes about twice the processor and 0.95 GB more memory (x264).
