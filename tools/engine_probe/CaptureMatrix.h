#pragma once
#include "ObsRuntime.h"

#include <filesystem>
#include <string>

// P02 capture-class matrix: creates one real instance of each GetUp source class, puts it on air and
// waits for frames. Result per class is PASS / SKIP (needs hardware or authorization) / FAIL, with the
// reason; nothing is recorded or stored. Returns the JSON report. Owner thread, Windows only.
struct MatrixOptions {
	std::filesystem::path mediaFile; // a local video for the media class; empty = SKIP
	std::string gameExe;             // running game to hook (e.g. "pro evolution soccer 2013.exe"); empty = SKIP
	bool includeCamera = false;      // opens the webcam: only with the owner's explicit authorization
};
std::string runCaptureMatrix(getup::obs::ObsRuntime &engine, const MatrixOptions &options, int &failures);

void pump(int ms); // waits, and lets Windows deliver messages meanwhile

// Helper mode (`--matrix-window-target`): shows one window titled "GetUp capture target" for up to 40 s and
// exits. The matrix starts it as a separate process because libobs never lists windows of its own process.
int runWindowTarget();

// Records `seconds` of ONE real capture source (cls: display | window | game | video_device) to an MKV through the
// normal program/recording path, so the file shows what GetUp would actually output. For `window`, `exe` picks
// the target by executable name (e.g. opera.exe). The caller verifies and then deletes the file: it contains
// whatever was on screen. Returns 0 on success; `report` is a one-line JSON result (no window titles).
int recordCapture(getup::obs::ObsRuntime &engine, const std::string &cls, const std::string &exe, const std::filesystem::path &out,
		  int seconds, std::string &report);
