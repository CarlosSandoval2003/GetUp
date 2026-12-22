#include "VirtualCam.h"

#include "Redact.h"

#include <obs.h>

#include <windows.h>

#include <chrono>
#include <thread>

namespace getup::obs {

VirtualCam::VirtualCam(ObsRuntime &runtime) : rt_(runtime), shared_(std::make_unique<Shared>()) {}

void VirtualCam::onStop(void *p, calldata_t *) { static_cast<Shared *>(p)->finished = true; }

VirtualCam::~VirtualCam()
{
	if (!output_)
		return;
	if (!stopping_)
		obs_output_stop(output_.get());
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (!shared_->finished.load() && std::chrono::steady_clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	if (!shared_->finished.load())
		obs_output_force_stop(output_.get());
	reap();
}

void VirtualCam::reap()
{
	if (!output_)
		return;
	if (signal_handler_t *sh = obs_output_get_signal_handler(output_.get()))
		signal_handler_disconnect(sh, "stop", onStop, shared_.get());
	output_.reset();
	stopping_ = false;
}

bool VirtualCam::installed()
{
	HKEY key = nullptr;
	const LONG r = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Classes\\CLSID\\{A3FCE0F5-3493-419F-958A-ABA1250EC20B}", 0, KEY_READ | KEY_WOW64_64KEY, &key);
	if (key)
		RegCloseKey(key);
	return r == ERROR_SUCCESS;
}

Status VirtualCam::start()
{
	auto err = [](const char *code, std::string msg) { return Status{Error{code, getup::redactSecrets(std::move(msg)), {}}}; };
	if (!rt_.onOwnerThread())
		return err("wrong_thread", "Engine calls must run on the thread that created the runtime.");
	info();
	if (output_)
		return err("already_running", "The virtual camera is already running.");
	lastError_.clear();
	if (obs_source_t *prog = obs_get_output_source(0))
		obs_source_release(prog);
	else
		return err("no_program", "There is no scene on air to send to the virtual camera.");
	output_.reset(obs_output_create("virtualcam_output", "getup virtualcam", nullptr, nullptr));
	if (!output_)
		return err("output_unsupported", "The virtual camera output is not available in this build.");
	obs_output_set_media(output_.get(), obs_get_video(), obs_get_audio());
	shared_->finished = false;
	stopping_ = false;
	signal_handler_connect(obs_output_get_signal_handler(output_.get()), "stop", onStop, shared_.get());
	if (!obs_output_start(output_.get())) {
		const char *le = obs_output_get_last_error(output_.get());
		reap();
		lastError_ = le && *le ? le : "The virtual camera could not start. Another program may already be using it.";
		return err("output_start_failed", lastError_);
	}
	return {};
}

Status VirtualCam::stop()
{
	if (!rt_.onOwnerThread())
		return Status{Error{"wrong_thread", "Engine calls must run on the thread that created the runtime.", {}}};
	if (!output_)
		return Status{Error{"not_running", "The virtual camera is not running.", {}}};
	if (!stopping_) {
		stopping_ = true;
		obs_output_stop(output_.get());
	}
	return {};
}

VirtualCamInfo VirtualCam::info()
{
	if (output_ && shared_->finished.load())
		reap();
	VirtualCamInfo r;
	r.lastError = lastError_;
	if (output_)
		r.state = stopping_ ? VirtualCamState::Stopping : VirtualCamState::Running;
	return r;
}

} // namespace getup::obs
