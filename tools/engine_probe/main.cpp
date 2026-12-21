// P00-05 smoke probe: proves the staged libobs loads, starts and shuts down,
// and reports the exact engine version. Capability enumeration is P01-02.
#include <obs.h>

#include <cstdio>
#include <cstring>

int main()
{
	if (!obs_startup("en-US", nullptr, nullptr)) {
		std::fprintf(stderr, "engine_probe: obs_startup failed\n");
		return 2;
	}
	const char *version = obs_get_version_string();
	std::printf("libobs version: %s (expected %s)\n", version, GETUP_OBS_EXPECTED_VERSION);
	const bool ok = version && std::strcmp(version, GETUP_OBS_EXPECTED_VERSION) == 0;
	obs_shutdown();
	return ok ? 0 : 3;
}
