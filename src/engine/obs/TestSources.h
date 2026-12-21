#pragma once

namespace getup::obs {

// Registers the deterministic fixture sources with libobs (call after obs_startup;
// libobs forgets registrations at obs_shutdown, so call once per startup).
//   getup_test_pattern: 1920x1080-style layout, see TestSources.cpp for exact geometry.
//   getup_test_tone:    440 Hz sine, 48 kHz stereo float.
void registerTestSources();

// Fixture sources currently alive (created minus destroyed); must be 0 before obs_shutdown.
int liveTestSources();

inline constexpr const char *kTestPatternId = "getup_test_pattern";
inline constexpr const char *kTestToneId = "getup_test_tone";

} // namespace getup::obs
