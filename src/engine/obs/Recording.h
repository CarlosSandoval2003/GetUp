#pragma once
#include "ObsRuntime.h"

#include <filesystem>
#include <functional>
#include <string>

namespace getup::obs {

struct RecordingRequest {
	std::filesystem::path outputPath; // must not exist; parent must be an existing directory
	int durationSeconds = 5;
	std::string videoEncoderId = "obs_x264"; // checked against the registered encoder list
	std::string audioEncoderId = "ffmpeg_aac";
	int videoBitrateKbps = 6000;
	int audioBitrateKbps = 160;
	// false: record whatever is already on program channel 0 (e.g. a Studio scene) instead of the
	// built-in fixture scene, and leave the channel untouched afterwards.
	bool useFixtureScene = true;
	// Runs on the calling thread right after the output started (e.g. scene switches under test).
	std::function<void()> whileRecording;
};

struct RecordingResult {
	bool ok = false;
	Error error;
	int stopCode = 0;          // OBS_OUTPUT_* from the "stop" signal
	int totalFrames = 0;       // frames the output reports it muxed
	std::string outputLastError; // sanitized obs_output_get_last_error
};

// Records the deterministic fixture scene (pattern + tone) to MKV (H.264 + AAC) through
// libobs' own ffmpeg muxer. Blocking; call on the ObsRuntime owner thread. Releases every
// handle it creates before returning, including on failure.
RecordingResult recordFixture(ObsRuntime &runtime, const RecordingRequest &request);

} // namespace getup::obs
