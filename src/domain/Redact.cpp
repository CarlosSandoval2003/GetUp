#include "Redact.h"

#include <regex>

namespace getup {

std::string redactSecrets(std::string_view text)
{
	// scheme://[user:pass@]host[:port]/anything -> scheme://host[:port]/<redacted>
	static const std::regex url(R"(([A-Za-z][A-Za-z0-9+.\-]*://)(?:[^/\s@]*@)?([^/\s?#]+)(?:[/?#]\S*)?)");
	// name=value / name: value for secret-looking names
	static const std::regex pair(R"(((?:stream[_\- ]?key|key|token|password|passwd|secret|authorization|bearer|code)\s*[=:]\s*)\S+)",
				     std::regex::icase);

	std::string s(text);
	s = std::regex_replace(s, url, "$1$2/<redacted>");
	s = std::regex_replace(s, pair, "$1<redacted>");
	return s;
}

} // namespace getup
