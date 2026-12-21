#pragma once
#include "ObsRuntime.h"

#include <string>

// E3 evidence: streams the synthetic pattern + 440 Hz tone through the real AudioMixer and Streamer to an RTMP(S) server for
// `seconds`, then stops. scripts/verify-stream.py runs the receiver (a loopback ffmpeg listener) and checks what arrived.
//   expectReconnect: the script drops the server mid-stream; the probe must see Reconnecting and come back to Live.
// Writes a JSON report (state timeline, counters, whether the key leaked into the engine log). Returns 0 pass, 2 failure.
int runStreamProbe(getup::obs::ObsRuntime &engine, const std::string &server, const std::string &key, int seconds, int delaySec,
		   bool expectReconnect, const std::string &reportPath);
