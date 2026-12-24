#pragma once
#include <string>

// What GetUp knows about the platforms besides their servers. The figures are the ones that each platform publishes, read on 2026-12-24:
// docs/platform-support.md has the pages and has to be updated with them.
namespace getup {

// What a destination stores as its service: a preset of the rtmp-services module, kTikTok (it has no preset: TikTok gives each account its
// own address) or "" for a custom server.
inline constexpr char kTwitch[] = "Twitch", kYouTube[] = "YouTube - RTMPS", kTikTok[] = "TikTok";

bool typedServer(const std::string &service);        // the user types the address
std::string serviceName(const std::string &service); // as the user knows it

struct BitrateAdvice {
	std::string picture;  // "1080p60"; "" when the platform publishes nothing for its live streams
	int leastKbps = 0;    // 0: it does not say
	int bestKbps = 0;
	int mostAudioKbps = 0; // 0: it does not say, or libobs already keeps to it
	bool tooBig = false;  // the picture is larger than the largest one of the guide, which is the one told
};
BitrateAdvice bitrateAdvice(const std::string &service, bool h264, int width, int height, double fps);

} // namespace getup
