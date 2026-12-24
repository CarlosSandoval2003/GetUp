// The bitrate that each platform recommends is found for the picture that is really sent.
#include "Platforms.h"

#include <cstdio>

static int failures = 0;

static void expect(const char *what, const getup::BitrateAdvice &a, const char *picture, int least, int best, bool tooBig = false)
{
	if (a.picture == picture && a.leastKbps == least && a.bestKbps == best && a.tooBig == tooBig)
		return;
	std::fprintf(stderr, "MISMATCH %s: '%s' %d %d %d\n", what, a.picture.c_str(), a.leastKbps, a.bestKbps, a.tooBig);
	++failures;
}

int main()
{
	using namespace getup;
	expect("Twitch 1080p60", bitrateAdvice(kTwitch, true, 1920, 1080, 60), "1080p60", 0, 6000);
	expect("Twitch 1080p29.97", bitrateAdvice(kTwitch, true, 1920, 1080, 29.97), "1080p30", 0, 4500);
	expect("Twitch 720p50", bitrateAdvice(kTwitch, true, 1280, 720, 50), "720p60", 0, 4500);
	expect("Twitch 900p60 counts as the next one up", bitrateAdvice(kTwitch, true, 1600, 900, 60), "1080p60", 0, 6000);
	expect("Twitch vertical", bitrateAdvice(kTwitch, true, 1080, 1920, 30), "1080p30", 0, 4500);
	expect("Twitch 1440p is beyond its guide", bitrateAdvice(kTwitch, true, 2560, 1440, 60), "1080p60", 0, 6000, true);
	expect("YouTube 1080p60", bitrateAdvice(kYouTube, true, 1920, 1080, 60), "1080p60", 6000, 17000);
	expect("YouTube 1080p60 with a newer codec", bitrateAdvice(kYouTube, false, 1920, 1080, 60), "1080p60", 4000, 12000);
	expect("YouTube 2160p30", bitrateAdvice(kYouTube, true, 3840, 2160, 30), "2160p30", 11000, 42000);
	expect("YouTube tiny", bitrateAdvice(kYouTube, true, 320, 180, 30), "360p30", 400, 4000);
	expect("TikTok publishes none", bitrateAdvice(kTikTok, true, 1080, 1920, 30), "", 0, 0);
	expect("a custom server", bitrateAdvice("", true, 1920, 1080, 60), "", 0, 0);
	expect("no picture yet", bitrateAdvice(kTwitch, true, 0, 0, 60), "", 0, 0);
	if (!typedServer("") || !typedServer(kTikTok) || typedServer(kTwitch) || serviceName(kYouTube) != "YouTube" || serviceName("Kick") != "Kick")
		std::fprintf(stderr, "MISMATCH names\n"), ++failures;
	if (!failures)
		std::puts("platforms_test: all passed");
	return failures ? 1 : 0;
}
