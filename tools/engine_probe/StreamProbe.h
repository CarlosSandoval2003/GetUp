#pragma once
#include "ObsRuntime.h"

#include <string>
#include <vector>

struct StreamProbeOptions {
	std::string server, key;
	int seconds = 0, delaySec = 0;
	bool expectReconnect = false; // the script drops the server mid-stream; the probe must see Reconnecting and come back to Live
	std::string expectError;      // the stream must never be Live and must end by itself with an error that contains this text
	int retries = -1;             // with expectError: the stream goes Live, loses the server and gives up after this many retries
	std::string stopIn;           // connecting | reconnecting: the state Stop is asked in, after `seconds`
	int sessions = 1;             // this many streams one after another with the same Streamer; all but the last are short
	std::string trustCa;          // DER file: RTMPS trusts only this certificate, in this process (the Windows store is not touched)
	std::string reportPath;       // JSON: state timeline, counters, whether the key leaked into the engine log
	std::string service;          // as in StreamConfig
};

// E3 evidence: streams the synthetic pattern + 440 Hz tone through the real AudioMixer and Streamer to an RTMP(S) server for
// `seconds`, then stops. scripts/verify-stream.py runs the receiver (ffmpeg or MediaMTX, loopback only) and checks what arrived.
// Returns 0 pass, 2 failure.
int runStreamProbe(getup::obs::ObsRuntime &engine, const StreamProbeOptions &opt);

// P05-02 evidence: the same picture to several servers at once. With two servers it measures how many encoders work and what they cost.
// With four it goes on: B leaves, B comes back (server 3), A leaves, and B leaves while C (server 4, slow to answer) still connects.
// secondKbps: video bitrate of every stream but the first; equal to the first one's (6000) they must share, otherwise they must not.
int runMultiStreamProbe(getup::obs::ObsRuntime &engine, const std::vector<std::string> &servers, const std::string &key, int secondKbps, const std::string &videoEncoder);
