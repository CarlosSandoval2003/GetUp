#include "Redact.h"

#include <charconv>
#include <mutex>
#include <regex>
#include <set>

namespace getup {

namespace {
std::mutex g_mutex;
std::set<std::string> g_known;
} // namespace

void addKnownSecret(std::string secret)
{
	if (secret.size() < 6)
		return;
	std::string sent; // the RTMP module decodes %XX before it sends a key, and a server may repeat that in its answer
	for (size_t i = 0; i < secret.size(); ++i) {
		unsigned value = 0;
		const char *hex = secret.data() + i + 1;
		if (secret[i] == '%' && i + 2 < secret.size() && std::from_chars(hex, hex + 2, value, 16).ptr == hex + 2)
			sent += char(value), i += 2;
		else
			sent += secret[i];
	}
	std::lock_guard<std::mutex> lock(g_mutex);
	if (sent.size() >= 6)
		g_known.insert(std::move(sent));
	g_known.insert(std::move(secret));
}

std::string redactSecrets(std::string_view text)
{
	// scheme://[user:pass@]host[:port]/anything -> scheme://host[:port]/<redacted>
	static const std::regex url(R"(([A-Za-z][A-Za-z0-9+.\-]*://)(?:[^/\s@]*@)?([^/\s?#]+)(?:[/?#]\S*)?)");
	// name=value / name: value for secret-looking names
	static const std::regex pair(R"(((?:stream[_\- ]?key|key|token|password|passwd|secret|authorization|bearer|code)\s*[=:]\s*)\S+)",
				     std::regex::icase);

	std::string s(text);
	{
		std::lock_guard<std::mutex> lock(g_mutex);
		for (auto k = g_known.rbegin(); k != g_known.rend(); ++k) // backwards: a secret that starts with another one goes first
			for (size_t p = 0; (p = s.find(*k, p)) != std::string::npos;)
				s.replace(p, k->size(), "<redacted>");
	}
	s = std::regex_replace(s, url, "$1$2/<redacted>");
	s = std::regex_replace(s, pair, "$1<redacted>");
	return s;
}

} // namespace getup
