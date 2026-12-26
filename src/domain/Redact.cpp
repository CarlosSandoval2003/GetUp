#include "Redact.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <mutex>
#include <set>

namespace getup {

namespace {
std::mutex g_mutex;
std::set<std::string> g_known;

// By hand: std::regex throws on a word of some thousand letters, and this runs on the threads of the engine, where that ends the program.
constexpr char kSpace[] = " \t\r\n\v\f";

// scheme://[user:pass@]host[:port]/anything -> scheme://host[:port]/<redacted>
std::string withoutPaths(const std::string &s)
{
	std::string out;
	size_t from = 0, end = 0;
	for (size_t p = 0; (p = s.find("://", p)) != std::string::npos; p += 3) {
		if (p >= end)
			end = (std::min)(s.find_first_of(kSpace, p), s.size());
		const std::string_view rest(s.data() + p + 3, end - p - 3);
		if (p == 0 || !std::isalnum(static_cast<unsigned char>(s[p - 1])) || rest.empty() || rest[0] == '/') // the last one is a file of this computer
			continue;
		std::string_view host = rest.substr(0, rest.find('/'));
		host.remove_prefix(host.rfind('@') + 1); // npos + 1 is 0
		out.append(s, from, p + 3 - from).append(host.substr(0, host.find_first_of("?#"))).append("/<redacted>");
		from = end;
		p = end - 3;
	}
	return out.append(s, from);
}

// name=value and name: value, for the names of secrets
std::string withoutValues(const std::string &s)
{
	static constexpr std::string_view names[] = {"key", "token", "password", "passwd", "secret", "authorization", "bearer", "code"};
	std::string low = s, out;
	std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	size_t from = 0;
	for (size_t p = 0; (p = s.find_first_of("=:", p)) != std::string::npos; ++p) {
		const std::string_view name = std::string_view(low).substr(0, p ? low.find_last_not_of(kSpace, p - 1) + 1 : 0);
		if (std::none_of(std::begin(names), std::end(names), [&](std::string_view n) { return name.ends_with(n); }))
			continue;
		const size_t value = s.find_first_not_of(kSpace, p + 1);
		if (value == std::string::npos)
			break;
		size_t end = s.find_first_of(kSpace, value);
		if (const std::string word = low.substr(value, end - value); word == "bearer" || word == "basic") // Authorization: Bearer value
			end = s.find_first_of(kSpace, s.find_first_not_of(kSpace, end));
		end = (std::min)(end, s.size());
		out.append(s, from, value - from).append("<redacted>");
		from = end;
		p = end - 1;
	}
	return out.append(s, from);
}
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
	std::string s(text);
	{
		std::lock_guard<std::mutex> lock(g_mutex);
		for (auto k = g_known.rbegin(); k != g_known.rend(); ++k) // backwards: a secret that starts with another one goes first
			for (size_t p = 0; (p = s.find(*k, p)) != std::string::npos;)
				s.replace(p, k->size(), "<redacted>");
	}
	return withoutValues(withoutPaths(s));
}

} // namespace getup
