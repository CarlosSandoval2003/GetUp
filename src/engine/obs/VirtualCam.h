#pragma once
#include "ObsRefs.h"
#include "ObsRuntime.h"
#include "Studio.h" // Status

#include <atomic>
#include <memory>
#include <string>

namespace getup::obs {

enum class VirtualCamState { Idle, Running, Stopping };

struct VirtualCamInfo {
	VirtualCamState state = VirtualCamState::Idle;
	std::string lastError;
};

// Publishes the program (what is on air) to libobs' `virtualcam_output`, which writes NV12 frames into a shared-memory queue.
// Other programs see them only through the "OBS Virtual Camera" DirectShow filter, which must be registered system-wide
// (see virtualCamInstalled()); the output itself runs either way. Same threading rules as Recorder.
class VirtualCam {
public:
	explicit VirtualCam(ObsRuntime &runtime);
	~VirtualCam();
	VirtualCam(const VirtualCam &) = delete;
	VirtualCam &operator=(const VirtualCam &) = delete;

	Status start();
	Status stop();
	VirtualCamInfo info();
	// Read-only registry query: is the DirectShow filter registered (so that Zoom, browsers, OBS... can pick the camera)?
	static bool installed();

private:
	struct Shared {
		std::atomic<bool> finished{false};
	};
	static void onStop(void *shared, calldata_t *);
	void reap();

	ObsRuntime &rt_;
	std::unique_ptr<Shared> shared_;
	OutputRef output_;
	bool stopping_ = false;
	std::string lastError_;
};

} // namespace getup::obs
