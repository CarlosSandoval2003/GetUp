#include "Streamer.h"

#include "Platforms.h"
#include "Recorder.h" // makeEncoders
#include "Redact.h"

#include <obs.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <thread>

namespace getup::obs {

namespace {

constexpr int kIdle = 0, kConnecting = 1, kLive = 2, kReconnecting = 3, kStopping = 4, kFinished = 5;
constexpr size_t kMaxUrl = 2048, kMaxKey = 1024;

int64_t nowMs()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool lowerStartsWith(const std::string &s, const char *prefix)
{
	const size_t n = std::strlen(prefix);
	return s.size() >= n && std::equal(prefix, prefix + n, s.begin(), [](char a, char b) { return a == std::tolower(static_cast<unsigned char>(b)); });
}

bool hasBadChars(const std::string &s)
{
	return std::any_of(s.begin(), s.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f || c == ' '; });
}

std::string describeStop(int code, const std::string &service)
{
	const std::string name = getup::serviceName(service);
	if (code == OBS_OUTPUT_INVALID_STREAM && service == getup::kTikTok)
		return "Needs a new key. TikTok did not accept this one, which may have expired. Copy the address and the key again from LIVE Center.";
	if (code == OBS_OUTPUT_INVALID_STREAM && !service.empty())
		return name + " did not accept the stream key. Copy it again from its page.";
	if (code == OBS_OUTPUT_CONNECT_FAILED && !service.empty())
		return "Could not connect to " + name + ". Check " + (getup::typedServer(service) ? "the address and " : "") + "your network, or try again later.";
	switch (code) {
	case OBS_OUTPUT_BAD_PATH: return "The server address is not valid.";
	case OBS_OUTPUT_CONNECT_FAILED: return "Could not connect to the server. Check the address, whether it is RTMP or RTMPS, the port and your network.";
	case OBS_OUTPUT_INVALID_STREAM: return "The server refused the stream. Check the stream key and the server path.";
	case OBS_OUTPUT_DISCONNECTED: return "The connection to the server was lost and could not be restored.";
	case OBS_OUTPUT_UNSUPPORTED: return "The selected encoder or protocol is not supported on this computer.";
	case OBS_OUTPUT_ENCODE_ERROR: return "The encoder failed while streaming.";
	default: return "The stream stopped with an error.";
	}
}

} // namespace

std::string streamServerHost(const std::string &server)
{
	size_t b = server.find("://");
	if (b == std::string::npos)
		return {};
	b += 3;
	size_t e = server.find_first_of("/?#", b);
	std::string authority = server.substr(b, e == std::string::npos ? std::string::npos : e - b);
	if (size_t at = authority.rfind('@'); at != std::string::npos)
		authority.erase(0, at + 1); // userinfo may carry credentials
	return authority;
}

std::string streamServerWarning(const std::string &server)
{
	if (!lowerStartsWith(server, "rtmp://"))
		return {};
	std::string host = streamServerHost(server);
	if (!host.empty() && host[0] == '[')
		host = host.substr(0, host.find(']') + 1);
	else
		host = host.substr(0, host.find(':'));
	std::transform(host.begin(), host.end(), host.begin(), [](unsigned char c) { return std::tolower(c); });
	if (host == "127.0.0.1" || host == "localhost" || host == "[::1]")
		return {};
	return "This address is not encrypted: the video and the stream key travel in the clear. Use an rtmps:// address when the service offers one.";
}

std::vector<std::string> listStreamServices()
{
	std::vector<std::string> out;
	PropertiesRef props(obs_get_service_properties("rtmp_common"));
	obs_property_t *p = props ? obs_properties_get(props.get(), "service") : nullptr;
	for (size_t i = 0; p && i < obs_property_list_item_count(p); ++i) {
		const char *v = obs_property_list_item_string(p, i);
		if (v && *v && !obs_property_list_item_disabled(p, i))
			out.emplace_back(v);
	}
	out.emplace_back(getup::kTikTok);
	return out;
}

std::vector<ServerOption> listStreamServers(const std::string &service, std::string *keyPage)
{
	std::vector<ServerOption> out;
	if (keyPage)
		*keyPage = service == getup::kTikTok ? "https://livecenter.tiktok.com/activity/obs_onboarding" : "";
	if (getup::typedServer(service))
		return out;
	const auto known = listStreamServices();
	if (std::find(known.begin(), known.end(), service) == known.end())
		return out;
	PropertiesRef props(obs_get_service_properties("rtmp_common"));
	if (!props)
		return out;
	DataRef s(obs_data_create());
	obs_data_set_string(s.get(), "service", service.c_str());
	obs_properties_apply_settings(props.get(), s.get()); // runs the module's "service selected" callback, which fills the servers
	if (const std::string page = obs_data_get_string(s.get(), "stream_key_link"); keyPage && page.rfind("https://", 0) == 0)
		*keyPage = page;
	obs_property_t *p = obs_properties_get(props.get(), "server");
	for (size_t i = 0; p && i < obs_property_list_item_count(p); ++i) {
		const char *name = obs_property_list_item_name(p, i), *url = obs_property_list_item_string(p, i);
		if (url && *url && !obs_property_list_item_disabled(p, i))
			out.push_back({name ? name : url, url});
	}
	return out;
}

StreamTarget streamTarget(const StreamConfig &cfg)
{
	StreamTarget t{cfg.server, cfg.key};
	if (cfg.service == getup::kTwitch) {
		// The module only has the plain addresses of Twitch. Twitch publishes the same ones with rtmps:// in its list of servers, and there
		// is no way back to plain when that fails: the key would travel in the clear. "auto" is the first one of that list.
		if (const size_t at = cfg.server.find("://"); at != std::string::npos)
			t.server = "rtmps" + cfg.server.substr(at);
		else if (cfg.server == "auto")
			t.server = "rtmps://ingest.global-contribute.live-video.net/app";
		if (cfg.bandwidthTest)
			t.key += (t.key.find('?') == std::string::npos ? "?" : "&") + std::string("bandwidthtest=true");
	}
	return t;
}

// Enough to know what the service changes in the encoders.
static ServiceRef serviceWithoutKey(const StreamConfig &cfg)
{
	const bool custom = getup::typedServer(cfg.service);
	DataRef s(obs_data_create());
	obs_data_set_string(s.get(), custom ? "server" : "service", (custom ? cfg.server : cfg.service).c_str());
	return ServiceRef(obs_service_create_private(custom ? "rtmp_custom" : "rtmp_common", "getup check", s.get()));
}

StreamProfileCheck checkStreamProfile(const StreamConfig &cfg)
{
	StreamProfileCheck r;
	ServiceRef service;
	if (!getup::typedServer(cfg.service))
		service = serviceWithoutKey(cfg);
	const std::string who = service ? getup::serviceName(cfg.service) : "An RTMP server";
	if (const char *codec = obs_get_encoder_codec(cfg.videoEncoderId.c_str()))
		r.h264 = std::strcmp(codec, "h264") == 0;
	auto check = [&](const std::string &encoder, const char *output, const char **accepted, const char *what) {
		const char *c = obs_get_encoder_codec(encoder.c_str());
		if (!c || !r.error.empty())
			return; // an unknown encoder has its own error
		const std::string codec = c;
		bool ok = (";" + std::string(output ? output : "") + ";").find(";" + codec + ";") != std::string::npos;
		if (ok && accepted) // no list: the service does not say
			for (ok = false; *accepted && !ok; ++accepted)
				ok = codec == *accepted;
		if (!ok)
			r.error = who + " does not accept " + (codec == "h264" ? "H.264" : codec == "hevc" ? "HEVC" : codec == "av1" ? "AV1" : codec == "opus" ? "Opus" : codec) + " " + what +
				  ". Choose another " + what + " encoder in Settings, Output.";
	};
	check(cfg.videoEncoderId, obs_get_output_supported_video_codecs("rtmp_output"), service ? obs_service_get_supported_video_codecs(service.get()) : nullptr, "video");
	check(cfg.audioEncoderId, obs_get_output_supported_audio_codecs("rtmp_output"), service ? obs_service_get_supported_audio_codecs(service.get()) : nullptr, "audio");
	int video = 0, audio = 0;
	if (service)
		obs_service_get_max_bitrate(service.get(), &video, &audio); // libobs lowers the encoders to it on its own
	if (video && cfg.videoBitrateKbps > video)
		r.note = who + " accepts at most " + std::to_string(video) + " kbps of video, so GetUp sends that.";
	if (audio && cfg.audioBitrateKbps > audio)
		r.note += (r.note.empty() ? "" : " ") + who + " accepts at most " + std::to_string(audio) + " kbps of audio, so GetUp sends that.";
	if (!r.error.empty())
		return r;
	service = serviceWithoutKey(cfg);
	const EncoderSettings e = encoderSettings(cfg.videoEncoderId, cfg.audioEncoderId, cfg.videoBitrateKbps, cfg.audioBitrateKbps, service.get());
	r.videoKbps = int(obs_data_get_int(e.video.get(), "bitrate"));
	r.audioKbps = int(obs_data_get_int(e.audio.get(), "bitrate"));
	r.encoding = (cfg.canvas ? "vertical " : "") + cfg.videoEncoderId + obs_data_get_json(e.video.get());
	return r;
}

Status makeStreamEncoders(const StreamConfig &cfg, EncoderRef &video, EncoderRef &audio, size_t audioMixer)
{
	if (const StreamProfileCheck p = checkStreamProfile(cfg); !p.error.empty())
		return Status{Error{"encoder_incompatible", p.error, {}}};
	return makeEncoders(cfg.videoEncoderId, cfg.audioEncoderId, cfg.videoBitrateKbps, cfg.audioBitrateKbps, "getup stream", serviceWithoutKey(cfg).get(), video, audio, audioMixer, cfg.canvas);
}

OpenEncoders openStreamEncoders(const StreamConfig &cfg)
{
	OpenEncoders e;
	if (!makeStreamEncoders(cfg, e.video, e.audio).ok())
		return e;
	e.opener.reset(obs_output_create("null_output", "getup stream opener", nullptr, nullptr));
	obs_output_set_video_encoder(e.opener.get(), e.video.get());
	obs_output_set_audio_encoder(e.opener.get(), e.audio.get(), 0);
	obs_output_initialize_encoders(e.opener.get(), 0);
	return e;
}

int videoKbpsThatFits(int uploadMbps, int streams, int audioKbpsOfAll)
{
	const int kbps = streams < 1 ? 0 : int((uploadMbps * 1000 * kUploadShare - audioKbpsOfAll) / streams) / 100 * 100;
	return kbps < 1000 ? 0 : kbps;
}

Streamer::Streamer(ObsRuntime &runtime) : rt_(runtime), shared_(std::make_unique<Shared>()) {}

void Streamer::onStart(void *p, calldata_t *)
{
	static_cast<Shared *>(p)->liveMs = nowMs();
	int expect = kConnecting; // a stop that already won the race must not be overwritten
	static_cast<Shared *>(p)->phase.compare_exchange_strong(expect, kLive);
}

void Streamer::onReconnect(void *p, calldata_t *)
{
	auto *s = static_cast<Shared *>(p);
	++s->attempt; // libobs signals every try
	int expect = kLive;
	if (s->phase.compare_exchange_strong(expect, kReconnecting))
		++s->reconnects;
}

void Streamer::onReconnected(void *p, calldata_t *)
{
	static_cast<Shared *>(p)->attempt = 0;
	int expect = kReconnecting;
	static_cast<Shared *>(p)->phase.compare_exchange_strong(expect, kLive);
}

void Streamer::onStop(void *p, calldata_t *cd)
{
	auto *s = static_cast<Shared *>(p);
	s->stopCode = static_cast<int>(calldata_int(cd, "code"));
	s->phase = kFinished;
}

Status checkStreamConfig(const StreamConfig &cfg)
{
	auto err = [](const char *code, std::string msg) { return Status{Error{code, std::move(msg), {}}}; };
	const bool typed = getup::typedServer(cfg.service), tiktok = cfg.service == getup::kTikTok;
	if (cfg.server.empty() && tiktok) // whether the account has access is something that only TikTok can tell
		return err("server_missing", "Needs RTMP access. TikTok gives a server address and a stream key to the accounts that may stream from other programs. Open LIVE Center to see if yours has them.");
	if (cfg.server.empty())
		return err("server_missing", "Enter the server address of your streaming service.");
	if (typed &&
	    (!(lowerStartsWith(cfg.server, "rtmp://") || lowerStartsWith(cfg.server, "rtmps://")) || streamServerHost(cfg.server).empty() ||
	     cfg.server.size() > kMaxUrl || hasBadChars(cfg.server)))
		return err("server_invalid", "The server address must be a rtmp:// or rtmps:// URL without spaces.");
	if (cfg.key.size() > kMaxKey || std::any_of(cfg.key.begin(), cfg.key.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f; }))
		return err("key_invalid", "The stream key is too long or contains invalid characters.");
	if (tiktok && cfg.key.empty())
		return err("key_missing", "Needs a stream key. Copy it from LIVE Center, next to the address.");
	if (!typed) {
		const auto known = listStreamServices();
		if (std::find(known.begin(), known.end(), cfg.service) == known.end())
			return err("service_unknown", "That streaming service is not in the list.");
		const auto servers = listStreamServers(cfg.service);
		if (std::none_of(servers.begin(), servers.end(), [&](const ServerOption &o) { return o.url == cfg.server; }))
			return err("server_invalid", "Choose one of the servers offered for this service.");
		if (cfg.key.empty())
			return err("key_missing", "Enter the stream key of your account for this service.");
	}
	if (cfg.videoBitrateKbps < 100 || cfg.videoBitrateKbps > 100000 || cfg.audioBitrateKbps < 32 || cfg.audioBitrateKbps > 1024)
		return err("config_invalid", "Video bitrate must be 100-100000 kbps and audio bitrate 32-1024 kbps.");
	if (cfg.delaySec < 0 || cfg.delaySec > 900 || cfg.reconnectRetries < 0 || cfg.reconnectRetries > 100 || cfg.reconnectSec < 1 || cfg.reconnectSec > 60)
		return err("config_invalid", "Delay must be 0-900 s, retries 0-100 and the retry wait 1-60 s.");
	if (const StreamProfileCheck p = checkStreamProfile(cfg); !p.error.empty())
		return err("encoder_incompatible", p.error);
	return {};
}

Streamer::~Streamer()
{
	if (!output_)
		return;
	requestStop();
	if (stopper_.joinable())
		stopper_.join(); // returns when libobs is done with the stop request (a stalled first connection can take ~30 s)
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5); // a delay buffer must not hold the app open
	while (shared_->phase.load() != kFinished && std::chrono::steady_clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	if (shared_->phase.load() != kFinished)
		obs_output_force_stop(output_.get());
	reap();
}

void Streamer::requestStop()
{
	for (int from : {kConnecting, kLive, kReconnecting}) {
		int expect = from;
		if (shared_->phase.compare_exchange_strong(expect, kStopping)) {
			cancelling_ = from != kLive;
			// obs_output_stop ignores an output that is not active yet, so a first connection in progress needs the forced variant.
			obs_output_t *out = output_.get();
			stopper_ = std::thread([out, from] { from == kConnecting ? obs_output_force_stop(out) : obs_output_stop(out); });
			return;
		}
	}
}

Status Streamer::err(const char *code, std::string msg) const
{
	return Status{Error{code, getup::redactSecrets(msg), {}}};
}

double Streamer::uptime() const
{
	const int64_t since = shared_->liveMs.load();
	return since ? (nowMs() - since) / 1000.0 : 0;
}

void Streamer::reap()
{
	if (!output_)
		return;
	if (signal_handler_t *sh = obs_output_get_signal_handler(output_.get())) {
		signal_handler_disconnect(sh, "start", onStart, shared_.get());
		signal_handler_disconnect(sh, "stop", onStop, shared_.get());
		signal_handler_disconnect(sh, "reconnect", onReconnect, shared_.get());
		signal_handler_disconnect(sh, "reconnect_success", onReconnected, shared_.get());
	}
	if (stopper_.joinable())
		stopper_.join();
	output_.reset(); // outputs first: they reference the service and the encoders
	keep_.reset();
	service_.reset();
	venc_.reset();
	aenc_.reset();
	shared_->phase = kIdle;
}

Status Streamer::start(const StreamConfig &cfg)
{
	if (!rt_.onOwnerThread())
		return err("wrong_thread", "Engine calls must run on the thread that created the runtime.");
	info(); // reaps a finished session so the state below is current
	if (output_)
		return err("already_streaming", "A stream is already in progress.");
	const Status s = begin(cfg);
	if (!s.ok())
		last_.lastError = s.error.message;
	return s;
}

Status Streamer::begin(const StreamConfig &cfg)
{
	last_ = {};
	kbps_ = 0;
	cancelling_ = false;
	servicePreset_ = cfg.service;
	getup::addKnownSecret(cfg.key); // from here on no message and no log line shows it
	if (const size_t q = cfg.server.find('?'); q != std::string::npos)
		getup::addKnownSecret(cfg.server.substr(q + 1));

	if (const Status s = checkStreamConfig(cfg); !s.ok())
		return s;
	if (obs_source_t *prog = obs_get_output_source(0))
		obs_source_release(prog);
	else
		return err("no_program", "There is no scene on air to stream.");

	const bool custom = getup::typedServer(cfg.service);
	const StreamTarget to = streamTarget(cfg);
	DataRef ss(obs_data_create());
	obs_data_set_string(ss.get(), "server", to.server.c_str());
	obs_data_set_string(ss.get(), "key", to.key.c_str());
	if (!custom)
		obs_data_set_string(ss.get(), "service", cfg.service.c_str());
	service_.reset(obs_service_create(custom ? "rtmp_custom" : "rtmp_common", "getup stream", ss.get(), nullptr));
	if (!service_)
		return err("service_unavailable", "The rtmp-services module is not loaded.");
	const char *proto = obs_service_get_protocol(service_.get());
	if (!proto || (std::strcmp(proto, "RTMP") != 0 && std::strcmp(proto, "RTMPS") != 0) || !obs_is_output_protocol_registered(proto)) {
		service_.reset();
		return err("protocol_unsupported", "Only RTMP and RTMPS destinations are supported.");
	}
	if (Status st = makeStreamEncoders(cfg, venc_, aenc_); !st.ok()) {
		service_.reset();
		return st;
	}
	output_.reset(obs_output_create("rtmp_output", "getup stream", nullptr, nullptr));
	keep_.reset(obs_output_create("null_output", "getup stream encoders", nullptr, nullptr));
	if (!output_ || !keep_) {
		keep_.reset();
		output_.reset();
		service_.reset();
		venc_.reset();
		aenc_.reset();
		return err("output_unsupported", "The rtmp_output output is not available (is obs-outputs loaded?).");
	}
	obs_output_set_video_encoder(output_.get(), venc_.get());
	obs_output_set_audio_encoder(output_.get(), aenc_.get(), 0);
	obs_output_set_service(output_.get(), service_.get());
	obs_output_set_reconnect_settings(output_.get(), cfg.reconnectRetries, cfg.reconnectSec);
	obs_output_set_delay(output_.get(), static_cast<uint32_t>(cfg.delaySec), 0);

	shared_->phase = kConnecting;
	shared_->stopCode = 0;
	shared_->reconnects = 0;
	shared_->attempt = 0;
	shared_->liveMs = 0;
	signal_handler_t *sh = obs_output_get_signal_handler(output_.get());
	signal_handler_connect(sh, "start", onStart, shared_.get());
	signal_handler_connect(sh, "stop", onStop, shared_.get());
	signal_handler_connect(sh, "reconnect", onReconnect, shared_.get());
	signal_handler_connect(sh, "reconnect_success", onReconnected, shared_.get());
	// rtmp_output prepares the encoders, connects, and only then joins them. If the last stream using them ended in between, libobs would
	// shut them down and this one would be live without sending anything. keep_ joins them at once.
	obs_output_set_video_encoder(keep_.get(), venc_.get());
	obs_output_set_audio_encoder(keep_.get(), aenc_.get(), 0);
	const bool kept = obs_output_start(keep_.get());
	if (!kept || !obs_output_start(output_.get())) {
		const char *le = obs_output_get_last_error(kept ? output_.get() : keep_.get());
		std::string why = le && *le ? le : "The output failed to start.";
		last_.lastError = getup::redactSecrets(why);
		reap();
		return err("output_start_failed", why);
	}
	rateMs_ = nowMs();
	rateBytes_ = 0;
	return {};
}

Status Streamer::stop()
{
	if (!rt_.onOwnerThread())
		return err("wrong_thread", "Engine calls must run on the thread that created the runtime.");
	if (!output_)
		return err("not_streaming", "No stream is in progress.");
	requestStop();
	return {}; // already stopping or finished: info() reports the end
}

StreamInfo Streamer::info()
{
	if (output_ && shared_->phase.load() == kFinished) {
		// The user cancelled the attempt, so its result does not matter. libobs may tell the end twice, first as a failed connection.
		last_.stopCode = cancelling_ ? OBS_OUTPUT_SUCCESS : shared_->stopCode.load();
		last_.frames = obs_output_get_total_frames(output_.get());
		last_.droppedFrames = obs_output_get_frames_dropped(output_.get());
		last_.bytes = obs_output_get_total_bytes(output_.get());
		last_.seconds = uptime();
		last_.reconnects = shared_->reconnects.load();
		if (last_.stopCode != OBS_OUTPUT_SUCCESS) {
			const char *le = obs_output_get_last_error(output_.get());
			std::string why = describeStop(last_.stopCode, servicePreset_);
			if (le && *le)
				why += std::string(" Details: ") + le;
			last_.lastError = getup::redactSecrets(why);
		}
		reap();
	}
	StreamInfo r = last_;
	if (output_) {
		switch (shared_->phase.load()) {
		case kConnecting: r.state = StreamState::Connecting; break;
		case kLive: r.state = StreamState::Live; break;
		case kReconnecting: r.state = StreamState::Reconnecting; break;
		default: r.state = StreamState::Stopping; r.cancelling = cancelling_;
		}
		const int64_t now = nowMs();
		r.seconds = uptime();
		r.bytes = obs_output_get_total_bytes(output_.get());
		r.frames = obs_output_get_total_frames(output_.get());
		r.droppedFrames = obs_output_get_frames_dropped(output_.get());
		r.congestion = obs_output_get_congestion(output_.get());
		r.connectMs = obs_output_get_connect_time_ms(output_.get());
		r.reconnects = shared_->reconnects.load();
		r.attempt = shared_->attempt.load();
		if (now - rateMs_ >= 1000) {
			kbps_ = r.bytes >= rateBytes_ ? (r.bytes - rateBytes_) * 8.0 / (now - rateMs_) : 0;
			rateMs_ = now;
			rateBytes_ = r.bytes;
		}
		r.kbps = kbps_;
	}
	return r;
}

} // namespace getup::obs
