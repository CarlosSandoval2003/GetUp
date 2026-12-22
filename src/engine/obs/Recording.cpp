#include "Recording.h"

#include "ObsRefs.h"
#include "Redact.h"
#include "Utf8.h"
#include "TestSources.h"

#include <obs.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>

namespace getup::obs {

namespace {

struct StopWaiter {
	std::mutex m;
	std::condition_variable cv;
	bool stopped = false;
	int code = 0;
};

void onStop(void *param, calldata_t *cd)
{
	auto *w = static_cast<StopWaiter *>(param);
	std::lock_guard<std::mutex> lock(w->m);
	w->code = static_cast<int>(calldata_int(cd, "code"));
	w->stopped = true;
	w->cv.notify_all();
}

RecordingResult fail(RecordingResult r, std::string code, std::string msg)
{
	r.ok = false;
	r.error = {std::move(code), getup::redactSecrets(msg)};
	return r;
}

} // namespace

RecordingResult recordFixture(ObsRuntime &rt, const RecordingRequest &req)
{
	namespace fs = std::filesystem;
	RecordingResult res;
	if (!rt.onOwnerThread())
		return fail(res, "wrong_thread", "Engine calls must run on the thread that created the runtime.");

	// Preflight (PLAN 5.3 / 8.1): never overwrite, never write into a missing folder.
	const fs::path parent = req.outputPath.parent_path().empty() ? fs::path(".") : req.outputPath.parent_path();
	std::error_code ec;
	if (!fs::is_directory(parent, ec))
		return fail(res, "invalid_output_path", "The output folder does not exist.");
	if (fs::exists(req.outputPath, ec))
		return fail(res, "output_exists", "The output file already exists; refusing to overwrite.");
	if (req.durationSeconds < 1 || req.durationSeconds > 3600)
		return fail(res, "config_invalid", "Duration must be between 1 and 3600 seconds.");
	if (!obs_get_encoder_codec(req.videoEncoderId.c_str()))
		return fail(res, "encoder_unsupported", "Video encoder '" + req.videoEncoderId + "' is not registered.");
	if (!obs_get_encoder_codec(req.audioEncoderId.c_str()))
		return fail(res, "encoder_unsupported", "Audio encoder '" + req.audioEncoderId + "' is not registered.");

	// Declaration order = creation order; destruction runs in reverse, so output goes first.
	SourceRef pattern, tone;
	SceneRef scene;
	EncoderRef venc, aenc;
	OutputRef output;
	StopWaiter waiter;
	signal_handler_t *sh = nullptr;

	struct Cleanup { // detach callbacks before the output dies, then clear the program channel
		signal_handler_t *&sh;
		StopWaiter &w;
		bool clearProgram;
		~Cleanup()
		{
			if (sh)
				signal_handler_disconnect(sh, "stop", onStop, &w);
			if (clearProgram)
				obs_set_output_source(0, nullptr);
		}
	} cleanup{sh, waiter, req.useFixtureScene};

	obs_video_info ovi{};
	obs_get_video_info(&ovi);

	if (req.useFixtureScene) {
		DataRef ps(obs_data_create());
		obs_data_set_int(ps.get(), "width", ovi.base_width);
		obs_data_set_int(ps.get(), "height", ovi.base_height);
		pattern.reset(obs_source_create(kTestPatternId, "getup pattern", ps.get(), nullptr));
		tone.reset(obs_source_create(kTestToneId, "getup tone", nullptr, nullptr));
		if (!pattern || !tone)
			return fail(res, "source_failed", "Could not create the fixture sources.");
		// Private on purpose: scenes in the main canvas stay alive after release (canvas keeps them until
		// obs_source_remove), which would leave the tone thread running past engine shutdown.
		scene.reset(obs_scene_create_private("getup fixture scene"));
		if (!scene)
			return fail(res, "scene_failed", "Could not create the fixture scene.");
		// obs_scene_add returns an item owned by the scene (borrowed here), so nothing to release.
		obs_sceneitem_t *i1 = obs_scene_add(scene.get(), pattern.get());
		obs_sceneitem_t *i2 = obs_scene_add(scene.get(), tone.get());
		if (!i1 || !i2)
			return fail(res, "scene_failed", "Could not add sources to the scene.");
		obs_set_output_source(0, obs_scene_get_source(scene.get()));

	} else {
		obs_source_t *prog = obs_get_output_source(0);
		if (!prog)
			return fail(res, "no_program", "No program scene is set on the output channel.");
		obs_source_release(prog);
	}

	DataRef vs(obs_encoder_defaults(req.videoEncoderId.c_str()));
	if (!vs)
		vs.reset(obs_data_create());
	obs_data_set_string(vs.get(), "rate_control", "CBR");
	obs_data_set_int(vs.get(), "bitrate", req.videoBitrateKbps);
	obs_data_set_int(vs.get(), "keyint_sec", 2);
	venc.reset(obs_video_encoder_create(req.videoEncoderId.c_str(), "getup rec video", vs.get(), nullptr));
	DataRef as(obs_encoder_defaults(req.audioEncoderId.c_str()));
	if (!as)
		as.reset(obs_data_create());
	obs_data_set_int(as.get(), "bitrate", req.audioBitrateKbps);
	aenc.reset(obs_audio_encoder_create(req.audioEncoderId.c_str(), "getup rec audio", as.get(), 0, nullptr));
	if (!venc || !aenc)
		return fail(res, "encoder_failed", "Could not create the encoders.");
	obs_encoder_set_video(venc.get(), obs_get_video());
	obs_encoder_set_audio(aenc.get(), obs_get_audio());

	DataRef os(obs_data_create());
	obs_data_set_string(os.get(), "path", toUtf8(req.outputPath).c_str());
	output.reset(obs_output_create("ffmpeg_muxer", "getup rec", os.get(), nullptr));
	if (!output)
		return fail(res, "output_unsupported", "The ffmpeg_muxer output is not available.");
	obs_output_set_video_encoder(output.get(), venc.get());
	obs_output_set_audio_encoder(output.get(), aenc.get(), 0);
	sh = obs_output_get_signal_handler(output.get());
	signal_handler_connect(sh, "stop", onStop, &waiter);

	if (!obs_output_start(output.get())) {
		const char *le = obs_output_get_last_error(output.get());
		res.outputLastError = getup::redactSecrets(le ? le : "");
		return fail(res, "output_start_failed", res.outputLastError.empty() ? "Output failed to start." : res.outputLastError);
	}

	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(req.durationSeconds);
	if (req.whileRecording)
		req.whileRecording();
	{
		std::unique_lock<std::mutex> lock(waiter.m);
		waiter.cv.wait_until(lock, deadline, [&] { return waiter.stopped; }); // early stop = failure below
	}
	bool earlyStop;
	{
		std::lock_guard<std::mutex> lock(waiter.m);
		earlyStop = waiter.stopped;
	}
	if (!earlyStop)
		obs_output_stop(output.get());
	{
		std::unique_lock<std::mutex> lock(waiter.m);
		if (!waiter.cv.wait_for(lock, std::chrono::seconds(20), [&] { return waiter.stopped; })) {
			lock.unlock();
			obs_output_force_stop(output.get());
			return fail(res, "output_stop_timeout", "The output did not finalize within 20 seconds.");
		}
		res.stopCode = waiter.code;
	}
	res.totalFrames = obs_output_get_total_frames(output.get());
	const char *le = obs_output_get_last_error(output.get());
	res.outputLastError = getup::redactSecrets(le ? le : "");
	if (res.stopCode != OBS_OUTPUT_SUCCESS)
		return fail(res, "output_failed", res.outputLastError.empty() ? "Output stopped with an error." : res.outputLastError);
	if (earlyStop)
		return fail(res, "output_stopped_early", "The output stopped before the requested duration.");
	res.ok = true;
	return res;
}

} // namespace getup::obs
