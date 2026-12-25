#pragma once
#include "Studio.h" // Status

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace getup::obs {

// Length in seconds of a finished media file, or nothing when it has no video, ends early or cannot be read to its end.
// Reads the whole file without decoding it.
std::optional<double> playableSeconds(const std::filesystem::path &file) noexcept;

struct StillPicture {
	int width = 0, height = 0;
	std::vector<uint8_t> bgra; // rows without padding
};

// A picture from the middle of a finished media file, no larger than maxWidth x maxHeight, or nothing when it has no video that
// can be decoded. Decodes a few frames on the calling thread: not for the GUI's or the engine's.
std::optional<StillPicture> pictureOf(const std::filesystem::path &file, int maxWidth, int maxHeight) noexcept;

enum class RemuxState { Queued, Working, Done, Failed, Cancelled };

struct RemuxJob {
	int id = 0;
	std::filesystem::path source, target; // target: set once Done
	RemuxState state = RemuxState::Queued;
	int percent = 0;
	std::string note; // Failed: why. Done: what the recording itself was missing, if anything
};

// Copies MKV recordings into MP4 files without re-encoding (libobs' own remuxer), one at a time on a low-priority
// thread. The recording is never changed or deleted. The copy is written next to it as "<name>.getup-partial.mp4" and only
// gets its final name after every track, packet count and timing matched the recording. Callable from any thread; needs
// obs.dll but no running engine.
class RemuxQueue {
public:
	// A job is refused when less than the recording's size plus `reserveBytes` is free.
	explicit RemuxQueue(uint64_t reserveBytes = 512ull * 1024 * 1024);
	~RemuxQueue(); // cancels the job in progress and removes its partial file
	RemuxQueue(const RemuxQueue &) = delete;
	RemuxQueue &operator=(const RemuxQueue &) = delete;

	Status add(const std::filesystem::path &source);
	void cancel(int id); // no effect on a finished job
	void clearFinished();
	std::vector<RemuxJob> jobs() const;

private:
	void run(std::stop_token stop);
	RemuxJob *find(int id); // with m_ held

	const uint64_t reserveBytes_;
	mutable std::mutex m_;
	std::condition_variable_any wake_;
	std::vector<RemuxJob> jobs_;
	int nextId_ = 1;
	std::jthread worker_; // last: starts after, and stops before, everything it uses
};

} // namespace getup::obs
