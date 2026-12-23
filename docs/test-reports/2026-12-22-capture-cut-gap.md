# Black frames when cutting back to a capture (2026-12-22)

Status: **fixed without keeping captures running**. GetUp now starts the captures of the scene it is about to show, waits for their first picture (0.3 s at most) and then cuts: 0 black frames in every run, and the cut happens later by that wait (65 to 203 ms with WGC). Keeping display captures running while their scene is off air also removes the gap, but it was rejected: with more than one capture GetUp drops frames of its own output.

Machine: i7-11800H, Intel UHD (adapter 0, laptop panel) + NVIDIA RTX 3050 Ti Laptop (adapter 1, external monitor), both screens 1920x1080 at 144 Hz, on mains power. GetUp's engine on adapter 0, 1080p60, x264 6000 kbps. Real recordings, read frame by frame at 60 fps.

## The gap
Black frames after each cut from a grey card back to the capture. "Lost" = frames libobs reports as lagged in the whole recording of three cuts.

| Source | Method | Before | Lost before | Kept running |
|---|---|---|---|---|
| Display, laptop panel | WGC (chosen by "auto") | 3 to 5 | 3 to 6 | 0, 0 lost |
| Display, external monitor on the other GPU | WGC (the only one possible) | 4 or 5 | 4 or 5 | 0, 0 lost |
| Display, laptop panel | DXGI | **0** | 0 | not needed |
| Window | WGC | 3 or 4, once 9 | 3 or 4 | not measured |
| Window | BitBlt | 0 | 0 | not needed |
| Game (same GPU as GetUp) | hook | 1 | 0 | not measured |

- The gap belongs to Windows Graphics Capture (WGC), not to display capture as such. "Auto" takes WGC when the monitor is on another GPU, or on a computer with a battery and two GPUs; otherwise DXGI (`choose_method`, `duplicator-monitor-capture.c`). So a desktop PC with one GPU should not have it (read in the source, not tested on one).
- Window capture with WGC is freed in its `hide` callback, game capture stops in its tick. Both start again when shown.

## The cost of keeping display captures running (WGC)
Grey card on air, recording on, captures in a scene that is off air. Test game: full screen D3D11 window on the NVIDIA GPU without a frame limit. 5 s per run. GPU = percent of the Intel GPU's 3D engine, engine process + desktop compositor (DWM); CPU = cores, engine + DWM. Several values = repeated runs. The percentages of the still desktop are not comparable with the rest: an idle GPU runs at a lower clock.

| Workload | Captures kept | Game fps | Game p99 frame time | Intel GPU | CPU | Frames lost by GetUp |
|---|---|---|---|---|---|---|
| Still desktop | none / 3 | - | - | 37.5 / 37.0 | 0.69 / 0.72 | 0 / 0 |
| Game about 160 fps, panel | none | 166, 160, 161 | 8.8 to 9.0 ms | 16 | 0.94 | 0 |
| | 1 | 164, 161 | 9.6 to 9.8 ms | 23 | 1.3 to 1.4 | 0 |
| | 3 | 162 | 10.0 ms | 42 | 1.5 | 1 of 300 |
| Game about 160 fps, external monitor | none | 161, 159 | 6.5 ms | 36 | 0.8 | 0 |
| | 1 | 153, 153 | 11.1 ms | 48 | 1.3 | 0 |
| | 3 | 150 | 12.0 ms | 68 | 1.7 | 0 |
| Light game about 430 fps, panel | none | 431, 429, 433 | 5.1 ms | 16 | 1.2 to 1.4 | 0 |
| | 1 | 366, 370 | 7.1 ms | 24 to 25 | 1.6 to 1.7 | 0 |
| | 2 | 296 | 8.4 ms | 37 | 1.9 | **7 of 300** |
| | 3 | 268, 272, 274 | 8.0 to 8.7 ms | 41 to 42 | 1.7 to 2.1 | **56, 54, 50 of 300** |

- Nothing while the desktop is still. With movement, every source has its own WGC session and copies the screen at the refresh rate (144 per second), whatever GetUp's frame rate is; three sources of the same monitor cost three times.
- One capture: 0 to 4 % fewer fps in the 160 fps game, uneven frames on the external monitor (p99 from 6.5 to 11.1 ms), 14 % fewer in the light game.
- Two or more with a busy Intel GPU: GetUp loses frames of its own recording (up to 19 %) for as long as the scene is off air. That is worse than 5 black frames at a cut.

## Second limit of keeping them running (read in the source, not tested)
If Windows ends a WGC session (monitor unplugged, HDR switched), upstream only notices while drawing. A capture kept off air would be found dead at the cut and restarted up to 3 s later; started at the cut, it starts again at once.

## The fix: wait for the first picture, then cut
`Studio::prepareScene` keeps the incoming scene showing, still off air, so libobs starts its captures; `StudioController::cutTo` checks every 10 ms whether every display, window and game capture the user has not hidden in it has a picture, and cuts then or after 0.3 s. A scene without captures, or whose captures already run (the Studio Mode preview, a source shared with the scene on air), cuts at once as before. The scene list and the inspector change at once; only the picture on air waits.

Three cuts per run in the bench, through the same engine calls. "Wait" = delay of each cut. Runs repeated where several values of lost frames are given.

| Source | Load | Wait (ms) | Black frames | Lost frames | Black / lost without the wait, same load |
|---|---|---|---|---|---|
| Display, panel, WGC | still desktop | 97, 76, 88 | 0 | 6 | 3 to 5 / 3 to 6 |
| Display, panel, WGC | game about 160 fps | 76 to 120 | 0 | 24, 13, 7 | 4 to 6 / 10, 9 |
| Display, panel, WGC | light game about 430 fps | 129, 127, 159 | 0 | 15 | 7 or 8 / 15 |
| Display, external, WGC | game about 160 fps | 76, 77, 99 | 0 | 5 | 4 or 5 / 4 |
| Both displays at once, WGC | still desktop | 98, 87, 86 | 0 | 6 | not measured |
| Both displays at once, WGC | game about 160 fps | 98, 108, 106 | 0 | 13 | not measured |
| Both displays at once, WGC | light game about 430 fps | 160, 150, 171 | 0 | 22 | not measured |
| Display, panel, DXGI | game about 160 fps | 22, 11, 22 | 0 | 12 | not measured |
| Window, WGC | small moving window | 161, 76, 65 | 0 | 4 | 3 or 4 / 3 or 4 |
| Window, WGC | window drawing without a limit | 85 to 203 | 0 | 7, 10 | not measured |
| Window, BitBlt | small moving window | 97, 0, 0 | 0 | 0 | 0 / 0 |
| Game, same GPU | itself | 22 to 43 | 0 | 0 | 1 / 0 |
| Game on the other GPU (never a picture) | itself | 303, 301, 302 | all | 0 | the limit works |

In GetUp itself (`session_restart`, still desktop, WGC): five cuts back to the screen took 117, 91, 101, 92 and 95 ms, and the two recordings have 0 black frames at 60 per second.

- The wait does not reduce the frames lost while WGC starts; they repeat the outgoing scene instead of showing black. One run with the wait lost 24, more than any without it; the other two lost 13 and 7. Three runs are too few to say whether that is noise.
- No cost off air: nothing runs until a scene is chosen.
- A capture whose window or game is not open never has a picture, so every cut to its scene takes the whole 0.3 s.
- Deleting the scene that is on air cuts at once, without the wait.
- Without code: with the capture's method set to DXGI in its properties (monitor on the GPU GetUp uses) the wait falls to 11 to 22 ms.

## Not tested
A desktop computer with one GPU, a real game, and a stream.

## Tests
`ctest` on the final build, both monitors connected: 44 of 44 pass in one run (`out/logs/p0308-cut-ctest.log`). New checks:
- `studio_scenes_preview`: the hold on a prepared scene ends when it goes on air, is replaced, deleted, let go or another collection loads; a hidden capture is not waited for.
- `app_preview_selftest`: a capture without a window holds the cut for 0.3 s and no longer; another scene chosen meanwhile, Studio Mode, Transition pressed twice and deleting the scene during the wait.
- `session_restart`: any black frame at 60 per second in the recordings fails it (before, up to 0.2 s of black was accepted).

The engine test found that libobs puts off hiding a source with sound (a window capture) while its scene is off air, so the first version would have waited for a capture the user had hidden. The check now reads the item's own flag. The bench runs above were made before that change, which does not affect captures that are visible.
