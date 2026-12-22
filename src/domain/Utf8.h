#pragma once
#include <filesystem>
#include <string>

namespace getup {

// libobs and FFmpeg take UTF-8 paths. path::string() and path(std::string) use the ANSI code page on Windows, which breaks any
// folder with an accent in its name.
inline std::string toUtf8(const std::filesystem::path &p)
{
	const auto s = p.u8string();
	return {s.begin(), s.end()};
}
inline std::filesystem::path fromUtf8(const std::string &s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }

} // namespace getup
