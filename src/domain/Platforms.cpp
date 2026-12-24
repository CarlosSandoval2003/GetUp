#include "Platforms.h"

#include <algorithm>

namespace getup {

bool typedServer(const std::string &service) { return service.empty() || service == kTikTok; }

std::string serviceName(const std::string &service) { return service == kYouTube ? "YouTube" : service; }

BitrateAdvice bitrateAdvice(const std::string &service, bool h264, int width, int height, double fps)
{
	struct Row { int lines; int least60, best60, least30, best30; };
	static const Row twitch[] = {{720, 0, 4500, 0, 3000}, {1080, 0, 6000, 0, 4500}};
	static const Row youtube[] = {{360, 400, 4000, 400, 4000}, {480, 400, 4000, 400, 4000}, {720, 3000, 8000, 3000, 8000}, {1080, 6000, 17000, 5000, 14000}, {1440, 8000, 34000, 7000, 21000}, {2160, 14000, 50000, 11000, 42000}};
	static const Row youtubeNew[] = {{360, 300, 3000, 300, 3000}, {480, 300, 3000, 300, 3000}, {720, 2000, 6000, 2000, 6000}, {1080, 4000, 12000, 4000, 10000}, {1440, 6000, 24000, 5000, 15000}, {2160, 10000, 35000, 8000, 30000}}; // AV1 and H.265

	const Row *from = nullptr, *to = nullptr;
	if (service == kTwitch)
		from = std::begin(twitch), to = std::end(twitch);
	else if (service == kYouTube)
		from = std::begin(h264 ? youtube : youtubeNew), to = std::end(h264 ? youtube : youtubeNew);
	const int lines = std::min(width, height); // a vertical picture has as many pixels as the horizontal one
	if (!from || lines <= 0)
		return {};
	const Row *row = std::find_if(from, to, [&](const Row &r) { return r.lines >= lines; });
	BitrateAdvice a;
	a.tooBig = row == to;
	if (a.tooBig)
		--row;
	const bool fast = fps > 30;
	a.picture = std::to_string(row->lines) + (fast ? "p60" : "p30");
	a.leastKbps = fast ? row->least60 : row->least30;
	a.bestKbps = fast ? row->best60 : row->best30;
	a.mostAudioKbps = service == kTwitch ? 160 : 0;
	return a;
}

} // namespace getup
