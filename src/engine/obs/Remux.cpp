#include "Remux.h"

#include "Utf8.h"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <media-io/media-remux.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>

namespace getup::obs {

namespace {

namespace fs = std::filesystem;

constexpr double kTimingToleranceS = 0.05;

struct HandleCloser {
	using pointer = HANDLE;
	void operator()(HANDLE h) const { CloseHandle(h); }
};
using Handle = std::unique_ptr<HANDLE, HandleCloser>;

Handle openShared(const fs::path &p, DWORD access, DWORD share)
{
	const HANDLE h = CreateFileW(p.c_str(), access, share, nullptr, OPEN_EXISTING, 0, nullptr);
	return Handle(h == INVALID_HANDLE_VALUE ? nullptr : h);
}

double sizeOf(const Handle &h)
{
	LARGE_INTEGER n{};
	return h && GetFileSizeEx(h.get(), &n) ? double(n.QuadPart) : 0;
}

using Tick = std::function<bool(double fraction)>; // progress of the current pass; false = stop

struct Track {
	AVMediaType type;
	AVCodecID codec;
	int width, height, sampleRate, channels;
	int64_t packets = 0;
	double first = INFINITY, last = -INFINITY; // seconds
};

struct Media {
	bool opened = false, stopped = false; // stopped: Tick said so
	bool cut = false;                     // ends before its header says, or in the middle of a packet
	std::vector<Track> tracks;
	double start = INFINITY, end = -INFINITY; // earliest and latest timestamp of any track
};

// Reads every packet (no decoding): this also proves that the whole file is readable.
Media inspect(const fs::path &path, double bytes, const Tick &tick)
{
	Media m;
	AVFormatContext *raw = nullptr;
	if (avformat_open_input(&raw, toUtf8(path).c_str(), nullptr, nullptr) < 0)
		return m;
	const std::unique_ptr<AVFormatContext, void (*)(AVFormatContext *)> ctx(raw, [](AVFormatContext *c) { avformat_close_input(&c); });
	if (avformat_find_stream_info(raw, nullptr) < 0)
		return m;
	m.opened = true;
	for (unsigned i = 0; i < raw->nb_streams; ++i) {
		const AVCodecParameters &c = *raw->streams[i]->codecpar;
		m.tracks.push_back({c.codec_type, c.codec_id, c.width, c.height, c.sample_rate, c.ch_layout.nb_channels});
	}
	const std::unique_ptr<AVPacket, void (*)(AVPacket *)> pkt(av_packet_alloc(), [](AVPacket *p) { av_packet_free(&p); });
	int rc = 0;
	for (unsigned n = 0; (rc = av_read_frame(raw, pkt.get())) >= 0; ++n) {
		if (size_t(pkt->stream_index) < m.tracks.size()) {
			Track &t = m.tracks[pkt->stream_index];
			++t.packets;
			if (pkt->pts != AV_NOPTS_VALUE) {
				const double at = double(pkt->pts) * av_q2d(raw->streams[pkt->stream_index]->time_base);
				t.first = (std::min)(t.first, at);
				t.last = (std::max)(t.last, at);
				m.start = (std::min)(m.start, at);
				m.end = (std::max)(m.end, at);
			}
		}
		const double pos = double(pkt->pos);
		av_packet_unref(pkt.get());
		if (n % 64 == 0 && !tick(bytes > 0 ? pos / bytes : 0)) {
			m.stopped = true;
			return m;
		}
	}
	m.cut = rc != AVERROR_EOF || (raw->duration != AV_NOPTS_VALUE && double(raw->duration) / AV_TIME_BASE > m.end + 1);
	return m;
}

std::string label(const Media &m, size_t i)
{
	return "track " + std::to_string(i + 1) + " (" + avcodec_get_name(m.tracks[i].codec) + ")";
}

// Empty when the copy holds the same tracks, packets and timing as the recording.
std::string difference(const Media &in, const Media &out)
{
	if (!out.opened)
		return "it cannot be read back";
	if (in.tracks.size() != out.tracks.size())
		return "it has " + std::to_string(out.tracks.size()) + " of " + std::to_string(in.tracks.size()) + " tracks";
	for (size_t i = 0; i < in.tracks.size(); ++i) {
		const Track &a = in.tracks[i], &b = out.tracks[i];
		if (a.type != b.type || a.codec != b.codec || a.width != b.width || a.height != b.height || a.sampleRate != b.sampleRate || a.channels != b.channels)
			return label(in, i) + " has a different format";
		if (a.packets != b.packets)
			return label(in, i) + " has " + std::to_string(b.packets) + " of " + std::to_string(a.packets) + " packets";
		// Start relative to the file (audio/video sync) and length.
		const double sync = (a.first - in.start) - (b.first - out.start);
		const double length = (a.last - a.first) - (b.last - b.first);
		if (std::isfinite(a.first) && !(std::abs(sync) < kTimingToleranceS && std::abs(length) < kTimingToleranceS))
			return label(in, i) + " has different timing";
	}
	return {};
}

struct CopyProgress {
	const Tick &tick;
	Handle file; // libobs measures the recording with an ANSI call, which fails on non-ASCII paths: watch the copy grow instead
	double bytes;
	bool stopped = false;
};

bool onCopyProgress(void *p, float)
{
	auto *c = static_cast<CopyProgress *>(p);
	c->stopped = c->stopped || !c->tick(sizeOf(c->file) / c->bytes);
	return !c->stopped;
}

void convert(RemuxJob &job, const fs::path &partial, uint64_t reserveBytes, const Tick &progress)
{
	auto fail = [&](const std::string &why) {
		job.state = RemuxState::Failed;
		job.note = why;
	};
	// Three passes over about the same number of bytes: read the recording, copy it, read the copy.
	int pass = 0;
	const Tick tick = [&](double f) { return progress((pass + std::clamp(f, 0.0, 1.0)) / 3); };

	// Shares reading only: refused while something still writes the recording, and nothing can change it during the copy.
	const Handle source = openShared(job.source, GENERIC_READ, FILE_SHARE_READ);
	if (!source)
		return fail(GetLastError() == ERROR_SHARING_VIOLATION ? "This file is still being recorded, or another program is using it."
								      : "This file cannot be opened.");
	const double bytes = sizeOf(source);
	std::error_code ec;
	const auto space = fs::space(job.source.parent_path(), ec);
	if (!ec && double(space.available) < bytes + double(reserveBytes))
		return fail("Not enough free space: the copy needs " + std::to_string(uint64_t((bytes + double(reserveBytes)) / 1048576) + 1) + " MB free in the same folder.");
	fs::remove(partial, ec); // left behind when a previous conversion was interrupted
	if (ec)
		return fail("The unfinished copy of an earlier conversion is in use. Close the program that has it open and try again.");

	const Media in = inspect(job.source, bytes, tick);
	if (in.stopped)
		return;
	if (!in.opened || std::none_of(in.tracks.begin(), in.tracks.end(), [](const Track &t) { return t.packets > 0; }))
		return fail("This file holds no readable audio or video.");
	for (size_t i = 0; i < in.tracks.size(); ++i)
		if (avformat_query_codec(av_guess_format("mp4", nullptr, nullptr), in.tracks[i].codec, FF_COMPLIANCE_NORMAL) != 1)
			return fail("MP4 cannot hold " + label(in, i) + " without re-encoding it.");

	pass = 1;
	media_remux_job_t remux = nullptr;
	if (!media_remux_job_create(&remux, toUtf8(job.source).c_str(), toUtf8(partial).c_str()))
		return fail("The MP4 file could not be created in this folder.");
	CopyProgress copy{tick, openShared(partial, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE), bytes};
	const bool copied = media_remux_job_process(remux, onCopyProgress, &copy);
	media_remux_job_destroy(remux);
	if (copy.stopped) // libobs reports a stopped copy as a success
		return;
	if (!copied && !in.cut) // a recording cut short ends in a read error, although all of its packets were copied
		return fail("The copy could not be written. Check the free space on the disk.");

	pass = 2;
	const Media out = inspect(partial, sizeOf(copy.file), tick);
	if (out.stopped)
		return;
	if (const std::string why = difference(in, out); !why.empty())
		return fail("The copy was discarded because " + why + ". The recording is untouched.");

	copy.file.reset();
	fs::path target = job.source;
	target.replace_extension(L".mp4");
	for (int n = 1; !MoveFileW(partial.c_str(), target.c_str()); ++n) { // fails instead of overwriting
		if (GetLastError() != ERROR_ALREADY_EXISTS && GetLastError() != ERROR_FILE_EXISTS)
			return fail("The finished copy could not be renamed.");
		target.replace_filename(job.source.stem().wstring() + L" (" + std::to_wstring(n) + L").mp4");
	}
	job.target = target;
	job.state = RemuxState::Done;
	job.percent = 100;
	if (in.cut)
		job.note = "The recording was cut short. Everything readable was copied.";
}

} // namespace

std::optional<double> playableSeconds(const fs::path &file) noexcept
{
	try {
		const Media m = inspect(file, 0, [](double) { return true; });
		if (m.opened && !m.cut && std::any_of(m.tracks.begin(), m.tracks.end(), [](const Track &t) { return t.type == AVMEDIA_TYPE_VIDEO && t.packets > 0; }))
			return m.end - m.start;
	} catch (const std::exception &) { // e.g. out of memory: called from a libobs thread, which must not see it
	}
	return std::nullopt;
}

std::optional<StillPicture> pictureOf(const fs::path &file, int maxWidth, int maxHeight) noexcept
{
	try {
		AVFormatContext *raw = nullptr;
		if (avformat_open_input(&raw, toUtf8(file).c_str(), nullptr, nullptr) < 0)
			return std::nullopt;
		const std::unique_ptr<AVFormatContext, void (*)(AVFormatContext *)> ctx(raw, [](AVFormatContext *c) { avformat_close_input(&c); });
		const AVCodec *codec = nullptr;
		const int video = avformat_find_stream_info(raw, nullptr) < 0 ? -1 : av_find_best_stream(raw, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
		if (video < 0)
			return std::nullopt;
		const std::unique_ptr<AVCodecContext, void (*)(AVCodecContext *)> decoder(avcodec_alloc_context3(codec), [](AVCodecContext *c) { avcodec_free_context(&c); });
		const auto freeFrame = [](AVFrame *f) { av_frame_free(&f); };
		const std::unique_ptr<AVFrame, void (*)(AVFrame *)> frame(av_frame_alloc(), freeFrame), shown(av_frame_alloc(), freeFrame);
		const std::unique_ptr<AVPacket, void (*)(AVPacket *)> pkt(av_packet_alloc(), [](AVPacket *p) { av_packet_free(&p); });
		const std::unique_ptr<SwsContext, void (*)(SwsContext *)> scaler(sws_alloc_context(), [](SwsContext *c) { sws_free_context(&c); });
		if (!decoder || !frame || !shown || !pkt || !scaler || avcodec_parameters_to_context(decoder.get(), raw->streams[video]->codecpar) < 0 || avcodec_open2(decoder.get(), codec, nullptr) < 0)
			return std::nullopt;
		if (raw->duration > 0) // the start is often black; without an index it stays at the start
			av_seek_frame(raw, -1, (raw->start_time == AV_NOPTS_VALUE ? 0 : raw->start_time) + raw->duration / 2, AVSEEK_FLAG_BACKWARD);
		bool got = false;
		for (int n = 0; n < 2000 && !got; ++n) { // a damaged file is not read to its end
			const bool more = av_read_frame(raw, pkt.get()) >= 0;
			if (!more || pkt->stream_index == video)
				avcodec_send_packet(decoder.get(), more ? pkt.get() : nullptr); // at the end: whatever the decoder still holds
			av_packet_unref(pkt.get());
			got = avcodec_receive_frame(decoder.get(), frame.get()) == 0;
			if (!more)
				break;
		}
		if (!got || frame->width <= 0 || frame->height <= 0)
			return std::nullopt;
		const double scale = (std::min)({double(maxWidth) / frame->width, double(maxHeight) / frame->height, 1.0});
		StillPicture out{(std::max)(1, int(std::lround(frame->width * scale))), (std::max)(1, int(std::lround(frame->height * scale))), {}};
		shown->format = AV_PIX_FMT_BGRA;
		shown->width = out.width;
		shown->height = out.height;
		scaler->flags = SWS_AREA;
		if (av_frame_get_buffer(shown.get(), 0) < 0 || sws_scale_frame(scaler.get(), shown.get(), frame.get()) < 0)
			return std::nullopt;
		out.bgra.resize(size_t(out.width) * out.height * 4);
		if (av_image_copy_to_buffer(out.bgra.data(), int(out.bgra.size()), shown->data, shown->linesize, AV_PIX_FMT_BGRA, out.width, out.height, 1) < 0)
			return std::nullopt;
		return out;
	} catch (const std::exception &) { // e.g. a file name that is not valid Unicode
		return std::nullopt;
	}
}

RemuxQueue::RemuxQueue(uint64_t reserveBytes) : reserveBytes_(reserveBytes), worker_([this](std::stop_token s) { run(s); }) {}
RemuxQueue::~RemuxQueue() = default; // jthread: requests stop and joins

RemuxJob *RemuxQueue::find(int id)
{
	const auto it = std::find_if(jobs_.begin(), jobs_.end(), [id](const RemuxJob &j) { return j.id == id; });
	return it == jobs_.end() ? nullptr : &*it;
}

Status RemuxQueue::add(const fs::path &source)
{
	auto bad = [](const char *code, const char *msg) { return Status{Error{code, msg, {}}}; };
	std::error_code ec;
	if (_wcsicmp(source.extension().c_str(), L".mkv") != 0)
		return bad("config_invalid", "Only MKV recordings can be converted.");
	if (!fs::is_regular_file(source, ec))
		return bad("invalid_input_path", "The recording was not found. It may have been moved or deleted.");
	const std::lock_guard lock(m_);
	for (const RemuxJob &j : jobs_)
		if ((j.state == RemuxState::Queued || j.state == RemuxState::Working) && fs::equivalent(j.source, source, ec))
			return bad("already_queued", "This recording is already in the list.");
	std::erase_if(jobs_, [&](const RemuxJob &j) { return j.state != RemuxState::Done && fs::equivalent(j.source, source, ec); }); // a retry replaces the failed or cancelled try
	RemuxJob job;
	job.id = nextId_++;
	job.source = source;
	jobs_.push_back(std::move(job));
	wake_.notify_one();
	return {};
}

void RemuxQueue::cancel(int id)
{
	const std::lock_guard lock(m_);
	if (RemuxJob *j = find(id); j && (j->state == RemuxState::Queued || j->state == RemuxState::Working))
		j->state = RemuxState::Cancelled; // the worker notices at its next progress report
}

void RemuxQueue::clearFinished()
{
	const std::lock_guard lock(m_);
	std::erase_if(jobs_, [](const RemuxJob &j) { return j.state != RemuxState::Queued && j.state != RemuxState::Working; });
}

std::vector<RemuxJob> RemuxQueue::jobs() const
{
	const std::lock_guard lock(m_);
	return jobs_;
}

void RemuxQueue::run(std::stop_token stop)
{
	// Behind recording and streaming. Not THREAD_MODE_BACKGROUND_BEGIN: it took 4-24 s instead of 1.1 s for 580 MB, and a recording
	// made during eleven conversions kept its frame cadence without it.
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
	auto queued = [&] { return std::find_if(jobs_.begin(), jobs_.end(), [](const RemuxJob &j) { return j.state == RemuxState::Queued; }); };
	std::unique_lock lock(m_);
	while (wake_.wait(lock, stop, [&] { return queued() != jobs_.end(); }) && !stop.stop_requested()) {
		const auto next = queued();
		next->state = RemuxState::Working;
		RemuxJob job = *next;
		lock.unlock();
		const Tick tick = [&](double f) {
			const std::lock_guard l(m_);
			RemuxJob *j = find(job.id);
			if (stop.stop_requested() || !j || j->state != RemuxState::Working)
				return false;
			j->percent = int(f * 100);
			return true;
		};
		fs::path partial = job.source;
		partial.replace_extension(L".getup-partial.mp4");
		try {
			convert(job, partial, reserveBytes_, tick);
		} catch (const std::exception &) { // e.g. a file name that is not valid Unicode; must not take a live stream down
			job.state = RemuxState::Failed;
			job.note = "This file cannot be converted.";
		}
		std::error_code ec;
		fs::remove(partial, ec); // already renamed when Done
		lock.lock();
		if (RemuxJob *j = find(job.id); j && (j->state == RemuxState::Working || job.state == RemuxState::Done)) // a cancel that came too late: the file exists
			*j = job;
	}
}

} // namespace getup::obs
