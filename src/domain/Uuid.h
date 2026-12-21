#pragma once
#include <cstdio>
#include <random>
#include <string>

namespace getup {

// Random (version 4) UUID string. Identity only, not a secret: std::random_device is enough.
inline std::string newUuid()
{
	static thread_local std::mt19937_64 rng{std::random_device{}()};
	const unsigned long long a = rng(), b = rng();
	char buf[37];
	std::snprintf(buf, sizeof buf, "%08x-%04x-4%03x-%04x-%012llx", static_cast<unsigned>(a >> 32),
		      static_cast<unsigned>((a >> 16) & 0xFFFF), static_cast<unsigned>(a & 0x0FFF),
		      static_cast<unsigned>(0x8000 | ((b >> 48) & 0x3FFF)), b & 0xFFFFFFFFFFFFULL);
	return buf;
}

} // namespace getup
