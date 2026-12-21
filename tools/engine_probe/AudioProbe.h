#pragma once
#include "ObsRuntime.h"

#include <string>

// E2 audio evidence, recorded through the real Recorder + AudioMixer path (not the P01 fixture recorder).
//   mode "tone":    deterministic fader/mute timeline on a test-tone strip (8 s); the file is checked by verify-audio.py
//   mode "devices": real WASAPI capture of the default output (and the microphone when micDevice is non-empty) for `seconds`
// Writes a JSON report (levels seen, device counts, states) to reportPath. Returns 0 pass, 2 failure.
int runAudioProbe(getup::obs::ObsRuntime &engine, const std::string &mode, const std::string &path, int seconds,
		  const std::string &micDevice, const std::string &reportPath);
