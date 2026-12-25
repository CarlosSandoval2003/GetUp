#pragma once
#include "ObsRuntime.h"

#include <filesystem>
#include <string>

// P08-01 and P08-02: a horizontal and a vertical canvas at the same time, with the same sources in both, one sound and an encoder each.
struct DualOptions {
	std::filesystem::path folder;           // gets the recordings; nothing in it is overwritten
	std::string videoEncoder = "obs_x264";
	std::string window;                     // "title:class:exe" of a window to capture instead of the test pattern
	std::filesystem::path media;            // or a video, repeated. For the cost
	int costSeconds = 0;                    // > 0: only the cost, this long with one recording, with an idle second canvas and with both
};
// Files: horizontal.mkv (8 s, and what the vertical one took to start), vertical.mkv (6 s) and vertical-30fps.mkv (2 s), checked by scripts/verify-dual.py. Returns 0 or 2.
int runDualCanvasProbe(getup::obs::ObsRuntime &engine, const DualOptions &options);
